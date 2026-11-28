#!/usr/bin/env python3
"""Прошивальщик RT-860 по стоковому bootloader-протоколу.

Протокол восстановлен из RT860 Upgrade V1_09_250717.exe (см. info/updater/):
  115200 8N1, пакеты connect/update по 5 байт, затем 480 пакетов по 260 байт
  (0x57, seq_hi, seq_lo, 256 данных, checksum). Область приложения:
  0x08002000..0x0801FFFF (120 КиБ), загрузчик 0x08000000..0x08001FFF не
  затрагивается.

Примеры:
  python3 tools/flash.py --dry-run info/stock/RT860_V1.09_250717.hex
  python3 tools/flash.py --port /dev/ttyUSB0 info/stock/RT860_V1.09_250717.hex

Перед прошивкой: выключить радио, зажать PTT, включить, отпустить PTT,
подключить кабель. Прошивка не проверена на живом устройстве.
"""

import argparse
import hashlib
import sys
import time

try:
    import serial
except ImportError:
    serial = None

APP_BASE = 0x08002000
APP_SIZE = 480 * 256
BLOCK_SIZE = 256
BLOCKS = APP_SIZE // BLOCK_SIZE

ACK = 0x06
NAK = 0xFF

CHECKSUM_OFFSET = 0x43
CONNECT = bytes([0x39, 0x33, 0x05, 0x10, 0xC4])
UPDATE = bytes([0x39, 0x33, 0x05, 0x55, 0x09])
END = bytes([0x39, 0x33, 0x05, 0xEE, 0xA2])


def checksum(buf, length):
    return (sum(buf[: length - 1]) + CHECKSUM_OFFSET) & 0xFF


def _hex_checksum_ok(rec):
    return (sum(rec) & 0xFF) == 0


def load_image(path, pad=b"\x00"):
    data = open(path, "rb").read()
    image = bytearray(pad * APP_SIZE)

    if path.lower().endswith((".hex", ".ihex")):
        ext = 0
        seen = 0
        for lineno, line in enumerate(data.decode("ascii", "replace").splitlines(), 1):
            line = line.strip()
            if not line.startswith(":"):
                continue
            try:
                rec = bytes.fromhex(line[1:])
            except ValueError:
                sys.exit(f"{path}:{lineno}: invalid hex")
            if len(rec) < 5 or len(rec) != rec[0] + 5:
                sys.exit(f"{path}:{lineno}: bad record length")
            if not _hex_checksum_ok(rec):
                sys.exit(f"{path}:{lineno}: bad checksum")
            length, addr, rtype = rec[0], (rec[1] << 8) | rec[2], rec[3]
            payload = rec[4 : 4 + length]
            if rtype == 0:
                absolute = ext + addr
                offset = absolute - APP_BASE
                if offset < 0 or offset + length > APP_SIZE:
                    sys.exit(
                        f"{path}:{lineno}: 0x{absolute:08x} outside "
                        f"0x{APP_BASE:08x}..0x{APP_BASE + APP_SIZE - 1:08x}"
                    )
                image[offset : offset + length] = payload
                seen += length
            elif rtype == 1:
                break
            elif rtype == 4:
                if length != 2:
                    sys.exit(f"{path}:{lineno}: bad extended address")
                ext = int.from_bytes(payload, "big") << 16
            elif rtype in (2, 3, 5):
                continue
            else:
                sys.exit(f"{path}:{lineno}: unsupported record type {rtype}")
        if not seen:
            sys.exit(f"{path}: no data records")
    else:
        if len(data) > APP_SIZE:
            sys.exit(f"{path}: {len(data)} bytes > {APP_SIZE} (application area)")
        image[: len(data)] = data

    return bytes(image)


def packet(index, image):
    offset = index * BLOCK_SIZE
    pkt = bytearray(3 + BLOCK_SIZE + 1)
    pkt[0] = 0x57
    pkt[1] = (offset >> 8) & 0xFF
    pkt[2] = offset & 0xFF
    pkt[3 : 3 + BLOCK_SIZE] = image[offset : offset + BLOCK_SIZE]
    pkt[-1] = checksum(pkt, len(pkt))
    return bytes(pkt)


class Flasher:
    def __init__(self, port, image, baud, wait_last, send_end, verbose=False):
        self.port = port
        self.image = image
        self.baud = baud
        self.wait_last = wait_last
        self.send_end = send_end
        self.verbose = verbose
        self.ser = None
        self.last_error = None

    def _log(self, msg):
        if self.verbose:
            print(msg, file=sys.stderr)

    def _read_byte(self, timeout):
        deadline = time.time() + timeout
        while time.time() < deadline:
            b = self.ser.read(1)
            if b:
                return b[0]
        return None

    def _wait_ack(self, timeout=3.0):
        while True:
            b = self._read_byte(timeout)
            if b is None:
                return None
            if b == ACK:
                return ACK
            if b == NAK:
                return NAK
            self._log(f"  ignore 0x{b:02x}")

    def _send_wait(self, pkt, what, retries=4, timeout=3.0):
        for attempt in range(1, retries + 1):
            self.ser.write(pkt)
            self.ser.flush()
            r = self._wait_ack(timeout)
            if r == ACK:
                return True
            self._log(f"  {what}: attempt {attempt}/{retries} -> "
                      f"{'timeout' if r is None else hex(r)}")
            time.sleep(0.05)
        self.last_error = f"{what}: no ACK"
        return False

    def run(self):
        if serial is None:
            sys.exit("pyserial is required: python3 -m pip install pyserial")
        self.ser = serial.Serial(
            self.port,
            self.baud,
            bytesize=8,
            parity="N",
            stopbits=1,
            timeout=0.1,
        )
        try:
            self.ser.dtr = True
        except (OSError, IOError):
            pass
        try:
            time.sleep(0.05)
            self.ser.reset_input_buffer()
            self.ser.reset_output_buffer()

            if not self._send_wait(CONNECT, "connect", retries=4, timeout=0.5):
                return False
            for _ in range(2):
                if not self._send_wait(CONNECT, "connect"):
                    return False
            if not self._send_wait(UPDATE, "update"):
                return False

            for i in range(BLOCKS):
                pkt = packet(i, self.image)
                if i + 1 < BLOCKS:
                    if not self._send_wait(pkt, f"block {i}"):
                        return False
                else:
                    for attempt in range(4):
                        self.ser.write(pkt)
                        self.ser.flush()
                        if not self.wait_last:
                            break
                        r = self._wait_ack(2.0)
                        if r == ACK:
                            break
                        if r == NAK:
                            print("warning: last block NAK, retry",
                                  file=sys.stderr)
                            time.sleep(0.05)
                            continue
                        print(
                            f"warning: last block ACK={r!r}; "
                            "the stock updater also closes without waiting",
                            file=sys.stderr,
                        )
                        break
                    else:
                        self.last_error = "last block: no ACK"
                        return False
                    time.sleep(0.2)
                if (i + 1) % 16 == 0 or i + 1 == BLOCKS:
                    print(f"\r  {i + 1}/{BLOCKS} blocks "
                          f"({(i + 1) * BLOCK_SIZE // 1024}/{APP_SIZE // 1024} KiB)",
                          end="", flush=True)
            print()

            if self.send_end:
                self._send_wait(END, "end", retries=2, timeout=1.0)
            return True
        finally:
            if self.ser and self.ser.is_open:
                self.ser.close()


def main():
    ap = argparse.ArgumentParser(
        description="RT-860 stock bootloader flasher (115200 8N1)",
    )
    ap.add_argument("firmware", help="firmware .hex or .bin (application image)")
    ap.add_argument("--port", default="/dev/ttyUSB0", help="serial port")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--dry-run", action="store_true",
                    help="only parse/check the image, do not open the port")
    ap.add_argument("--no-wait-last", dest="wait_last", action="store_false",
                    help="do not wait for ACK of the last block (stock behavior)")
    ap.add_argument("--send-end", action="store_true",
                    help="send the END packet after the last block (stock tool does not)")
    ap.add_argument("-v", "--verbose", action="store_true")
    args = ap.parse_args()

    image = load_image(args.firmware)
    print(f"image: {args.firmware}")
    print(f"sha256: {hashlib.sha256(image).hexdigest()}")
    print(f"target: 0x{APP_BASE:08x}..0x{APP_BASE + APP_SIZE - 1:08x} "
          f"({APP_SIZE} bytes / {BLOCKS} blocks)")
    print(f"connect={CONNECT.hex(' ')} update={UPDATE.hex(' ')} "
          f"checksum_offset=0x{CHECKSUM_OFFSET:02x}")
    first, last = packet(0, image), packet(BLOCKS - 1, image)
    print(f"first packet: {first[:3].hex(' ')} ... {first[-1]:02x}, "
          f"last: {last[:3].hex(' ')} ... {last[-1]:02x}")

    if args.dry_run:
        for i in range(BLOCKS):
            packet(i, image)
        print("dry-run OK")
        return 0

    print(f"port: {args.port} @ {args.baud} 8N1")
    ok = Flasher(
        args.port,
        image,
        args.baud,
        wait_last=args.wait_last,
        send_end=args.send_end,
        verbose=args.verbose,
    ).run()
    if not ok:
        print("flash failed", file=sys.stderr)
        return 1
    print("done")
    return 0


if __name__ == "__main__":
    sys.exit(main())

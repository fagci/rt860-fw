#!/usr/bin/env python3
"""Дамп внешней SPI-flash W25Q через UART alpha.

Команда: ASCII "RTDUMP\n" на 115200 8N1.
Ответ: 16-байтный заголовок "RTD1" + jedec(u32 LE) + size(u32 LE) +
error(u32 LE), затем raw-дамп и u32 LE контрольная сумма (сумма байтов).

Пример:
  python3 tools/dump_w25q.py --port /dev/ttyUSB0 --out w25q_stock.bin

Перед запуском радио должно быть включено в alpha (не в загрузчике), PTT
не нажат. Во время дампа PTT не нажимать.
"""

import argparse
import hashlib
import os
import struct
import sys
import time

try:
    import serial
except ImportError:
    serial = None

CMD = b"RTDUMP\n"
MAGIC = b"RTD1"
HEADER = struct.Struct("<4sIII")
CHECKSUM = struct.Struct("<I")
MAX_SIZE = 64 * 1024 * 1024


def read_exact(port, size, timeout):
    data = bytearray()
    deadline = time.monotonic() + timeout
    while len(data) < size:
        chunk = port.read(size - len(data))
        if chunk:
            data.extend(chunk)
        elif time.monotonic() >= deadline:
            raise TimeoutError(
                f"нет данных: получено {len(data)} из {size} байт")
    return bytes(data)


def chip_name(jedec):
    manufacturer = jedec & 0xFF
    capacity = (jedec >> 16) & 0xFF
    size = 1 << capacity if 0x10 <= capacity <= 0x1A else 0
    if manufacturer == 0xEF and size:
        return f"Winbond W25Q{size * 8 // (1024 * 1024)}"
    if manufacturer == 0x85 and size:
        return f"Puya P25Q{size * 8 // (1024 * 1024)}"
    if manufacturer == 0xC8 and size:
        return f"GigaDevice GD25Q{size * 8 // (1024 * 1024)}"
    return "unknown"


def main():
    parser = argparse.ArgumentParser(
        description="RT-860: дамп внешней W25Q по UART")
    parser.add_argument("--port", required=True)
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--out", default="w25q_dump.bin")
    parser.add_argument("--timeout", type=float, default=10.0,
                        help="таймаут тишины при чтении, секунды")
    parser.add_argument("--retries", type=int, default=3,
                        help="сколько раз послать RTDUMP до ответа")
    parser.add_argument("--force", action="store_true",
                        help="перезаписать существующий файл")
    args = parser.parse_args()

    if serial is None:
        print("нужен pyserial: pip install pyserial", file=sys.stderr)
        return 2
    if os.path.exists(args.out) and not args.force:
        print(f"{args.out} уже существует (--force для перезаписи)",
              file=sys.stderr)
        return 2

    part = args.out + ".part"
    try:
        port = serial.Serial(args.port, args.baud, timeout=0.5,
                             write_timeout=2)
    except Exception as exc:
        print(f"не открыть {args.port}: {exc}", file=sys.stderr)
        return 2

    try:
        port.dtr = True
    except Exception:
        pass
    time.sleep(0.05)

    try:
        port.reset_input_buffer()
        header = None
        for attempt in range(args.retries):
            port.write(CMD)
            port.flush()
            try:
                header = read_exact(port, HEADER.size, args.timeout)
                break
            except TimeoutError:
                if attempt + 1 == args.retries:
                    raise
                time.sleep(0.3)

        magic, jedec, size, error = HEADER.unpack(header)
        if magic != MAGIC:
            raise RuntimeError(
                f"неверный заголовок: {magic!r} (ожидался {MAGIC!r})")
        if error:
            raise RuntimeError(f"радио вернуло ошибку {error} (нет W25Q?)")
        if not 0 < size <= MAX_SIZE:
            raise RuntimeError(f"подозрительный размер дампа: {size}")

        print(f"W25Q: {chip_name(jedec)} jedec=0x{jedec:06x} "
              f"size={size} байт")

        digest = hashlib.sha256()
        total = 0
        checksum = 0
        started = time.monotonic()

        with open(part, "wb") as out:
            while total < size:
                chunk = port.read(min(65536, size - total))
                if not chunk:
                    if time.monotonic() - started > args.timeout:
                        raise TimeoutError(
                            f"дамп прерван на {total} из {size} байт")
                    continue

                out.write(chunk)
                digest.update(chunk)
                checksum = (checksum + sum(chunk)) & 0xFFFFFFFF
                total += len(chunk)
                started = time.monotonic()

                percent = total * 100 // size
                print(f"\r  {total}/{size} ({percent}%)", end="",
                      file=sys.stderr, flush=True)

        tail = read_exact(port, CHECKSUM.size, args.timeout)
        received = CHECKSUM.unpack(tail)[0]

    except (TimeoutError, RuntimeError, serial.SerialException) as exc:
        print(f"\nошибка: {exc}", file=sys.stderr)
        return 1
    finally:
        port.close()

    print(file=sys.stderr)
    os.replace(part, args.out)

    sha = digest.hexdigest()
    print(f"файл: {args.out}")
    print(f"sha256: {sha}")
    if checksum != received:
        print(f"контрольная сумма не совпала: "
              f"0x{checksum:08x} != 0x{received:08x}", file=sys.stderr)
        return 1
    print(f"checksum: 0x{checksum:08x} OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())

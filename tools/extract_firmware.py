#!/usr/bin/env python3
"""Извлекает встроенную прошивку RT-860 из стокового .exe.

В .NET-строке updater'а лежит Intel HEX без переводов строк:
  :020000040800F2:10200000703C0020...
Скрипт ищет UTF-16LE-строку от :020000040800 до :00000001FF, проверяет
контрольные суммы записей и раскладывает результат в info/stock/.

  python3 tools/extract_firmware.py [RT860*.exe] [--out-dir info/stock]
"""

import argparse
import hashlib
import os
import re
import sys

APP_BASE = 0x08002000
APP_SIZE = 480 * 256


def find_hex_string(exe):
    data = open(exe, "rb").read()
    start_pat = ":020000040800".encode("utf-16le")
    end_pat = ":00000001FF".encode("utf-16le")
    start = data.find(start_pat)
    if start < 0:
        sys.exit(f"{exe}: embedded HEX string not found")
    end = data.find(end_pat, start)
    if end < 0:
        sys.exit(f"{exe}: HEX terminator not found")
    end += len(end_pat)
    return data[start:end].decode("utf-16le")


def parse_hex(text):
    records = []
    chunks = {}
    ext = 0
    i = 0
    while i < len(text):
        if text[i] != ":":
            break
        if i + 11 > len(text):
            sys.exit("truncated record")
        length = int(text[i + 1 : i + 3], 16)
        chars = 1 + 2 * (length + 5)
        rec = text[i : i + chars]
        if len(rec) != chars:
            sys.exit(f"truncated record at {i}")
        raw = bytes.fromhex(rec[1:])
        if len(raw) != length + 5 or (sum(raw) & 0xFF):
            sys.exit(f"bad record at {i}: {rec}")
        addr = (raw[1] << 8) | raw[2]
        rtype = raw[3]
        payload = raw[4 : 4 + length]
        records.append(rec)
        if rtype == 0:
            chunks[ext + addr] = payload
        elif rtype == 1:
            break
        elif rtype == 4:
            ext = int.from_bytes(payload, "big") << 16
        elif rtype not in (2, 3, 5):
            sys.exit(f"unsupported record type {rtype}")
        i += chars
    if not chunks:
        sys.exit("no data records")
    lo = min(chunks)
    hi = max(k + len(v) for k, v in chunks.items())
    image = bytearray(hi - lo)
    for addr, payload in chunks.items():
        image[addr - lo : addr - lo + len(payload)] = payload
    return records, lo, bytes(image)


def main():
    here = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ap = argparse.ArgumentParser()
    ap.add_argument("exe", nargs="?", default=os.path.join(here, "RT860 Upgrade V1_09_250717.exe"))
    ap.add_argument("--out-dir", default=os.path.join(here, "info", "stock"))
    ap.add_argument("--name", default="RT860_V1.09_250717")
    args = ap.parse_args()

    text = find_hex_string(args.exe)
    records, lo, image = parse_hex(text)
    if lo != APP_BASE:
        sys.exit(f"unexpected base 0x{lo:08x}, expected 0x{APP_BASE:08x}")

    os.makedirs(args.out_dir, exist_ok=True)
    hex_path = os.path.join(args.out_dir, args.name + ".hex")
    bin_path = os.path.join(args.out_dir, args.name + ".bin")
    flash_path = os.path.join(args.out_dir, args.name + ".flash.bin")

    with open(hex_path, "w") as f:
        f.write("\n".join(records) + "\n")
    open(bin_path, "wb").write(image)
    flash = bytearray(b"\x00" * APP_SIZE)
    flash[: len(image)] = image
    open(flash_path, "wb").write(flash)

    print(f"records: {len(records)}, image: 0x{lo:08x}..0x{lo + len(image):08x} "
          f"({len(image)} bytes)")
    for path in (hex_path, bin_path, flash_path):
        digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
        print(f"{digest}  {os.path.basename(path)}")


if __name__ == "__main__":
    main()

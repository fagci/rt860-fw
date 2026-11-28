#!/usr/bin/env python3
"""Послать ASCII-команду alpha по UART и напечатать ответ.

Примеры:
  python3 tools/rt_cmd.py RTPING
  python3 tools/rt_cmd.py RTID
  python3 tools/rt_cmd.py RTTEST
  python3 tools/rt_cmd.py RTBOOT   # затем зажать PTT для входа в загрузчик

Для RTDUMP используйте tools/dump_w25q.py (бинарный поток).
"""

import argparse
import sys
import time

try:
    import serial
except ImportError:
    serial = None


def main():
    parser = argparse.ArgumentParser(description="RT-860 alpha UART command")
    parser.add_argument("command")
    parser.add_argument("--port", default="/dev/ttyUSB0")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--timeout", type=float, default=2.0)
    args = parser.parse_args()

    if serial is None:
        print("нужен pyserial: pip install pyserial", file=sys.stderr)
        return 2
    if args.command.upper().startswith("RTDUMP"):
        print("для RTDUMP используйте tools/dump_w25q.py", file=sys.stderr)
        return 2

    try:
        port = serial.Serial(args.port, args.baud, timeout=0.1)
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
        port.write(args.command.encode("ascii") + b"\n")
        port.flush()

        deadline = time.monotonic() + args.timeout
        data = bytearray()
        while time.monotonic() < deadline:
            chunk = port.read(256)
            if chunk:
                data.extend(chunk)
                deadline = time.monotonic() + 0.3
    finally:
        port.close()

    if not data:
        print("(нет ответа)", file=sys.stderr)
        return 1
    sys.stdout.write(data.decode("ascii", "replace"))
    return 0


if __name__ == "__main__":
    sys.exit(main())

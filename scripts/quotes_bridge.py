#!/usr/bin/env python3
"""Serial bridge for the CYD focus timer.

Keep this running while the board is plugged in. It:
  - prints everything the board logs (so it doubles as the serial monitor), and
  - answers "Update local file" on the board by sending break-quotes.txt
    from the project folder over the USB cable.

Run it with PlatformIO's Python (pyserial is already installed there):
    ~/.platformio/penv/bin/python scripts/quotes_bridge.py

Stop it with Ctrl+C before flashing: only one program can use the port at a time.

Protocol (details in src/usb_transfer.h):
    board -> computer:  @@FILE?<name>
    computer -> board:  @@FILE:<size>:<sum>  + 256-byte chunks (board sends @@ACK after each)
                        or  @@FILE:ERR:<message>
"""
import argparse
import glob
import os
import sys
import time

import serial

PROJECT_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ALLOWED = {"break-quotes.txt"}  # only these files can be requested
CHUNK = 256  # must match CHUNK in src/usb_transfer.cpp
ACK_TIMEOUT = 3.0


def wait_for_ack(port):
    """The board saves each chunk to flash, then sends @@ACK. Other lines are log output."""
    end = time.time() + ACK_TIMEOUT
    while time.time() < end:
        raw = port.readline()
        if not raw:
            continue
        line = raw.decode(errors="replace").rstrip("\r\n")
        if line == "@@ACK":
            return True
        if line:
            print(line)
    return False


def send_file(port, name, folder):
    if name not in ALLOWED:
        port.write(f"@@FILE:ERR:{name} is not shared by the computer\n".encode())
        print(f"[bridge] refused request for {name!r}")
        return
    path = os.path.join(folder, name)
    if not os.path.isfile(path):
        port.write(f"@@FILE:ERR:{name} not found on computer\n".encode())
        print(f"[bridge] {path} not found")
        return
    with open(path, "rb") as f:
        data = f.read()
    checksum = sum(data) & 0xFFFFFFFF
    port.write(f"@@FILE:{len(data)}:{checksum}\n".encode())
    port.flush()
    for i in range(0, len(data), CHUNK):
        port.write(data[i:i + CHUNK])
        port.flush()
        if not wait_for_ack(port):
            print(f"[bridge] board stopped answering after {i} bytes")
            return
    print(f"[bridge] sent {name} ({len(data)} bytes)")


def find_port():
    """The CYD's CH340 shows up as /dev/cu.usbserial-<n>; <n> depends on the USB socket."""
    ports = sorted(glob.glob("/dev/cu.usbserial-*"))
    if not ports:
        sys.exit("[bridge] no /dev/cu.usbserial-* port found: is the board plugged in?")
    if len(ports) > 1:
        print(f"[bridge] several USB serial ports, using {ports[0]} (pick one with --port): {', '.join(ports)}")
    return ports[0]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port (default: the first /dev/cu.usbserial-*)")
    ap.add_argument("--baud", type=int, default=115200)
    ap.add_argument("--dir", default=PROJECT_DIR, help="folder holding the shared files")
    args = ap.parse_args()
    if not args.port:
        args.port = find_port()

    port = serial.Serial()
    port.port = args.port
    port.baudrate = args.baud
    port.timeout = 0.2
    # Don't toggle the reset lines when opening, so the board keeps running
    port.dtr = False
    port.rts = False
    try:
        port.open()
    except serial.SerialException as e:
        sys.exit(f"[bridge] can't open {args.port}: {e}\n(is PlatformIO's monitor or another bridge running?)")

    print(f"[bridge] listening on {args.port}, sharing {', '.join(sorted(ALLOWED))} from {args.dir}")
    try:
        while True:
            raw = port.readline()
            if not raw:
                continue
            line = raw.decode(errors="replace").rstrip("\r\n")
            if line.startswith("@@FILE?"):
                send_file(port, line[len("@@FILE?"):].strip(), args.dir)
            elif line:
                print(line)
    except KeyboardInterrupt:
        print("\n[bridge] stopped")
    finally:
        port.close()


if __name__ == "__main__":
    main()

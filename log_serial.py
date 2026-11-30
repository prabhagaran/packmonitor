#!/usr/bin/env python3
"""
Log the ADBMS2950B reader sketch's serial output.

Writes two files per run into --outdir:
  packmon_<timestamp>.log  raw, every line the board emits, timestamped
  packmon_<timestamp>.csv  parsed measurement rows only

The sketch prints a PEC15 self-test preamble and then repeating lines of:
  I1: 0.0000 A  I2: 0.0000 A  PEC OK   |   VB1: 0.000 V  VB2: 0.000 V  PEC OK
Only the measurement lines go to the CSV; everything (self-test, banners,
garbage) goes to the .log.

Usage:
  python log_serial.py                      # auto-detect the Uno, log until Ctrl+C
  python log_serial.py --port COM14
  python log_serial.py --duration 60        # stop after 60 s
"""

import argparse
import csv
import re
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

import serial
from serial.tools import list_ports

# Arduino's float printing can emit nan/inf/ovf, so accept those alongside numbers.
NUM = r"(-?(?:\d+\.?\d*|nan|inf|ovf))"
MEAS_RE = re.compile(
    rf"I1:\s*{NUM}\s*A\s+"
    rf"I2:\s*{NUM}\s*A\s+"
    r"PEC\s+(OK|FAIL)\s*\|\s*"
    rf"VB1:\s*{NUM}\s*V\s+"
    rf"VB2:\s*{NUM}\s*V\s+"
    r"PEC\s+(OK|FAIL)",
    re.IGNORECASE,
)

CSV_HEADER = [
    "timestamp_iso", "elapsed_s",
    "i1_a", "i2_a", "pec_current",
    "vb1_v", "vb2_v", "pec_voltage",
]


def to_float(tok):
    """Arduino prints nan/inf/ovf for non-finite floats; keep them as-is in the CSV."""
    try:
        return float(tok)
    except ValueError:
        return tok.lower()


def autodetect_port():
    """Prefer a port whose description names an Arduino; fall back to a lone USB port."""
    ports = list(list_ports.comports())
    named = [p for p in ports if "arduino" in (p.description or "").lower()]
    if len(named) == 1:
        return named[0].device
    if len(named) > 1:
        raise SystemExit(
            "Multiple Arduino ports found: "
            + ", ".join(p.device for p in named)
            + "\nPick one with --port."
        )
    usb = [p for p in ports if p.vid is not None]
    if len(usb) == 1:
        return usb[0].device
    raise SystemExit(
        "Could not auto-detect the board. Available ports:\n  "
        + "\n  ".join(f"{p.device}  {p.description}" for p in ports)
        + "\nPick one with --port."
    )


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", help="serial port (default: auto-detect)")
    ap.add_argument("--baud", type=int, default=115200,
                    help="baud rate, must match Serial.begin() (default: 115200)")
    ap.add_argument("--outdir", type=Path, default=Path(__file__).parent / "logs",
                    help="directory for the .log/.csv pair (default: ./logs)")
    ap.add_argument("--duration", type=float,
                    help="stop after N seconds (default: run until Ctrl+C)")
    ap.add_argument("--quiet", action="store_true",
                    help="do not echo lines to the console")
    ap.add_argument("--no-reset", action="store_true",
                    help="do not toggle DTR on open; skips the board reset, so you "
                         "will miss the PEC15 self-test preamble but will not "
                         "interrupt a run already in progress")
    args = ap.parse_args()

    port = args.port or autodetect_port()
    args.outdir.mkdir(parents=True, exist_ok=True)
    stamp = datetime.now().strftime("%Y%m%d_%H%M%S")
    log_path = args.outdir / f"packmon_{stamp}.log"
    csv_path = args.outdir / f"packmon_{stamp}.csv"

    try:
        ser = serial.Serial()
        ser.port = port
        ser.baudrate = args.baud
        ser.timeout = 1.0
        # Opening with DTR asserted resets the Uno, so the sketch restarts and we
        # capture its self-test output from the first line.
        ser.dtr = not args.no_reset
        ser.open()
    except serial.SerialException as e:
        raise SystemExit(
            f"Could not open {port}: {e}\n"
            "If this is 'Access is denied', close the Arduino IDE Serial Monitor "
            "or any other program holding the port."
        )

    if not args.no_reset:
        time.sleep(2.0)  # bootloader handoff; discard the reset noise
        ser.reset_input_buffer()

    print(f"Logging {port} @ {args.baud} baud")
    print(f"  raw -> {log_path}")
    print(f"  csv -> {csv_path}")
    print("Ctrl+C to stop.\n")

    started = time.time()
    n_lines = n_rows = 0
    pec_i_fail = pec_v_fail = 0

    try:
        with open(log_path, "w", encoding="utf-8", newline="") as raw, \
             open(csv_path, "w", encoding="utf-8", newline="") as csvf:
            writer = csv.writer(csvf)
            writer.writerow(CSV_HEADER)

            while True:
                if args.duration and (time.time() - started) >= args.duration:
                    break

                raw_line = ser.readline()
                if not raw_line:
                    continue  # read timeout, just loop and re-check duration

                now = time.time()
                iso = datetime.now(timezone.utc).astimezone().isoformat(timespec="milliseconds")
                elapsed = now - started
                text = raw_line.decode("utf-8", errors="replace").rstrip("\r\n")

                raw.write(f"{iso}\t{elapsed:9.3f}\t{text}\n")
                raw.flush()  # flush so a killed run still leaves a usable log
                n_lines += 1

                if not args.quiet:
                    print(f"[{elapsed:8.2f}s] {text}")

                m = MEAS_RE.search(text)
                if m:
                    i1, i2, pec_i, vb1, vb2, pec_v = m.groups()
                    writer.writerow([
                        iso, f"{elapsed:.3f}",
                        to_float(i1), to_float(i2), pec_i.upper(),
                        to_float(vb1), to_float(vb2), pec_v.upper(),
                    ])
                    csvf.flush()
                    n_rows += 1
                    if pec_i.upper() == "FAIL":
                        pec_i_fail += 1
                    if pec_v.upper() == "FAIL":
                        pec_v_fail += 1
    except KeyboardInterrupt:
        print("\nStopped.")
    finally:
        ser.close()

    elapsed = time.time() - started
    print(f"\n{elapsed:.1f} s  |  {n_lines} lines  |  {n_rows} measurement rows")
    if n_rows:
        print(f"PEC failures: current {pec_i_fail}/{n_rows}, voltage {pec_v_fail}/{n_rows}")
    elif n_lines:
        print("No measurement lines matched — check that the sketch's print format "
              "still matches MEAS_RE in this script.")
    else:
        print("No data received at all — check the baud rate and that the board is running.")
    print(f"raw -> {log_path}\ncsv -> {csv_path}")


if __name__ == "__main__":
    sys.exit(main())

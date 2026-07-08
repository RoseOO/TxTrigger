#!/usr/bin/env python3
"""HID diagnostic: probe 16C0:05DF relay device"""
import sys
try:
    import hid
except ImportError:
    print("Install: pip install hidapi"); sys.exit(1)

VID, PID = 0x16C0, 0x05DF

devs = hid.enumerate(VID, PID)
if not devs:
    print("No device found!"); sys.exit(1)

d = devs[0]
print(f"Found: {d['manufacturer_string']} / {d['product_string']}")
print(f"  Usage Page: {d['usage_page']:#06x}  Usage: {d['usage']:#06x}")

dev = hid.Device()
dev.open_path(d['path'])
dev.nonblocking = 0

# Read current feature report
try:
    buf = dev.get_feature_report(0, 64)
    print(f"\nGET_FEATURE ({len(buf)} bytes):")
    print("  " + " ".join(f"{b:02X}" for b in buf))
except Exception as e:
    print(f"GET_FEATURE error: {e}")

# Try sending commands as single bytes in a 64-byte buffer
tests = [
    ("All ON",  0xF9),
    ("R1 ON",   0xF1),
    ("R2 ON",   0xF2),
    ("R3 ON",   0xF3),
    ("R4 ON",   0xF4),
]
print("\n--- Sending SET_FEATURE (1-byte cmds, 64-byte buffer) ---")
for label, cmd in tests:
    try:
        data = [cmd] + [0]*63
        dev.send_feature_report(data)
        print(f"  {label}: {cmd:02X} OK")
    except Exception as e:
        print(f"  {label}: {cmd:02X} ERROR: {e}")

# Read back
try:
    buf2 = dev.get_feature_report(0, 64)
    print(f"\nGET_FEATURE after commands ({len(buf2)} bytes):")
    print("  " + " ".join(f"{b:02X}" for b in buf2[:8]))
    print(f"  byte[0] = {buf2[0]:02X}")
except Exception as e:
    print(f"GET_FEATURE error: {e}")

# Try with 1-byte buffer
print("\n--- Trying 1-byte buffer ---")
try:
    data = [0xF9]
    dev.send_feature_report(data)
    print("  Sent [F9] OK")
except Exception as e:
    print(f"  1-byte send error: {e}")

dev.close()
print("\nDone. Check web UI debug log for HID data.")

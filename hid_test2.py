import hid
import time

dev = hid.Device(vid=0x16C0, pid=0x05DF)

# Try writing an Output report (9 bytes = report ID 6 + 8 data bytes)
print("Writing output report (report ID 6, cmd 0xF1)...")
try:
    dev.write(b'\x06\xF1\x00\x00\x00\x00\x00\x00\x00')
    print("WRITE OK")
except Exception as e:
    print(f"WRITE FAIL: {e}")

time.sleep(0.5)

# Try reading an Input report
print("Reading input report...")
buf = dev.read(64, 2000)
if buf:
    print("READ:", " ".join(f"{b:02X}" for b in buf[:16]))
else:
    print("READ: timeout (no data)")

# Also try Output report without Report ID (8 bytes)
print("\nWriting output (no report ID, 8 bytes, cmd 0xF1)...")
try:
    dev.write(b'\xF1\x00\x00\x00\x00\x00\x00\x00')
    print("WRITE OK")
except Exception as e:
    print(f"WRITE FAIL: {e}")

time.sleep(0.5)

print("Reading input...")
buf = dev.read(64, 2000)
if buf:
    print("READ:", " ".join(f"{b:02X}" for b in buf[:16]))
else:
    print("READ: timeout")

dev.close()
print("Done")

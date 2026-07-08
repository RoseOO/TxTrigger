#!/usr/bin/env python3
"""Fake remote relay controller for testing the SDR USB HID bridge.
Advertises via mDNS, listens on TCP 7373, responds to relay protocol commands."""

import socket
import threading
import time
import sys

try:
    from zeroconf import Zeroconf, ServiceInfo
    HAVE_ZEROCONF = True
except ImportError:
    HAVE_ZEROCONF = False
    print("[WARN] zeroconf not installed — mDNS disabled. Install: pip install zeroconf")

TCP_PORT = 7373
relay_bitmap = 0x00        # R4 R3 R2 R1
tot_seconds = 300           # default TOT in seconds, 0 = infinite
tot_remaining = 0            # current countdown, 0 = idle/inactive

def get_lan_ip():
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.connect(("8.8.8.8", 80))
        ip = s.getsockname()[0]
        s.close()
        return ip
    except Exception:
        return socket.gethostbyname(socket.gethostname())

def apply_bitmap(new_bm):
    global relay_bitmap, tot_remaining
    new_bm &= 0x0F
    relay_bitmap = new_bm
    # Start/stop TOT
    if new_bm and tot_seconds > 0:
        tot_remaining = tot_seconds
    else:
        tot_remaining = 0
    return True

def build_state():
    return "STATE {}{}{}{}\n".format(
        (relay_bitmap & 8) and '1' or '0',
        (relay_bitmap & 4) and '1' or '0',
        (relay_bitmap & 2) and '1' or '0',
        (relay_bitmap & 1) and '1' or '0',
    )

def handle_line(line, addr):
    global tot_seconds, tot_remaining
    line = line.strip()
    if not line:
        return None
    print(f"[{addr}] RX: {line}")
    parts = line.split()
    cmd = parts[0].upper() if parts else ""

    if cmd == "HELLO":
        return "OK\n"
    elif cmd == "PING":
        return "PONG\n"
    elif cmd == "STATE?":
        return build_state()
    elif cmd == "SET" and len(parts) >= 3:
        try:
            r, s = int(parts[1]), int(parts[2])
            if 1 <= r <= 4 and s in (0, 1):
                bm = relay_bitmap
                if s: bm |= (1 << (r - 1))
                else: bm &= ~(1 << (r - 1))
                apply_bitmap(bm)
                print(f"   Relay {r} -> {'ON' if s else 'OFF'}  bitmap={relay_bitmap:#06b}")
                return build_state()
        except ValueError: pass
        return "ERR INVALID_COMMAND\n"
    elif cmd == "ALL" and len(parts) >= 2:
        try:
            s = int(parts[1])
            if s in (0, 1):
                apply_bitmap(0x0F if s else 0x00)
                print(f"   ALL -> {'ON' if s else 'OFF'}  bitmap={relay_bitmap:#06b}")
                return build_state()
        except ValueError: pass
        return "ERR INVALID_COMMAND\n"
    elif cmd == "BITMAP" and len(parts) >= 2:
        try:
            bm = int(parts[1], 16)
            if 0 <= bm <= 0x0F and len(parts[1]) == 2:
                apply_bitmap(bm)
                print(f"   BITMAP -> {bm:#04x}  state={relay_bitmap:#06b}")
                return build_state()
        except ValueError: pass
        return "ERR INVALID_COMMAND\n"
    elif cmd == "TOT" and len(parts) >= 2:
        val = parts[1].upper()
        if val == "INF" or val == "0":
            tot_seconds = 0
            tot_remaining = 0
        else:
            try:
                v = int(val)
                if v >= 0:
                    tot_seconds = v
                    tot_remaining = 0
            except ValueError:
                return "ERR INVALID_COMMAND\n"
        print(f"   TOT set to {tot_seconds}s")
        if tot_remaining > 0:
            return f"TOT {tot_remaining}\n"
        return "TOT INF\n" if tot_seconds == 0 else f"TOT {tot_seconds}\n"
    elif cmd == "TOT?":
        if tot_remaining > 0:
            return f"TOT {tot_remaining}\n"
        return "TOT INF\n" if tot_seconds == 0 else f"TOT {tot_seconds}\n"
    else:
        return "ERR INVALID_COMMAND\n"

def handle_client(conn, addr):
    global tot_remaining, relay_bitmap
    buf = b""
    last_sec = time.time()
    try:
        while True:
            conn.settimeout(1.0)
            try:
                data = conn.recv(1024)
            except socket.timeout:
                data = None
            except Exception:
                break

            if data:
                buf += data
                while b'\n' in buf:
                    line, buf = buf.split(b'\n', 1)
                    resp = handle_line(line.decode('ascii', errors='replace'), addr)
                    if resp:
                        conn.sendall(resp.encode())

            # TOT countdown
            now = time.time()
            if tot_remaining > 0 and now - last_sec >= 1.0:
                last_sec = now
                tot_remaining -= 1
                if tot_remaining == 0:
                    apply_bitmap(0x00)
                    print(f"[{addr}] TOT EXPIRED — forcing relays off")
                    conn.sendall(b"TOT 0\n")
                    conn.sendall(build_state().encode())
    except Exception as e:
        print(f"[{addr}] Error: {e}")
    finally:
        print(f"[{addr}] Disconnected")
        apply_bitmap(0x00)
        conn.close()

def main():
    print(f"=== Fake SDR Remote Relay Controller ===")
    print(f"Listening on TCP port {TCP_PORT}")

    lan_ip = get_lan_ip()
    print(f"LAN IP: {lan_ip}")

    if HAVE_ZEROCONF:
        zc = Zeroconf()
        info = ServiceInfo(
            "_sdrrelay._tcp.local.",
            "sdrrelay._sdrrelay._tcp.local.",
            addresses=[socket.inet_aton(lan_ip)],
            port=TCP_PORT,
            properties={"version": "1"},
            server="sdrrelay.local.",
        )
        zc.register_service(info)
        print(f"mDNS: advertising sdrrelay._tcp.local at {lan_ip}:{TCP_PORT}")

    server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server.bind(("0.0.0.0", TCP_PORT))
    server.listen(1)
    server.settimeout(1)

    print("Ready — waiting for local bridge connection...")
    try:
        while True:
            try:
                conn, addr = server.accept()
                print(f"\n[+] Client connected: {addr}")
                t = threading.Thread(target=handle_client, args=(conn, addr), daemon=True)
                t.start()
            except socket.timeout:
                continue
    except KeyboardInterrupt:
        print("\nShutting down...")
    finally:
        if HAVE_ZEROCONF:
            zc.unregister_all_services()
            zc.close()
        server.close()

if __name__ == "__main__":
    main()

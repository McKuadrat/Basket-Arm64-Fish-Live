#!/usr/bin/env python3
"""Klien Remote Spy untuk PC. HP terhubung lewat adb (USB atau wireless).

  python3 tools/spy.py                      # REPL interaktif
  python3 tools/spy.py -c "classes baileyz" # satu perintah
  python3 tools/spy.py -f skrip.txt         # jalankan file (satu perintah per baris)

Token dibaca otomatis dari HP; kalau gagal pakai --token. --no-adb kalau port sudah
terhubung (mis. dijalankan di Termux di HP yang sama dengan --token manual).
"""
import argparse, re, subprocess, sys, urllib.error, urllib.request

PKG = "com.baileyz.aquarium"

def adb(*a):
    return subprocess.run(["adb", *a], capture_output=True, text=True).stdout

def find_token():
    t = adb("shell", "cat", "/sdcard/Android/data/%s/files/spy_token.txt" % PKG).strip()
    if re.fullmatch(r"[0-9a-f]{16}", t): return t
    m = re.findall(r"token=([0-9a-f]{16})", adb("logcat", "-d", "-s", "SPY:I"))
    return m[-1] if m else None

def send(port, token, text):
    req = urllib.request.Request("http://127.0.0.1:%d/" % port, data=text.encode("utf-8"),
                                 headers={"X-Spy-Token": token})
    try:
        with urllib.request.urlopen(req, timeout=20) as r:
            return r.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        return "HTTP %d: %s" % (e.code, e.read().decode("utf-8", "replace"))
    except Exception as e:
        return "ERR koneksi: %s (game sudah dibuka? sudah adb forward?)" % e

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-c", help="satu perintah")
    ap.add_argument("-f", help="file skrip")
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--token")
    ap.add_argument("--no-adb", action="store_true")
    a = ap.parse_args()
    token = a.token
    if not a.no_adb:
        adb("forward", "tcp:%d" % a.port, "tcp:%d" % a.port)
        token = token or find_token()
    if not token: sys.exit("Token tidak ketemu. Buka game dulu, atau beri --token.")
    if a.c: print(send(a.port, token, a.c), end=""); return
    if a.f: print(send(a.port, token, open(a.f, encoding="utf-8").read()), end=""); return
    try: import readline  # noqa: F401  (riwayat panah atas)
    except ImportError: pass
    print("Remote Spy terhubung. 'help' untuk perintah, Ctrl+D keluar.")
    while True:
        try: line = input("spy> ")
        except (EOFError, KeyboardInterrupt): print(); break
        if line.strip(): print(send(a.port, token, line), end="")

if __name__ == "__main__": main()

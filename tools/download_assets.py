#!/usr/bin/env python3
"""Unduh aset ikan Fish Live dari server cloud aslinya, ekstrak, cek md5 dengan ls.txt.

Pakai (Termux/PC, hanya butuh python3):
    python3 tools/download_assets.py [folder_tujuan]
Default tujuan: /sdcard/.fishlive  (folder yang dibaca game)
Opsi: --base URL  (tambah alamat server cadangan, boleh diulang)
"""
import hashlib, io, os, sys, time, urllib.request, zipfile
from pathlib import Path

BASES = [
    "http://d2mhb2lq46cvu6.cloudfront.net/fish_live/download_res/",
    "http://s3.amazonaws.com/dm-games/fish_live/download_res/",
]
args = sys.argv[1:]
while "--base" in args:
    i = args.index("--base"); BASES.insert(0, args[i + 1].rstrip("/") + "/"); del args[i:i + 2]
dest = Path(args[0] if args else "/sdcard/.fishlive")
ls = Path(__file__).with_name("ls.txt")

# parse ls.txt -> {zip: {file: md5}}
plan, cur = {}, None
for line in ls.read_text().splitlines():
    line = line.strip()
    if not line: continue
    if line.startswith("zip:"): cur = line[4:].strip(); plan[cur] = {}
    elif cur:
        p = line.split()
        if len(p) == 2: plan[cur][p[0]] = p[1]

def md5(b): return hashlib.md5(b).hexdigest()
def fetch(name):
    err = None
    for b in BASES:
        try:
            with urllib.request.urlopen(urllib.request.Request(b + name, headers={"User-Agent": "Dalvik/2.1"}), timeout=15) as r:
                return r.read(), b
        except Exception as e:
            err = "%s -> %s" % (b, e)
    raise RuntimeError(err)

def good(z):
    return all((dest / f).exists() and md5((dest / f).read_bytes()) == m for f, m in plan[z].items())

dest.mkdir(parents=True, exist_ok=True)
ok = skip = fail = streak = 0
for n, (z, files) in enumerate(plan.items(), 1):
    tag = "[%d/%d] %s" % (n, len(plan), z)
    if good(z): skip += 1; print(tag, "sudah ada, md5 OK"); continue
    try:
        data, base = fetch(z)
        with zipfile.ZipFile(io.BytesIO(data)) as zf:
            for m in zf.namelist():
                if m.endswith("/"): continue
                (dest / os.path.basename(m)).write_bytes(zf.read(m))
        streak = 0
        if good(z): ok += 1; print(tag, "OK")
        else: fail += 1; print(tag, "terunduh tapi md5 TIDAK cocok")
    except Exception as e:
        fail += 1; streak += 1; print(tag, "GAGAL:", e)
        if streak >= 3:
            print("\n3 unduhan berturut-turut gagal: server kemungkinan sudah mati / file dihapus. Berhenti.")
            break
print("\nBaru diunduh: %d  Sudah ada: %d  Gagal: %d  -> %s" % (ok, skip, fail, dest))
sys.exit(1 if fail else 0)

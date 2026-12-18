#!/usr/bin/env python3
"""Cek folder aset ikan terhadap daftar md5 di ls.txt.
Pakai: python3 tools/check_assets.py <folder_berisi_png> [tools/ls.txt]
"""
import hashlib, sys
from pathlib import Path
folder = Path(sys.argv[1]); ls = Path(sys.argv[2] if len(sys.argv) > 2 else Path(__file__).with_name("ls.txt"))
ok = bad = miss = 0
for line in ls.read_text().splitlines():
    p = line.split()
    if len(p) != 2 or p[0].startswith("zip:"): continue
    f = folder / p[0]
    if not f.exists(): miss += 1; print("HILANG ", p[0]); continue
    if hashlib.md5(f.read_bytes()).hexdigest() == p[1]: ok += 1
    else: bad += 1; print("MD5 SALAH", p[0])
print("\nOK=%d  md5-salah=%d  hilang=%d" % (ok, bad, miss))

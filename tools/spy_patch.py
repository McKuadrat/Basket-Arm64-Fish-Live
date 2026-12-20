"""Level 'spy' (Remote Spy): level offline + server inspeksi/eksekusi kode di dalam game.

Yang dilakukan patch ini (sisanya dikerjakan tools/spy_build.py setelah apktool b):
  - dm/patch/SpyHook.start: pembungkus dengan try/catch Throwable, jadi kalau dex Spy
    gagal dimuat game tetap jalan.
  - MainActivity.onCreate memanggil SpyHook.start(this).
"""
import sys
from pathlib import Path
from offline_patch import ON_CREATE

def log(*a): print("[patch]", *a)

SPYHOOK_SMALI = """.class public Ldm/patch/SpyHook;
.super Ljava/lang/Object;

.method public static start(Landroid/content/Context;)V
    .locals 1
    :ts
    invoke-static {p0}, Ldm/spy/Spy;->start(Landroid/content/Context;)V
    :te
    return-void
    :h
    move-exception v0
    return-void
    .catch Ljava/lang/Throwable; {:ts .. :te} :h
.end method
"""

def patch_spy(root: Path, smali_dirs):
    dirs = smali_dirs(root)
    (dirs[0] / "dm" / "patch").mkdir(parents=True, exist_ok=True)
    (dirs[0] / "dm" / "patch" / "SpyHook.smali").write_text(SPYHOOK_SMALI, encoding="utf-8")
    hit = 0
    for d in dirs:
        f = d / "com" / "baileyz" / "aquarium" / "MainActivity.smali"
        if not f.exists(): continue
        t = f.read_text(encoding="utf-8")
        t2, k = ON_CREATE.subn(lambda m: m.group(1)
            + "\n    invoke-static {p0}, Ldm/patch/SpyHook;->start(Landroid/content/Context;)V"
            + m.group(2), t, count=1)
        if k: f.write_text(t2, encoding="utf-8"); hit += 1
    if not hit: sys.exit("ERROR: spy: MainActivity.onCreate / invoke-super tidak cocok")
    log("Remote Spy: SpyHook.start dipasang di MainActivity.onCreate")

#!/usr/bin/env python3
"""Kompilasi spy/dm/spy/*.java jadi dex lalu sisipkan ke APK sebagai classesN.dex.

Pemakaian (setelah `apktool b`, sebelum zipalign): spy_build.py unsigned.apk spy
Butuh: javac (JDK 17), $ANDROID_HOME/build-tools/*/d8, $ANDROID_HOME/platforms/android-NN/android.jar
"""
import os, re, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path

def log(*a): print("[spy]", *a)

def newest(parent: Path, pattern: str):
    best = None
    for d in parent.iterdir():
        m = re.fullmatch(pattern, d.name)
        if m:
            key = tuple(int(x) for x in re.findall(r"\d+", d.name))
            if best is None or key > best[0]: best = (key, d)
    if not best: sys.exit("ERROR: tidak ada %s di %s" % (pattern, parent))
    return best[1]

def main():
    apk, src = Path(sys.argv[1]), Path(sys.argv[2])
    sdk = Path(os.environ.get("ANDROID_HOME") or os.environ["ANDROID_SDK_ROOT"])
    bt = newest(sdk / "build-tools", r"\d+(\.\d+)*")
    jar = newest(sdk / "platforms", r"android-\d+") / "android.jar"
    log("build-tools", bt.name, "| android.jar", jar.parent.name)
    javas = sorted(src.rglob("*.java"))
    if not javas: sys.exit("ERROR: tidak ada .java di %s" % src)
    tmp = Path(tempfile.mkdtemp())
    cls, dexdir = tmp / "cls", tmp / "dex"
    cls.mkdir(); dexdir.mkdir()
    subprocess.check_call(["javac", "--release", "8", "-nowarn", "-cp", str(jar),
                           "-d", str(cls)] + [str(j) for j in javas])
    classes = sorted(str(p) for p in cls.rglob("*.class"))
    subprocess.check_call([str(bt / "d8"), "--release", "--min-api", "21", "--lib", str(jar),
                           "--output", str(dexdir)] + classes)
    dex = dexdir / "classes.dex"
    if not dex.exists(): sys.exit("ERROR: d8 tidak menghasilkan classes.dex")
    with zipfile.ZipFile(apk) as z:
        nums = [int(m.group(1) or 1) for n in z.namelist()
                if (m := re.fullmatch(r"classes(\d*)\.dex", n))]
    name = "classes%d.dex" % (max(nums, default=1) + 1)
    with zipfile.ZipFile(apk, "a", zipfile.ZIP_DEFLATED) as z:
        z.write(dex, name)
    log("%d kelas -> %s (%d byte) disisipkan ke %s" % (len(classes), name, dex.stat().st_size, apk))
    shutil.rmtree(tmp, ignore_errors=True)

if __name__ == "__main__": main()

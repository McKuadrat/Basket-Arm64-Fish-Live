#!/usr/bin/env python3
"""Patch hasil `apktool d` agar fish-live.apk jalan di arm64 modern.

Pemakaian: patch_apk.py <folder_apktool> <folder_so_arm64> [--level base|noads|offline|freebuy|spy] [--assets DIR]

base  : ganti lib 32-bit dengan arm64, targetSdk 28, cleartext + legacy storage,
        arahkan penyimpanan ke folder app (tanpa izin storage).
noads : base + matikan init Unity Ads / AppLovin / Facebook (server-nya sudah mati,
        SDK lama rawan crash di Android baru).
offline: noads + 73 aset ikan dibundel di APK (disalin otomatis saat game dibuka) + semua
        panggilan HTTP ke server game dijawab lokal. Butuh: --assets <folder_png>
spy   : offline + Remote Spy (server refleksi 127.0.0.1:8765 di dalam game; dex-nya
        disisipkan oleh tools/spy_build.py setelah apktool b)
"""
import re, shutil, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).parent))

def log(*a): print("[patch]", *a)

def patch_libs(root: Path, sodir: Path):
    lib = root / "lib"
    if lib.exists():
        for d in lib.iterdir():
            log("hapus lib/%s: %s" % (d.name, sorted(p.name for p in d.iterdir())))
            shutil.rmtree(d)
    dst = lib / "arm64-v8a"
    dst.mkdir(parents=True, exist_ok=True)
    sos = sorted(sodir.glob("*.so"))
    if not {s.name for s in sos} >= {"libbasket.so", "libbasketgl1.so", "libbasketgl2.so"}:
        sys.exit("ERROR: .so arm64 tidak lengkap di %s: %s" % (sodir, [s.name for s in sos]))
    for s in sos:
        shutil.copy2(s, dst / s.name); log("pasang", s.name)

def patch_manifest(root: Path):
    mf = root / "AndroidManifest.xml"
    x = mf.read_text(encoding="utf-8")
    m = re.search(r'<application\b[^>]*>', x)
    if not m: sys.exit("ERROR: tag <application> tidak ketemu")
    tag = m.group(0); new = tag
    for k, v in (("android:usesCleartextTraffic", "true"),
                 ("android:requestLegacyExternalStorage", "true"),
                 ("android:extractNativeLibs", "true")):
        if k in new: new = re.sub(k + r'="[^"]*"', '%s="%s"' % (k, v), new)
        else: new = new[:-1] + ' %s="%s">' % (k, v)
    x = x.replace(tag, new, 1)
    # Android 9+ (targetSdk >= 28) tidak lagi menyertakan org.apache.http di classpath.
    # Game memakainya (NameValuePair dll di com.doodlemobile.gamecenter.Platform) -> NoClassDefFoundError.
    if "org.apache.http.legacy" not in x:
        i = x.index(new) + len(new)
        x = x[:i] + '\n        <uses-library android:name="org.apache.http.legacy" android:required="false"/>' + x[i:]
        log("uses-library org.apache.http.legacy ditambahkan")
    mf.write_text(x, encoding="utf-8")
    pkg = re.search(r'package="([^"]+)"', x).group(1)
    log("manifest ok, package =", pkg)
    # targetSdk -> 28 (Android 14+ menolak install targetSdk < 23)
    yml = root / "apktool.yml"; y = yml.read_text(encoding="utf-8")
    if re.search(r"targetSdkVersion:", y):
        y = re.sub(r"targetSdkVersion: *'?\d+'?", "targetSdkVersion: '28'", y)
    else:
        y = re.sub(r"(sdkInfo:\n)", r"\1  targetSdkVersion: '28'\n", y) if "sdkInfo:" in y \
            else y + "\nsdkInfo:\n  targetSdkVersion: '28'\n"
    yml.write_text(y, encoding="utf-8"); log("targetSdkVersion = 28")
    return pkg

STORAGE = """.class public Ldm/patch/Storage;
.super Ljava/lang/Object;

.method public static root()Ljava/io/File;
    .locals 3
    invoke-static {}, Landroid/os/Environment;->getExternalStorageDirectory()Ljava/io/File;
    move-result-object v0
    new-instance v1, Ljava/io/File;
    const-string v2, "Android/data/%s/files"
    invoke-direct {v1, v0, v2}, Ljava/io/File;-><init>(Ljava/io/File;Ljava/lang/String;)V
    invoke-virtual {v1}, Ljava/io/File;->mkdirs()Z
    return-object v1
.end method
"""
GETEXT = "invoke-static {}, Landroid/os/Environment;->getExternalStorageDirectory()Ljava/io/File;"
NEWEXT = "invoke-static {}, Ldm/patch/Storage;->root()Ljava/io/File;"

def smali_dirs(root: Path):
    return [d for d in sorted(root.iterdir()) if d.is_dir() and d.name.startswith("smali")]

def patch_storage(root: Path, pkg: str):
    dirs = smali_dirs(root)
    helper = dirs[0] / "dm" / "patch" / "Storage.smali"
    helper.parent.mkdir(parents=True, exist_ok=True)
    helper.write_text(STORAGE % pkg, encoding="utf-8")
    n = 0
    for d in dirs:
        for f in d.rglob("*.smali"):
            if f == helper: continue
            t = f.read_text(encoding="utf-8")
            if GETEXT in t:
                f.write_text(t.replace(GETEXT, NEWEXT), encoding="utf-8"); n += 1
    log("getExternalStorageDirectory dialihkan di %d file -> /sdcard/Android/data/%s/files" % (n, pkg))

def stub_void_method(text: str, name: str):
    pat = re.compile(r"(\.method [^\n]*? %s\(\)V\n)(.*?)(\.end method)" % re.escape(name), re.S)
    new, k = pat.subn(lambda m: m.group(1) + "    .locals 0\n    return-void\n" + m.group(3), text)
    return new, k

KILL_CALLS = [  # static void -> nop
    r"invoke-static[^\n]*Lcom/unity3d/ads/android/UnityAds;->init\([^\n]*\)V",
    r"invoke-static[^\n]*Lcom/unity3d/ads/android/UnityAds;->changeActivity\([^\n]*\)V",
    r"invoke-static[^\n]*Lcom/applovin/sdk/AppLovinSdk;->initializeSdk\([^\n]*\)V",
]

def patch_noads(root: Path):
    total = 0
    for d in smali_dirs(root):
        for f in d.rglob("*.smali"):
            t = f.read_text(encoding="utf-8"); o = t
            if f.name == "MainActivity.smali" and "baileyz/aquarium" in str(f):
                for nm in ("LoadApploVinVideo", "initFacebook"):
                    t, k = stub_void_method(t, nm); total += k; log("stub", nm, "x%d" % k)
            for p in KILL_CALLS:
                t, k = re.subn(p, "nop", t); total += k
            if t != o: f.write_text(t, encoding="utf-8")
    log("noads: %d perubahan" % total)
    if total == 0: sys.exit("ERROR: patch noads tidak mengenai apa pun, cek nama kelas")

def main():
    a = [x for x in sys.argv[1:] if not x.startswith("--")]
    level = "base"
    if "--level" in sys.argv: level = sys.argv[sys.argv.index("--level") + 1]; a = [x for x in a if x != level]
    assets = None
    if "--assets" in sys.argv:
        assets = sys.argv[sys.argv.index("--assets") + 1]; a = [x for x in a if x != assets]
    root, sodir = Path(a[0]), Path(a[1])
    patch_libs(root, sodir)
    pkg = patch_manifest(root)
    patch_storage(root, pkg)
    if level in ("noads", "offline", "freebuy", "spy"): patch_noads(root)
    if level in ("offline", "freebuy", "spy"):
        from offline_patch import patch_offline
        patch_offline(root, assets, smali_dirs)
    if level == "spy":
        from spy_patch import patch_spy
        patch_spy(root, smali_dirs)
    if level == "freebuy":
        from offline_patch import patch_freebuy
        patch_freebuy(root, smali_dirs)
    log("selesai, level =", level)

if __name__ == "__main__": main()

"""Patch level 'offline' untuk Fish Live: aset ikan dibundel di APK + HTTP dijawab lokal."""
import re, shutil, sys
from pathlib import Path

def log(*a): print("[patch]", *a)

OFFLINE_SMALI = """.class public Ldm/patch/Offline;
.super Ljava/lang/Object;

.method public static install(Landroid/content/Context;)V
    .locals 8
    :ts
    invoke-static {}, Ldm/patch/Storage;->root()Ljava/io/File;
    move-result-object v0
    new-instance v1, Ljava/io/File;
    const-string v2, ".fishlive"
    invoke-direct {v1, v0, v2}, Ljava/io/File;-><init>(Ljava/io/File;Ljava/lang/String;)V
    invoke-virtual {v1}, Ljava/io/File;->mkdirs()Z
    invoke-virtual {p0}, Landroid/content/Context;->getAssets()Landroid/content/res/AssetManager;
    move-result-object v2
    const-string v3, "fishlive"
    invoke-virtual {v2, v3}, Landroid/content/res/AssetManager;->list(Ljava/lang/String;)[Ljava/lang/String;
    move-result-object v3
    array-length v4, v3
    const/4 v5, 0x0
    :loop
    if-ge v5, v4, :te
    aget-object v6, v3, v5
    new-instance v7, Ljava/io/File;
    invoke-direct {v7, v1, v6}, Ljava/io/File;-><init>(Ljava/io/File;Ljava/lang/String;)V
    invoke-static {v2, v6, v7}, Ldm/patch/Offline;->copyOne(Landroid/content/res/AssetManager;Ljava/lang/String;Ljava/io/File;)V
    add-int/lit8 v5, v5, 0x1
    goto :loop
    :te
    return-void
    :h
    move-exception v0
    return-void
    .catch Ljava/lang/Exception; {:ts .. :te} :h
.end method

.method public static copyOne(Landroid/content/res/AssetManager;Ljava/lang/String;Ljava/io/File;)V
    .locals 8
    :ts
    invoke-virtual {p2}, Ljava/io/File;->exists()Z
    move-result v0
    if-eqz v0, :copy
    invoke-virtual {p2}, Ljava/io/File;->length()J
    move-result-wide v0
    const-wide/16 v2, 0x0
    cmp-long v0, v0, v2
    if-gtz v0, :te
    :copy
    const-string v0, "fishlive/"
    invoke-virtual {v0, p1}, Ljava/lang/String;->concat(Ljava/lang/String;)Ljava/lang/String;
    move-result-object v0
    invoke-virtual {p0, v0}, Landroid/content/res/AssetManager;->open(Ljava/lang/String;)Ljava/io/InputStream;
    move-result-object v4
    new-instance v5, Ljava/io/FileOutputStream;
    invoke-direct {v5, p2}, Ljava/io/FileOutputStream;-><init>(Ljava/io/File;)V
    const/16 v0, 0x2000
    new-array v6, v0, [B
    :rd
    invoke-virtual {v4, v6}, Ljava/io/InputStream;->read([B)I
    move-result v7
    if-lez v7, :rdend
    const/4 v0, 0x0
    invoke-virtual {v5, v6, v0, v7}, Ljava/io/OutputStream;->write([BII)V
    goto :rd
    :rdend
    invoke-virtual {v5}, Ljava/io/FileOutputStream;->close()V
    invoke-virtual {v4}, Ljava/io/InputStream;->close()V
    :te
    return-void
    :h
    move-exception v0
    invoke-virtual {p2}, Ljava/io/File;->delete()Z
    return-void
    .catch Ljava/lang/Exception; {:ts .. :te} :h
.end method
"""

# Balasan default sama dengan tools/mock_server.py: {"code":1,"msg":"ok","data":base64(08 00)}.
# Khusus api=LocalOnStartSession balasan membawa doodleid (field 3), kalau tidak game menyimpan
# pemain dengan ID kosong dan tiap buka dianggap pemain baru (progres hilang).
FAKE_JSON = '{"code":1,"msg":"ok","data":"CAA="}'
SESSION_JSON = '{"code":1,"msg":"ok","data":"CAAaFUZJU0hMSVZFLU9GRkxJTkUtMDAwMQ=="}'

FAKEHTTP_SMALI = """.class public Ldm/patch/FakeHttp;
.super Ljava/lang/Object;

.method public static execute(Lorg/apache/http/client/HttpClient;Lorg/apache/http/client/methods/HttpUriRequest;)Lorg/apache/http/HttpResponse;
    .locals 8
    const-string v6, "__DEFAULT__"
    :ts
    check-cast p1, Lorg/apache/http/HttpEntityEnclosingRequest;
    invoke-interface {p1}, Lorg/apache/http/HttpEntityEnclosingRequest;->getEntity()Lorg/apache/http/HttpEntity;
    move-result-object v0
    invoke-static {v0}, Lorg/apache/http/util/EntityUtils;->toString(Lorg/apache/http/HttpEntity;)Ljava/lang/String;
    move-result-object v0
    const-string v1, "api=LocalOnStartSession"
    invoke-virtual {v0, v1}, Ljava/lang/String;->contains(Ljava/lang/CharSequence;)Z
    move-result v0
    if-eqz v0, :build
    const-string v6, "__SESSION__"
    :te
    goto :build
    :h
    move-exception v0
    :build
    new-instance v0, Lorg/apache/http/ProtocolVersion;
    const-string v1, "HTTP"
    const/4 v2, 0x1
    invoke-direct {v0, v1, v2, v2}, Lorg/apache/http/ProtocolVersion;-><init>(Ljava/lang/String;II)V
    new-instance v3, Lorg/apache/http/message/BasicStatusLine;
    const/16 v4, 0xc8
    const-string v5, "OK"
    invoke-direct {v3, v0, v4, v5}, Lorg/apache/http/message/BasicStatusLine;-><init>(Lorg/apache/http/ProtocolVersion;ILjava/lang/String;)V
    new-instance v0, Lorg/apache/http/message/BasicHttpResponse;
    invoke-direct {v0, v3}, Lorg/apache/http/message/BasicHttpResponse;-><init>(Lorg/apache/http/StatusLine;)V
    new-instance v1, Lorg/apache/http/entity/StringEntity;
    const-string v3, "UTF-8"
    invoke-direct {v1, v6, v3}, Lorg/apache/http/entity/StringEntity;-><init>(Ljava/lang/String;Ljava/lang/String;)V
    invoke-virtual {v0, v1}, Lorg/apache/http/message/BasicHttpResponse;->setEntity(Lorg/apache/http/HttpEntity;)V
    return-object v0
    .catch Ljava/lang/Exception; {:ts .. :te} :h
.end method
""".replace("__DEFAULT__", FAKE_JSON.replace('"', '\\"')).replace("__SESSION__", (SESSION_JSON).replace('"', '\\"'))

ON_CREATE = re.compile(
    r"(\.method [^\n]*onCreate\(Landroid/os/Bundle;\)V\n.*?)"
    r"(\n[ \t]*invoke-super \{p0, p1\}, [^\n]*->onCreate\(Landroid/os/Bundle;\)V)", re.S)
EXEC = re.compile(
    r"invoke-(?:interface|virtual) \{([vp]\d+), ([vp]\d+)\}, "
    r"Lorg/apache/http/(?:client/HttpClient|impl/client/[A-Za-z]+);->execute"
    r"\(Lorg/apache/http/client/methods/HttpUriRequest;\)Lorg/apache/http/HttpResponse;")
CHECKNET = re.compile(r"(\.method [^\n]*\bcheckNetwork\(\)Z\n)(.*?)(\.end method)", re.S)

def patch_offline(root: Path, assets, smali_dirs):
    if not assets or not Path(assets).is_dir():
        sys.exit("ERROR: level offline butuh --assets <folder_png>")
    pngs = sorted(Path(assets).glob("*.png"))
    if len(pngs) < 73: sys.exit("ERROR: aset ikan kurang: %d dari 73" % len(pngs))
    dst = root / "assets" / "fishlive"; dst.mkdir(parents=True, exist_ok=True)
    for f in pngs: shutil.copy2(f, dst / f.name)
    log("%d aset ikan dibundel ke assets/fishlive" % len(pngs))

    dirs = smali_dirs(root)
    (dirs[0] / "dm" / "patch").mkdir(parents=True, exist_ok=True)
    (dirs[0] / "dm" / "patch" / "Offline.smali").write_text(OFFLINE_SMALI, encoding="utf-8")

    hit = 0
    for d in dirs:
        f = d / "com" / "baileyz" / "aquarium" / "MainActivity.smali"
        if not f.exists(): continue
        t = f.read_text(encoding="utf-8")
        t2, k = ON_CREATE.subn(lambda m: m.group(1)
            + "\n    invoke-static {p0}, Ldm/patch/Offline;->install(Landroid/content/Context;)V"
            + m.group(2), t, count=1)
        if k: f.write_text(t2, encoding="utf-8"); hit += 1
    if not hit: sys.exit("ERROR: MainActivity.onCreate / invoke-super tidak cocok")
    log("Offline.install dipasang di MainActivity.onCreate")

    (dirs[0] / "dm" / "patch" / "FakeHttp.smali").write_text(FAKEHTTP_SMALI, encoding="utf-8")
    n = 0
    for d in dirs:
        f = d / "com" / "baileyz" / "aquarium" / "dal" / "Client.smali"
        if not f.exists(): continue
        t = f.read_text(encoding="utf-8")
        t2, k = EXEC.subn(lambda m: "invoke-static {%s, %s}, Ldm/patch/FakeHttp;->execute("
            "Lorg/apache/http/client/HttpClient;Lorg/apache/http/client/methods/HttpUriRequest;)"
            "Lorg/apache/http/HttpResponse;" % (m.group(1), m.group(2)), t)
        if k: f.write_text(t2, encoding="utf-8"); n += k
    if n != 1: sys.exit("ERROR: Client.mConnect: HttpClient.execute harusnya 1 panggilan, ketemu %d" % n)
    log("Client.mConnect: HTTP ke server dijawab lokal (FakeHttp)")

    n = 0
    for d in dirs:
        f = d / "com" / "baileyz" / "aquarium" / "MainActivity.smali"
        if not f.exists(): continue
        t = f.read_text(encoding="utf-8")
        t2, k = CHECKNET.subn(lambda m: m.group(1) + "    .locals 1\n    const/4 v0, 0x1\n    return v0\n" + m.group(3), t)
        if k: f.write_text(t2, encoding="utf-8"); n += k
    if n != 1: sys.exit("ERROR: MainActivity.checkNetwork tidak ketemu (%d)" % n)
    log("MainActivity.checkNetwork selalu true")


# ---------------------------------------------------------------------------
# Level 'freebuy': semua top up (beli koin/cash pakai uang asli) jadi gratis.
# Alur asli: MainActivity$24.handleMessage -> IabHelper.launchPurchaseFlow (Google Play)
#   -> $4.onIabPurchaseFinished -> consumeAsync -> $5.onConsumeFinished -> beri koin/cash.
# Patch: panggilan launchPurchaseFlow diganti FreeBuy.buy(), yang langsung memanggil
#   $5.onConsumeFinished dengan Purchase + IabResult(sukses) buatan sendiri.
# ---------------------------------------------------------------------------
FREEBUY_SMALI = """.class public Lcom/baileyz/aquarium/FreeBuy;
.super Ljava/lang/Object;

.method public static buy(Landroid/app/Activity;Ljava/lang/String;ILcom/doodlemobile/inapp/IabHelper$OnIabPurchaseFinishedListener;)V
    .locals 8
    :ts
    check-cast p0, Lcom/baileyz/aquarium/MainActivity;
    new-instance v0, Lcom/baileyz/aquarium/MainActivity$5;
    invoke-direct {v0, p0}, Lcom/baileyz/aquarium/MainActivity$5;-><init>(Lcom/baileyz/aquarium/MainActivity;)V
    new-instance v1, Lorg/json/JSONObject;
    invoke-direct {v1}, Lorg/json/JSONObject;-><init>()V
    const-string v2, "productId"
    invoke-virtual {v1, v2, p1}, Lorg/json/JSONObject;->put(Ljava/lang/String;Ljava/lang/Object;)Lorg/json/JSONObject;
    const-string v2, "orderId"
    const-string v3, "FREE"
    invoke-virtual {v1, v2, v3}, Lorg/json/JSONObject;->put(Ljava/lang/String;Ljava/lang/Object;)Lorg/json/JSONObject;
    invoke-virtual {v1}, Lorg/json/JSONObject;->toString()Ljava/lang/String;
    move-result-object v1
    new-instance v2, Lcom/doodlemobile/inapp/Purchase;
    const-string v3, "inapp"
    const-string v4, ""
    invoke-direct {v2, v3, v1, v4}, Lcom/doodlemobile/inapp/Purchase;-><init>(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V
    new-instance v3, Lcom/doodlemobile/inapp/IabResult;
    const/4 v4, 0x0
    const-string v5, "OK"
    invoke-direct {v3, v4, v5}, Lcom/doodlemobile/inapp/IabResult;-><init>(ILjava/lang/String;)V
    invoke-virtual {v0, v2, v3}, Lcom/baileyz/aquarium/MainActivity$5;->onConsumeFinished(Lcom/doodlemobile/inapp/Purchase;Lcom/doodlemobile/inapp/IabResult;)V
    :te
    return-void
    :h
    move-exception v0
    return-void
    .catch Ljava/lang/Exception; {:ts .. :te} :h
.end method
"""

LAUNCH = re.compile(
    r"invoke-virtual/range \{([vp])(\d+) \.\. ([vp])(\d+)\}, Lcom/doodlemobile/inapp/IabHelper;->launchPurchaseFlow"
    r"\(Landroid/app/Activity;Ljava/lang/String;ILcom/doodlemobile/inapp/IabHelper\$OnIabPurchaseFinishedListener;Ljava/lang/String;\)V")

def patch_freebuy(root: Path, smali_dirs):
    dirs = smali_dirs(root)
    pkgdir = dirs[0] / "com" / "baileyz" / "aquarium"
    pkgdir.mkdir(parents=True, exist_ok=True)
    (pkgdir / "FreeBuy.smali").write_text(FREEBUY_SMALI, encoding="utf-8")
    n = 0
    def sub(m):
        if m.group(1) != m.group(3) or int(m.group(4)) - int(m.group(2)) != 5:
            sys.exit("ERROR: bentuk range launchPurchaseFlow tak terduga: " + m.group(0))
        a = int(m.group(2))
        return ("invoke-static/range {%s%d .. %s%d}, Lcom/baileyz/aquarium/FreeBuy;->buy("
                "Landroid/app/Activity;Ljava/lang/String;ILcom/doodlemobile/inapp/IabHelper$OnIabPurchaseFinishedListener;)V"
                % (m.group(1), a + 1, m.group(1), a + 4))
    for d in dirs:
        f = d / "com" / "baileyz" / "aquarium" / "MainActivity$24.smali"
        if not f.exists(): continue
        t = f.read_text(encoding="utf-8")
        t2, k = LAUNCH.subn(sub, t)
        if k: f.write_text(t2, encoding="utf-8"); n += k
    if n != 1: sys.exit("ERROR: launchPurchaseFlow di MainActivity$24 harusnya 1 panggilan, ketemu %d" % n)
    log("freebuy: pembelian Google Play diganti FreeBuy.buy (top up gratis)")

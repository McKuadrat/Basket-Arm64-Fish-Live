# Port libbasket + libbasketgl2 ke arm64 (Fish Live / Aquarium)

Status per 18 Des 2026: SEMUA 103 fungsi JNI sudah ditulis (44 libbasket + 59 libbasketgl2). Belum pernah di-compile
dengan NDK dan belum diuji di perangkat. Yang sudah dicek: sintaks (clang + header GLES tiruan), logika TileLayer dan
pola indeks lewat harness GL palsu, dan tanda tangan semua method native dicocokkan dengan classes.dex APK.

## Cara build
- Lokal: `cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 && cmake --build build`
- Atau push folder ini ke repo GitHub: workflow `.github/workflows/build.yml` menghasilkan artifact `lib-arm64-v8a` (libbasket.so, libbasketgl2.so).

## Temuan baru dari disassembly (llvm-objdump terhadap .so armeabi-v7a)
Dump radare2 + pembacaan langsung binary. Semua di bawah ini sudah tertulis di kode.

- Pola indeks quad (elements_vbo): per quad, 6 indeks `b, b, b+1, b+2, b+3, b+3`, 4096 quad, gambar pakai GL_TRIANGLE_STRIP.
  Urutan 4 titik quad = strip: kiri-atas, kiri-bawah, kanan-atas, kanan-bawah.
- KOREKSI bagian 1: binding atribut shader berbeda per program.
  Program bertekstur: a_Position=0, a_texcoord=1, a_Color=2. Program tanpa tekstur: a_Position=0, a_Color=1.
- MatrixStack: .so asli membaca `base + top*64` -> struct kini ada di basket_common.h dan dipakai bersama.
- TileAnimation: 8 float per tile (bukan 4). setTileTexcoord/setTileVertices(i, a,b,c,d) = (x, y, lebar, tinggi)
  -> titik (x,y) (x,y+d) (x+c,y) (x+c,y+d). Titik default = persegi -0.5..0.5. Indeks tile = baris*cols + kolom.
  (libbasket.cpp lama menulis 4 float per tile; sudah diganti.)
- TileLayer.createNativeObject(tw, th, perRowTekstur, tidakDipakai, lebarTilePx, tinggiTilePx, kolomLayer, barisLayer, tiles[]):
  nilai tile -1 dilewati; bit 29 = balik vertikal; id = nilai & 0x0FFFFFFF; ada offset setengah-texel.
- Animation.callrender menerima pointer Matrix mentah, callrender1 menerima pointer MatrixStack.
- PointParticle.nativeRender = (positions 3f, colors 4f, count, stack). Method ini TIDAK dideklarasikan di classes.dex
  (kelasnya tidak dipakai Java), jadi hanya disertakan demi kelengkapan.
- Semua method native (kecuali GLES20) di dex bertipe static; kode memakai `jobject` / `jclass` untuk parameter ke-2, ABI-nya sama.

## Penyimpangan kecil dari binary asli (disengaja)
- FBMesh.render di binary asli memakai lokasi uniform u_vmatrix milik program BERTEKSTUR untuk program tanpa tekstur
  (kebetulan sama-sama lokasi 0 di driver umum). Di sini dipakai lokasi yang benar.
- Gambar > 4096 quad dipecah per 4096 (asli tidak memeriksa batas).
- Ada pengecekan null/batas indeks; pointer 0 untuk stack matriks = matriks identitas (sama dengan asli).
- elements_vbo dibuat ulang setiap bglLoadBuildingInResources (asli juga begitu).

## Belum / perlu dicek saat uji
1. Compile dengan NDK asli (kemungkinan hanya perlu perbaikan kecil).
2. Rakit ulang APK (lihat bagian 8 ringkasan lama): hapus lib/armeabi*, taruh .so di lib/arm64-v8a,
   bersihkan inisialisasi jaringan/iklan/Facebook/pengunduhan zip di smali, apktool b, tanda tangan, instal.
3. Bagian pembelian/lisensi (libdecrypt) tetap tidak disentuh, seperti kesepakatan.
4. Debug: `adb logcat -s Basket`. Layar hitam atau sprite miring di percobaan pertama itu wajar.
5. Kalau ada visual terbalik/geser: kandidat penyebab paling mungkin = urutan argumen yang diasumsikan di
   nativeRenderParticle/nativeRenderRects (belum ada pemanggilnya yang diverifikasi dari Java).

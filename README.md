# Fish Live arm64 — cara build

## Build (tanpa install apa pun di PC)
1. Buat repo GitHub, upload **seluruh isi folder ini** (termasuk `apk/fish-live.apk`).
2. Tab **Actions** → tunggu workflow `build-arm64` selesai (± 5–10 menit).
3. Unduh artifact:
   - `fish-live-arm64-offline` → **PAKAI INI untuk main tanpa internet**: 73 aset ikan sudah di dalam APK (folder `fish_assets/`), tidak perlu Termux/izin penyimpanan, semua panggilan ke server game dijawab lokal
   - `fish-live-arm64-base`  → coba ini dulu (hanya lib arm64 + perbaikan penyimpanan/jaringan)
   - `fish-live-arm64-noads` → kalau `base` crash saat start (mematikan init Unity Ads / AppLovin / Facebook)
   - `lib-arm64-v8a`          → hanya `.so`
4. Install APK-nya (izinkan "install dari sumber tidak dikenal").

## Mode offline (`fish-live-arm64-offline`)
- Saat game dibuka, `dm/patch/Offline.install` menyalin `assets/fishlive/*.png` ke `Android/data/<package>/files/.fishlive/` (hanya kalau belum ada), lalu game jalan seperti biasa.
- `DHttpClient.post` (2 varian) langsung mengembalikan balasan sukses yang sama dengan `tools/mock_server.py`, jadi mock server tidak diperlukan.
- Level ini juga mematikan init iklan (seperti `noads`).
- Belum diuji di perangkat. Kalau game tidak mau lanjut dari layar loading, cek `adb logcat -s Basket` dan kabari lognya.

## Aset ikan untuk level `base`/`noads` (tidak ada di APK)
Sprite 73 ikan dulu diunduh game dari server cloud:
- `http://d2mhb2lq46cvu6.cloudfront.net/fish_live/download_res/`
- `http://s3.amazonaws.com/dm-games/fish_live/download_res/`

Server itu kemungkinan sudah mati. Coba unduh dari HP (Termux, sudah `termux-setup-storage`):
```
pkg install python
python3 tools/download_assets.py            # tujuan default: /sdcard/.fishlive
```
Script menyalin hanya file yang md5-nya cocok dengan `ls.txt`, dan berhenti sendiri kalau 3 unduhan berturut-turut gagal.
Kalau server mati, cari file `fish_*.png` dari HP lama / backup, taruh di `/sdcard/.fishlive/`, lalu cek:
`python3 tools/check_assets.py /sdcard/.fishlive`

Setelah APK terpasang: Pengaturan → Aplikasi → Fish Live → Izin → **Penyimpanan / File dan media → Izinkan**
(game lama tidak meminta izin ini sendiri).

## Yang dikerjakan otomatis oleh `tools/patch_apk.py`
- Hapus lib 32-bit (`libdecrypt.so` ikut terbuang: dex tidak memuatnya), pasang `libbasket`, `libbasketgl1` (stub), `libbasketgl2` arm64.
- targetSdk 28 (Android 14+ menolak targetSdk < 23), izinkan HTTP, `requestLegacyExternalStorage`.
- Pastikan izin READ/WRITE_EXTERNAL_STORAGE ada. Opsional `--app-storage`: arahkan penyimpanan ke folder app.
- Tanda tangan baru (keystore dibuat otomatis di CI; tanda tangan asli FRUITSMO tidak bisa dipakai lagi).

## Belum teruji di perangkat (jujur)
- Kode C++ sudah lolos cek sintaks (g++ + header tiruan), tapi belum dikompilasi dengan NDK asli dan belum dijalankan.
- `apktool b` bisa gagal di resource lama; log CI akan menunjukkan baris errornya.
- `libbasketgl1` hanya stub. Kalau game masuk jalur GLES1, log akan menulis peringatan (`adb logcat -s Basket`).
- Patch `noads` memakai pencocokan nama dari dex, bukan hasil menjalankan game.
- Billing (IabHelper) dibiarkan; tanpa Play Store hanya gagal diam-diam.

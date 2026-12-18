// Stub libbasketgl1 untuk arm64.
// Java (GLSurfaceView$EglHelper.start) memanggil System.loadLibrary("basketgl1") di jalur GLES1.
// Semua HP arm64 modern mendukung GLES2, jadi jalur render yang dipakai adalah libbasketgl2.
// Stub ini hanya memastikan loadLibrary tidak melempar UnsatisfiedLinkError.
// Kalau game ternyata masuk jalur GLES1, log "Basket" akan menyebutnya.
#include <jni.h>
#include <android/log.h>

extern "C" JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM*, void*) {
    __android_log_print(ANDROID_LOG_WARN, "Basket",
        "libbasketgl1 (stub) dimuat: jalur GLES1 tidak diimplementasikan di port arm64");
    return JNI_VERSION_1_6;
}

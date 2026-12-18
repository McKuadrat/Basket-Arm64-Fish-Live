// Port arm64 dari libbasket.so (matematika, matrix stack, buffer, animasi tile).
// Nama fungsi JNI diambil dari simbol libbasket.so 32-bit; tanda tangan dari hasil decompile.
#include "basket_common.h"
#include <android/log.h>

using basket::Matrix;
using basket::TileAnimation;
using basket::Animation;

#define JF(cls, name) Java_com_doodlemobile_basket_##cls##_##name

static const float kIdentity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};

// ---------- helper pembuat matriks transformasi (column-major) ----------
static void makeTranslate(float* o, float x, float y, float z) {
    std::memcpy(o, kIdentity, sizeof(kIdentity)); o[12] = x; o[13] = y; o[14] = z;
}
static void makeScale(float* o, float x, float y, float z) {
    std::memcpy(o, kIdentity, sizeof(kIdentity)); o[0] = x; o[5] = y; o[10] = z;
}
// Rotasi dari quaternion (w, x, y, z). Dicocokkan dengan matrix::load_quat di libbasket 32-bit:
// hasilnya TRANSPOSE dari matriks rotasi standar (tanda suku w terbalik), dan TIDAK dinormalisasi.
static void makeFromQuat(float* o, float w, float x, float y, float z) {
    std::memcpy(o, kIdentity, sizeof(kIdentity));
    o[0]  = 1 - 2 * (y * y + z * z);
    o[5]  = 1 - 2 * (x * x + z * z);
    o[10] = 1 - 2 * (x * x + y * y);
    o[1]  = 2 * (x * y - z * w);   o[4] = 2 * (x * y + z * w);
    o[2]  = 2 * (x * z + y * w);   o[8] = 2 * (x * z - y * w);
    o[6]  = 2 * (y * z - x * w);   o[9] = 2 * (y * z + x * w);
}
static void makeAxisAngle(float* o, float ax, float ay, float az, float angle) {
    float len = std::sqrt(ax * ax + ay * ay + az * az);
    if (len == 0.f) { std::memcpy(o, kIdentity, sizeof(kIdentity)); return; }
    ax /= len; ay /= len; az /= len;
    float h = angle * 0.5f, s = std::sin(h);          // sudut dalam RADIAN
    makeFromQuat(o, std::cos(h), ax * s, ay * s, az * s);
}
// Rotasi 2D (sumbu Z), dihitung langsung di tempat seperti matrix::push_rotation(float):
// kolom0' = c*kolom0 + s*kolom1 ; kolom1' = -s*kolom0 + c*kolom1
static void pushRotationZ(float* m, float angle) {
    float c = std::cos(angle), s = std::sin(angle);
    for (int i = 0; i < 4; ++i) {
        float a = m[i], b = m[i + 4];
        m[i]     = c * a + s * b;
        m[i + 4] = c * b - s * a;
    }
}
// push_scale(float) asli TIDAK mengalikan kolom 0-2, melainkan MEMBAGI kolom translasi/w (m[12..15]) dengan s.
static void pushUniformScale(float* m, float s) {
    for (int i = 12; i < 16; ++i) m[i] /= s;
}
// Cocok dengan matrix::load_ortho2d asli: x' = 2(x-cx)/w ; y' = -2(y-cy)/h (Y ke bawah) ; z tetap.
static void makeOrtho2d(float* o, float cx, float cy, float w, float h) {
    std::memcpy(o, kIdentity, sizeof(kIdentity));
    o[0]  = 2.f / w;
    o[5]  = -2.f / h;
    o[10] = 1.f;
    o[12] = -2.f * cx / w;
    o[13] =  2.f * cy / h;
}

extern "C" {

// ======================= MathUtil =======================
JNIEXPORT jfloat JNICALL JF(math_MathUtil, acos)(JNIEnv*, jclass, jfloat v)  { return acosf(v); }
JNIEXPORT jfloat JNICALL JF(math_MathUtil, asin)(JNIEnv*, jclass, jfloat v)  { return asinf(v); }
JNIEXPORT jfloat JNICALL JF(math_MathUtil, atan)(JNIEnv*, jclass, jfloat v)  { return atanf(v); }
JNIEXPORT jfloat JNICALL JF(math_MathUtil, atan2)(JNIEnv*, jclass, jfloat y, jfloat x) { return atan2f(y, x); }
JNIEXPORT jfloat JNICALL JF(math_MathUtil, cos)(JNIEnv*, jclass, jfloat v)   { return cosf(v); }
JNIEXPORT jfloat JNICALL JF(math_MathUtil, sin)(JNIEnv*, jclass, jfloat v)   { return sinf(v); }
JNIEXPORT jfloat JNICALL JF(math_MathUtil, sqrt)(JNIEnv*, jclass, jfloat v)  { return sqrtf(v); }
JNIEXPORT jfloat JNICALL JF(math_MathUtil, tan)(JNIEnv*, jclass, jfloat v)   { return tanf(v); }

// ======================= Matrix =======================
static inline Matrix* M(jlong p) { return reinterpret_cast<Matrix*>(p); }

JNIEXPORT jlong JNICALL JF(math_Matrix, createNativeObject)(JNIEnv*, jclass) { return reinterpret_cast<jlong>(new Matrix()); }
JNIEXPORT void  JNICALL JF(math_Matrix, releaseNativeObject)(JNIEnv*, jclass, jlong p) { delete M(p); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativeCopyTo)(JNIEnv*, jclass, jlong from, jlong to) { *M(to) = *M(from); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativeloadortho2d)(JNIEnv*, jclass, jlong p, jfloat cx, jfloat cy, jfloat w, jfloat h) { makeOrtho2d(M(p)->m, cx, cy, w, h); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativeloadquat)(JNIEnv*, jclass, jlong p, jfloat c, jfloat x, jfloat y, jfloat z) { makeFromQuat(M(p)->m, c, x, y, z); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativepushrotation)(JNIEnv*, jclass, jlong p, jfloat a) { pushRotationZ(M(p)->m, a); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativepushrotation1)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y, jfloat z, jfloat a) { float t[16]; makeAxisAngle(t, x, y, z, a); M(p)->mulRight(t); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativepushrotationwithquat)(JNIEnv*, jclass, jlong p, jfloat c, jfloat x, jfloat y, jfloat z) { float t[16]; makeFromQuat(t, c, x, y, z); M(p)->mulRight(t); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativepushscale)(JNIEnv*, jclass, jlong p, jfloat s) { pushUniformScale(M(p)->m, s); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativepushscale1)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y) { float t[16]; makeScale(t, x, y, 1.f); M(p)->mulRight(t); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativepushscale2)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y, jfloat z) { float t[16]; makeScale(t, x, y, z); M(p)->mulRight(t); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativepushtranslate)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y) { float t[16]; makeTranslate(t, x, y, 0.f); M(p)->mulRight(t); }
JNIEXPORT void  JNICALL JF(math_Matrix, nativepushtranslate1)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y, jfloat z) { float t[16]; makeTranslate(t, x, y, z); M(p)->mulRight(t); }

// ======================= MatrixStack =======================
using basket::MatrixStack;
static inline MatrixStack* S(jlong p) { return reinterpret_cast<MatrixStack*>(p); }

JNIEXPORT jlong JNICALL JF(math_MatrixStack, createNativeObject)(JNIEnv*, jclass, jint size) { return reinterpret_cast<jlong>(new MatrixStack(size)); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, releaseNativeObject)(JNIEnv*, jclass, jlong p) { delete S(p); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativereset)(JNIEnv*, jclass, jlong p) { S(p)->top = 0; S(p)->cur().identity(); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepush)(JNIEnv*, jclass, jlong p) {
    MatrixStack* s = S(p);
    if (s->top + 1 < (int)s->st.size()) { s->st[s->top + 1] = s->st[s->top]; ++s->top; }
    else __android_log_print(ANDROID_LOG_ERROR, "basket", "MatrixStack overflow");
}
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepop)(JNIEnv*, jclass, jlong p) {
    MatrixStack* s = S(p);
    if (s->top > 0) --s->top; else __android_log_print(ANDROID_LOG_ERROR, "basket", "MatrixStack underflow");
}
// Salin matriks teratas stack ke sebuah Matrix.
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativeCopyTo)(JNIEnv*, jclass, jlong stack, jlong mat) { *M(mat) = S(stack)->cur(); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativeloadortho2d)(JNIEnv*, jclass, jlong p, jfloat cx, jfloat cy, jfloat w, jfloat h) { makeOrtho2d(S(p)->cur().m, cx, cy, w, h); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepushrotation)(JNIEnv*, jclass, jlong p, jfloat a) { pushRotationZ(S(p)->cur().m, a); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepushrotation1)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y, jfloat z, jfloat a) { float t[16]; makeAxisAngle(t, x, y, z, a); S(p)->cur().mulRight(t); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepushscale)(JNIEnv*, jclass, jlong p, jfloat s) { pushUniformScale(S(p)->cur().m, s); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepushscale1)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y) { float t[16]; makeScale(t, x, y, 1.f); S(p)->cur().mulRight(t); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepushscale2)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y, jfloat z) { float t[16]; makeScale(t, x, y, z); S(p)->cur().mulRight(t); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepushtranslate)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y) { float t[16]; makeTranslate(t, x, y, 0.f); S(p)->cur().mulRight(t); }
JNIEXPORT void  JNICALL JF(math_MatrixStack, nativepushtranslate1)(JNIEnv*, jclass, jlong p, jfloat x, jfloat y, jfloat z) { float t[16]; makeTranslate(t, x, y, z); S(p)->cur().mulRight(t); }

// ======================= NativeBuffer =======================
// Catatan: parameter pertama writeInt/writeFloat adalah ALAMAT absolut (pObj + offset), bukan handle.
JNIEXPORT jlong JNICALL JF(opengl_NativeBuffer, nativeAlloc)(JNIEnv*, jclass, jlong size) { return reinterpret_cast<jlong>(std::calloc(1, size_t(size))); }
JNIEXPORT void  JNICALL JF(opengl_NativeBuffer, releaseNativeObject)(JNIEnv*, jclass, jlong p) { std::free(reinterpret_cast<void*>(p)); }
JNIEXPORT void  JNICALL JF(opengl_NativeBuffer, writeFloat)(JNIEnv*, jclass, jlong addr, jfloat v) { *reinterpret_cast<float*>(addr) = v; }
JNIEXPORT void  JNICALL JF(opengl_NativeBuffer, writeInt)(JNIEnv*, jclass, jlong addr, jint v) { *reinterpret_cast<int32_t*>(addr) = v; }
// fill() dan fillInt() dideklarasikan di Java tapi TIDAK diekspor libbasket 32-bit, jadi tidak dipakai.

// ======================= Util =======================
JNIEXPORT void JNICALL JF(util_Util, initdbg)(JNIEnv*, jclass) { /* hanya setup debug/crash handler di versi asli */ }

// ======================= Animation / TileAnimation =======================
JNIEXPORT void  JNICALL JF(graphics_Animation, releaseNativeObject)(JNIEnv*, jclass, jlong p) { delete reinterpret_cast<Animation*>(p); }
JNIEXPORT jlong JNICALL JF(graphics_TileAnimation, createNativeObject)(JNIEnv*, jclass, jfloat tw, jfloat th, jint cols, jint rows) {
    return reinterpret_cast<jlong>(new TileAnimation(tw, th, cols, rows));
}
// Layout dikonfirmasi dari tile_animation::set_tile_texcoord/set_tile_vertices (32-bit):
// (a,b,c,d) = (x, y, lebar, tinggi) -> 4 titik strip (x,y) (x,y+d) (x+c,y) (x+c,y+d), 8 float per tile.
JNIEXPORT void JNICALL JF(graphics_TileAnimation, setTileTexcoord)(JNIEnv*, jclass, jlong p, jint i, jfloat a, jfloat b, jfloat c, jfloat d) {
    TileAnimation* t = reinterpret_cast<TileAnimation*>(p);
    if (!t || i < 0 || i >= t->tileCount) return;
    TileAnimation::setQuad(&t->texcoord[size_t(i) * 8], a, b, c, d);
}
JNIEXPORT void JNICALL JF(graphics_TileAnimation, setTileVertices)(JNIEnv*, jclass, jlong p, jint i, jfloat a, jfloat b, jfloat c, jfloat d) {
    TileAnimation* t = reinterpret_cast<TileAnimation*>(p);
    if (!t || i < 0 || i >= t->tileCount) return;
    TileAnimation::setQuad(&t->vertices[size_t(i) * 8], a, b, c, d);
}

} // extern "C"

// Port arm64 dari libbasketgl2.so (OpenGL ES 2.0).
// BAGIAN 1: pembungkus GLES20 + shader + setup program.
// BAGIAN 2: fungsi render (TileLayer, Util.nativeRender*, FBMesh, Rect, StaticImageDrawable,
//           PointParticle, Animation.callrender/callrender1).
// Semua perilaku bagian 2 diturunkan dari disassembly libbasketgl2.so armeabi-v7a (bukan tebakan);
// komentar "asli:" menunjuk ke fungsi 32-bit-nya.
#include "basket_common.h"
#include <GLES2/gl2.h>
#include <android/log.h>
#include <algorithm>

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "Basket", __VA_ARGS__)
#define GF(name) Java_com_doodlemobile_basket_opengl_GLES20_##name

using basket::Matrix;
using basket::MatrixStack;
using basket::TileAnimation;

namespace basket_gl {

// Teks shader diambil persis dari libbasketgl2.so 32-bit.
static const char* kVsTexture =
    "precision highp float;uniform mat4 u_vmatrix;attribute vec4 a_Position;attribute vec2 a_texcoord;"
    "attribute vec4 a_Color;varying vec2 v_texcoord;varying vec4 v_Color;"
    "void main(){\tgl_Position = u_vmatrix * a_Position;\tv_texcoord = a_texcoord;\tv_Color = a_Color;}";
static const char* kFsTexture =
    "precision mediump float;uniform sampler2D u_texture;varying vec4 v_Color;varying vec2 v_texcoord;"
    "void main(){\tgl_FragColor = v_Color * texture2D(u_texture, v_texcoord);}";
static const char* kVsPlain =
    "precision mediump float;uniform mat4 u_vmatrix;attribute vec4 a_Color;attribute vec4 a_Position;"
    "varying vec4 v_Color;void main(){\tgl_Position = u_vmatrix * a_Position;\tgl_PointSize = 1.0;\tv_Color = a_Color;}";
static const char* kFsPlain =
    "precision mediump float;varying vec4 v_Color;void main(){\tgl_FragColor = v_Color;}";

// DIKOREKSI dari binary asli (tabel nama atribut di .data): lokasi atribut BERBEDA per program.
//   program dengan tekstur : a_Position=0, a_texcoord=1, a_Color=2
//   program tanpa tekstur  : a_Position=0, a_Color=1        (tidak ada texcoord!)
static const char* const kAttrTexture[] = {"a_Position", "a_texcoord", "a_Color", nullptr};
static const char* const kAttrPlain[]   = {"a_Position", "a_Color", nullptr};

// Variabel global yang sama dengan simbol di .so asli.
GLuint programWithTexture = 0, programWithoutTexture = 0;
GLint  uniform_vmatrix_with_texture = -1, uniform_texture_with_texture = -1, uniform_vmatrix_without_texture = -1;
GLuint elements_vbo = 0;

static const int   kMaxQuads = 4096;                    // asli: generateElementsVbo() = 16384 titik = 4096 quad
static const float kIdentity[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};   // asli: basket::math::matrix::identity

static GLuint CompileShader(const char* src, GLenum type) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, nullptr);
    glCompileShader(s);
    GLint ok = 0; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512]; GLsizei n = 0; glGetShaderInfoLog(s, sizeof(log) - 1, &n, log); log[n] = 0;
        LOGE("Error compiling shader: %s", log);
        glDeleteShader(s); return 0;
    }
    return s;
}

static GLuint BuildProgram(const char* vsSrc, const char* fsSrc, const char* const* attrs) {
    GLuint vs = CompileShader(vsSrc, GL_VERTEX_SHADER), fs = CompileShader(fsSrc, GL_FRAGMENT_SHADER);
    if (!vs || !fs) return 0;
    GLuint p = glCreateProgram();
    if (!p) { LOGE("Failed to create programe object."); return 0; }
    glAttachShader(p, vs); glAttachShader(p, fs);
    for (int i = 0; attrs[i]; ++i) glBindAttribLocation(p, i, attrs[i]);
    glLinkProgram(p);
    GLint ok = 0; glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512]; GLsizei n = 0; glGetProgramInfoLog(p, sizeof(log) - 1, &n, log); log[n] = 0;
        LOGE("Error linking shader: %s", log);
        glDeleteProgram(p); return 0;
    }
    glDeleteShader(vs); glDeleteShader(fs);
    return p;
}

// asli: generateElementsVbo(). Per quad (titik b..b+3) 6 indeks: b, b, b+1, b+2, b+3, b+3
// -> satu GL_TRIANGLE_STRIP panjang; segitiga degenerate memisahkan quad yang berurutan.
static void GenerateElementsVbo() {
    static uint16_t idx[kMaxQuads * 6];
    for (int q = 0; q < kMaxQuads; ++q) {
        uint16_t b = (uint16_t)(q * 4);
        uint16_t* o = &idx[q * 6];
        o[0] = b; o[1] = b; o[2] = b + 1; o[3] = b + 2; o[4] = b + 3; o[5] = b + 3;
    }
    glGenBuffers(1, &elements_vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, elements_vbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(idx), idx, GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

// asli: load_buildingin_resources(). Dipanggil lagi oleh Java setelah context GL hilang, jadi selalu bikin baru.
static void LoadBuiltinResources() {
    programWithTexture    = BuildProgram(kVsTexture, kFsTexture, kAttrTexture);
    uniform_vmatrix_with_texture = glGetUniformLocation(programWithTexture, "u_vmatrix");
    uniform_texture_with_texture = glGetUniformLocation(programWithTexture, "u_texture");
    programWithoutTexture = BuildProgram(kVsPlain, kFsPlain, kAttrPlain);
    uniform_vmatrix_without_texture = glGetUniformLocation(programWithoutTexture, "u_vmatrix");
    GenerateElementsVbo();
}

// ---------- helper render bersama ----------
static inline const float* MatFromStack(jlong stack) {          // asli: matrix_stack::top() (null -> identity)
    return stack ? reinterpret_cast<MatrixStack*>(stack)->topMatrix()->m : kIdentity;
}
static inline const float* MatRaw(jlong m) {                    // asli: callrender memakai pointer Matrix mentah
    return m ? reinterpret_cast<Matrix*>(m)->m : kIdentity;
}
static inline void Attribs(bool a0, bool a1, bool a2) {
    if (a0) glEnableVertexAttribArray(0); else glDisableVertexAttribArray(0);
    if (a1) glEnableVertexAttribArray(1); else glDisableVertexAttribArray(1);
    if (a2) glEnableVertexAttribArray(2); else glDisableVertexAttribArray(2);
}
static inline void UsePlain(const float* mat) {
    glUseProgram(programWithoutTexture);
    glUniformMatrix4fv(uniform_vmatrix_without_texture, 1, GL_FALSE, mat);
    glBindBuffer(GL_ARRAY_BUFFER, 0);       // array klien di bawah ini tidak boleh bentrok dengan VBO yang tersisa
}
static inline void UseTextured(const float* mat, GLuint tex) {
    glUseProgram(programWithTexture);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glUniform1i(uniform_texture_with_texture, 0);
    glUniformMatrix4fv(uniform_vmatrix_with_texture, 1, GL_FALSE, mat);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
static inline const GLvoid* P(jlong p) { return reinterpret_cast<const GLvoid*>(static_cast<intptr_t>(p)); }
static inline const float* FP(jlong p) { return reinterpret_cast<const float*>(static_cast<intptr_t>(p)); }

// Gambar `count` quad (4 titik per quad) lewat elements_vbo, dipecah per 4096 quad bila lebih.
template <class SetPointers>
static void DrawQuadsElements(int count, SetPointers setPointers) {
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, elements_vbo);
    for (int start = 0; start < count; start += kMaxQuads) {
        int n = std::min(kMaxQuads, count - start);
        setPointers(start);
        glDrawElements(GL_TRIANGLE_STRIP, n * 6, GL_UNSIGNED_SHORT, nullptr);
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
}

// ---------- tile_layer (asli: basket::graphics::tile_layer) ----------
// VBO per layer: 16 float per tile terisi (4 titik x [x, y, u, v]); tile bernilai -1 dilewati.
struct TileLayer {
    float tileW, tileH;      // lebar/tinggi 1 tile dalam piksel (asli: float di +0 dan +4)
    int   perRow;            // jumlah tile per baris di tekstur (+8)
    int   unused;            // (+0xc) disimpan Java tapi tidak dipakai render
    int   cols, rows;        // ukuran layer dalam tile (+0x10, +0x14)
    std::vector<int> tiles;  // (+0x18)
    int   count = 0;         // jumlah tile terisi (+0x1c)
    std::vector<float> data; // (+0x20) count*16 float
    GLuint vbo = 0;          // (+0x24)

    TileLayer(float tw, float th, int i1, int i2, int i3, int i4, int i5, int i6, const int* t)
        : tileW((float)i3), tileH((float)i4), perRow(i1), unused(i2), cols(i5), rows(i6) {
        long n = (long)i5 * i6;
        if (n < 0) n = 0;
        tiles.assign(t, t + n);
        for (long j = 0; j < n; ++j) if (tiles[j] != -1) ++count;
        if (!count || perRow <= 0 || cols <= 0) { count = 0; return; }
        data.resize((size_t)count * 16);
        // setengah-texel supaya sampling tepat di tengah piksel (asli: 0.5/ukuranTile * ukuranTileTekstur)
        const float halfU = (tw * 0.5f) / tileW, halfV = (th * 0.5f) / tileH;
        size_t k = 0;
        for (long j = 0; j < n; ++j) {
            int raw = tiles[j];
            if (raw == -1) continue;
            int id   = raw & 0x0FFFFFFF;
            bool flipV = (raw & 0x20000000) != 0;        // bit 29: balik vertikal (tukar v atas/bawah)
            int texRow = id / perRow, texCol = id % perRow;
            int col = (int)(j % cols), row = (int)(j / cols);
            float x0 = (float)(tileW * col), x1 = (float)(tileW * (col + 1));
            float y0 = (float)(tileH * row), y1 = (float)(tileH * (row + 1));
            float u0 = halfU + texCol * tw, u1 = (texCol + 1) * tw;
            float vTop = halfV + texRow * th, vBot = (texRow + 1) * th;
            float vA = flipV ? vBot : vTop, vB = flipV ? vTop : vBot;
            float* o = &data[k]; k += 16;
            // titik strip: kiri-atas, kiri-bawah, kanan-atas, kanan-bawah; masing-masing [x, y, u, v]
            o[0]  = x0; o[1]  = y0; o[2]  = u0; o[3]  = vA;
            o[4]  = x0; o[5]  = y1; o[6]  = u0; o[7]  = vB;
            o[8]  = x1; o[9]  = y0; o[10] = u1; o[11] = vA;
            o[12] = x1; o[13] = y1; o[14] = u1; o[15] = vB;
        }
    }
    ~TileLayer() { if (vbo) { glDeleteBuffers(1, &vbo); vbo = 0; } }

    void onDeviceLost() { vbo = 0; }                      // context sudah hilang: cukup lupakan id-nya
    void prepareHw() {
        if (data.empty()) return;
        glGenBuffers(1, &vbo);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)data.size() * sizeof(float), data.data(), GL_STATIC_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
    void render(GLuint tex, const float* mat) {
        if (!count) return;
        if (!vbo) prepareHw();
        glUseProgram(programWithTexture);
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        Attribs(true, true, false);
        glVertexAttrib4f(2, 1.f, 1.f, 1.f, 1.f);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, tex);
        glUniform1i(uniform_texture_with_texture, 0);
        glUniformMatrix4fv(uniform_vmatrix_with_texture, 1, GL_FALSE, mat);
        DrawQuadsElements(count, [&](int start) {
            uintptr_t off = (uintptr_t)start * 64;        // 4 titik x 16 byte
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, (const void*)(off));
            glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (const void*)(off + 8));
        });
        glBindBuffer(GL_ARRAY_BUFFER, 0);
    }
};

// ---------- fbmesh (asli: basket::graphics::fbmesh) : mesh garis (wireframe) ----------
struct FBMesh {
    int vertexCount;                 // (+4)
    std::vector<uint8_t> verts;      // (+8)  vertexCount*stride byte
    int indexCount;                  // (+0xc)
    std::vector<uint16_t> indices;   // (+0x10) dari int[] Java
    int stride, offset, extra1, extra2;   // (+0x14, +0x18, +0x1c, +0x20)

    FBMesh(int vc, const float* v, int ic, const int* idx, int st, int off, int e1, int e2)
        : vertexCount(vc), indexCount(ic), stride(st), offset(off), extra1(e1), extra2(e2) {
        size_t bytes = (size_t)(vc * st) / 4 * 4;
        verts.resize(bytes);
        if (bytes) std::memcpy(verts.data(), v, bytes);
        indices.resize(ic > 0 ? ic : 0);
        for (int i = 0; i < ic; ++i) indices[i] = (uint16_t)idx[i];
    }
    void render(const float* mat, float r, float g, float b, float a) {
        UsePlain(mat);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, 0);
        Attribs(true, false, false);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, verts.data() + offset);
        // lintasan 1: garis tebal redup; lintasan 2: garis tipis warna penuh
        glVertexAttrib4f(1, r * 0.15f, g * 0.15f, b * 0.15f, a * 0.1f);
        glLineWidth(3.0f);
        glDrawElements(GL_LINES, indexCount, GL_UNSIGNED_SHORT, indices.data());
        glLineWidth(1.0f);
        glVertexAttrib4f(1, r, g, b, a);
        glDrawElements(GL_LINES, indexCount, GL_UNSIGNED_SHORT, indices.data());
    }
};

} // namespace basket_gl

// Ambil string UTF-8 dari Java dan lepaskan otomatis.
struct JStr {
    JNIEnv* e; jstring s; const char* c;
    JStr(JNIEnv* env, jstring str) : e(env), s(str), c(str ? env->GetStringUTFChars(str, nullptr) : "") {}
    ~JStr() { if (s) e->ReleaseStringUTFChars(s, c); }
};

extern "C" {

// Semua method GLES20 di Java berupa method INSTANCE (jobject), kecuali nativeClassInit (static).
JNIEXPORT void JNICALL GF(nativeClassInit)(JNIEnv*, jclass) {}
JNIEXPORT void JNICALL GF(bglLoadBuildingInResources)(JNIEnv*, jobject) { basket_gl::LoadBuiltinResources(); }

JNIEXPORT void JNICALL GF(glActiveTexture)(JNIEnv*, jobject, jint t) { glActiveTexture(t); }
JNIEXPORT void JNICALL GF(glBindAttribLocation)(JNIEnv* e, jobject, jint p, jint i, jstring n) { JStr s(e, n); glBindAttribLocation(p, i, s.c); }
JNIEXPORT void JNICALL GF(glBindTexture)(JNIEnv*, jobject, jint t, jint tex) { glBindTexture(t, tex); }
JNIEXPORT void JNICALL GF(glBlendFunc)(JNIEnv*, jobject, jint a, jint b) { glBlendFunc(a, b); }
JNIEXPORT void JNICALL GF(glClear)(JNIEnv*, jobject, jint m) { glClear(m); }
JNIEXPORT void JNICALL GF(glClearColor)(JNIEnv*, jobject, jfloat r, jfloat g, jfloat b, jfloat a) { glClearColor(r, g, b, a); }
JNIEXPORT void JNICALL GF(glClearDepthf)(JNIEnv*, jobject, jfloat d) { glClearDepthf(d); }
JNIEXPORT void JNICALL GF(glCullFace)(JNIEnv*, jobject, jint m) { glCullFace(m); }
JNIEXPORT void JNICALL GF(glDeleteProgram)(JNIEnv*, jobject, jint p) { glDeleteProgram(p); }
JNIEXPORT void JNICALL GF(glDeleteShader)(JNIEnv*, jobject, jint s) { glDeleteShader(s); }
JNIEXPORT void JNICALL GF(glDeleteTexture)(JNIEnv*, jobject, jint t) { GLuint u = t; glDeleteTextures(1, &u); }
JNIEXPORT void JNICALL GF(glDepthFunc)(JNIEnv*, jobject, jint f) { glDepthFunc(f); }
JNIEXPORT void JNICALL GF(glDisable)(JNIEnv*, jobject, jint c) { glDisable(c); }
JNIEXPORT void JNICALL GF(glDisableVertexAttribArray)(JNIEnv*, jobject, jint i) { glDisableVertexAttribArray(i); }
JNIEXPORT void JNICALL GF(glDrawArrays)(JNIEnv*, jobject, jint m, jint f, jint c) { glDrawArrays(m, f, c); }
// Parameter terakhir = alamat memori (NativeBuffer) atau offset VBO, dikirim Java sebagai long.
JNIEXPORT void JNICALL GF(glDrawElements)(JNIEnv*, jobject, jint m, jint c, jint t, jlong p) { glDrawElements(m, c, t, reinterpret_cast<const void*>(p)); }
JNIEXPORT void JNICALL GF(glEnable)(JNIEnv*, jobject, jint c) { glEnable(c); }
JNIEXPORT void JNICALL GF(glEnableVertexAttribArray)(JNIEnv*, jobject, jint i) { glEnableVertexAttribArray(i); }
JNIEXPORT void JNICALL GF(glFinish)(JNIEnv*, jobject) { glFinish(); }
JNIEXPORT void JNICALL GF(glFlush)(JNIEnv*, jobject) { glFlush(); }
JNIEXPORT jint JNICALL GF(glGenTexture)(JNIEnv*, jobject) { GLuint t = 0; glGenTextures(1, &t); return (jint)t; }
JNIEXPORT void JNICALL GF(glGenerateMipmap)(JNIEnv*, jobject, jint t) { glGenerateMipmap(t); }
JNIEXPORT jint JNICALL GF(glGetAttribLocation)(JNIEnv* e, jobject, jint p, jstring n) { JStr s(e, n); return glGetAttribLocation(p, s.c); }
JNIEXPORT jint JNICALL GF(glGetUniformLocation)(JNIEnv* e, jobject, jint p, jstring n) { JStr s(e, n); return glGetUniformLocation(p, s.c); }
JNIEXPORT void JNICALL GF(glHint)(JNIEnv*, jobject, jint t, jint m) { glHint(t, m); }
JNIEXPORT void JNICALL GF(glLineWidth)(JNIEnv*, jobject, jfloat w) { glLineWidth(w); }
JNIEXPORT void JNICALL GF(glSampleCoverage)(JNIEnv*, jobject, jfloat v, jboolean inv) { glSampleCoverage(v, inv); }
JNIEXPORT void JNICALL GF(glScissor)(JNIEnv*, jobject, jint x, jint y, jint w, jint h) { glScissor(x, y, w, h); }
// Java tidak mengirim data piksel (8 int saja), jadi dipanggil dengan pixels = NULL (alokasi tekstur kosong).
JNIEXPORT void JNICALL GF(glTexImage2D)(JNIEnv*, jobject, jint t, jint l, jint ifmt, jint w, jint h, jint b, jint fmt, jint type) { glTexImage2D(t, l, ifmt, w, h, b, fmt, type, nullptr); }
JNIEXPORT void JNICALL GF(glTexParameterf)(JNIEnv*, jobject, jint t, jint n, jfloat v) { glTexParameterf(t, n, v); }
JNIEXPORT void JNICALL GF(glUniform1i)(JNIEnv*, jobject, jint l, jint v) { glUniform1i(l, v); }
JNIEXPORT void JNICALL GF(glUniform2f)(JNIEnv*, jobject, jint l, jfloat a, jfloat b) { glUniform2f(l, a, b); }
JNIEXPORT void JNICALL GF(glUniform4f)(JNIEnv*, jobject, jint l, jfloat a, jfloat b, jfloat c, jfloat d) { glUniform4f(l, a, b, c, d); }
JNIEXPORT void JNICALL GF(glUniformMatrix4fv)(JNIEnv*, jobject, jint l, jint n, jboolean tr, jlong p) { glUniformMatrix4fv(l, n, tr, reinterpret_cast<const GLfloat*>(p)); }
JNIEXPORT void JNICALL GF(glUseProgram)(JNIEnv*, jobject, jint p) { glUseProgram(p); }
JNIEXPORT void JNICALL GF(glVertexAttribPointer)(JNIEnv*, jobject, jint i, jint s, jint t, jboolean n, jint st, jlong p) { glVertexAttribPointer(i, s, t, n, st, reinterpret_cast<const void*>(p)); }
JNIEXPORT void JNICALL GF(glViewport)(JNIEnv*, jobject, jint x, jint y, jint w, jint h) { glViewport(x, y, w, h); }

} // extern "C"

// =====================================================================================
// BAGIAN 2: fungsi render. Urutan parameter = urutan argumen Java (diturunkan dari slot stack 32-bit).
// "stack" = pointer MatrixStack (long) atau 0 -> matriks identitas.
// =====================================================================================
using namespace basket_gl;
#define JU(name)  Java_com_doodlemobile_basket_util_Util_##name
#define JG(cls, name) Java_com_doodlemobile_basket_graphics_##cls##_##name
#define JT(name)  Java_com_doodlemobile_basket_game2d_TileLayer_##name

extern "C" {

// ---------- game2d.TileLayer ----------
JNIEXPORT jlong JNICALL JT(createNativeObject)(JNIEnv* env, jobject, jfloat tw, jfloat th, jint i1, jint i2,
                                                jint i3, jint i4, jint i5, jint i6, jintArray tiles) {
    jint* t = env->GetIntArrayElements(tiles, nullptr);
    TileLayer* l = new TileLayer(tw, th, i1, i2, i3, i4, i5, i6, t);
    env->ReleaseIntArrayElements(tiles, t, JNI_ABORT);
    return reinterpret_cast<jlong>(l);
}
JNIEXPORT void JNICALL JT(releaseNativeObject)(JNIEnv*, jobject, jlong self) { delete reinterpret_cast<TileLayer*>(self); }
JNIEXPORT void JNICALL JT(nativeRender)(JNIEnv*, jobject, jlong self, jint tex, jlong stack) {
    if (self) reinterpret_cast<TileLayer*>(self)->render((GLuint)tex, MatFromStack(stack));
}
JNIEXPORT void JNICALL JT(ondevicelost)(JNIEnv*, jobject, jlong self) { if (self) reinterpret_cast<TileLayer*>(self)->onDeviceLost(); }
JNIEXPORT void JNICALL JT(preparehwresource)(JNIEnv*, jobject, jlong self) { if (self) reinterpret_cast<TileLayer*>(self)->prepareHw(); }

// ---------- graphics.FBMesh ----------
JNIEXPORT jlong JNICALL JG(FBMesh, nativeCreateObject)(JNIEnv* env, jobject, jint vertexCount, jfloatArray verts, jint indexCount,
                                                       jintArray indices, jint stride, jint offset, jint e1, jint e2) {
    jfloat* v = env->GetFloatArrayElements(verts, nullptr);
    jint*   i = env->GetIntArrayElements(indices, nullptr);
    FBMesh* m = new FBMesh(vertexCount, v, indexCount, i, stride, offset, e1, e2);
    env->ReleaseFloatArrayElements(verts, v, JNI_ABORT);
    env->ReleaseIntArrayElements(indices, i, JNI_ABORT);
    return reinterpret_cast<jlong>(m);
}
JNIEXPORT void JNICALL JG(FBMesh, nativeRender)(JNIEnv*, jobject, jlong self, jlong stack, jfloat r, jfloat g, jfloat b, jfloat a) {
    if (self) reinterpret_cast<FBMesh*>(self)->render(MatFromStack(stack), r, g, b, a);
}
JNIEXPORT void JNICALL JG(FBMesh, nativeReleaseObject)(JNIEnv*, jobject, jlong self) { delete reinterpret_cast<FBMesh*>(self); }

// ---------- graphics.Rect : kotak garis (GL_LINE_LOOP) ----------
// a0,a1 = x kiri/kanan ; a2,a3 = y atas/bawah (titik: (a0,a2) (a1,a2) (a1,a3) (a0,a3))
JNIEXPORT void JNICALL JG(Rect, nativeRender)(JNIEnv*, jobject, jlong stack, jfloat a0, jfloat a1, jfloat a2, jfloat a3,
                                              jfloat r, jfloat g, jfloat b, jfloat a) {
    const float v[8] = {a0, a2, a1, a2, a1, a3, a0, a3};
    UsePlain(MatFromStack(stack));
    Attribs(true, false, false);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, v);
    glVertexAttrib4f(1, r, g, b, a);
    glDrawArrays(GL_LINE_LOOP, 0, 4);
}

// ---------- graphics.StaticImageDrawable : quad persegi satuan (-0.5..0.5), skala/posisi lewat matriks ----------
// f0,f1 = u,v kiri-atas ; f2,f3 = u,v kanan-bawah
JNIEXPORT void JNICALL JG(StaticImageDrawable, nativeRender)(JNIEnv*, jobject, jint tex, jlong stack,
                                                             jfloat f0, jfloat f1, jfloat f2, jfloat f3) {
    static const float quad[8] = {-0.5f, -0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.5f, 0.5f};
    const float tc[8] = {f0, f1, f0, f3, f2, f1, f2, f3};
    UseTextured(MatFromStack(stack), (GLuint)tex);
    Attribs(true, true, false);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, quad);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, tc);
    glVertexAttrib4f(2, 1.f, 1.f, 1.f, 1.f);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

// ---------- graphics.PointParticle ----------
// positions: 3 float/titik, colors: 4 float/titik (keduanya alamat memori NativeBuffer), titik GL_POINTS.
// Tanda tangan baru ditemukan dari binary: (long positions, long colors, int count, long stack).
JNIEXPORT void JNICALL JG(PointParticle, nativeRender)(JNIEnv*, jobject, jlong positions, jlong colors, jint count, jlong stack) {
    UsePlain(MatFromStack(stack));
    Attribs(true, true, false);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 0, P(positions));
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 0, P(colors));
    glDrawArrays(GL_POINTS, 0, count);
}

// ---------- graphics.Animation : render 1 tile dari TileAnimation ----------
static void RenderTileAnim(jlong anim, const float* mat, jint tex, jint index, jfloat r, jfloat g, jfloat b, jfloat a) {
    TileAnimation* t = reinterpret_cast<TileAnimation*>(anim);
    if (!t || index < 0 || index >= t->tileCount) return;
    UseTextured(mat, (GLuint)tex);
    Attribs(true, true, false);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, &t->vertices[(size_t)index * 8]);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, &t->texcoord[(size_t)index * 8]);
    glVertexAttrib4f(2, r, g, b, a);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
// callrender : parameter ke-2 = pointer Matrix MENTAH (bukan stack)  -- asli: matriks langsung ke glUniformMatrix4fv
JNIEXPORT void JNICALL JG(Animation, callrender)(JNIEnv*, jobject, jlong anim, jlong matrix, jint tex, jint index,
                                                 jfloat r, jfloat g, jfloat b, jfloat a) {
    RenderTileAnim(anim, MatRaw(matrix), tex, index, r, g, b, a);
}
// callrender1 : parameter ke-2 = pointer MatrixStack (memakai matrix_stack::top())
JNIEXPORT void JNICALL JG(Animation, callrender1)(JNIEnv*, jobject, jlong anim, jlong stack, jint tex, jint index,
                                                  jfloat r, jfloat g, jfloat b, jfloat a) {
    RenderTileAnim(anim, MatFromStack(stack), tex, index, r, g, b, a);
}

// ---------- util.Util ----------
// Rect terisi: (a0,a1)=(kiri,atas), (a2,a3)=(kanan,bawah), GL_TRIANGLE_STRIP
JNIEXPORT void JNICALL JU(nativeRenderRect)(JNIEnv*, jclass, jlong stack, jfloat a0, jfloat a1, jfloat a2, jfloat a3,
                                            jfloat r, jfloat g, jfloat b, jfloat a) {
    const float v[8] = {a0, a1, a0, a3, a2, a1, a2, a3};
    UsePlain(MatFromStack(stack));
    Attribs(true, false, false);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, v);
    glVertexAttrib4f(1, r, g, b, a);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
// Rect bertekstur: (x,y,w,h) posisi dan (u,v,uw,vh) texcoord; warna dikali tekstur.
JNIEXPORT void JNICALL JU(nativeRenderRect1)(JNIEnv*, jclass, jlong stack, jint tex, jfloat r, jfloat g, jfloat b, jfloat a,
                                             jfloat x, jfloat y, jfloat w, jfloat h, jfloat u, jfloat v, jfloat uw, jfloat vh) {
    const float pos[8] = {x, y, x, y + h, x + w, y, x + w, y + h};
    const float tc[8]  = {u, v, u, v + vh, u + uw, v, u + uw, v + vh};
    UseTextured(MatFromStack(stack), (GLuint)tex);
    Attribs(true, true, false);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pos);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, tc);
    glVertexAttrib4f(2, r, g, b, a);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
// Titik 2D bebas, mode GL_* ditentukan Java.
JNIEXPORT void JNICALL JU(nativeRenderVertices)(JNIEnv*, jclass, jint mode, jlong stack, jlong verts, jfloat lineWidth, jint count,
                                                jfloat r, jfloat g, jfloat b, jfloat a) {
    UsePlain(MatFromStack(stack));
    Attribs(true, false, false);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, P(verts));
    glVertexAttrib4f(1, r, g, b, a);
    glLineWidth(lineWidth);
    glDrawArrays((GLenum)mode, 0, count);
}
JNIEXPORT void JNICALL JU(nativeRenderLines)(JNIEnv*, jclass, jlong stack, jlong verts, jfloat lineWidth, jint count,
                                             jfloat r, jfloat g, jfloat b, jfloat a) {
    UsePlain(MatFromStack(stack));
    Attribs(true, false, false);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, P(verts));
    glVertexAttrib4f(1, r, g, b, a);
    glLineWidth(lineWidth);
    glDrawArrays(GL_LINE_STRIP, 0, count);
}
JNIEXPORT void JNICALL JU(nativeRenderPolygon)(JNIEnv*, jclass, jlong stack, jlong verts, jint count,
                                               jfloat r, jfloat g, jfloat b, jfloat a, jfloat lineWidth) {
    UsePlain(MatFromStack(stack));
    Attribs(true, false, false);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, P(verts));
    glVertexAttrib4f(1, r, g, b, a);
    glLineWidth(lineWidth);
    glDrawArrays(GL_LINE_LOOP, 0, count);
}
// Partikel bertekstur: count quad, 4 titik per quad. positions 2f, colors 4f, texcoords 2f (per titik).
JNIEXPORT void JNICALL JU(nativeRenderParticle)(JNIEnv*, jclass, jlong stack, jlong positions, jlong colors, jlong texcoords,
                                                jint tex, jint count) {
    UseTextured(MatFromStack(stack), (GLuint)tex);
    Attribs(true, true, true);
    const float* pp = FP(positions); const float* cc = FP(colors); const float* tt = FP(texcoords);
    DrawQuadsElements(count, [&](int s) {
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pp + (size_t)s * 8);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, tt + (size_t)s * 8);
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 0, cc + (size_t)s * 16);
    });
}
// Banyak rect bertekstur: count quad, 4 titik per quad. positions 2f, texcoords 2f; warna konstan.
JNIEXPORT void JNICALL JU(nativeRenderRects)(JNIEnv*, jclass, jlong stack, jlong positions, jlong texcoords, jint tex, jint count,
                                             jfloat r, jfloat g, jfloat b, jfloat a) {
    UseTextured(MatFromStack(stack), (GLuint)tex);
    Attribs(true, true, false);
    glVertexAttrib4f(2, r, g, b, a);
    const float* pp = FP(positions); const float* tt = FP(texcoords);
    DrawQuadsElements(count, [&](int s) {
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, pp + (size_t)s * 8);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 0, tt + (size_t)s * 8);
    });
}

} // extern "C"

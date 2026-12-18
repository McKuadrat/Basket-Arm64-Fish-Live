// Struktur bersama untuk libbasket (matematika) dan libbasketgl2 (render).
// Dua-duanya harus sepakat soal layout ini karena pointer-nya lewat Java (long).
#pragma once
#include <jni.h>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <cstdlib>
#include <vector>

namespace basket {

// Matriks 4x4, column-major (konvensi OpenGL): elemen (baris r, kolom c) = m[c*4 + r]
struct Matrix {
    float m[16];
    Matrix() { identity(); }
    void identity() { std::memset(m, 0, sizeof(m)); m[0] = m[5] = m[10] = m[15] = 1.f; }
    // this = this * x  (sama seperti glTranslate/glRotate/glScale)
    void mulRight(const float* x) {
        float r[16];
        for (int c = 0; c < 4; ++c)
            for (int row = 0; row < 4; ++row) {
                float s = 0;
                for (int k = 0; k < 4; ++k) s += m[k * 4 + row] * x[c * 4 + k];
                r[c * 4 + row] = s;
            }
        std::memcpy(m, r, sizeof(m));
    }
};

// Matrix stack. libbasketgl2 memanggil topMatrix() (di .so asli: matrix_stack::top() = base + top*64).
struct MatrixStack {
    std::vector<Matrix> st;
    int top = 0;
    explicit MatrixStack(int n) : st(n > 0 ? n : 1) {}
    Matrix& cur() { return st[top]; }
    Matrix* topMatrix() { return &st[top]; }
};

// Dasar semua animasi. Destruktor virtual supaya releaseNativeObject bisa generik.
struct Animation {
    virtual ~Animation() {}
};

// Animasi berbasis tile (sprite sheet). DIKONFIRMASI dari disassembly tile_animation (32-bit):
//  - 8 float per tile (4 titik x (x,y)), urutan triangle-strip: kiri-atas, kiri-bawah, kanan-atas, kanan-bawah
//  - indeks tile = baris * cols + kolom
//  - titik default = persegi -0.5..0.5 (dipakai bersama matriks untuk skala/posisi)
struct TileAnimation : Animation {
    std::vector<float> texcoord;   // 8 float per tile
    std::vector<float> vertices;   // 8 float per tile
    int tileCount;
    TileAnimation(float tw, float th, int cols, int rows)
        : tileCount((cols > 0 && rows > 0) ? cols * rows : 0) {
        texcoord.assign(size_t(tileCount) * 8, 0.f);
        vertices.assign(size_t(tileCount) * 8, 0.f);
        static const float quad[8] = {-0.5f, -0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.5f, 0.5f};
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c) {
                size_t i = (size_t(r) * cols + c) * 8;
                std::memcpy(&vertices[i], quad, sizeof(quad));
                setQuad(&texcoord[i], c * tw, r * th, tw, th);
            }
    }
    // (x, y, w, h) -> 4 titik strip: (x,y) (x,y+h) (x+w,y) (x+w,y+h)
    static void setQuad(float* o, float x, float y, float w, float h) {
        o[0] = x;     o[1] = y;
        o[2] = x;     o[3] = y + h;
        o[4] = x + w; o[5] = y;
        o[6] = x + w; o[7] = y + h;
    }
};

} // namespace basket

// MineCraft-CPP: minimal math (vec2/3/4, 4x4 matrix) for Vulkan (0..1 depth)
#pragma once
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846 // MSVC needs this; POSIX defines it
#endif

namespace mcpp {

struct Vec2f {
    float x = 0, y = 0;
    Vec2f() = default;
    Vec2f(float x_, float y_) : x(x_), y(y_) {}
    Vec2f operator+(const Vec2f& o) const { return {x + o.x, y + o.y}; }
    Vec2f operator*(float s) const { return {x * s, y * s}; }
};

struct Vec3f {
    float x = 0, y = 0, z = 0;
    Vec3f() = default;
    Vec3f(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3f operator+(const Vec3f& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3f operator-(const Vec3f& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3f operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3f& operator+=(const Vec3f& o) { x += o.x; y += o.y; z += o.z; return *this; }
    float length() const { return std::sqrt(x * x + y * y + z * z); }
    Vec3f normalized() const {
        float l = length();
        return l > 1e-8f ? Vec3f{x / l, y / l, z / l} : Vec3f{0, 0, 0};
    }
};

struct Vec3d {
    double x = 0, y = 0, z = 0;
    Vec3d() = default;
    Vec3d(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
    Vec3d operator+(const Vec3d& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3d operator-(const Vec3d& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3d operator*(double s) const { return {x * s, y * s, z * s}; }
    Vec3d& operator+=(const Vec3d& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3f toF() const { return Vec3f(float(x), float(y), float(z)); }
};

struct Vec3i {
    int32_t x = 0, y = 0, z = 0;
    Vec3i() = default;
    Vec3i(int32_t x_, int32_t y_, int32_t z_) : x(x_), y(y_), z(z_) {}
    bool operator==(const Vec3i& o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const Vec3i& o) const { return !(*this == o); }
};

inline Vec3f cross(const Vec3f& a, const Vec3f& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float dot(const Vec3f& a, const Vec3f& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// Column-major 4x4 matrix (m[col * 4 + row]), compatible with GLSL layout(0) mat4.
struct Mat4 {
    float m[16] = {};

    static Mat4 identity() {
        Mat4 r;
        r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
        return r;
    }
    static Mat4 mul(const Mat4& a, const Mat4& b) {
        Mat4 r;
        for (int c = 0; c < 4; c++)
            for (int ro = 0; ro < 4; ro++) {
                float s = 0;
                for (int k = 0; k < 4; k++) s += a.m[k * 4 + ro] * b.m[c * 4 + k];
                r.m[c * 4 + ro] = s;
            }
        return r;
    }
    // Vulkan-style perspective: depth range 0..1
    static Mat4 perspective(float fovYDeg, float aspect, float nearZ, float farZ) {
        Mat4 r; // zero-initialized
        float f = 1.0f / std::tan(fovYDeg * float(M_PI) / 360.0f);
        r.m[0] = f / aspect;
        r.m[5] = f;
        r.m[10] = farZ / (nearZ - farZ);
        r.m[11] = -1.0f;
        r.m[14] = farZ * nearZ / (nearZ - farZ);
        return r;
    }
    static Mat4 lookAt(const Vec3f& eye, const Vec3f& center, const Vec3f& up) {
        Vec3f f = (center - eye).normalized();
        Vec3f s = cross(f, up).normalized();
        Vec3f u = cross(s, f);
        Mat4 r = identity();
        r.m[0] = s.x;  r.m[4] = s.y;  r.m[8]  = s.z;
        r.m[1] = u.x;  r.m[5] = u.y;  r.m[9]  = u.z;
        r.m[2] = -f.x; r.m[6] = -f.y; r.m[10] = -f.z;
        r.m[12] = -dot(s, eye);
        r.m[13] = -dot(u, eye);
        r.m[14] = dot(f, eye);
        return r;
    }
    // Pixel-space (x right, y down) to Vulkan NDC
    static Mat4 orthoPixels(float width, float height) {
        Mat4 r; // zero
        r.m[0] = 2.0f / width;
        r.m[5] = -2.0f / height;
        r.m[10] = 1.0f;
        r.m[12] = -1.0f;
        r.m[13] = 1.0f;
        r.m[15] = 1.0f;
        return r;
    }
};

constexpr float DEG2RAD = float(M_PI) / 180.0f;
constexpr float RAD2DEG = 180.0f / float(M_PI);

} // namespace mcpp

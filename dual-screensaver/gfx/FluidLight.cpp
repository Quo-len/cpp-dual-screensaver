#include "FluidLight.h"
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace fluid {

namespace {

Vec3 Mix(const Vec3& a, const Vec3& b, float t) {
    return { a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t };
}

float Shine(const Vec3& r, const Vec3& center, const Vec3& spread) {
    const float x = (r.x - center.x) / spread.x;
    const float y = (r.y - center.y) / spread.y;
    const float z = (r.z - center.z) / spread.z;
    return std::exp(-(x * x + y * y + z * z));
}

uint32_t Rgb(const Vec3& c) { return Byte(c.x) << 16 | Byte(c.y) << 8 | Byte(c.z); }

struct Light {
    Vec3 color;
    float strength;
};

// The light a surface with the unit normal n reflects.
Light Shade(const Vec3& n, const Vec3& tint, float gloss) {
    const Vec3 r = { 2.0f * n.x * n.z, 2.0f * n.y * n.z, 2.0f * n.z * n.z - 1.0f };
    const float sun = (std::max)(0.0f, -0.56f * n.x - 0.77f * n.y + 0.30f * n.z);
    const float rim = (1.0f - n.z) * (1.0f - n.z);
    const float below = (std::max)(0.0f, 0.36f * n.x + 0.91f * n.y);
    const float ruby = 0.43f + 0.48f * sun * sun + 0.45f * below * below * below + 0.31f * rim;
    const float spec = gloss * (1.28f * Shine(r, { -0.41f, -0.78f, 0.47f }, { 0.38f, 0.109f, 0.6f })
        + 0.42f * Shine(r, { -0.46f, -0.76f, 0.54f }, { 0.68f, 0.29f, 0.82f })
        + 0.91f * Shine(r, { -0.88f, -0.18f, -0.17f }, { 0.095f, 0.31f, 0.70f })
        + 0.64f * Shine(r, { 0.62f, 0.63f, -0.44f }, { 0.31f, 0.11f, 0.65f })
        + rim * sun * 1.4f);
    const float depth = 0.65f + 0.35f * ruby;
    const Vec3 body = { tint.x * depth, tint.y * depth, tint.z * depth };
    return { Mix(body, PAPER, Smooth(0.07f, 1.0f, spec)), 0.1f + 0.87f * ruby + 0.42f * spec };
}

} // namespace

void FluidLight::Update(const Vec3& newTint, float newGloss, float newGrain) {
    grain = newGrain;
    const bool sameTint = tint.x == newTint.x && tint.y == newTint.y && tint.z == newTint.z;
    if (!colors.empty() && sameTint && gloss == newGloss) return;
    tint = newTint;
    gloss = newGloss;
    dark = 0xFF000000u | Rgb({ tint.x * 0.1f, tint.y * 0.1f, tint.z * 0.1f });
    colors.resize(static_cast<size_t>(SIZE) * SIZE);
    for (int y = 0; y < SIZE; ++y) {
        for (int x = 0; x < SIZE; ++x) colors[static_cast<size_t>(y) * SIZE + x] = ColorAt(x, y);
    }
}

uint32_t FluidLight::ColorAt(int x, int y) const {
    float u = static_cast<float>(x) / SCALE - 1.0f;
    float v = static_cast<float>(y) / SCALE - 1.0f;
    float square = u * u + v * v;
    if (square > 1.0f) {
        const float length = std::sqrt(square);
        u /= length;
        v /= length;
        square = 1.0f;
    }
    const Vec3 n = { 2.0f * u / (1.0f + square), 2.0f * v / (1.0f + square), (1.0f - square) / (1.0f + square) };
    const Light lit = Shade(n, tint, gloss);
    return Byte(lit.strength / MOST_STRENGTH) << 24 | Rgb(lit.color);
}

} // namespace fluid

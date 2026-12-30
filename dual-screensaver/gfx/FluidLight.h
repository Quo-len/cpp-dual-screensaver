#pragma once
#include "Lanes.h"
#include <cstdint>
#include <vector>

namespace fluid {

struct Vec3 {
    float x, y, z;
};

// The color of the brightest reflections.
constexpr Vec3 PAPER = { 0.97f, 0.951f, 0.912f };

// Strength of the light from which on the film reflects it, and where it is all reflection.
constexpr float SHINE_FROM = 0.735f;
constexpr float SHINE_TO = 1.16f;

// By value, because compilers turn these into single instructions; std::min and std::clamp take
// references and can become branches, which cost much for the random values of the grains.
constexpr float Least(float a, float b) { return a < b ? a : b; }
constexpr float Most(float a, float b) { return a > b ? a : b; }

inline float Smooth(float from, float to, float v) {
    const float t = Least(Most((v - from) / (to - from), 0.0f), 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

constexpr uint32_t Byte(float v) { return static_cast<uint32_t>(Least(Most(v, 0.0f), 1.0f) * 255.0f + 0.5f); }

// The light on a surface, for each direction it can face, see FluidSurface. A port of the look in
// site/app/ex_finale_art.blood from github.com/anomalyco/blood, (c) 2026 Anomaly, MIT, see
// assets/LICENSE-blood.txt.
class FluidLight {
public:
    // `gloss` scales the reflections; `grain` is 0 for a smooth film, 1 for one made of grains.
    void Update(const Vec3& tint, float gloss, float grain);

    // The colors by LightIndex(), 0xSSRRGGBB. S is the strength of the light, from 0 to MOST_STRENGTH.
    const uint32_t* Colors() const { return colors.data(); }
    // The color of the film where no light is: between the grains, except in reflections.
    uint32_t Dark() const { return dark; }
    float Grain() const { return grain; }

    static constexpr float MOST_STRENGTH = 2.0f;
    static constexpr int StrengthByte(float strength) { return static_cast<int>(Byte(strength / MOST_STRENGTH)); }
    static constexpr int SIZE = 256;
    static constexpr float SCALE = (SIZE - 1) * 0.5f;

private:
    uint32_t ColorAt(int x, int y) const;

    std::vector<uint32_t> colors; // SIZE * SIZE, small enough to stay in the processor's cache
    uint32_t dark = 0;
    Vec3 tint = {};
    float gloss = 0.0f;
    float grain = 0.0f;
};

// Where in a FluidLight the light of some directions is.
inline IntLanes LightIndex(Lanes x, Lanes y) {
    const IntLanes row(y * FluidLight::SCALE + (FluidLight::SCALE + 0.5f));
    return row * FluidLight::SIZE + IntLanes(x * FluidLight::SCALE + (FluidLight::SCALE + 0.5f));
}

// The light of some directions.
struct Lights {
    IntLanes colors;

    Lights(const FluidLight& light, Lanes x, Lanes y) : colors(0) {
        int places[Lanes::COUNT];
        LightIndex(x, y).Store(places);
        colors = IntLanes::Pick(light.Colors(), places);
    }
    Lanes Strength() const { return Lanes(colors >> 24) * (FluidLight::MOST_STRENGTH / 255.0f); }
    IntLanes Opaque() const { return colors | static_cast<int>(0xFF000000u); }
};

} // namespace fluid

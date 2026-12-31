#pragma once
#include "Frame.h"
#include <cstdint>
#include <vector>

// Drawing for the Black Hole saver: light bent around a hole, the hole itself with its glowing
// disk, and the stars behind it.

// 0x00RRGGBB pixels of a part of the screen
struct ScreenPicture {
    IRect rect;
    std::vector<uint32_t> px;

    bool Covers(const IRect& r) const {
        return !px.empty() && rect.left <= r.left && rect.top <= r.top && rect.right >= r.right && rect.bottom >= r.bottom;
    }
};

struct BlackHoleView {
    static constexpr float LENS_REACH = 4.4f; // in radii of the black disc

    int width = 0, height = 0; // of the screen
    float cx = 0, cy = 0;
    float radius = 0; // of the black disc

    float LensReach() const { return radius * LENS_REACH; }
    float FarCorner() const; // from the hole
    IRect BoxAround(float reach) const;
    IRect LensBox() const;
    IRect DiskBox() const;
};

// How far the picture has gone into the hole: every place moved in by `pull` pixels and turned
// by up to `spin`. Within `reach` pixels the picture is bent as well.
struct SwallowState {
    float pull = 0, spin = 0, reach = 0;

    bool operator==(const SwallowState&) const = default;
};

enum BlackHoleColor : int { BLACK_HOLE_ORANGE, BLACK_HOLE_BLUE, BLACK_HOLE_WHITE, BLACK_HOLE_VIOLET, BLACK_HOLE_COLOR_COUNT };

class BlackHoleLens {
public:
    static constexpr int GRID = 16; // DrawSwallowed areas start and end on multiples of this

    // Makes the random stars and disk streaks.
    void Build();
    void SetColor(int color);

    uint32_t Star(int x, int y) const { return stars_[(y & (STARS - 1)) * STARS + (x & (STARS - 1))]; }
    void DrawStars(const Frame& f, const IRect& area) const;

    // Draws `picture` bent around the hole, everywhere the lens reaches. `fadeEdge` blends the
    // border into what is behind the window.
    void DrawBent(const Frame& f, const BlackHoleView& v, const ScreenPicture& picture, bool fadeEdge);

    // Draws what is left of a full-screen `picture` over the stars in `area`. Returns a box
    // around that rest; everything outside it shows stars.
    IRect DrawSwallowed(const Frame& f, const BlackHoleView& v, const ScreenPicture& picture, const SwallowState& swallow, const IRect& area);

    // DrawSwallowed shows the full-screen `picture` at half its detail, for when it moves too fast
    // to tell; null ends that.
    void SetCoarse(const ScreenPicture* picture);

    // The black disc and its disk, `strength` 0..1 bright and turned by `time`. With `keep`,
    // TurnDisk can then redraw just the disk for as long as all else stands still.
    void DrawHole(const Frame& f, const BlackHoleView& v, float strength, float time, bool keep);
    void TurnDisk(const Frame& f, const BlackHoleView& v, float strength, float time);

    // Adds a round glow, brightest in the middle, or a glowing circle of `radius` when it is not 0.
    static void AddGlow(const Frame& f, const BlackHoleView& v, float radius, float width, float strength);

private:
    // The glowing disk is worked out at a small fixed size and scaled up. Each of its pixels adds
    // up to two places of a polar texture: the disk itself, and its far side bent over the hole.
    struct DiskSample {
        uint32_t at = 0;
        uint16_t ring[2] = {};
        uint16_t angle[2] = {};
        uint8_t weight[2] = {};
    };
    static constexpr int STARS = 512; // size of the repeating star texture
    static constexpr int FADES = 256;

    void DrawDisc(const Frame& f, const BlackHoleView& v) const;
    void DrawDisk(const Frame& f, const BlackHoleView& v, float strength, float time, bool onKept);
    void BuildFade();

    std::vector<uint32_t> stars_;
    std::vector<DiskSample> disk_;
    std::vector<uint8_t> streaks_;
    std::vector<uint32_t> diskPx_; // premultiplied
    std::vector<int> glowFrom_, glowTo_; // the part of each of its rows that can glow
    std::vector<uint32_t> half_;   // the picture at half size
    std::vector<uint32_t> kept_;   // what is behind the disk
    uint8_t fade_[FADES] = {};     // alpha across the border of the lens
    std::vector<float> warp_;      // source positions of each grid point
    uint32_t heat_[256] = {};
    uint32_t ringColor_ = 0;
};

// Eases 0..1 in and out.
float SmoothStep01(float t);

// Smooth noise from period x period random cells; repeats after `period` in both directions.
std::vector<float> NoiseCells(int period);
float WrapNoise(const std::vector<float>& cells, int period, float x, float y);

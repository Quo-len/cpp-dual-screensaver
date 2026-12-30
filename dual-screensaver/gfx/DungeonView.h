#pragma once
#include <cstdint>
#include <vector>

namespace dungeon {

struct Theme {
    float bgR, bgG, bgB;
    float stR, stG, stB;
    float ltR, ltG, ltB;
    float tcR, tcG, tcB;
    uint32_t hudColor;
    uint32_t mapWallColor;
    uint32_t mapVisitedColor;
    uint32_t mapPlayerColor;
    uint32_t mapBorderColor;
};

struct Camera {
    float x, y;  // place on the map
    float ang;
    float bob;   // how much lower the horizon is, in pixels
    float flick; // strength of the lantern and the torches
};

// Draws what the walker sees. A ray for each column finds the wall there, then the ceiling, the
// wall and the floor get their light and stones, a few neighboring columns at once.
class View {
public:
    void Resize(int w, int h);
    // Fills a picture of the size given to Resize().
    void Draw(uint32_t* px, const Camera& camera, const Theme& theme, uint32_t seed);

private:
    struct Columns;
    // A torch in sight: the column nearest to its middle, and the halo around it.
    struct Torch {
        uint64_t key;
        float off;
        float x, y, r;
    };

    void StartRows();
    void CastRay(Columns& cols, int lane, int column, uint32_t seed);
    void DrawColumns(uint32_t* out, int stride, const Columns& cols, const float* vig, const Theme& th) const;
    void DrawHalo(uint32_t* px, const Torch& torch, const Theme& th) const;

    int width = 0;
    int height = 0;
    Camera cam = {};
    float dirX = 0.0f, dirY = 0.0f;
    float focal = 0.0f;
    float mid = 0.0f; // height of the horizon
    std::vector<float> vignette; // sorted like the columns are drawn
    std::vector<float> rowFar;   // distance of the floor and the ceiling in each row
    std::vector<float> rowFloor; // their light
    std::vector<float> rowCeiling;
    std::vector<uint32_t> spare;
    std::vector<Torch> torches;
};

} // namespace dungeon

#pragma once
#include <cstdint>
#include <vector>

// The room a fluid (utils/FluidSolver.h) has on the screen: everything no box covers, and the
// ways through it. Places are in the units of the fluid's world, which has about the same
// area for every screen, so the fluid costs the same at any resolution.

constexpr int FLUID_CELL = 4;       // size of one grid cell
constexpr float FLUID_WALL = 8.0f;  // how far the middle of a drop stays from boxes
constexpr float FLUID_EDGE = 14.0f; // and from the edges of the screen
constexpr float FLUID_FAR = 1e9f;   // a distance where there is no box or no way

// Something the fluid flows around, in screen pixels.
struct FluidBox {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;
};

// A wide place where the fluid gathers, with the way to it from every cell.
struct FluidPocket {
    float x = 0.0f;
    float y = 0.0f;
    float room = 0.0f;       // from its middle to the nearest wall
    std::vector<float> wayX; // which way leads here around the boxes
    std::vector<float> wayY;
    std::vector<float> far;  // how long it is, FLUID_FAR where there is none
};

struct FluidSpace {
    int columns = 0;
    int rows = 0;
    float width = 0.0f;
    float height = 0.0f;
    float open = 0.0f;                // the share of the cells that has room, 0 to 1
    std::vector<float> distance;      // per cell, to the nearest box; below 0 inside of one
    std::vector<uint32_t> exit;       // per cell, the nearest one that has room
    std::vector<FluidPocket> pockets; // the widest first
};

FluidSpace CreateFluidSpace(int screenWidth, int screenHeight, const std::vector<FluidBox>& boxes);

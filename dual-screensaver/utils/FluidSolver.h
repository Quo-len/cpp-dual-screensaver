#pragma once
#include "FluidGrid.h"
#include "FluidSpace.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

// A thick fluid that wanders over the screen by itself. A port of "a fluid simulation written
// in Blood" from blood-lang.org (site/app/ex_finale_ink.blood in github.com/anomalyco/blood),
// (c) 2026 Anomaly, MIT, see assets/LICENSE-blood.txt.

constexpr int FLUID_GRAINS_PER_DROP = 5;

// One speck of the fluid's texture, carried by a drop.
struct FluidGrain {
    float x = 0.0f;
    float y = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    float pitch = 0.0f; // about how far it is from the ones around it
};

// The surface at one cell. A normal n is stored as (n.x, n.y) / (1 + n.z), which spreads the
// directions evenly over a circle and can be interpolated.
struct FluidSurface {
    float x = 0.0f;
    float y = 0.0f;
    float mass = 0.0f; // how much fluid is there, 0 to 1
    float unused = 0.0f;
};

class FluidSolver {
public:
    // `amount` is the share of the usual number of drops, up to MOST_AMOUNT.
    static constexpr float MOST_AMOUNT = 1.5f;
    FluidSolver(FluidSpace space, float amount);
    // The fluid starts as even discs at random places, with the currents at a random time and maybe
    // mirrored. It looks natural after SETTLE_STEPS of these, which cost several frames of work, so
    // they can be spread out before it is first shown.
    static constexpr int SETTLE_STEPS = 20;
    void Settle(int steps);

    // For a new screen size or other boxes: the fluid moves out of the new ones.
    void SetSpace(FluidSpace space);
    // The number of drops follows slowly.
    void SetAmount(float amount);

    // Moves the fluid on by `span`, where a sixtieth of a second is 0.55, in as many steps as it
    // needs to stay stable. `flow` scales the currents.
    void Advance(float span, float flow);
    // Pushes everything near (x, y) away from it.
    void Splash(float x, float y, float force = 18.0f);
    // Brings Surface() up to date with the drops.
    void UpdateSurface();

    const FluidSpace& Space() const { return space; }
    int DropCount() const { return count; }
    float DropX(int drop) const { return x[drop]; }
    float DropY(int drop) const { return y[drop]; }
    size_t GrainCount() const { return static_cast<size_t>(count) * FLUID_GRAINS_PER_DROP; }
    static size_t MostGrains();
    FluidGrain Grain(size_t i) const {
        const size_t drop = i / FLUID_GRAINS_PER_DROP;
        const Offset& o = offsets[i];
        return { x[drop] + o.x, y[drop] + o.y, vx[drop] + o.vx, vy[drop] + o.vy, o.pitch };
    }
    // How large a grain is drawn, 0 to 1: drops about to go shrink first.
    float GrainSize(size_t grain) const;
    // columns * rows cells of the space.
    const std::vector<FluidSurface>& Surface() const { return surface; }

private:
    // The others are in groups that move on to the next pocket one after another.
    static constexpr int GROUPS = 16;
    // Cells of the surface that are worked on together.
    static constexpr int BLOCK = 4;

    // A grain as seen from its drop. It moves away from the others with the speed (vx, vy).
    struct Offset {
        float x = 0.0f;
        float y = 0.0f;
        float vx = 0.0f;
        float vy = 0.0f;
        float pitch = 0.0f;
    };
    // Cells from one block to another.
    struct Run {
        int from = 0;
        int to = 0;
    };

    void Prepare();
    void SetTarget();
    void ShareGroups();
    void FindPockets();
    const FluidPocket* PocketOf(int drop) const { return pocketOf[static_cast<size_t>(drop % GROUPS)]; }
    void Pour();
    void SeedGrains(int from, int to);
    void Step(float dt, float flow);
    void ChangeCount();
    void ShareMomentum(int from, int to);
    void Wander(int spray, float flow);
    void Drift(float dt, float flow);
    void LeaveWalls(int drop, float most);
    void Carry(float dt);
    void SpreadGrains(float dt);
    void Deposit();
    void FindWetRuns();
    void Smooth(const std::vector<float>& from, std::vector<float>& to, int stride) const;
    void FindNormals();
    size_t CellAt(float px, float py) const;

    FluidSpace space;
    float amount = 1.0f;
    int count = 0;
    int target = 0; // drops from here on shrink and then go
    int edge = 0;
    double time = 0.0;
    float side = 1.0f; // -1 mirrors the currents, which slant the fluid
    std::vector<int> groupPockets; // pocket index of each group; empty without pockets
    std::array<const FluidPocket*, GROUPS> pocketOf = {}; // where the groups are drawn to now

    std::vector<float> x, y, vx, vy, ax, ay;
    FluidGrid dropGrid;
    std::vector<float> nearVx, nearVy, pressure, tension; // in the order of dropGrid
    FluidGrid grainGrid;
    std::vector<Offset> offsets;         // by grain
    float unspread = 0.0f;               // time since the grains were spread
    std::vector<float> mass, room, field, other; // `room`: the most mass each cell can have
    std::vector<Run> wet;                // where there is mass
    std::vector<uint8_t> shaped;         // whether a block of the surface is not empty
    std::vector<FluidSurface> surface;
};

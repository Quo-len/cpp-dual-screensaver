#include "FluidSolver.h"
#include "Random.h"
#include <cmath>
#include <cstdio>

// The fluid of the Blood saver stays on the screen and out of the boxes, whatever happens to it.

static int g_failures = 0;

static void Check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_failures;
    }
}

// Every drop has a place on the screen outside of the boxes. Returns how many cells are wet.
static int CheckFluid(FluidSolver& solver, int width, int height, const std::vector<FluidBox>& boxes) {
    const FluidSpace& space = solver.Space();
    bool onScreen = true;
    bool outside = true;
    for (int i = 0; i < solver.DropCount(); ++i) {
        const float x = solver.DropX(i) * static_cast<float>(width) / space.width;
        const float y = solver.DropY(i) * static_cast<float>(height) / space.height;
        if (!(x > 0.0f && x < static_cast<float>(width) && y > 0.0f && y < static_cast<float>(height))) onScreen = false;
        for (const FluidBox& b : boxes) {
            if (x > b.left && x < b.right && y > b.top && y < b.bottom) outside = false;
        }
    }
    Check(onScreen, "every drop is on the screen");
    Check(outside, "no drop is inside of a box");

    bool grainsOk = true;
    for (size_t i = 0; i < solver.GrainCount(); ++i) {
        const FluidGrain g = solver.Grain(i);
        if (!(std::fabs(g.x) < 1e5f && std::fabs(g.y) < 1e5f && g.pitch > 0.0f && g.pitch < 1e5f)) grainsOk = false;
    }
    Check(grainsOk, "every grain has a place and a pitch");

    solver.UpdateSurface();
    int wet = 0;
    bool dryBoxes = true;
    for (size_t i = 0; i < solver.Surface().size(); ++i) {
        if (solver.Surface()[i].mass <= 0.0f) continue;
        ++wet;
        if (space.distance[i] <= 0.0f) dryBoxes = false;
    }
    Check(dryBoxes, "the surface ends at the boxes");
    return wet;
}

static void TestLayout(int width, int height, const std::vector<FluidBox>& boxes) {
    FluidSolver solver(CreateFluidSpace(width, height, boxes), 1.0f);
    solver.Settle(FluidSolver::SETTLE_STEPS);
    Check(CheckFluid(solver, width, height, boxes) > 500, "there is fluid at the start");
    for (int i = 0; i < 450; ++i) {
        if (i % 45 == 0) solver.Splash(solver.DropX(i % solver.DropCount()), solver.DropY(i % solver.DropCount()));
        solver.Advance(0.7f, i < 225 ? 1.0f : 2.5f);
        if (i % 50 == 0) CheckFluid(solver, width, height, boxes);
    }
    Check(CheckFluid(solver, width, height, boxes) > 500, "there is fluid at the end");
}

static void TestAmount() {
    FluidSolver solver(CreateFluidSpace(1920, 1080, {}), 1.0f);
    solver.Settle(FluidSolver::SETTLE_STEPS);
    const int usual = solver.DropCount();
    for (float amount : { 0.25f, 1.5f, 1.0f }) {
        solver.SetAmount(amount);
        for (int i = 0; i < 450; ++i) solver.Advance(0.55f, 1.0f);
        Check(solver.DropCount() == static_cast<int>(static_cast<float>(usual) * amount), "the number of drops follows the amount");
        CheckFluid(solver, 1920, 1080, {});
    }
}

static void TestNewBox() {
    FluidSolver solver(CreateFluidSpace(1920, 1080, {}), 1.0f);
    solver.Settle(FluidSolver::SETTLE_STEPS);
    const std::vector<FluidBox> boxes = { { 500.0f, 250.0f, 1400.0f, 800.0f } };
    solver.SetSpace(CreateFluidSpace(1920, 1080, boxes));
    for (int i = 0; i < 200; ++i) solver.Advance(0.55f, 1.0f);
    Check(CheckFluid(solver, 1920, 1080, boxes) > 500, "the fluid makes room for a new box");
}

static void TestRandomStart() {
    SeedRand(1);
    FluidSolver first(CreateFluidSpace(1920, 1080, {}), 1.0f);
    FluidSolver second(CreateFluidSpace(1920, 1080, {}), 1.0f);
    first.Settle(FluidSolver::SETTLE_STEPS);
    second.Settle(FluidSolver::SETTLE_STEPS);
    int moved = 0;
    for (int i = 0; i < first.DropCount(); ++i) {
        if (std::hypot(first.DropX(i) - second.DropX(i), first.DropY(i) - second.DropY(i)) > 20.0f) ++moved;
    }
    Check(moved > first.DropCount() / 2, "every start is different");
}

int main() {
    TestLayout(1920, 1080, {});
    TestLayout(3440, 1440, {});
    TestLayout(1080, 1920, {});
    TestLayout(1920, 1080, { { 200.0f, 150.0f, 900.0f, 700.0f }, { 1100.0f, 400.0f, 1700.0f, 1000.0f }, { 0.0f, 1032.0f, 1920.0f, 1080.0f } });
    TestAmount();
    TestNewBox();
    TestRandomStart();

    FluidSolver none(CreateFluidSpace(800, 600, { { 0.0f, 0.0f, 800.0f, 600.0f } }), 1.0f);
    none.Advance(0.55f, 1.0f);
    none.UpdateSurface();
    Check(none.DropCount() == 0, "a covered screen has no fluid");

    if (g_failures == 0) std::printf("All fluid solver checks passed.\n");
    return g_failures == 0 ? 0 : 1;
}

#include "DungeonView.h"
#include "DungeonMap.h"
#include "Lanes.h"
#include <algorithm>
#include <cmath>

namespace dungeon {

namespace {

constexpr int N = Lanes::COUNT;
constexpr int COURSES = 5; // rows of bricks in a wall
constexpr float PLANE = 0.95f;

int FastFloor(float x) {
    const int i = static_cast<int>(x);
    return i - (x < static_cast<float>(i));
}

Lanes StoneNoise(IntLanes a, IntLanes b) {
    IntLanes h = Multiply(a, 374761393u) ^ Multiply(b, 668265263u);
    h = Multiply(h ^ (h >> 13), 1274126177u);
    return UnsignedToFloat(h ^ (h >> 16)) * (1.0f / 4294967296.0f);
}

float StoneNoise(int a, int b) {
    uint32_t h = (static_cast<uint32_t>(a) * 374761393u) ^ (static_cast<uint32_t>(b) * 668265263u);
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return static_cast<float>(h) * (1.0f / 4294967296.0f);
}

float LightAt(float distance, float flick) { return flick / (1.0f + 0.26f * distance * distance); }

IntLanes Channel(Lanes v) { return IntLanes(Min(Max(v + 0.5f, 0.0f), 255.0f)); }

IntLanes Opaque(IntLanes r, IntLanes g, IntLanes b) {
    return IntLanes(static_cast<int>(0xFF000000u)) | (r << 16) | (g << 8) | b;
}

} // namespace

// What the rays of N neighboring columns found.
struct View::Columns {
    int x;
    float rx[N], ry[N];
    int first[N], last[N]; // rows of the wall
    float v[N];            // height on the wall in the first of them, from 0 at the top to 1
    float step[N];         // how much it grows in each row
    int stone[N];          // place along the wall, for the grain of the stone
    float light[N];
    float brick[COURSES][N];  // brightness of the brick in each course
    float mortar[COURSES][N]; // and of the mortar under it
    float floorMortar[N];     // how dark the mortar of the floor and the ceiling is
    bool anyTorch;
    bool torch[N];
    float glowX[N], flameX[N]; // exponents of a torch's light in this column
    float glow[N];
};

void View::Resize(int w, int h) {
    width = w;
    height = h;
    rowFar.resize(h);
    rowFloor.resize(h);
    rowCeiling.resize(h);
    spare.resize(static_cast<size_t>(h) * N);

    vignette.clear();
    vignette.reserve(static_cast<size_t>(w + N) * h);
    const float cx = w * 0.5f;
    const float cy = h * 0.5f;
    for (int left = 0; left < w; left += N) {
        for (int y = 0; y < h; ++y) {
            const float vy = (y - cy) / cy;
            for (int x = left; x < left + N; ++x) {
                const float vx = (x - cx) / cx;
                const float d2 = vx * vx + vy * vy;
                const float dark = 0.45f * ((sqrtf(d2) - 0.55f) / 0.45f);
                vignette.push_back(d2 > 0.3025f ? (std::max)(1.0f - dark, 0.38f) : 1.0f); // 0.55^2
            }
        }
    }
}

void View::StartRows() {
    for (int y = 0; y < height; ++y) {
        const float o = fabsf(y + 0.5f - mid);
        const float distance = o < 0.5f ? 80.0f : focal * 0.5f / o;
        rowFar[y] = distance;
        rowFloor[y] = LightAt(distance, cam.flick) * 0.75f;
        rowCeiling[y] = LightAt(distance, cam.flick) * 0.36f;
    }
}

void View::CastRay(Columns& cols, int lane, int column, uint32_t seed) {
    const float camX = 2.0f * (column + 0.5f) / static_cast<float>(width) - 1.0f;
    const float rx = dirX - dirY * PLANE * camX;
    const float ry = dirY + dirX * PLANE * camX;

    int mx = FastFloor(cam.x);
    int my = FastFloor(cam.y);
    const float ddx = fabsf(1.0f / (fabsf(rx) > 1e-9f ? rx : 1e-9f));
    const float ddy = fabsf(1.0f / (fabsf(ry) > 1e-9f ? ry : 1e-9f));
    const int sx = rx < 0.0f ? -1 : 1;
    const int sy = ry < 0.0f ? -1 : 1;
    float sdx = (rx < 0.0f ? cam.x - mx : mx + 1.0f - cam.x) * ddx;
    float sdy = (ry < 0.0f ? cam.y - my : my + 1.0f - cam.y) * ddy;

    int side = 0;
    bool hit = false;
    for (int guard = 0; !hit && guard < 46; ++guard) {
        if (sdx < sdy) {
            sdx += ddx;
            mx += sx;
            side = 0;
        } else {
            sdy += ddy;
            my += sy;
            side = 1;
        }
        hit = WallAt(mx, my, seed);
    }

    const float perp = (std::max)(0.08f, hit ? (side == 0 ? sdx - ddx : sdy - ddy) : 46.0f);
    const float wu = side == 0 ? cam.y + perp * ry : cam.x + perp * rx;
    const float wallX = wu - FastFloor(wu);
    const float wallPx = focal / perp;
    const float y0 = mid - wallPx * 0.5f;
    const float y1 = mid + wallPx * 0.5f;
    const float offCenter = wallX - 0.5f;

    const bool torch = hit && TorchAt(mx, my, seed);
    if (torch) {
        const uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(mx)) << 33) |
                             (static_cast<uint64_t>(static_cast<uint32_t>(my)) << 1) |
                             static_cast<uint64_t>(side);
        const Torch seen = { key, fabsf(offCenter), static_cast<float>(column), y0 + wallPx * 0.42f, wallPx * 0.5f };
        const auto known = std::find_if(torches.begin(), torches.end(), [key](const Torch& t) { return t.key == key; });
        if (known == torches.end()) torches.push_back(seen);
        else if (seen.off < known->off) *known = seen;
    }

    cols.rx[lane] = rx;
    cols.ry[lane] = ry;
    cols.first[lane] = std::clamp(static_cast<int>(ceilf(y0)), 0, height);
    cols.last[lane] = std::clamp(FastFloor(y1), 0, height - 1);
    cols.step[lane] = 1.0f / wallPx;
    cols.v[lane] = (cols.first[lane] + 0.5f - y0) * cols.step[lane];
    cols.stone[lane] = FastFloor(wu * 16.0f);
    cols.light[lane] = LightAt(perp, cam.flick) * (side ? 0.7f : 1.0f) *
                       (1.0f - 0.5f * expf(-(std::min)(wallX, 1.0f - wallX) * 16.0f));

    const float mortarFade = std::clamp(1.0f - perp / 9.0f, 0.0f, 1.0f);
    const float wallMortar = 1.0f - 0.55f * mortarFade;
    cols.floorMortar[lane] = 1.0f - 0.5f * mortarFade;
    for (int course = 0; course < COURSES; ++course) {
        const float along = wu * 2.0f + (course & 1) * 0.5f + StoneNoise(course, 11) * 0.35f;
        const int brick = FastFloor(along);
        const float tone = 0.74f + 0.34f * StoneNoise(brick + (side ? 300 : 0), course * 7 + (side ? mx : my) * 3);
        cols.mortar[course][lane] = tone * wallMortar;
        cols.brick[course][lane] = along - brick < 0.045f ? tone * wallMortar : tone;
    }

    cols.torch[lane] = torch && fabsf(offCenter) < 0.36f;
    cols.anyTorch |= cols.torch[lane];
    cols.glowX[lane] = -(offCenter * offCenter * 20.0f);
    cols.flameX[lane] = -(offCenter * offCenter * (1.0f / 0.0014f));
    cols.glow[lane] = 1.25f * cam.flick / (1.0f + 0.03f * perp * perp);
}

void View::DrawColumns(uint32_t* out, int stride, const Columns& cols, const float* vig, const Theme& th) const {
    const Lanes litR = th.stR * th.ltR, litG = th.stG * th.ltG, litB = th.stB * th.ltB;
    int places[N];
    for (int i = 0; i < N; ++i) places[i] = (cols.x + i) * 7;
    const IntLanes ditherX = IntLanes::Load(places);

    // The color of the stone in row y with some light on it, and with the flame of a torch.
    auto shade = [&](int y, Lanes light, Lanes flame) {
        const Lanes dither = Lanes((ditherX + y * 13) & 3) - 1.5f;
        const Lanes dark = Lanes::Load(vig + static_cast<size_t>(y) * N);
        return Opaque(Channel((Lanes(th.bgR) + litR * light + flame * th.tcR + dither) * dark),
                      Channel((Lanes(th.bgG) + litG * light + flame * th.tcG + dither) * dark),
                      Channel((Lanes(th.bgB) + litB * light + flame * th.tcB + dither) * dark));
    };
    auto pixels = [&](int y) { return reinterpret_cast<int*>(out + static_cast<size_t>(y) * stride); };

    const Lanes rx = Lanes::Load(cols.rx), ry = Lanes::Load(cols.ry);
    const Lanes floorMortar = Lanes::Load(cols.floorMortar);
    auto flagstones = [&](int y, float light, int stones) {
        const Lanes distance = rowFar[y];
        const Lanes wy = Lanes(cam.y * 2.0f) + ry * 2.0f * distance;
        const IntLanes fj = FloorToInt(wy);
        const Lanes wx = Lanes(cam.x * 2.0f) + rx * 2.0f * distance + Lanes(fj & 1) * 0.5f;
        const IntLanes fi = FloorToInt(wx);
        const IntLanes inMortar = Less(wx - Lanes(fi), 0.07f) | Less(wy - Lanes(fj), 0.07f);
        const Lanes grain = StoneNoise(FloorToInt(Lanes(cam.x * 9.0f) + rx * 9.0f * distance),
                                       FloorToInt(Lanes(cam.y * 9.0f) + ry * 9.0f * distance));
        const Lanes tone = (Lanes(0.72f) + StoneNoise(fi + stones, fj) * 0.32f) * Choose(inMortar, floorMortar, 1.0f) *
                           (Lanes(0.9f) + grain * 0.1f);
        shade(y, tone * light, 0.0f).Store(pixels(y));
    };

    // Rows that hold both a wall and floor or ceiling get both, first what is not the wall.
    const auto [firstMin, firstMax] = std::minmax_element(cols.first, cols.first + N);
    const auto [lastMin, lastMax] = std::minmax_element(cols.last, cols.last + N);
    for (int y = 0; y < *firstMax; ++y) flagstones(y, rowCeiling[y], 977);
    for (int y = *lastMin + 1; y < height; ++y) flagstones(y, rowFloor[y], 0);

    const IntLanes first = IntLanes::Load(cols.first), last = IntLanes::Load(cols.last);
    const IntLanes stone = IntLanes::Load(cols.stone);
    const Lanes wallLight = Lanes::Load(cols.light);
    const Lanes step = Lanes::Load(cols.step);
    const float flameLight = (0.85f + 0.3f * (cam.flick - 1.0f) * 6.0f) * 1.3f;
    Lanes v = Lanes::Load(cols.v);
    IntLanes course = -1;
    Lanes brick = 0.0f, mortar = 0.0f;
    for (int y = *firstMin; y <= *lastMax; ++y) {
        const Lanes courses = v * static_cast<float>(COURSES);
        const IntLanes now = IntLanes(Min(Max(courses, 0.0f), COURSES - 1.0f));
        if (!Same(now, course)) {
            course = now;
            now.Store(places);
            float b[N], m[N];
            for (int i = 0; i < N; ++i) {
                b[i] = cols.brick[places[i]][i];
                m[i] = cols.mortar[places[i]][i];
            }
            brick = Lanes::Load(b);
            mortar = Lanes::Load(m);
        }
        const IntLanes inMortar = Less(courses - Lanes(FloorToInt(courses)), 0.08f);
        const Lanes tone = Choose(inMortar, mortar, brick) * (Lanes(0.9f) + StoneNoise(stone, FloorToInt(v * 36.0f)) * 0.1f);
        const Lanes q = v * 2.0f - 1.0f;
        Lanes light = wallLight * tone * (Lanes(1.0f) - q * q * (q * q) * 0.5f);

        Lanes flame = 0.0f;
        if (cols.anyTorch) {
            float at[N], glows[N], flames[N];
            v.Store(at);
            for (int i = 0; i < N; ++i) {
                const bool near = cols.torch[i] && fabsf(at[i] - 0.40f) < 0.36f;
                const float dy = at[i] - 0.40f;
                const float dyFlame = at[i] - 0.38f;
                glows[i] = near ? cols.glow[i] * expf(cols.glowX[i] - dy * dy * (1.0f / 0.03f)) : 0.0f;
                flames[i] = near ? expf(cols.flameX[i] - dyFlame * dyFlame * (1.0f / 0.0024f)) * flameLight : 0.0f;
            }
            light = light + Lanes::Load(glows) * tone;
            flame = Lanes::Load(flames);
        }

        const IntLanes above = Less(y, first);
        int* const px = pixels(y);
        Choose(above | Less(last, y), IntLanes::Load(px), shade(y, light, flame)).Store(px);
        v = v + Choose(above, 0.0f, step);
    }
}

void View::DrawHalo(uint32_t* px, const Torch& torch, const Theme& th) const {
    const float r = (std::min)(torch.r * 1.7f, width * 0.45f);
    if (r < 2.0f) return;

    const int minX = (std::max)(0, static_cast<int>(torch.x - r));
    const int maxX = (std::min)(width - 1, static_cast<int>(torch.x + r));
    const int minY = (std::max)(0, static_cast<int>(torch.y - r));
    const int maxY = (std::min)(height - 1, static_cast<int>(torch.y + r));
    // The last pixels must not lie outside the picture. Those left of the halo get no light.
    const int groups = (maxX - minX + N) / N;
    const int left = (std::min)(minX, width - groups * N);
    float at[N];
    for (int i = 0; i < N; ++i) at[i] = static_cast<float>(i);

    auto add = [](IntLanes channel, Lanes light) {
        const IntLanes sum = (channel & 255) + IntLanes(light + 0.5f);
        return Choose(Less(255, sum), 255, sum);
    };
    for (int y = minY; y <= maxY; ++y) {
        const float dy = (y - torch.y) / r;
        if (dy * dy >= 1.0f) continue;
        for (int x = left; x < left + groups * N; x += N) {
            const Lanes dx = (Lanes(static_cast<float>(x)) + Lanes::Load(at) - torch.x) * (1.0f / r);
            const Lanes d = Sqrt(dx * dx + dy * dy);
            const Lanes in = d * (1.0f / 0.45f);
            const Lanes bright = (Lanes(1.0f) - in) * (0.16f * cam.flick) + in * 0.04f;
            const Lanes dim = Max(Lanes(1.0f) - (d - 0.45f) * (1.0f / 0.55f), 0.0f) * 0.04f;
            const Lanes light = Choose(Less(d, 0.45f), bright, dim);
            int* const p = reinterpret_cast<int*>(px + static_cast<size_t>(y) * width + x);
            const IntLanes was = IntLanes::Load(p);
            Opaque(add(was >> 16, light * th.tcR), add(was >> 8, light * th.tcG), add(was, light * th.tcB)).Store(p);
        }
    }
}

void View::Draw(uint32_t* px, const Camera& camera, const Theme& theme, uint32_t seed) {
    cam = camera;
    dirX = cosf(cam.ang);
    dirY = sinf(cam.ang);
    focal = (width * 0.5f) / PLANE * 0.6f;
    mid = height * 0.5f + cam.bob;
    StartRows();
    torches.clear();

    for (int x = 0; x < width; x += N) {
        Columns cols;
        cols.x = x;
        cols.anyTorch = false;
        for (int i = 0; i < N; ++i) CastRay(cols, i, (std::min)(x + i, width - 1), seed);

        const float* vig = vignette.data() + static_cast<size_t>(x) * height;
        if (x + N <= width) {
            DrawColumns(px + x, width, cols, vig, theme);
            continue;
        }
        DrawColumns(spare.data(), N, cols, vig, theme);
        for (int y = 0; y < height; ++y) {
            std::copy_n(spare.data() + static_cast<size_t>(y) * N, width - x, px + static_cast<size_t>(y) * width + x);
        }
    }
    for (const Torch& torch : torches) DrawHalo(px, torch, theme);
}

} // namespace dungeon

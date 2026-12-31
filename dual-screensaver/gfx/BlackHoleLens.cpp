#include "BlackHoleLens.h"
#include "Overlay.h"
#include "Random.h"
#include "Simd.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {

constexpr float PI = 3.14159265f;

// Sizes in radii of the black disc
constexpr float EINSTEIN = 1.9f; // light passing here comes from right behind the hole
constexpr float DISK_INNER = 1.5f;
constexpr float DISK_OUTER = 3.7f;
constexpr float DISK_FLATNESS = 0.13f;
constexpr float DISK_TILT = -0.26f;

constexpr float FADE_FROM = 0.85f; // of the lens, where its border starts to fade out

constexpr int RINGS = 64;
constexpr int ANGLES = 512;
constexpr int DISK_UNIT = 40; // small pixels per radius of the black disc
constexpr int DISK_W = 2 * 152;
constexpr int DISK_H = 2 * 88;

// One color of the disk: how each channel rises with its heat, 0..1
struct DiskColor {
    float gain[3];
    float power[3];
    uint8_t ring[3]; // the thin ring of light
};
constexpr DiskColor COLORS[BLACK_HOLE_COLOR_COUNT] = {
    { { 255, 235, 205 }, { 0.0f, 1.35f, 2.6f }, { 255, 226, 180 } },
    { { 215, 235, 255 }, { 2.6f, 1.35f, 0.0f }, { 190, 222, 255 } },
    { { 255, 252, 248 }, { 0.7f, 0.72f, 0.75f }, { 246, 246, 255 } },
    { { 240, 205, 255 }, { 1.0f, 2.6f, 0.0f }, { 232, 200, 255 } },
};

float Rand01() { return static_cast<float>(Rand() % 10000) / 10000.0f; }

uint32_t Rgb(float r, float g, float b) {
    auto channel = [](float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 255.0f)); };
    return channel(r) << 16 | channel(g) << 8 | channel(b);
}

uint32_t AddLight(uint32_t a, uint32_t b) {
#if DS_HAVE_SSE2
    return static_cast<uint32_t>(_mm_cvtsi128_si32(_mm_adds_epu8(_mm_cvtsi32_si128(static_cast<int>(a)), _mm_cvtsi32_si128(static_cast<int>(b)))));
#else
    uint32_t out = 0;
    for (int shift = 0; shift < 32; shift += 8) {
        out |= (std::min)(255u, ((a >> shift) & 0xFF) + ((b >> shift) & 0xFF)) << shift;
    }
    return out;
#endif
}

// How much closer to the hole than `r` the light seen there comes from. Fades out toward `reach`.
float Bend(float r, float radius, float reach) {
    return EINSTEIN * EINSTEIN * radius * radius / r * SmoothStep01(2.0f * (1.0f - r / reach));
}

// A position in 16.16 fixed point moving along a row between two columns of grid points.
struct Walk {
    int u, v, du, dv;

    // `top` and `bottom` hold x and y at the left points, `stride` floats before the right ones.
    Walk(const float* top, const float* bottom, int stride, float fy, int step, int skip) {
        const float x0 = top[0] + (bottom[0] - top[0]) * fy;
        const float y0 = top[1] + (bottom[1] - top[1]) * fy;
        const float x1 = top[stride] + (bottom[stride] - top[stride]) * fy;
        const float y1 = top[stride + 1] + (bottom[stride + 1] - top[stride + 1]) * fy;
        du = static_cast<int>((x1 - x0) / step);
        dv = static_cast<int>((y1 - y0) / step);
        u = static_cast<int>(x0) + du * skip + 32768;
        v = static_cast<int>(y0) + dv * skip + 32768;
    }
    void Next() { u += du; v += dv; }
};

// Reads a picture by position on the screen.
struct Sampler {
    const uint32_t* px;
    IRect rect;
    int w, h;

    explicit Sampler(const ScreenPicture& p)
        : px(p.px.data()), rect(p.rect), w(p.rect.right - p.rect.left), h(p.rect.bottom - p.rect.top) {}
    bool Has(int u, int v) const {
        return static_cast<unsigned>((u >> 16) - rect.left) < static_cast<unsigned>(w) &&
               static_cast<unsigned>((v >> 16) - rect.top) < static_cast<unsigned>(h);
    }
    bool Has(const Walk& from, int steps) const {
        return Has(from.u, from.v) && Has(from.u + from.du * steps, from.v + from.dv * steps);
    }
    uint32_t At(int u, int v) const {
        return 0xFF000000u | px[static_cast<ptrdiff_t>((v >> 16) - rect.top) * w + (u >> 16) - rect.left];
    }
    // n pixels that are all inside. Works on copies of the members, which the compiler would
    // otherwise read again after every pixel written.
    void Copy(uint32_t* dst, int n, Walk at) const {
        const ptrdiff_t stride = w;
        const uint32_t* origin = px - rect.top * stride - rect.left;
        for (int i = 0; i < n; ++i, at.Next()) dst[i] = 0xFF000000u | origin[(at.v >> 16) * stride + (at.u >> 16)];
    }
};

constexpr int POINT = 5; // floats of a grid point: where the picture and the stars seen there come from, in the lens or not

// Whether a tile between these grid points shows stars as they are: no lens, and all of it past
// the same side of the picture.
bool OnlyStars(const float* top, const float* bottom, const BlackHoleView& view) {
    const float* p[4] = { top, top + POINT, bottom, bottom + POINT };
    if (p[0][4] + p[1][4] + p[2][4] + p[3][4] > 0.0f) return false;
    auto all = [&](auto past) { return past(p[0]) && past(p[1]) && past(p[2]) && past(p[3]); };
    constexpr float ONE = 65536.0f;
    const float right = (view.width + 1) * ONE, low = (view.height + 1) * ONE;
    return all([&](const float* q) { return q[0] < -ONE; }) || all([&](const float* q) { return q[0] > right; }) ||
           all([&](const float* q) { return q[1] < -ONE; }) || all([&](const float* q) { return q[1] > low; });
}

// Writes one row of a tile. A whole cache line goes straight to memory instead of being read in first.
void PutRow(uint32_t* dst, const uint32_t* row, int n) {
#if DS_HAVE_SSE2
    if (n == BlackHoleLens::GRID && (reinterpret_cast<uintptr_t>(dst) & 63) == 0) {
        for (int i = 0; i < n; i += 4) {
            _mm_stream_si128(reinterpret_cast<__m128i*>(dst + i), _mm_loadu_si128(reinterpret_cast<const __m128i*>(row + i)));
        }
        return;
    }
#endif
    std::memcpy(dst, row, static_cast<size_t>(n) * sizeof(uint32_t));
}

} // namespace

float SmoothStep01(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float WrapNoise(const std::vector<float>& cells, int period, float x, float y) {
    const int x0 = static_cast<int>(floorf(x)), y0 = static_cast<int>(floorf(y));
    const float fx = SmoothStep01(x - x0), fy = SmoothStep01(y - y0);
    auto at = [&](int cx, int cy) {
        return cells[static_cast<size_t>((cy % period + period) % period) * period + (cx % period + period) % period];
    };
    const float top = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * fx;
    const float bottom = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * fx;
    return top + (bottom - top) * fy;
}

std::vector<float> NoiseCells(int period) {
    std::vector<float> cells(static_cast<size_t>(period) * period);
    for (float& c : cells) c = Rand01();
    return cells;
}

float BlackHoleView::FarCorner() const {
    const float dx = (std::max)(cx, width - cx), dy = (std::max)(cy, height - cy);
    return sqrtf(dx * dx + dy * dy);
}

IRect BlackHoleView::BoxAround(float reach) const {
    return IntersectRects({ static_cast<int>(cx - reach) - 2, static_cast<int>(cy - reach) - 2,
                            static_cast<int>(cx + reach) + 3, static_cast<int>(cy + reach) + 3 }, { 0, 0, width, height });
}

IRect BlackHoleView::LensBox() const { return BoxAround(LensReach()); }

IRect BlackHoleView::DiskBox() const {
    const float halfH = DISK_H * 0.5f * radius / DISK_UNIT;
    return IntersectRects(BoxAround(DISK_W * 0.5f * radius / DISK_UNIT),
        { 0, static_cast<int>(cy - halfH), width, static_cast<int>(cy + halfH) + 1 });
}

void BlackHoleLens::Build() {
    BuildFade();
    stars_.assign(static_cast<size_t>(STARS) * STARS, 0xFF020207u);
    for (int i = 0; i < 520; ++i) {
        const int x = Rand() % STARS;
        const int y = Rand() % STARS;
        const float light = 40.0f + 215.0f * powf(Rand01(), 3.0f);
        const float warm = Rand01();
        const uint32_t c = 0xFF000000u | Rgb(light * (0.75f + 0.25f * warm), light * 0.88f, light * (1.0f - 0.3f * warm));
        stars_[y * STARS + x] = c;
        if (light > 170.0f) {
            const uint32_t dim = 0xFF000000u | ((c >> 1) & 0x7F7F7F);
            stars_[y * STARS + (x + 1) % STARS] = dim;
            stars_[y * STARS + (x + STARS - 1) % STARS] = dim;
            stars_[(y + 1) % STARS * STARS + x] = dim;
            stars_[(y + STARS - 1) % STARS * STARS + x] = dim;
        }
    }

    constexpr int PERIOD = 32;
    const std::vector<float> cells = NoiseCells(PERIOD);
    streaks_.resize(static_cast<size_t>(RINGS) * ANGLES);
    for (int r = 0; r < RINGS; ++r) {
        for (int a = 0; a < ANGLES; ++a) {
            const float turn = static_cast<float>(a) / ANGLES;
            const float fine = WrapNoise(cells, PERIOD, turn * 32.0f, r * 0.9f);
            const float broad = WrapNoise(cells, PERIOD, turn * 32.0f + 7.0f, r * 0.22f + 11.0f);
            streaks_[r * ANGLES + a] = static_cast<uint8_t>(255.0f * std::clamp(0.25f + 0.55f * fine + 0.4f * broad, 0.0f, 1.0f));
        }
    }

    disk_.clear();
    glowFrom_.assign(DISK_H, DISK_W);
    glowTo_.assign(DISK_H, -1);
    diskPx_.assign(static_cast<size_t>(DISK_W) * DISK_H, 0);
    const float cosT = cosf(DISK_TILT), sinT = sinf(DISK_TILT);
    for (int y = 0; y < DISK_H; ++y) {
        for (int x = 0; x < DISK_W; ++x) {
            const float sx = (x + 0.5f - DISK_W / 2) / DISK_UNIT, sy = (y + 0.5f - DISK_H / 2) / DISK_UNIT;
            const float px = sx * cosT + sy * sinT;
            const float py = sy * cosT - sx * sinT;
            const float r = sqrtf(px * px + py * py);
            DiskSample d;
            d.at = static_cast<uint32_t>(y * DISK_W + x);
            // The side turning toward us is brighter.
            const float beaming = 1.0f - 0.55f * px / (std::max)(r, 0.2f);

            auto put = [&](int slot, float diskR, float angle, float weight) {
                if (weight <= 0.0f || diskR < DISK_INNER || diskR > DISK_OUTER) return;
                const float t = (diskR - DISK_INNER) / (DISK_OUTER - DISK_INNER);
                const float light = (std::min)(1.0f, t * 14.0f) * powf(1.0f - t, 1.3f);
                d.ring[slot] = static_cast<uint16_t>((std::min)(RINGS - 1, static_cast<int>(t * RINGS)));
                d.angle[slot] = static_cast<uint16_t>(static_cast<int>((angle / (2.0f * PI) + 1.0f) * ANGLES) % ANGLES);
                d.weight[slot] = static_cast<uint8_t>(std::clamp(weight * light * beaming * 150.0f, 0.0f, 255.0f));
            };

            // The near half passes in front of the hole; the far half shows only beside it.
            const float flatY = py / DISK_FLATNESS;
            if (py > 0.0f || r > 1.05f) put(0, sqrtf(px * px + flatY * flatY), atan2f(flatY, px), 1.25f);
            // The far half's light bends over the top, and a thinner image under the bottom.
            if (r > 1.04f) {
                const bool above = py < 0.0f;
                const float width = above ? 0.78f : 0.30f;
                const float up = fabsf(py) / r;
                put(1, DISK_INNER + (r - 1.04f) / width * (DISK_OUTER - DISK_INNER), atan2f(py, px),
                    (above ? 1.0f : 0.7f) * SmoothStep01(up * 2.2f));
            }
            if (d.weight[0] == 0 && d.weight[1] == 0) continue;
            disk_.push_back(d);
            glowFrom_[y] = (std::min)(glowFrom_[y], x);
            glowTo_[y] = x;
        }
    }
}

void BlackHoleLens::BuildFade() {
    for (int i = 0; i < FADES; ++i) {
        // Evenly spaced in the squared distance, which saves a square root per pixel
        const float r = sqrtf(FADE_FROM * FADE_FROM + (1.0f - FADE_FROM * FADE_FROM) * (i + 0.5f) / FADES);
        fade_[i] = static_cast<uint8_t>(255.0f * (1.0f - r) / (1.0f - FADE_FROM));
    }
}

void BlackHoleLens::SetColor(int color) {
    const DiskColor& c = COLORS[std::clamp(color, 0, BLACK_HOLE_COLOR_COUNT - 1)];
    for (int i = 0; i < 256; ++i) {
        const float t = i / 255.0f;
        auto channel = [&](int k) {
            return c.gain[k] * (c.power[k] == 0.0f ? (std::min)(1.0f, t * 2.0f) : powf(t, c.power[k]));
        };
        const uint32_t rgb = Rgb(channel(0), channel(1), channel(2));
        // Dense enough to show in front of a white window too
        const uint32_t dense = static_cast<uint32_t>(255.0f * (std::min)(1.0f, t * 3.2f));
        const uint32_t a = (std::max)({ rgb >> 16, (rgb >> 8) & 0xFF, rgb & 0xFF, dense });
        heat_[i] = a << 24 | rgb;
    }
    ringColor_ = static_cast<uint32_t>(c.ring[0]) << 16 | static_cast<uint32_t>(c.ring[1]) << 8 | c.ring[2];
}

void BlackHoleLens::DrawStars(const Frame& f, const IRect& area) const {
    for (int y = area.top; y < area.bottom; ++y) {
        const uint32_t* src = stars_.data() + static_cast<size_t>(y & (STARS - 1)) * STARS;
        for (int x = area.left; x < area.right;) {
            const int n = (std::min)(STARS - (x & (STARS - 1)), area.right - x);
            std::memcpy(f.Row(y) + x, src + (x & (STARS - 1)), static_cast<size_t>(n) * sizeof(uint32_t));
            x += n;
        }
    }
}

void BlackHoleLens::DrawBent(const Frame& f, const BlackHoleView& view, const ScreenPicture& picture, bool fadeEdge) {
    constexpr int STEP = 8, SHIFT = 3;
    const float reach = view.LensReach();
    const IRect box = view.LensBox();
    const int gw = (box.right - box.left + STEP - 1) / STEP + 1, gh = (box.bottom - box.top + STEP - 1) / STEP + 1;
    warp_.resize(static_cast<size_t>(gw) * gh * 2);
    float* out = warp_.data();
    for (int gy = 0; gy < gh; ++gy) {
        for (int gx = 0; gx < gw; ++gx, out += 2) {
            const float dx = box.left + gx * STEP - view.cx, dy = box.top + gy * STEP - view.cy;
            const float r = (std::max)(sqrtf(dx * dx + dy * dy), view.radius * 0.5f + 0.5f);
            const float scale = 1.0f - Bend(r, view.radius, reach) / r;
            out[0] = (view.cx + dx * scale) * 65536.0f;
            out[1] = (view.cy + dy * scale) * 65536.0f;
        }
    }

    const Sampler pic(picture);
    const float fadeFrom = reach * FADE_FROM;
    const float fadeScale = FADES / (reach * reach - fadeFrom * fadeFrom);
    for (int y = box.top; y < box.bottom; ++y) {
        const float dy = y - view.cy, half2 = reach * reach - dy * dy;
        if (half2 <= 0.0f) continue;
        const float half = sqrtf(half2);
        const int from = (std::max)(box.left, static_cast<int>(view.cx - half));
        const int to = (std::min)(box.right, static_cast<int>(view.cx + half) + 1);
        uint32_t* dst = f.Row(y);
        const float fy = static_cast<float>((y - box.top) & (STEP - 1)) / STEP;
        const float* top = &warp_[static_cast<size_t>((y - box.top) >> SHIFT) * gw * 2];
        for (int x = from; x < to;) {
            const int gx = (x - box.left) >> SHIFT;
            const int end = (std::min)(to, box.left + ((gx + 1) << SHIFT));
            Walk w(top + gx * 2, top + (gx + gw) * 2, 2, fy, STEP, (x - box.left) & (STEP - 1));
            if (pic.Has(w, end - x - 1)) {
                pic.Copy(dst + x, end - x, w);
                x = end;
            } else {
                for (; x < end; ++x, w.Next()) dst[x] = pic.Has(w.u, w.v) ? pic.At(w.u, w.v) : Star(w.u >> 16, w.v >> 16);
            }
        }
        if (!fadeEdge) continue;
        // The picture may be a moment older than the live desktop around it, so its border fades out.
        auto fade = [&](int x) {
            const float dx = x - view.cx, r2 = dx * dx + dy * dy;
            if (r2 < fadeFrom * fadeFrom) return false;
            const uint32_t a = fade_[(std::min)(FADES - 1, static_cast<int>((r2 - fadeFrom * fadeFrom) * fadeScale))];
            const uint32_t c = dst[x];
            dst[x] = a << 24 | (((c & 0xFF00FF) * a >> 8) & 0xFF00FF) | (((c & 0x00FF00) * a >> 8) & 0x00FF00);
            return true;
        };
        const int middle = std::clamp(static_cast<int>(view.cx) + 1, from, to);
        for (int x = from; x < middle && fade(x); ++x) {}
        for (int x = to - 1; x >= middle && fade(x); --x) {}
    }
}

void BlackHoleLens::SetCoarse(const ScreenPicture* picture) {
    if (!picture) {
        half_ = {};
        return;
    }
    if (!half_.empty()) return;
    const int w = picture->rect.right - picture->rect.left, h = picture->rect.bottom - picture->rect.top;
    const int halfW = (w + 1) / 2, halfH = (h + 1) / 2;
    half_.resize(static_cast<size_t>(halfW) * halfH);
    for (int y = 0; y < halfH; ++y) {
        const uint32_t* a = picture->px.data() + static_cast<size_t>(y) * 2 * w;
        const uint32_t* b = y * 2 + 1 < h ? a + w : a;
        for (int x = 0; x < halfW; ++x) {
            const int l = x * 2, r = (std::min)(l + 1, w - 1);
            auto average = [&](uint32_t mask, uint32_t round) {
                return (((a[l] & mask) + (a[r] & mask) + (b[l] & mask) + (b[r] & mask) + round) >> 2) & mask;
            };
            half_[static_cast<size_t>(y) * halfW + x] = 0xFF000000u | average(0xFF00FF, 0x020002) | average(0x00FF00, 0x000200);
        }
    }
}

IRect BlackHoleLens::DrawSwallowed(const Frame& f, const BlackHoleView& view, const ScreenPicture& picture, const SwallowState& swallow, const IRect& area) {
    const int gw = (area.right - area.left + GRID - 1) / GRID + 1, gh = (area.bottom - area.top + GRID - 1) / GRID + 1;
    warp_.resize(static_cast<size_t>(gw) * gh * POINT);
    const float lensReach = view.LensReach();
    const float spinReach = 0.35f * view.FarCorner();
    const Sampler pic(picture);
    float* out = warp_.data();
    for (int gy = 0; gy < gh; ++gy) {
        for (int gx = 0; gx < gw; ++gx, out += POINT) {
            const int px = area.left + gx * GRID, py = area.top + gy * GRID;
            const float dx = px - view.cx, dy = py - view.cy;
            const float r = (std::max)(sqrtf(dx * dx + dy * dy), view.radius * 0.5f + 0.5f);
            const float scale = (r - Bend(r, view.radius, swallow.reach) + swallow.pull) / r;
            const float turn = -swallow.spin * expf(-r / spinReach);
            const float c = cosf(turn) * scale, s = sinf(turn) * scale;
            out[0] = (view.cx + dx * c - dy * s) * 65536.0f;
            out[1] = (view.cy + dx * s + dy * c) * 65536.0f;
            const float starScale = r < lensReach ? 1.0f - Bend(r, view.radius, lensReach) / r : 1.0f;
            out[4] = r < lensReach ? 1.0f : 0.0f;
            out[2] = (view.cx + dx * starScale) * 65536.0f;
            out[3] = (view.cy + dy * starScale) * 65536.0f;
        }
    }

    // Tile by tile: a tile's source pixels lie close together, while a turned row's are spread over
    // the whole picture.
    IRect rest;
    const bool coarse = !half_.empty();
    const int halfW = (view.width + 1) / 2;
    for (int gy = 0; gy + 1 < gh; ++gy) {
        for (int gx = 0; gx + 1 < gw; ++gx) {
            const float* top = &warp_[(static_cast<size_t>(gy) * gw + gx) * POINT];
            const float* bottom = top + gw * POINT;
            const int x0 = area.left + gx * GRID, y0 = area.top + gy * GRID;
            const int w = (std::min)(area.right - x0, GRID), h = (std::min)(area.bottom - y0, GRID);
            if (OnlyStars(top, bottom, view)) {
                DrawStars(f, { x0, y0, x0 + w, y0 + h });
                continue;
            }
            bool seen = false; // some of the picture
            uint32_t row[GRID];
            bool inside = false; // `row` shows only the picture
            for (int y = 0; y < h; ++y) {
                uint32_t* dst = f.Row(y0 + y) + x0;
                if (coarse && inside && (y & 1) != 0) {
                    PutRow(dst, row, w);
                    continue;
                }
                const float fy = static_cast<float>(y) / GRID;
                Walk at(top, bottom, POINT, fy, GRID, 0);
                inside = pic.Has(at, w - 1);
                seen |= inside;
                if (inside && coarse) {
                    for (int x = 0; x < GRID; x += 2, at.Next(), at.Next()) {
                        if (x >= w) break;
                        row[x] = row[x + 1] = half_[static_cast<size_t>(at.v >> 17) * halfW + (at.u >> 17)];
                    }
                    PutRow(dst, row, w);
                } else if (inside) {
                    pic.Copy(row, w, at);
                    PutRow(dst, row, w);
                } else {
                    Walk star(top + 2, bottom + 2, POINT, fy, GRID, 0);
                    for (int x = 0; x < w; ++x, at.Next(), star.Next()) {
                        const bool shows = pic.Has(at.u, at.v);
                        dst[x] = shows ? pic.At(at.u, at.v) : Star(star.u >> 16, star.v >> 16);
                        seen |= shows;
                    }
                }
            }
            // With a tile to spare, as the picture does not shrink evenly
            if (seen) rest = UnionRects(rest, { x0 - GRID, y0 - GRID, x0 + 2 * GRID, y0 + 2 * GRID });
        }
    }
#if DS_HAVE_SSE2
    _mm_sfence();
#endif
    return IntersectRects(rest, { 0, 0, view.width, view.height });
}

// The black disc with the thin ring of light around it.
void BlackHoleLens::DrawDisc(const Frame& f, const BlackHoleView& view) const {
    const float outer = view.radius * 1.10f + 1.5f;
    const float ringWidth = (std::max)(1.2f, view.radius * 0.028f);
    const float ringAt = view.radius + ringWidth;
    const IRect box = view.BoxAround(outer);
    for (int y = box.top; y < box.bottom; ++y) {
        uint32_t* row = f.Row(y);
        const float dy = y - view.cy;
        if (dy * dy >= outer * outer) continue;
        const float half = sqrtf(outer * outer - dy * dy);
        const float inner = view.radius - 2.0f * ringWidth - 1.0f; // plain black up to here
        const float blackHalf = inner > fabsf(dy) ? sqrtf(inner * inner - dy * dy) : 0.0f;
        const int black0 = std::clamp(static_cast<int>(view.cx - blackHalf) + 1, box.left, box.right);
        const int black1 = std::clamp(static_cast<int>(view.cx + blackHalf), black0, box.right);
        if (blackHalf > 1.0f) std::fill(row + black0, row + black1, 0xFF000000u);
        const int end = (std::min)(box.right, static_cast<int>(view.cx + half) + 1);
        for (int x = (std::max)(box.left, static_cast<int>(view.cx - half)); x < end; ++x) {
            if (blackHalf > 1.0f && x == black0) x = black1;
            if (x >= end) break;
            const float dx = x - view.cx, r = sqrtf(dx * dx + dy * dy);
            if (r >= outer) continue;
            const float dark = std::clamp(view.radius + 1.0f - r, 0.0f, 1.0f);
            if (dark > 0.0f) BlendPremul(row[x], PremulARGB(static_cast<uint8_t>(dark * 255.0f), 0, 0, 0));
            const float d = (r - ringAt) / ringWidth;
            const float light = expf(-d * d) * (0.8f - 0.2f * dx / (std::max)(r, 1.0f));
            if (light > 0.01f) BlendPremul(row[x], PremulARGB(static_cast<uint8_t>(light * 255.0f), static_cast<uint8_t>(ringColor_ >> 16), static_cast<uint8_t>(ringColor_ >> 8), static_cast<uint8_t>(ringColor_)));
        }
    }
}

void BlackHoleLens::DrawDisk(const Frame& f, const BlackHoleView& view, float strength, float time, bool onKept) {
    int turn[RINGS]; // the inner rings turn faster
    for (int r = 0; r < RINGS; ++r) {
        const float at = DISK_INNER + (DISK_OUTER - DISK_INNER) * r / RINGS;
        turn[r] = static_cast<int>(fmodf(time * 0.55f * powf(at / DISK_INNER, -1.5f), 1.0f) * ANGLES);
    }
    const int level = static_cast<int>(strength * 256.0f);
    for (const DiskSample& d : disk_) {
        int light = 0;
        for (int k = 0; k < 2; ++k) {
            if (d.weight[k] != 0) light += d.weight[k] * streaks_[d.ring[k] * ANGLES + ((d.angle[k] + ANGLES - turn[d.ring[k]]) & (ANGLES - 1))];
        }
        diskPx_[d.at] = heat_[(std::min)(255, ((light >> 7) * level) >> 8)];
    }

    // Scale it up with smooth steps between the small pixels.
    const float scale = DISK_UNIT / view.radius;
    const IRect box = view.DiskBox();
    const int du = static_cast<int>(scale * 65536.0f);
    for (int y = box.top; y < box.bottom; ++y) {
        const int v = static_cast<int>(((y - view.cy) * scale + DISK_H / 2 - 0.5f) * 256.0f);
        const int row = v >> 8;
        if (row < 0 || row + 1 >= DISK_H) continue;
        const int first = (std::min)(glowFrom_[row], glowFrom_[row + 1]), last = (std::max)(glowTo_[row], glowTo_[row + 1]);
        if (first > last) continue;
        const int x0 = (std::max)(box.left, static_cast<int>(view.cx + (first - 1 - DISK_W / 2) / scale));
        const int x1 = (std::min)(box.right, static_cast<int>(view.cx + (last + 2 - DISK_W / 2) / scale) + 1);
        const uint32_t* a = diskPx_.data() + static_cast<size_t>(row) * DISK_W;
        const uint32_t* b = a + DISK_W;
        const int fv = v & 255;
        uint32_t* dst = f.Row(y);
        const uint32_t* under = onKept ? kept_.data() + static_cast<size_t>(y - box.top) * (box.right - box.left) - box.left : dst;
        int u = static_cast<int>(((x0 - view.cx) * scale + DISK_W / 2 - 0.5f) * 65536.0f);
#if DS_HAVE_SSE2
        const __m128i zero = _mm_setzero_si128();
        const __m128i weightA = _mm_set1_epi16(static_cast<short>(256 - fv)), weightB = _mm_set1_epi16(static_cast<short>(fv));
        alignas(16) uint16_t mixed[(DISK_W + 1) * 4];
        for (int i = (std::max)(0, first - 2) & ~1; i < (std::min)(DISK_W, last + 3); i += 2) {
            const __m128i pa = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(a + i)), zero);
            const __m128i pb = _mm_unpacklo_epi8(_mm_loadl_epi64(reinterpret_cast<const __m128i*>(b + i)), zero);
            _mm_store_si128(reinterpret_cast<__m128i*>(mixed + i * 4),
                _mm_srli_epi16(_mm_add_epi16(_mm_mullo_epi16(pa, weightA), _mm_mullo_epi16(pb, weightB)), 8));
        }
#endif
        for (int x = x0; x < x1; ++x, u += du) {
            const int col = u >> 16;
            if (col < 0 || col + 1 >= DISK_W || (a[col] | a[col + 1] | b[col] | b[col + 1]) == 0) {
                dst[x] = under[x];
                continue;
            }
            const int fu = (u >> 8) & 255;
#if DS_HAVE_SSE2
            const __m128i pair = _mm_loadu_si128(reinterpret_cast<const __m128i*>(mixed + col * 4));
            const __m128i sides = _mm_mullo_epi16(pair, _mm_unpacklo_epi64(_mm_set1_epi16(static_cast<short>(256 - fu)), _mm_set1_epi16(static_cast<short>(fu))));
            const __m128i sum = _mm_srli_epi16(_mm_add_epi16(sides, _mm_srli_si128(sides, 8)), 8);
            // BlendPremul for the four channels at once
            const __m128i inv = _mm_sub_epi16(_mm_set1_epi16(255), _mm_shufflelo_epi16(sum, 0xFF));
            const __m128i dimmed = _mm_add_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(_mm_cvtsi32_si128(static_cast<int>(under[x])), zero), inv), _mm_set1_epi16(127));
            const __m128i out = _mm_add_epi16(sum, _mm_srli_epi16(_mm_add_epi16(_mm_add_epi16(dimmed, _mm_set1_epi16(1)), _mm_srli_epi16(dimmed, 8)), 8));
            dst[x] = static_cast<uint32_t>(_mm_cvtsi128_si32(_mm_packus_epi16(out, out)));
#else
            uint32_t c = 0;
            for (int shift = 0; shift < 32; shift += 8) {
                auto channel = [&](uint32_t p) { return (p >> shift) & 0xFF; };
                const uint32_t left = (channel(a[col]) * (256 - fv) + channel(b[col]) * fv) >> 8;
                const uint32_t right = (channel(a[col + 1]) * (256 - fv) + channel(b[col + 1]) * fv) >> 8;
                c |= ((left * (256 - fu) + right * fu) >> 8) << shift;
            }
            dst[x] = under[x];
            BlendPremul(dst[x], c);
#endif
        }
    }
}

void BlackHoleLens::DrawHole(const Frame& f, const BlackHoleView& v, float strength, float time, bool keep) {
    if (v.radius < 1.0f) return;
    DrawDisc(f, v);
    if (keep) {
        const IRect box = v.DiskBox();
        const size_t w = static_cast<size_t>(box.right - box.left);
        kept_.resize(w * (box.bottom - box.top));
        for (int y = box.top; y < box.bottom; ++y) {
            std::memcpy(kept_.data() + (y - box.top) * w, f.Row(y) + box.left, w * sizeof(uint32_t));
        }
    }
    DrawDisk(f, v, strength, time, false);
}

void BlackHoleLens::TurnDisk(const Frame& f, const BlackHoleView& v, float strength, float time) {
    DrawDisk(f, v, strength, time, true);
}

void BlackHoleLens::AddGlow(const Frame& f, const BlackHoleView& view, float radius, float width, float strength) {
    if (strength <= 0.0f || width <= 0.0f) return;
    const bool ring = radius > 0.0f;
    const float reach = radius + width, inner = radius - width;
    // Looked up by the squared distance, which saves a square root per pixel
    constexpr int STEPS = 2048;
    uint32_t glow[STEPS + 1];
    for (int i = 0; i <= STEPS; ++i) {
        const float r = reach * sqrtf((i + 0.5f) / STEPS);
        const float d = (std::max)(0.0f, 1.0f - fabsf(r - radius) / width);
        glow[i] = PremulARGB(static_cast<uint8_t>((std::min)(1.0f, strength * d * d) * 255.0f), 255, 238, 214);
    }
    const float scale = STEPS / (reach * reach);
    const IRect box = view.BoxAround(reach);
    for (int y = box.top; y < box.bottom; ++y) {
        const float dy = y - view.cy;
        if (reach * reach <= dy * dy) continue;
        const float half = sqrtf(reach * reach - dy * dy);
        const float gap = ring && inner > 0.0f && inner * inner > dy * dy ? sqrtf(inner * inner - dy * dy) : 0.0f;
        uint32_t* row = f.Row(y);
        const int x0 = (std::max)(box.left, static_cast<int>(view.cx - half)), x1 = (std::min)(box.right, static_cast<int>(view.cx + half) + 1);
        const int gap0 = std::clamp(static_cast<int>(view.cx - gap) + 1, x0, x1), gap1 = std::clamp(static_cast<int>(view.cx + gap), gap0, x1);
        auto add = [&](int from, int to) {
            for (int x = from; x < to; ++x) {
                const float dx = x - view.cx;
                row[x] = AddLight(row[x], glow[(std::min)(STEPS, static_cast<int>((dx * dx + dy * dy) * scale))]);
            }
        };
        add(x0, gap0);
        add(gap1, x1);
    }
}

#include "core/Sprites.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

namespace subtle {

namespace {

struct Pixel {
    std::uint8_t r, g, b, a;
};

class Canvas {
public:
    explicit Canvas(std::vector<std::uint8_t>& data) : data(data) {}

    void set(int cell, int x, int y, Pixel p) {
        if (x < 0 || y < 0 || x >= kCell || y >= kCell) return;
        auto const i = (static_cast<std::size_t>(y) * kAtlasWidth + static_cast<std::size_t>(cell * kCell + x)) * 4;
        data[i]      = p.r;
        data[i + 1]  = p.g;
        data[i + 2]  = p.b;
        data[i + 3]  = p.a;
    }

private:
    std::vector<std::uint8_t>& data;
};

// Snap alpha to a few steps so soft shapes still read as pixel art.
std::uint8_t stepAlpha(float a) {
    a = std::clamp(a, 0.0f, 1.0f);
    float const steps = 4.0f;
    float const q     = std::round(a * steps) / steps;
    return static_cast<std::uint8_t>(std::lround(q * 255.0f));
}

void radial(Canvas& c, int cell, float core, float radius, float power) {
    for (int y = 0; y < kCell; ++y)
        for (int x = 0; x < kCell; ++x) {
            float const dx = x + 0.5f - kCell * 0.5f, dy = y + 0.5f - kCell * 0.5f;
            float const d  = std::sqrt(dx * dx + dy * dy);
            float       a  = d <= core ? 1.0f : std::pow(std::max(0.0f, 1.0f - (d - core) / (radius - core)), power);
            auto const  al = stepAlpha(a);
            if (al) c.set(cell, x, y, {255, 255, 255, al});
        }
}

void blobs(Canvas& c, int cell, std::initializer_list<std::array<float, 3>> circles, float edge, Pixel inner,
           Pixel rim) {
    for (int y = 0; y < kCell; ++y)
        for (int x = 0; x < kCell; ++x) {
            float best = -1e9f;
            for (auto const& circle : circles) {
                float const dx = x + 0.5f - circle[0], dy = y + 0.5f - circle[1];
                best           = std::max(best, circle[2] - std::sqrt(dx * dx + dy * dy));
            }
            if (best <= 0.0f) continue;
            float const a = std::min(1.0f, best / edge);
            Pixel       p = best < 1.2f ? rim : inner;
            p.a           = static_cast<std::uint8_t>(p.a * (stepAlpha(a) / 255.0f));
            if (p.a) c.set(cell, x, y, p);
        }
}

void pattern(Canvas& c, int cell, std::array<std::string_view, kCell> const& rows,
             std::initializer_list<std::pair<char, Pixel>> palette) {
    for (int y = 0; y < kCell; ++y)
        for (int x = 0; x < kCell && x < static_cast<int>(rows[y].size()); ++x) {
            for (auto const& [key, p] : palette)
                if (rows[y][x] == key) c.set(cell, x, y, p);
        }
}

} // namespace

std::vector<std::uint8_t> buildAtlas() {
    std::vector<std::uint8_t> data(static_cast<std::size_t>(kAtlasWidth) * kAtlasHeight * 4, 0);
    Canvas                    c(data);

    // Glow: bright core with a soft halo (fireflies, sparks).
    radial(c, static_cast<int>(Sprite::Glow), 1.5f, 8.0f, 1.6f);
    // Ember: small hot dot with a short falloff.
    radial(c, static_cast<int>(Sprite::Ember), 2.2f, 5.5f, 1.0f);
    // Steam: lumpy cloud, slightly darker underside.
    {
        // Metaball cloud: smooth where the puffs merge.
        constexpr std::array<std::array<float, 3>, 3> puffs{{{5.5f, 9.5f, 3.6f}, {10.5f, 9.0f, 3.4f}, {8.0f, 5.8f, 3.4f}}};
        for (int y = 0; y < kCell; ++y)
            for (int x = 0; x < kCell; ++x) {
                float field = 0.0f;
                for (auto const& puff : puffs) {
                    float const dx = x + 0.5f - puff[0], dy = y + 0.5f - puff[1];
                    field += puff[2] * puff[2] / (dx * dx + dy * dy + 0.5f);
                }
                auto const a = stepAlpha((field - 0.6f) / 1.6f);
                if (a) c.set(static_cast<int>(Sprite::Steam), x, y, {255, 255, 255, static_cast<std::uint8_t>(a * 0.85f)});
            }
    }
    // Splat: flat puddle with a couple of droplets.
    blobs(c, static_cast<int>(Sprite::Splat),
          {{{8.0f, 8.0f, 5.2f}}, {{5.0f, 9.5f, 3.4f}}, {{11.0f, 6.5f, 3.0f}}, {{13.5f, 12.5f, 1.3f}}, {{2.5f, 3.5f, 1.2f}}},
          1.6f, {255, 255, 255, 215}, {205, 205, 205, 235});

    pattern(
        c,
        static_cast<int>(Sprite::Feather),
        {
            "................",
            "...........LWW..",
            ".........LWWWWW.",
            "........LWWWWSL.",
            ".......LWWWWSWL.",
            "......LWWWWSWW..",
            ".....LWWWWSWWL..",
            "....LWWWWSWWL...",
            "....LWWWSWWL....",
            "...LWWWSWWL.....",
            "...LWWSWWL......",
            "...LWSWWL.......",
            "....SLL.........",
            "...S............",
            "..S.............",
            "................",
        },
        {{'W', {250, 248, 242, 255}}, {'L', {222, 216, 204, 255}}, {'S', {150, 136, 116, 255}}}
    );

    pattern(
        c,
        static_cast<int>(Sprite::Snore),
        {
            "................",
            ".KKKKKKKKKKKKK..",
            ".KWWWWWWWWWWWK..",
            ".KWWWWWWWWWWWK..",
            ".KKKKKKKKWWWKK..",
            "........KWWWK...",
            ".......KWWWK....",
            "......KWWWK.....",
            ".....KWWWK......",
            "....KWWWK.......",
            "...KWWWK........",
            "..KKWWWKKKKKKK..",
            ".KWWWWWWWWWWWK..",
            ".KWWWWWWWWWWWK..",
            ".KKKKKKKKKKKKK..",
            "................",
        },
        {{'W', {255, 255, 255, 255}}, {'K', {34, 38, 50, 230}}}
    );
    return data;
}

UvRect uvOf(Sprite sprite) {
    float const cell  = static_cast<float>(static_cast<int>(sprite));
    float const halfU = 0.5f / kAtlasWidth, halfV = 0.5f / kAtlasHeight;
    float const u0    = cell * kCell / static_cast<float>(kAtlasWidth);
    float const u1    = (cell + 1.0f) * kCell / static_cast<float>(kAtlasWidth);
    return {u0 + halfU, 0.0f + halfV, u1 - halfU, 1.0f - halfV};
}

} // namespace subtle

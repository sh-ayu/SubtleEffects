#pragma once

// Original pixel-art sprites for SubtleEffects, generated in code so the mod ships
// no image files. Sprites are mostly white so the vertex colour can tint them.

#include <cstdint>
#include <vector>

namespace subtle {

enum class Sprite : std::uint8_t {
    Glow,
    Ember,
    Steam,
    Feather,
    Snore,
    Splat,
};
inline constexpr int kSpriteCount = 6;
inline constexpr int kCell        = 16;  // pixels per sprite
inline constexpr int kAtlasWidth  = 128; // 8 cells, power of two
inline constexpr int kAtlasHeight = 16;

struct UvRect {
    float u0, v0, u1, v1;
};

// RGBA8, row-major, kAtlasWidth x kAtlasHeight.
std::vector<std::uint8_t> buildAtlas();

// Texture coordinates of a sprite, inset half a texel to avoid bleeding.
UvRect uvOf(Sprite sprite);

} // namespace subtle

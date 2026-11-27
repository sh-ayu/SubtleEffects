#pragma once

// Game-agnostic particle model for SubtleEffects. Nothing in this header touches
// Minecraft types, so the simulation, the emitters and the block classifier can be
// unit tested without the game.

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace subtle {

struct Vec {
    float x = 0.0f, y = 0.0f, z = 0.0f;

    constexpr Vec operator+(Vec const& o) const { return {x + o.x, y + o.y, z + o.z}; }
    constexpr Vec operator-(Vec const& o) const { return {x - o.x, y - o.y, z - o.z}; }
    constexpr Vec operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec&          operator+=(Vec const& o) {
        x += o.x;
        y += o.y;
        z += o.z;
        return *this;
    }
};

// Small, fast, deterministic generator (xorshift32). Seeded explicitly in tests.
class Rng {
public:
    explicit Rng(std::uint32_t seed = 0x9e3779b9u) : state(seed ? seed : 0x9e3779b9u) {}

    std::uint32_t next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return state;
    }
    float unit() { return static_cast<float>(next() >> 8) * (1.0f / 16777216.0f); } // [0, 1)
    float range(float lo, float hi) { return lo + (hi - lo) * unit(); }
    bool  chance(float p) { return unit() < p; }

private:
    std::uint32_t state;
};

enum class Kind : std::uint8_t {
    Firefly,
    Ember,
    SoulEmber,
    Steam,
    Feather,
    Snore,
    SlimeSplat,
    Spark,
};
inline constexpr std::size_t kKindCount = 8;

// Glowing kinds are drawn with an additive-looking material, the rest with an
// alpha-blended one.
constexpr bool glows(Kind kind) {
    return kind == Kind::Firefly || kind == Kind::Ember || kind == Kind::SoulEmber || kind == Kind::Spark;
}

struct Particle {
    Kind          kind;
    Vec           pos;
    Vec           vel;
    float         age  = 0.0f;
    float         life = 1.0f;
    float         size = 0.05f;
    float         seed = 0.0f; // per-particle phase in [0, 1)
    std::uint32_t rgb  = 0xffffff;
};

class ParticleSystem {
public:
    explicit ParticleSystem(std::size_t capacity = 600, std::uint32_t seed = 0x51ab1e);

    // Returns false when the system is full; the particle is dropped.
    bool add(Particle const& particle);
    void update(float dt);
    void clear();
    void setCapacity(std::size_t capacity);

    [[nodiscard]] std::vector<Particle> const& particles() const { return items; }
    [[nodiscard]] std::size_t                  size() const { return items.size(); }
    [[nodiscard]] std::size_t                  capacity() const { return limit; }
    [[nodiscard]] std::size_t                  count(Kind kind) const { return perKind[static_cast<std::size_t>(kind)]; }

private:
    std::vector<Particle>              items;
    std::size_t                        limit;
    std::size_t                        perKind[kKindCount]{};
    Rng                                rng;
};

// Current opacity of a particle in [0, 1], including fades and blinking.
float alphaOf(Particle const& p);
// Current drawn size, for kinds that grow over their life.
float sizeOf(Particle const& p);
// Colour shift over life (embers cool down, sparks redden).
std::uint32_t colorOf(Particle const& p);

// Emitters. Each appends freshly spawned particles to `out`.
Particle makeFirefly(Vec at, Rng& rng);
void     emitEmbers(Vec at, bool soul, int count, Rng& rng, std::vector<Particle>& out);
void     emitSteam(Vec at, int count, Rng& rng, std::vector<Particle>& out);
void     emitFeathers(Vec center, float spread, int count, Rng& rng, std::vector<Particle>& out);
Particle makeSnore(Vec head, Rng& rng);
Particle makeSlimeSplat(Vec feet, float width, Rng& rng);
void     emitSparks(Vec at, int count, Rng& rng, std::vector<Particle>& out);

// World helpers.
enum class BlockCategory : std::uint8_t {
    None,
    Campfire,
    SoulCampfire,
    Fire,
    SoulFire,
    Lava,
    Water,
    FireflyPlant,
};
BlockCategory classifyBlock(std::string_view name);

// Bedrock time of day: 0 is sunrise, 6000 noon, 12000 sunset, 18000 midnight.
// Returns how "night" it is in [0, 1], ramping in at dusk and out before dawn.
float nightFactor(std::int64_t worldTime);

// Remembers when a key last fired. `ready` returns true and arms the key when at
// least `interval` ticks have passed.
class Cooldowns {
public:
    bool ready(std::uint64_t key, std::int64_t now, std::int64_t interval);
    void prune(std::int64_t now, std::int64_t maxAge);
    [[nodiscard]] std::size_t size() const { return last.size(); }

private:
    std::unordered_map<std::uint64_t, std::int64_t> last;
};

// Stable key for a block position, used to de-duplicate events.
std::uint64_t blockKey(int x, int y, int z);

} // namespace subtle

#include "core/Particles.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace subtle {

namespace {

constexpr float kTau = 6.28318530718f;

float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

// Linear fade in over `in` seconds and out over the last `out` seconds.
float envelope(Particle const& p, float in, float out) {
    float a = 1.0f;
    if (in > 0.0f) a = std::min(a, p.age / in);
    if (out > 0.0f) a = std::min(a, (p.life - p.age) / out);
    return clamp01(a);
}

std::uint32_t lerpColor(std::uint32_t from, std::uint32_t to, float t) {
    t = clamp01(t);
    auto channel = [&](int shift) {
        float const a = static_cast<float>((from >> shift) & 255u);
        float const b = static_cast<float>((to >> shift) & 255u);
        return static_cast<std::uint32_t>(std::lround(a + (b - a) * t)) << shift;
    };
    return channel(16) | channel(8) | channel(0);
}

void applyDrag(Vec& vel, float perSecond, float dt) {
    float const keep = std::exp(-perSecond * dt);
    vel              = vel * keep;
}

} // namespace

ParticleSystem::ParticleSystem(std::size_t capacity, std::uint32_t seed) : limit(capacity), rng(seed) {
    items.reserve(capacity);
}

bool ParticleSystem::add(Particle const& particle) {
    if (items.size() >= limit) return false;
    items.push_back(particle);
    ++perKind[static_cast<std::size_t>(particle.kind)];
    return true;
}

void ParticleSystem::clear() {
    items.clear();
    for (auto& n : perKind) n = 0;
}

void ParticleSystem::setCapacity(std::size_t capacity) {
    limit = capacity;
    if (items.size() > limit) {
        // Drop the oldest particles first.
        std::stable_sort(items.begin(), items.end(), [](Particle const& a, Particle const& b) {
            return a.life - a.age > b.life - b.age;
        });
        items.resize(limit);
        for (auto& n : perKind) n = 0;
        for (auto const& p : items) ++perKind[static_cast<std::size_t>(p.kind)];
    }
}

void ParticleSystem::update(float dt) {
    // A paused game or a long frame should not teleport particles.
    dt = std::clamp(dt, 0.0f, 0.1f);
    if (dt <= 0.0f) return;

    for (auto& p : items) {
        p.age += dt;
        switch (p.kind) {
        case Kind::Firefly: {
            // Lazy wandering: nudge the velocity a little each frame, keep it slow.
            Vec const nudge{rng.range(-1.0f, 1.0f), rng.range(-0.6f, 0.6f), rng.range(-1.0f, 1.0f)};
            p.vel += nudge * (0.9f * dt);
            float const speed = std::sqrt(p.vel.x * p.vel.x + p.vel.y * p.vel.y + p.vel.z * p.vel.z);
            constexpr float maxSpeed = 0.35f;
            if (speed > maxSpeed) p.vel = p.vel * (maxSpeed / speed);
            p.pos += p.vel * dt;
            break;
        }
        case Kind::Ember:
        case Kind::SoulEmber:
            p.vel.y += 0.25f * dt; // hot air keeps lifting them
            p.vel.x += std::sin((p.age * 3.1f + p.seed) * kTau) * 0.25f * dt;
            p.vel.z += std::cos((p.age * 2.7f + p.seed) * kTau) * 0.25f * dt;
            applyDrag(p.vel, 0.8f, dt);
            p.pos += p.vel * dt;
            break;
        case Kind::Steam:
            p.vel.y += 0.15f * dt;
            applyDrag(p.vel, 1.2f, dt);
            p.pos += p.vel * dt;
            break;
        case Kind::Feather: {
            p.vel.y -= 4.0f * dt;
            applyDrag(p.vel, 3.5f, dt);
            if (p.vel.y < -0.35f) p.vel.y = -0.35f; // flutter down slowly
            float const sway = std::sin((p.age * 0.9f + p.seed) * kTau) * 0.45f;
            p.pos += p.vel * dt;
            p.pos.x += sway * dt;
            p.pos.z += std::cos((p.age * 0.7f + p.seed) * kTau) * 0.3f * dt;
            break;
        }
        case Kind::Snore:
            p.pos.y += 0.32f * dt;
            p.pos.x += std::sin((p.age * 0.6f + p.seed) * kTau) * 0.12f * dt;
            break;
        case Kind::SlimeSplat:
            break; // stays on the ground
        case Kind::Spark:
            p.vel.y -= 11.0f * dt;
            applyDrag(p.vel, 1.5f, dt);
            p.pos += p.vel * dt;
            break;
        }
    }

    // Count before removing: remove_if leaves the tail in an unspecified state.
    for (auto const& p : items) {
        if (p.age >= p.life) --perKind[static_cast<std::size_t>(p.kind)];
    }
    std::erase_if(items, [](Particle const& p) { return p.age >= p.life; });
}

float alphaOf(Particle const& p) {
    switch (p.kind) {
    case Kind::Firefly: {
        float const blink = 0.5f + 0.5f * std::sin((p.age * 0.55f + p.seed) * kTau);
        return envelope(p, 0.8f, 1.2f) * (0.15f + 0.85f * blink * blink);
    }
    case Kind::Ember:
    case Kind::SoulEmber: {
        float const flicker = 0.75f + 0.25f * std::sin((p.age * 9.0f + p.seed) * kTau);
        return envelope(p, 0.05f, 0.5f) * flicker;
    }
    case Kind::Steam:
        return envelope(p, 0.25f, p.life * 0.7f) * 0.38f;
    case Kind::Feather:
        return envelope(p, 0.0f, 0.6f) * 0.95f;
    case Kind::Snore:
        return envelope(p, 0.3f, 0.7f) * 0.9f;
    case Kind::SlimeSplat:
        return envelope(p, 0.1f, 2.0f) * 0.6f;
    case Kind::Spark:
        return envelope(p, 0.0f, 0.15f);
    }
    return 1.0f;
}

float sizeOf(Particle const& p) {
    float const t = p.life > 0.0f ? clamp01(p.age / p.life) : 1.0f;
    switch (p.kind) {
    case Kind::Steam:
        return p.size * (0.6f + 1.8f * t);
    case Kind::Snore:
        return p.size * (0.7f + 0.8f * t);
    case Kind::Ember:
    case Kind::SoulEmber:
        return p.size * (1.0f - 0.5f * t);
    case Kind::SlimeSplat:
        return p.size * (0.85f + 0.15f * std::min(1.0f, p.age * 6.0f));
    default:
        return p.size;
    }
}

std::uint32_t colorOf(Particle const& p) {
    float const t = p.life > 0.0f ? clamp01(p.age / p.life) : 1.0f;
    switch (p.kind) {
    case Kind::Ember:
        return lerpColor(p.rgb, 0xb8321a, t);
    case Kind::SoulEmber:
        return lerpColor(p.rgb, 0x2a7f9e, t);
    case Kind::Spark:
        return lerpColor(p.rgb, 0xff6a1a, t * 1.3f);
    default:
        return p.rgb;
    }
}

Particle makeFirefly(Vec at, Rng& rng) {
    Particle p{Kind::Firefly, at, {rng.range(-0.1f, 0.1f), rng.range(-0.05f, 0.08f), rng.range(-0.1f, 0.1f)}};
    p.life = rng.range(5.0f, 9.0f);
    p.size = rng.range(0.045f, 0.06f);
    p.seed = rng.unit();
    p.rgb  = rng.chance(0.25f) ? 0xe6ff7a : 0xc4ff4d;
    return p;
}

void emitEmbers(Vec at, bool soul, int count, Rng& rng, std::vector<Particle>& out) {
    for (int i = 0; i < count; ++i) {
        Particle p{soul ? Kind::SoulEmber : Kind::Ember};
        p.pos  = at + Vec{rng.range(-0.25f, 0.25f), rng.range(0.0f, 0.15f), rng.range(-0.25f, 0.25f)};
        p.vel  = {rng.range(-0.15f, 0.15f), rng.range(0.45f, 1.0f), rng.range(-0.15f, 0.15f)};
        p.life = rng.range(0.9f, 1.8f);
        p.size = rng.range(0.028f, 0.042f);
        p.seed = rng.unit();
        p.rgb  = soul ? (rng.chance(0.5f) ? 0x7ff3ff : 0x5ad8f0) : (rng.chance(0.5f) ? 0xffb347 : 0xff8a2a);
        out.push_back(p);
    }
}

void emitSteam(Vec at, int count, Rng& rng, std::vector<Particle>& out) {
    for (int i = 0; i < count; ++i) {
        Particle p{Kind::Steam};
        p.pos  = at + Vec{rng.range(-0.3f, 0.3f), rng.range(0.0f, 0.1f), rng.range(-0.3f, 0.3f)};
        p.vel  = {rng.range(-0.08f, 0.08f), rng.range(0.45f, 0.8f), rng.range(-0.08f, 0.08f)};
        p.life = rng.range(1.4f, 2.4f);
        p.size = rng.range(0.14f, 0.22f);
        p.seed = rng.unit();
        p.rgb  = 0xe9eef2;
        out.push_back(p);
    }
}

void emitFeathers(Vec center, float spread, int count, Rng& rng, std::vector<Particle>& out) {
    for (int i = 0; i < count; ++i) {
        float const angle = rng.range(0.0f, kTau);
        float const speed = rng.range(0.8f, 1.8f);
        Particle    p{Kind::Feather};
        p.pos  = center + Vec{rng.range(-spread, spread), rng.range(-0.1f, 0.15f), rng.range(-spread, spread)};
        p.vel  = {std::cos(angle) * speed, rng.range(0.8f, 1.8f), std::sin(angle) * speed};
        p.life = rng.range(2.0f, 3.4f);
        p.size = rng.range(0.07f, 0.1f);
        p.seed = rng.unit();
        p.rgb  = rng.chance(0.3f) ? 0xe8e1d2 : 0xf7f5ee;
        out.push_back(p);
    }
}

Particle makeSnore(Vec head, Rng& rng) {
    Particle p{Kind::Snore, head + Vec{rng.range(0.1f, 0.25f), 0.25f, rng.range(-0.1f, 0.1f)}};
    p.life = rng.range(1.8f, 2.4f);
    p.size = 0.11f;
    p.seed = rng.unit();
    p.rgb  = 0xffffff;
    return p;
}

Particle makeSlimeSplat(Vec feet, float width, Rng& rng) {
    Particle p{Kind::SlimeSplat, feet + Vec{rng.range(-0.08f, 0.08f), 0.015f, rng.range(-0.08f, 0.08f)}};
    p.life = rng.range(4.5f, 6.0f);
    p.size = std::clamp(width, 0.2f, 2.6f) * rng.range(0.42f, 0.55f); // half extent
    p.seed = rng.unit();
    p.rgb  = rng.chance(0.5f) ? 0x76c95a : 0x8fd96b;
    return p;
}

void emitSparks(Vec at, int count, Rng& rng, std::vector<Particle>& out) {
    for (int i = 0; i < count; ++i) {
        float const angle = rng.range(0.0f, kTau);
        float const speed = rng.range(1.8f, 3.8f);
        Particle    p{Kind::Spark};
        p.pos  = at + Vec{rng.range(-0.2f, 0.2f), 0.0f, rng.range(-0.2f, 0.2f)};
        p.vel  = {std::cos(angle) * speed, rng.range(1.5f, 3.5f), std::sin(angle) * speed};
        p.life = rng.range(0.3f, 0.65f);
        p.size = rng.range(0.02f, 0.03f);
        p.seed = rng.unit();
        p.rgb  = rng.chance(0.5f) ? 0xfff1a8 : 0xffd36b;
        out.push_back(p);
    }
}

BlockCategory classifyBlock(std::string_view name) {
    if (name.starts_with("minecraft:")) name.remove_prefix(10);
    else return BlockCategory::None; // add-on blocks are left alone

    if (name == "campfire") return BlockCategory::Campfire;
    if (name == "soul_campfire") return BlockCategory::SoulCampfire;
    if (name == "fire") return BlockCategory::Fire;
    if (name == "soul_fire") return BlockCategory::SoulFire;
    if (name == "lava" || name == "flowing_lava") return BlockCategory::Lava;
    if (name == "water" || name == "flowing_water") return BlockCategory::Water;

    static constexpr std::array<std::string_view, 27> plants{
        "short_grass", "tallgrass", "tall_grass", "fern", "large_fern", "bush", "firefly_bush",
        "dandelion", "poppy", "blue_orchid", "allium", "azure_bluet", "red_tulip", "orange_tulip",
        "white_tulip", "pink_tulip", "oxeye_daisy", "cornflower", "lily_of_the_valley", "sunflower",
        "lilac", "rose_bush", "peony", "red_flower", "yellow_flower", "double_plant", "short_dry_grass",
    };
    for (auto plant : plants) {
        if (name == plant) return BlockCategory::FireflyPlant;
    }
    return BlockCategory::None;
}

float nightFactor(std::int64_t worldTime) {
    auto const t = static_cast<float>(((worldTime % 24000) + 24000) % 24000);
    // Fade in 12500..13500, full night until 22300, fade out until 23300.
    if (t < 12500.0f || t >= 23300.0f) return 0.0f;
    if (t < 13500.0f) return (t - 12500.0f) / 1000.0f;
    if (t < 22300.0f) return 1.0f;
    return (23300.0f - t) / 1000.0f;
}

bool Cooldowns::ready(std::uint64_t key, std::int64_t now, std::int64_t interval) {
    auto [it, inserted] = last.try_emplace(key, now);
    if (inserted) return true;
    if (now - it->second < interval) return false;
    it->second = now;
    return true;
}

void Cooldowns::prune(std::int64_t now, std::int64_t maxAge) {
    for (auto it = last.begin(); it != last.end();) {
        if (now - it->second > maxAge) it = last.erase(it);
        else ++it;
    }
}

std::uint64_t blockKey(int x, int y, int z) {
    auto const ux = static_cast<std::uint64_t>(static_cast<std::uint32_t>(x) & 0x3ffffffu);
    auto const uz = static_cast<std::uint64_t>(static_cast<std::uint32_t>(z) & 0x3ffffffu);
    auto const uy = static_cast<std::uint64_t>(static_cast<std::uint32_t>(y) & 0xfffu);
    return (ux << 38) | (uz << 12) | uy;
}

} // namespace subtle

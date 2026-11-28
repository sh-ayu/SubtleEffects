#include "core/Particles.h"
#include "core/Sprites.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <vector>

using namespace subtle;

namespace {

int failures = 0;
int checks   = 0;

void check(bool ok, char const* what) {
    ++checks;
    if (!ok) {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}

bool finite(Vec v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

void testClassifier() {
    check(classifyBlock("minecraft:campfire") == BlockCategory::Campfire, "campfire");
    check(classifyBlock("minecraft:soul_campfire") == BlockCategory::SoulCampfire, "soul campfire");
    check(classifyBlock("minecraft:fire") == BlockCategory::Fire, "fire");
    check(classifyBlock("minecraft:soul_fire") == BlockCategory::SoulFire, "soul fire");
    check(classifyBlock("minecraft:flowing_lava") == BlockCategory::Lava, "flowing lava");
    check(classifyBlock("minecraft:water") == BlockCategory::Water, "water");
    check(classifyBlock("minecraft:short_grass") == BlockCategory::FireflyPlant, "short grass");
    check(classifyBlock("minecraft:cornflower") == BlockCategory::FireflyPlant, "cornflower");
    check(classifyBlock("minecraft:grass_block") == BlockCategory::None, "grass block is not a plant");
    check(classifyBlock("minecraft:seagrass") == BlockCategory::None, "seagrass is not a plant");
    check(classifyBlock("minecraft:stone") == BlockCategory::None, "stone");
    check(classifyBlock("custom:campfire") == BlockCategory::None, "add-on namespace ignored");
    check(classifyBlock("") == BlockCategory::None, "empty name");
}

void testNight() {
    check(nightFactor(6000) == 0.0f, "noon is day");
    check(nightFactor(18000) == 1.0f, "midnight is night");
    check(nightFactor(12000) == 0.0f, "sunset start is day");
    check(nightFactor(13000) > 0.4f && nightFactor(13000) < 0.6f, "dusk ramps");
    check(nightFactor(23000) > 0.0f && nightFactor(23000) < 0.5f, "dawn ramps out");
    check(nightFactor(24000 * 5 + 18000) == 1.0f, "multi-day time wraps");
    check(nightFactor(-6000) == 1.0f, "negative time wraps to midnight");
}

void testCapacityAndCounts() {
    ParticleSystem system(10);
    Rng            rng(7);
    for (int i = 0; i < 20; ++i) system.add(makeFirefly({0, 64, 0}, rng));
    check(system.size() == 10, "capacity respected");
    check(system.count(Kind::Firefly) == 10, "per-kind count tracks adds");
    system.setCapacity(4);
    check(system.size() == 4 && system.count(Kind::Firefly) == 4, "shrinking capacity drops particles");
    system.clear();
    check(system.size() == 0 && system.count(Kind::Firefly) == 0, "clear resets counts");
}

void testLifetimes() {
    ParticleSystem        system(1000);
    Rng                   rng(42);
    std::vector<Particle> batch;
    emitEmbers({0, 0, 0}, false, 20, rng, batch);
    emitEmbers({0, 0, 0}, true, 20, rng, batch);
    emitSteam({0, 0, 0}, 10, rng, batch);
    emitFeathers({0, 0, 0}, 0.2f, 10, rng, batch);
    emitSparks({0, 0, 0}, 20, rng, batch);
    batch.push_back(makeSnore({0, 1, 0}, rng));
    batch.push_back(makeSlimeSplat({0, 0, 0}, 1.0f, rng));
    batch.push_back(makeFirefly({0, 0, 0}, rng));
    for (auto const& p : batch) system.add(p);
    check(system.size() == batch.size(), "all emitted particles fit");

    bool allFinite = true, alphaInRange = true, sizePositive = true;
    for (int frame = 0; frame < 600 && system.size() > 0; ++frame) {
        system.update(1.0f / 60.0f);
        for (auto const& p : system.particles()) {
            allFinite    = allFinite && finite(p.pos) && finite(p.vel);
            float const a = alphaOf(p);
            alphaInRange = alphaInRange && a >= 0.0f && a <= 1.0f;
            sizePositive = sizePositive && sizeOf(p) > 0.0f;
        }
    }
    check(allFinite, "positions stay finite");
    check(alphaInRange, "alpha stays in [0, 1]");
    check(sizePositive, "sizes stay positive");
    check(system.size() == 0, "every particle expires within 10 seconds");
    for (std::size_t k = 0; k < kKindCount; ++k) check(system.count(static_cast<Kind>(k)) == 0, "kind count returns to 0");
}

void testMotion() {
    Rng rng(3);
    {
        ParticleSystem        system(64);
        std::vector<Particle> embers;
        emitEmbers({0, 0, 0}, false, 16, rng, embers);
        for (auto const& p : embers) system.add(p);
        for (int i = 0; i < 30; ++i) system.update(1.0f / 60.0f);
        bool rising = true;
        for (auto const& p : system.particles()) rising = rising && p.pos.y > 0.1f;
        check(rising, "embers rise");
    }
    {
        ParticleSystem        system(64);
        std::vector<Particle> feathers;
        emitFeathers({0, 10, 0}, 0.1f, 8, rng, feathers);
        for (auto const& p : feathers) system.add(p);
        for (int i = 0; i < 90; ++i) system.update(1.0f / 60.0f);
        bool slow = true;
        for (auto const& p : system.particles()) slow = slow && p.vel.y >= -0.36f;
        check(slow, "feathers fall no faster than their flutter speed");
    }
    {
        ParticleSystem system(4);
        system.add(makeSlimeSplat({1, 2, 3}, 1.0f, rng));
        system.update(0.5f);
        auto const& p = system.particles().front();
        check(p.pos.y > 2.0f && p.pos.y < 2.05f, "slime splat stays on the ground");
    }
    {
        ParticleSystem system(4);
        auto           fly = makeFirefly({0, 0, 0}, rng);
        system.add(fly);
        for (int i = 0; i < 240; ++i) system.update(1.0f / 60.0f);
        auto const& p     = system.particles().front();
        float const speed = std::sqrt(p.vel.x * p.vel.x + p.vel.y * p.vel.y + p.vel.z * p.vel.z);
        check(speed <= 0.351f, "fireflies stay slow");
    }
    {
        ParticleSystem system(4);
        system.add(makeFirefly({0, 0, 0}, rng));
        auto const before = system.particles().front().age;
        system.update(5.0f); // a paused game resumes with a huge frame time
        check(system.particles().front().age - before <= 0.1001f, "frame time is clamped");
    }
}

void testColors() {
    Rng      rng(9);
    Particle ember{Kind::Ember};
    ember.rgb  = 0xffb347;
    ember.life = 1.0f;
    ember.age  = 0.0f;
    check(colorOf(ember) == 0xffb347, "ember starts at its colour");
    ember.age = 1.0f;
    check(colorOf(ember) == 0xb8321a, "ember cools to dark red");
    auto splat = makeSlimeSplat({0, 0, 0}, 1.0f, rng);
    check(colorOf(splat) == splat.rgb, "slime keeps its colour");
    check(glows(Kind::Firefly) && glows(Kind::Spark) && !glows(Kind::Feather) && !glows(Kind::Steam), "glow split");
}

void testCooldowns() {
    Cooldowns cd;
    check(cd.ready(1, 100, 20), "first event fires");
    check(!cd.ready(1, 110, 20), "repeat inside interval is suppressed");
    check(cd.ready(1, 120, 20), "fires again after interval");
    check(cd.ready(2, 121, 20), "keys are independent");
    cd.prune(1000, 100);
    check(cd.size() == 0, "prune drops stale keys");
    check(blockKey(1, 64, 2) != blockKey(2, 64, 1), "block keys differ by axis");
    check(blockKey(-1, -64, -1) != blockKey(1, 64, 1), "negative coordinates hash apart");
    check(blockKey(5, 70, -9) == blockKey(5, 70, -9), "block key is stable");
}

void testSprites(char const* dumpPath) {
    auto const atlas = buildAtlas();
    check(atlas.size() == static_cast<std::size_t>(kAtlasWidth) * kAtlasHeight * 4, "atlas size");
    for (int s = 0; s < kSpriteCount; ++s) {
        int opaque = 0, cornerAlpha = 0;
        for (int y = 0; y < kCell; ++y)
            for (int x = 0; x < kCell; ++x) {
                auto const a = atlas[(static_cast<std::size_t>(y) * kAtlasWidth + s * kCell + x) * 4 + 3];
                if (a > 0) ++opaque;
                if ((x == 0 || x == kCell - 1) && (y == 0 || y == kCell - 1)) cornerAlpha += a;
            }
        check(opaque > 4, "every sprite has pixels");
        check(cornerAlpha == 0, "sprite corners are transparent");
        auto const uv = uvOf(static_cast<Sprite>(s));
        check(uv.u0 < uv.u1 && uv.v0 < uv.v1 && uv.u0 >= 0.0f && uv.u1 <= 1.0f, "uv rect is ordered and in range");
    }
    check(uvOf(Sprite::Glow).u1 <= uvOf(Sprite::Ember).u0, "sprites do not overlap");
    if (dumpPath) {
        std::ofstream out(dumpPath, std::ios::binary);
        out.write(reinterpret_cast<char const*>(atlas.data()), static_cast<std::streamsize>(atlas.size()));
    }
}

} // namespace

int main(int argc, char** argv) {
    testClassifier();
    testNight();
    testCapacityAndCounts();
    testLifetimes();
    testMotion();
    testColors();
    testCooldowns();
    testSprites(argc > 1 ? argv[1] : nullptr);
    std::printf("%d/%d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}

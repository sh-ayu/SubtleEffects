// SubtleEffects: small ambient particle details for Minecraft Bedrock (LeviLamina client).
//
// Everything is client side and cosmetic. Particles are simulated by core/Particles and
// drawn as untextured camera-facing quads during the entity-effects pass, so no resource
// pack is needed and nothing is sent to the server.

#include "core/Particles.h"
#include "core/Sprites.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "ll/api/Config.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/world/ClientLevelTickEvent.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/service/TargetedBedrock.h"
#include "mc/client/game/ClientInstance.h"
#include "mc/client/game/IClientInstance.h"
#include "mc/client/game/IMinecraftGame.h"
#include "mc/client/gui/screens/ScreenContext.h"
#include "mc/client/network/ClientNetworkHandler.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/client/player/LocalPlayer.h"
#include "mc/client/renderer/BaseActorRenderContext.h"
#include "mc/client/renderer/RenderMaterialGroup.h"
#include "mc/client/renderer/SupplementaryFieldAutoGenerationMode.h"
#include "mc/client/renderer/Tessellator.h"
#include "mc/client/renderer/TextureGroup.h"
#include "mc/deps/core/container/Blob.h"
#include "mc/deps/core/file/PathView.h"
#include "mc/deps/core/image/Image.h"
#include "mc/deps/core/image/ImageFormat.h"
#include "mc/deps/core/image/ImageUsage.h"
#include "mc/deps/core/resource/ResourceFileSystem.h"
#include "mc/deps/core/resource/ResourceLocation.h"
#include "mc/deps/core_graphics/ImageBuffer.h"
#include "mc/deps/core_graphics/TextureSetLayerType.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTexture.h"
#include "mc/deps/minecraft_renderer/renderer/BedrockTextureData.h"
#include "mc/deps/minecraft_renderer/renderer/IsMissingTexture.h"
#include "mc/deps/minecraft_renderer/renderer/TextureLoadState.h"
#include "mc/client/renderer/game/LevelRendererPlayer.h"
#include "mc/deps/core/string/HashedString.h"
#include "mc/deps/core_graphics/enums/PrimitiveMode.h"
#include "mc/deps/minecraft_renderer/renderer/MaterialPtr.h"
#include "mc/deps/minecraft_renderer/renderer/Mesh.h"
#include "mc/deps/minecraft_renderer/resources/ClientTexture.h"
#include "mc/deps/minecraft_renderer/renderer/TexturePtr.h"
#include "mc/deps/minecraft_renderer/resources/OffscreenCaptureDescription.h"
#include "mc/deps/minecraft_renderer/resources/ServerTexture.h"
#include "mc/deps/renderer/Camera.h"
#include "mc/deps/renderer/MatrixStack.h"
#include "mc/deps/shared_types/legacy/LevelEvent.h"
#include "mc/deps/shared_types/legacy/LevelSoundEvent.h"
#include "mc/network/packet/ActorEventPacket.h"
#include "mc/network/packet/LevelEventPacket.h"
#include "mc/world/actor/Actor.h"
#include "mc/world/actor/ActorEvent.h"
#include "mc/world/actor/ActorFlags.h"
#include "mc/world/actor/ActorSoundIdentifier.h"
#include "mc/world/actor/ActorType.h"
#include "mc/world/level/BlockPos.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/Weather.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/BlockType.h"
#include "mc/world/level/block/VanillaStates.h"
#include "mc/world/level/dimension/Dimension.h"

namespace subtle {

struct Config {
    int   version         = 3;
    bool  enabled         = true;
    bool  textures        = true;
    bool  debug           = false;
    int   maxParticles    = 600;
    float density         = 1.0f;
    float radius          = 14.0f;
    bool  fireflies       = true;
    int   maxFireflies    = 45;
    bool  campfireEmbers  = true;
    bool  fireEmbers      = true;
    bool  lavaSteam       = true;
    bool  chickenFeathers = true;
    bool  sleepingZzz     = true;
    bool  slimeTrails     = true;
    bool  anvilSparks     = true;
};

namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using SoundEvent = SharedTypes::Legacy::LevelSoundEvent;

constexpr auto  kCameraLifetime   = 250ms;
constexpr float kDrawDistance     = 48.0f;
constexpr float kActorRange       = 32.0f;
constexpr int   kMaxSources       = 256;
constexpr int   kSourceRecheck    = 40; // ticks
constexpr int   kConfigPollTicks  = 40;
constexpr int   kPruneTicks       = 100;

// ---------------------------------------------------------------------------
// Shared state. The tick, packet, sound and render hooks can run on different
// threads. Simulation state is guarded by `stateMutex`; the event queues filled by
// network and sound hooks use `eventMutex` and the camera basis `cameraMutex`, so a
// hook that fires while the tick holds `stateMutex` can never deadlock.

struct Source {
    BlockCategory category;
    int           x, y, z;
    Vec           emitAt;
    std::int64_t  checkedAt;
};

struct PendingSplat {
    Vec          feet;
    float        width;
    std::int64_t due;
};

struct TrackedActor {
    int          health   = -1;
    bool         onGround = true;
    std::int64_t seenAt   = 0;
};

struct CameraFrame {
    LevelRendererPlayer const* renderer;
    Clock::time_point          captured;
    Vec                        right, up, forward;
};

std::mutex                                       stateMutex;
std::mutex                                       eventMutex;
std::mutex                                       cameraMutex;
Config                                           settings;
ParticleSystem                                   particles(600);
Rng                                              rng(0x5ab71e);
Cooldowns                                        cooldowns;
std::unordered_map<std::uint64_t, Source>        sources;
std::unordered_map<std::uint64_t, TrackedActor>  tracked;
std::unordered_map<void const*, BlockCategory>   categoryCache;
std::vector<std::uint64_t>                       pendingHurts;
std::vector<Vec>                                 pendingAnvils;
std::vector<Vec>                                 pendingSteam;
std::vector<PendingSplat>                        pendingSplats;
std::vector<Particle>                            spawnBuffer;
std::optional<CameraFrame>                       camera;
std::int64_t                                     ticks = 0;
void const*                                      lastLevel = nullptr;
int                                              lastDimension = -1;
Clock::time_point                                lastRender = Clock::now();
std::filesystem::path                            configPath;
std::filesystem::file_time_type                  configStamp{};

std::atomic_bool active{false};
std::atomic_bool texturesWanted{true};
std::atomic_bool renderErrorLogged{false};
std::atomic_bool tickErrorLogged{false};

ll::mod::NativeMod& self() { return *ll::mod::NativeMod::current(); }

Vec toVec(Vec3 const& v) { return {v.x, v.y, v.z}; }

float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec   cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float length(Vec a) { return std::sqrt(dot(a, a)); }
Vec   normalized(Vec a) {
    float const l = length(a);
    return l > 1e-5f ? a * (1.0f / l) : Vec{0.0f, 1.0f, 0.0f};
}

std::uint64_t eventKey(Kind kind, std::uint64_t id) { return (static_cast<std::uint64_t>(kind) << 58) ^ id; }

// ---------------------------------------------------------------------------
// Configuration

void clampSettings(Config& cfg) {
    cfg.maxParticles = std::clamp(cfg.maxParticles, 50, 4000);
    cfg.density      = std::clamp(cfg.density, 0.0f, 4.0f);
    cfg.radius       = std::clamp(cfg.radius, 4.0f, 32.0f);
    cfg.maxFireflies = std::clamp(cfg.maxFireflies, 0, 300);
}

// Caller holds stateMutex.
void loadSettings() {
    Config loaded;
    try {
        std::filesystem::create_directories(configPath.parent_path());
        auto updater = [](Config& cfg, nlohmann::ordered_json& data) {
            int const old = data.contains("version") && data["version"].is_number_integer() ? data["version"].get<int>() : 0;
            if (old < 3) data.erase("maxFireflies"); // retuned default after in-game testing
            return ll::config::defaultConfigUpdater(cfg, data);
        };
        bool const upToDate = ll::config::loadConfig(loaded, configPath, updater);
        clampSettings(loaded);
        if (!upToDate) ll::config::saveConfig(loaded, configPath);
        std::error_code ec;
        configStamp = std::filesystem::last_write_time(configPath, ec);
    } catch (std::exception const& error) {
        self().getLogger().warn("SubtleEffects is using default settings: {}", error.what());
        loaded = Config{};
    }
    settings = loaded;
    texturesWanted.store(settings.textures);
    particles.setCapacity(static_cast<std::size_t>(settings.maxParticles));
}

// Caller holds stateMutex.
void reloadIfChanged() {
    std::error_code ec;
    auto const      stamp = std::filesystem::last_write_time(configPath, ec);
    if (ec || stamp == configStamp) return;
    loadSettings();
    self().getLogger().info("Reloaded settings from {}", configPath.string());
}

// ---------------------------------------------------------------------------
// World sampling (tick thread, stateMutex held)

BlockCategory categoryOf(Block const& block) {
    void const* type = &block.getBlockType();
    if (auto it = categoryCache.find(type); it != categoryCache.end()) return it->second;
    auto const category = classifyBlock(block.getTypeName());
    categoryCache.emplace(type, category);
    return category;
}

// A lit campfire emits light; an extinguished one does not. The block state is a
// second opinion in case the cached brightness is not filled in.
bool campfireLit(Block const& block) {
    if (block.mCachedComponentData->mEmissiveBrightness->mValue > 0) return true;
    auto const extinguished = block.getState<bool>(VanillaStates::Extinguished());
    return extinguished.has_value() && !*extinguished;
}

bool solid(Block const& block) { return block.mCachedComponentData->mIsSolid && !block.isAir(); }

// Top surface of the first solid block at or below `y`, searching a few blocks down.
std::optional<float> groundBelow(BlockSource const& region, float x, float y, float z) {
    int const bx = static_cast<int>(std::floor(x));
    int const bz = static_cast<int>(std::floor(z));
    int const by = static_cast<int>(std::floor(y + 0.25f));
    for (int dy = 0; dy >= -3; --dy) {
        if (solid(region.getBlock(BlockPos{bx, by + dy, bz}))) return static_cast<float>(by + dy + 1);
    }
    return std::nullopt;
}

bool categoryEnabled(BlockCategory category) {
    switch (category) {
    case BlockCategory::Campfire:
    case BlockCategory::SoulCampfire:
        return settings.campfireEmbers;
    case BlockCategory::Fire:
    case BlockCategory::SoulFire:
        return settings.fireEmbers;
    case BlockCategory::Lava:
        return settings.lavaSteam;
    default:
        return false;
    }
}

// For lava, returns where steam should rise if water touches it.
std::optional<Vec> steamPoint(BlockSource const& region, int x, int y, int z) {
    static constexpr std::array<std::array<int, 3>, 5> neighbours{{{0, 1, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}}};
    for (auto const& n : neighbours) {
        auto const& other = region.getBlock(BlockPos{x + n[0], y + n[1], z + n[2]});
        if (categoryOf(other) == BlockCategory::Water) {
            return Vec{x + 0.5f + n[0] * 0.5f, y + 0.9f + n[1] * 0.2f, z + 0.5f + n[2] * 0.5f};
        }
    }
    return std::nullopt;
}

// Checks a block against what a source needs. Returns the emit point when valid.
std::optional<Vec> validSource(BlockSource const& region, BlockCategory category, int x, int y, int z) {
    auto const& block = region.getBlock(BlockPos{x, y, z});
    if (categoryOf(block) != category || !categoryEnabled(category)) return std::nullopt;
    switch (category) {
    case BlockCategory::Campfire:
    case BlockCategory::SoulCampfire:
        if (!campfireLit(block)) return std::nullopt;
        return Vec{x + 0.5f, y + 0.45f, z + 0.5f};
    case BlockCategory::Fire:
    case BlockCategory::SoulFire:
        return Vec{x + 0.5f, y + 0.35f, z + 0.5f};
    case BlockCategory::Lava:
        return steamPoint(region, x, y, z);
    default:
        return std::nullopt;
    }
}

void emitFromSource(Source const& source) {
    float const d = settings.density;
    switch (source.category) {
    case BlockCategory::Campfire:
    case BlockCategory::SoulCampfire:
        if (rng.chance(0.16f * d)) {
            emitEmbers(source.emitAt, source.category == BlockCategory::SoulCampfire, rng.chance(0.4f) ? 2 : 1, rng, spawnBuffer);
        }
        break;
    case BlockCategory::Fire:
    case BlockCategory::SoulFire:
        if (rng.chance(0.08f * d)) emitEmbers(source.emitAt, source.category == BlockCategory::SoulFire, 1, rng, spawnBuffer);
        break;
    case BlockCategory::Lava:
        if (rng.chance(0.14f * d)) emitSteam(source.emitAt, rng.chance(0.4f) ? 2 : 1, rng, spawnBuffer);
        break;
    default:
        break;
    }
}

void sampleBlocks(LocalPlayer& player, Level& level) {
    auto const& region   = player.getDimensionBlockSourceConst();
    Vec const   center   = toVec(player.getPosition());
    float const radius   = settings.radius;
    int const   samples  = static_cast<int>(160.0f * std::max(settings.density, 0.25f));

    bool const  overworld = static_cast<int>(player.getDimensionId()) == 0;
    float       night     = 0.0f;
    if (settings.fireflies && overworld) {
        night = nightFactor(level.getTime());
        auto& dimension = player.getDimension();
        if (auto const& weather = dimension.mWeather.get(); weather && weather->mRainLevel > 0.2f) night = 0.0f;
    }
    std::size_t const fireflyCap = static_cast<std::size_t>(static_cast<float>(settings.maxFireflies) * night);

    for (int i = 0; i < samples; ++i) {
        int const x = static_cast<int>(std::floor(center.x + rng.range(-radius, radius)));
        int const y = static_cast<int>(std::floor(center.y + rng.range(-radius * 0.5f, radius * 0.5f)));
        int const z = static_cast<int>(std::floor(center.z + rng.range(-radius, radius)));
        if (y < -64 || y > 320) continue;

        auto const& block    = region.getBlock(BlockPos{x, y, z});
        auto const  category = categoryOf(block);
        if (category == BlockCategory::None || category == BlockCategory::Water) continue;

        if (category == BlockCategory::FireflyPlant) {
            if (night > 0.0f && particles.count(Kind::Firefly) < fireflyCap && rng.chance(0.18f * settings.density)) {
                Vec const at{x + rng.range(0.1f, 0.9f), y + rng.range(0.4f, 1.8f), z + rng.range(0.1f, 0.9f)};
                particles.add(makeFirefly(at, rng));
            }
            continue;
        }

        std::uint64_t const key = blockKey(x, y, z);
        if (sources.contains(key) || static_cast<int>(sources.size()) >= kMaxSources) continue;
        if (auto at = validSource(region, category, x, y, z)) {
            sources.emplace(key, Source{category, x, y, z, *at, ticks});
        }
    }

    // Emit from known sources, re-validating them now and then.
    float const keepSq = (radius + 4.0f) * (radius + 4.0f);
    for (auto it = sources.begin(); it != sources.end();) {
        auto& source = it->second;
        Vec const offset = source.emitAt - center;
        bool keep = dot(offset, offset) <= keepSq;
        if (keep && ticks - source.checkedAt >= kSourceRecheck) {
            auto at = validSource(region, source.category, source.x, source.y, source.z);
            keep = at.has_value();
            if (keep) {
                source.emitAt    = *at;
                source.checkedAt = ticks;
            }
        }
        if (!keep) {
            it = sources.erase(it);
            continue;
        }
        emitFromSource(source);
        ++it;
    }
}

Vec boxCenter(Actor const& actor) {
    auto const& box = actor.getAABB();
    return {(box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f};
}

void featherBurst(Actor const& actor) {
    if (!settings.chickenFeathers) return;
    std::uint64_t const id = actor.getRuntimeID().rawID;
    if (!cooldowns.ready(eventKey(Kind::Feather, id), ticks, 20)) return;
    auto const& box    = actor.getAABB();
    float const spread = std::max(0.1f, (box.max.x - box.min.x) * 0.4f);
    int const   count  = std::max(1, static_cast<int>(std::lround(rng.range(2.0f, 4.0f) * settings.density)));
    emitFeathers(boxCenter(actor), spread, count, rng, spawnBuffer);
}

void scanActors(LocalPlayer& player, Level& level) {
    Vec const   center  = toVec(player.getPosition());
    auto const& dim     = player.getDimension();
    float const rangeSq = kActorRange * kActorRange;

    for (auto* actor : level.getRuntimeActorList()) {
        if (!actor || &actor->getDimension() != &dim) continue;
        Vec const   offset = toVec(actor->getPosition()) - center;
        if (dot(offset, offset) > rangeSq) continue;
        std::uint64_t const id = actor->getRuntimeID().rawID;

        bool const chicken = actor->isType(ActorType::Chicken);
        bool const slime   = actor->isType(ActorType::Slime);

        if (settings.sleepingZzz && actor != &player && actor->getStatusFlag(ActorFlags::Sleeping)
            && !actor->isInvisible()) {
            if (cooldowns.ready(eventKey(Kind::Snore, id), ticks, 28 + static_cast<int>(id % 9))) {
                if (settings.density > 0.0f) particles.add(makeSnore(toVec(actor->getHeadPos()), rng));
            }
        }

        if (!chicken && !slime) continue;
        auto& state = tracked[id];
        bool const first = state.seenAt == 0;

        if (chicken) {
            int const health = actor->getHealth();
            if (!first && state.health > 0 && health < state.health) featherBurst(*actor);
            state.health = health;
        }
        if (slime && settings.slimeTrails) {
            bool const onGround = actor->isOnGround();
            if (!first && onGround && !state.onGround && !actor->isInWater()
                && cooldowns.ready(eventKey(Kind::SlimeSplat, id), ticks, 6)) {
                // The server reports the landing a few ticks before the interpolated
                // body gets there, so place the splat a little later.
                auto const& box = actor->getAABB();
                if (pendingSplats.size() < 64) {
                    pendingSplats.push_back({{(box.min.x + box.max.x) * 0.5f, box.min.y, (box.min.z + box.max.z) * 0.5f},
                                             box.max.x - box.min.x,
                                             ticks + 4});
                }
            }
            state.onGround = onGround;
        }
        state.seenAt = ticks;
    }
}

bool isAnvil(Block const& block) {
    auto const& name = block.getTypeName();
    return name.ends_with("anvil") && name.starts_with("minecraft:");
}

// Sound and level-event positions are usually the block centre; search a little in
// case they are the corner or the player's position.
std::optional<BlockPos> findAnvil(BlockSource const& region, Vec at) {
    int const bx = static_cast<int>(std::floor(at.x));
    int const by = static_cast<int>(std::floor(at.y));
    int const bz = static_cast<int>(std::floor(at.z));
    if (isAnvil(region.getBlock(BlockPos{bx, by, bz}))) return BlockPos{bx, by, bz};
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            for (int dz = -1; dz <= 1; ++dz) {
                BlockPos const pos{bx + dx, by + dy, bz + dz};
                if (isAnvil(region.getBlock(pos))) return pos;
            }
    return std::nullopt;
}

void handlePending(LocalPlayer& player, Level& level) {
    std::vector<std::uint64_t> hurts;
    std::vector<Vec>           anvils;
    std::vector<Vec>           steam;
    {
        std::lock_guard lock(eventMutex);
        hurts.swap(pendingHurts);
        anvils.swap(pendingAnvils);
        steam.swap(pendingSteam);
    }
    auto const& region = player.getDimensionBlockSourceConst();
    Vec const   center = toVec(player.getPosition());
    if (!hurts.empty()) {
        for (auto id : hurts) {
            auto* actor = level.getRuntimeEntity(ActorRuntimeID{id}, false);
            if (actor && actor->isType(ActorType::Chicken) && &actor->getDimension() == &player.getDimension()) {
                featherBurst(*actor);
            }
        }
    }
    if (!anvils.empty()) {
        for (auto const& at : anvils) {
            Vec const offset = at - center;
            if (!settings.anvilSparks || dot(offset, offset) > kActorRange * kActorRange) continue;
            auto const pos = findAnvil(region, at);
            if (!pos || !cooldowns.ready(eventKey(Kind::Spark, blockKey(pos->x, pos->y, pos->z)), ticks, 6)) continue;
            int const count = std::max(1, static_cast<int>(std::lround(rng.range(10.0f, 16.0f) * settings.density)));
            emitSparks({pos->x + 0.5f, pos->y + 1.02f, pos->z + 0.5f}, count, rng, spawnBuffer);
        }
    }
    // Water meeting lava (or putting out fire) fizzes: a short burst of steam.
    for (auto const& at : steam) {
        Vec const offset = at - center;
        if (!settings.lavaSteam || dot(offset, offset) > kActorRange * kActorRange) continue;
        int const bx = static_cast<int>(std::floor(at.x));
        int const by = static_cast<int>(std::floor(at.y));
        int const bz = static_cast<int>(std::floor(at.z));
        if (!cooldowns.ready(eventKey(Kind::Steam, blockKey(bx, by, bz)), ticks, 8)) continue;
        int const count = std::max(1, static_cast<int>(std::lround(rng.range(5.0f, 8.0f) * settings.density)));
        emitSteam({bx + 0.5f, by + 0.75f, bz + 0.5f}, count, rng, spawnBuffer);
    }
    // Slime splats that are due, snapped onto the ground they landed on.
    for (auto it = pendingSplats.begin(); it != pendingSplats.end();) {
        if (it->due > ticks) {
            ++it;
            continue;
        }
        if (auto ground = groundBelow(region, it->feet.x, it->feet.y, it->feet.z);
            ground && std::abs(*ground - it->feet.y) < 1.25f) {
            spawnBuffer.push_back(makeSlimeSplat({it->feet.x, *ground, it->feet.z}, it->width, rng));
        }
        it = pendingSplats.erase(it);
    }
}

void logStats(LocalPlayer& player, Level& level) {
    std::array<int, 8> bySource{};
    for (auto const& [key, source] : sources) ++bySource[static_cast<std::size_t>(source.category)];
    self().getLogger().info(
        "[debug] particles {} (fireflies {}, embers {}, steam {}, feathers {}, zzz {}, splats {}, sparks {}); "
        "sources campfire {} soul {} fire {} soulFire {} lava {}; night {:.2f}; time {}",
        particles.size(),
        particles.count(Kind::Firefly),
        particles.count(Kind::Ember) + particles.count(Kind::SoulEmber),
        particles.count(Kind::Steam),
        particles.count(Kind::Feather),
        particles.count(Kind::Snore),
        particles.count(Kind::SlimeSplat),
        particles.count(Kind::Spark),
        bySource[static_cast<std::size_t>(BlockCategory::Campfire)],
        bySource[static_cast<std::size_t>(BlockCategory::SoulCampfire)],
        bySource[static_cast<std::size_t>(BlockCategory::Fire)],
        bySource[static_cast<std::size_t>(BlockCategory::SoulFire)],
        bySource[static_cast<std::size_t>(BlockCategory::Lava)],
        static_cast<int>(player.getDimensionId()) == 0 ? nightFactor(level.getTime()) : 0.0f,
        level.getTime()
    );
}

void tick(Level& eventLevel) {
    auto client = ll::service::getClientInstance();
    if (!client) return;
    auto* player = client->getLocalPlayer();
    if (!player) return;
    Level& level = player->getLevel();
    if (&eventLevel != &level) return; // only the client's own level

    std::lock_guard lock(stateMutex);
    ++ticks;
    if (ticks % kConfigPollTicks == 0) reloadIfChanged();

    int const dimension = static_cast<int>(player->getDimensionId());
    if (&level != lastLevel || dimension != lastDimension) {
        particles.clear();
        sources.clear();
        tracked.clear();
        categoryCache.clear();
        pendingSplats.clear();
        {
            std::lock_guard events(eventMutex);
            pendingHurts.clear();
            pendingAnvils.clear();
            pendingSteam.clear();
        }
        lastLevel     = &level;
        lastDimension = dimension;
    }
    if (!settings.enabled) return;

    spawnBuffer.clear();
    handlePending(*player, level);
    sampleBlocks(*player, level);
    scanActors(*player, level);
    for (auto const& p : spawnBuffer) {
        if (!particles.add(p)) break;
    }
    spawnBuffer.clear();

    if (settings.debug && ticks % kPruneTicks == 0) logStats(*player, level);
    if (ticks % kPruneTicks == 0) {
        cooldowns.prune(ticks, 400);
        for (auto it = tracked.begin(); it != tracked.end();) {
            if (ticks - it->second.seenAt > 60) it = tracked.erase(it);
            else ++it;
        }
    }
}

// ---------------------------------------------------------------------------
// Rendering

struct Vertex {
    float x, y, z;
    float r, g, b, a;
    float u = 0.0f, v = 0.0f;
};

struct Basis {
    Vec right, up, forward;
};

class QuadBuilder {
public:
    std::vector<Vertex> vertices;

    void quad(Vertex const& a, Vertex const& b, Vertex const& c, Vertex const& d) {
        vertices.push_back(a);
        vertices.push_back(b);
        vertices.push_back(c);
        vertices.push_back(d);
    }
};

Vertex vtx(Vec p, std::uint32_t rgb, float alpha, float u = 0.0f, float v = 0.0f) {
    return {p.x,
            p.y,
            p.z,
            ((rgb >> 16) & 255u) / 255.0f,
            ((rgb >> 8) & 255u) / 255.0f,
            (rgb & 255u) / 255.0f,
            std::clamp(alpha, 0.0f, 1.0f),
            u,
            v};
}

constexpr float kTau = 6.28318530718f;

// ---- Untextured fallback shapes -------------------------------------------

// A line segment in the billboard plane around `center`, from 2D point a to b.
void segment(QuadBuilder& out, Basis const& basis, Vec center, float ax, float ay, float bx, float by, float halfWidth,
             std::uint32_t rgb, float alpha) {
    float dx = bx - ax, dy = by - ay;
    float const len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-5f) {
        dx = 1.0f;
        dy = 0.0f;
    } else {
        dx /= len;
        dy /= len;
    }
    float const nx = -dy * halfWidth, ny = dx * halfWidth;
    auto at = [&](float u, float v) { return center + basis.right * u + basis.up * v; };
    out.quad(vtx(at(ax + nx, ay + ny), rgb, alpha), vtx(at(bx + nx, by + ny), rgb, alpha),
             vtx(at(bx - nx, by - ny), rgb, alpha), vtx(at(ax - nx, ay - ny), rgb, alpha));
}

void square(QuadBuilder& out, Basis const& basis, Vec center, float half, std::uint32_t rgb, float alpha) {
    segment(out, basis, center, -half, 0.0f, half, 0.0f, half, rgb, alpha);
}

// Soft blob: 3x3 vertex grid, opaque centre fading to the rim.
void blob(QuadBuilder& out, Vec center, Vec ax, Vec ay, float half, std::uint32_t rgb, float alpha, float edge,
          float corner) {
    std::array<float, 3> const coord{-1.0f, 0.0f, 1.0f};
    auto weight = [&](int i, int j) {
        int const rim = (i != 1) + (j != 1);
        return rim == 0 ? 1.0f : rim == 1 ? edge : corner;
    };
    auto point = [&](int i, int j) {
        return vtx(center + ax * (coord[i] * half) + ay * (coord[j] * half), rgb, alpha * weight(i, j));
    };
    for (int i = 0; i < 2; ++i)
        for (int j = 0; j < 2; ++j) out.quad(point(i, j), point(i + 1, j), point(i + 1, j + 1), point(i, j + 1));
}

void buildShape(Particle const& p, Vec rel, Basis const& basis, QuadBuilder& glow, QuadBuilder& soft) {
    float const a = alphaOf(p);
    if (a <= 0.01f) return;
    float const s   = sizeOf(p);
    auto const  rgb = colorOf(p);

    switch (p.kind) {
    case Kind::Firefly:
        blob(glow, rel, basis.right, basis.up, s * 3.0f, rgb, a * 0.35f, 0.0f, 0.0f);
        square(glow, basis, rel, s * 0.5f, 0xf6ffd0, a);
        break;
    case Kind::Ember:
    case Kind::SoulEmber:
        blob(glow, rel, basis.right, basis.up, s * 2.2f, rgb, a * 0.3f, 0.0f, 0.0f);
        square(glow, basis, rel, s * 0.5f, rgb, a);
        break;
    case Kind::Spark: {
        float vx = dot(p.vel, basis.right), vy = dot(p.vel, basis.up);
        float const speed = std::sqrt(vx * vx + vy * vy);
        float const len   = std::clamp(speed * 0.035f, s, 0.16f);
        if (speed > 1e-4f) {
            vx /= speed;
            vy /= speed;
        } else {
            vx = 0.0f;
            vy = 1.0f;
        }
        segment(glow, basis, rel, -vx * len, -vy * len, vx * len * 0.3f, vy * len * 0.3f, s * 0.5f, rgb, a);
        break;
    }
    case Kind::Steam:
        blob(soft, rel, basis.right, basis.up, s, rgb, a, 0.35f, 0.0f);
        break;
    case Kind::Feather: {
        float const angle = std::sin((p.age * 0.8f + p.seed) * kTau) * 0.9f + p.seed * 3.0f;
        float const cx = std::cos(angle) * s, cy = std::sin(angle) * s;
        segment(soft, basis, rel, -cx, -cy, cx, cy, s * 0.32f, rgb, a);
        break;
    }
    case Kind::Snore: {
        float const h = s, w = s * 0.8f, t = s * 0.13f;
        segment(soft, basis, rel, -w, h, w, h, t, rgb, a);
        segment(soft, basis, rel, w, h, -w, -h, t, rgb, a);
        segment(soft, basis, rel, -w, -h, w, -h, t, rgb, a);
        break;
    }
    case Kind::SlimeSplat: {
        float const angle = p.seed * kTau;
        Vec const   ax{std::cos(angle), 0.0f, std::sin(angle)};
        Vec const   ay{-std::sin(angle), 0.0f, std::cos(angle)};
        blob(soft, rel, ax, ay, s, rgb, a, 0.75f, 0.2f);
        break;
    }
    }
}

// ---- Textured sprites -----------------------------------------------------

// `ax`/`ay` are the half extents along the sprite's right and up directions.
void sprite(QuadBuilder& out, Vec c, Vec ax, Vec ay, UvRect const& uv, std::uint32_t rgb, float alpha) {
    out.quad(vtx(c - ax - ay, rgb, alpha, uv.u0, uv.v1), vtx(c + ax - ay, rgb, alpha, uv.u1, uv.v1),
             vtx(c + ax + ay, rgb, alpha, uv.u1, uv.v0), vtx(c - ax + ay, rgb, alpha, uv.u0, uv.v0));
}

void billboard(QuadBuilder& out, Basis const& b, Vec c, float half, float angle, Sprite s, std::uint32_t rgb,
               float alpha) {
    float const cs = std::cos(angle), sn = std::sin(angle);
    Vec const   ax = (b.right * cs + b.up * sn) * half;
    Vec const   ay = (b.up * cs - b.right * sn) * half;
    sprite(out, c, ax, ay, uvOf(s), rgb, alpha);
}

void buildSprite(Particle const& p, Vec rel, Basis const& basis, QuadBuilder& glow, QuadBuilder& soft) {
    float const a = alphaOf(p);
    if (a <= 0.01f) return;
    float const s   = sizeOf(p);
    auto const  rgb = colorOf(p);

    switch (p.kind) {
    case Kind::Firefly:
        billboard(glow, basis, rel, s * 3.2f, 0.0f, Sprite::Glow, rgb, a * 0.8f);
        billboard(glow, basis, rel, s * 0.9f, 0.0f, Sprite::Ember, 0xf6ffd0, a);
        break;
    case Kind::Ember:
    case Kind::SoulEmber:
        billboard(glow, basis, rel, s * 5.0f, 0.0f, Sprite::Glow, rgb, a * 0.45f);
        billboard(glow, basis, rel, s * 3.0f, 0.0f, Sprite::Ember, rgb, a);
        billboard(glow, basis, rel, s * 1.1f, 0.0f, Sprite::Ember, 0xfff4c0, a * 0.9f);
        break;
    case Kind::Spark: {
        float vx = dot(p.vel, basis.right), vy = dot(p.vel, basis.up);
        float const speed = std::sqrt(vx * vx + vy * vy);
        if (speed > 1e-4f) {
            vx /= speed;
            vy /= speed;
        } else {
            vx = 0.0f;
            vy = 1.0f;
        }
        float const len  = std::clamp(speed * 0.03f, s * 1.5f, 0.14f);
        Vec const   dir  = basis.right * vx + basis.up * vy;
        Vec const   perp = basis.up * vx - basis.right * vy;
        sprite(glow, rel - dir * (len * 0.4f), dir * len, perp * (s * 1.6f), uvOf(Sprite::Glow), rgb, a);
        break;
    }
    case Kind::Steam:
        billboard(soft, basis, rel, s * 1.4f, p.seed * kTau, Sprite::Steam, rgb, a);
        break;
    case Kind::Feather: {
        float const angle = std::sin((p.age * 0.8f + p.seed) * kTau) * 0.9f + p.seed * 3.0f;
        billboard(soft, basis, rel, s * 1.5f, angle, Sprite::Feather, rgb, a);
        break;
    }
    case Kind::Snore:
        billboard(soft, basis, rel, s * 1.2f, std::sin((p.age * 0.7f + p.seed) * kTau) * 0.15f, Sprite::Snore, rgb, a);
        break;
    case Kind::SlimeSplat: {
        float const angle = p.seed * kTau;
        Vec const   ax{std::cos(angle) * s, 0.0f, std::sin(angle) * s};
        Vec const   ay{-std::sin(angle) * s, 0.0f, std::cos(angle) * s};
        sprite(soft, rel, ax, ay, uvOf(Sprite::Splat), rgb, a);
        break;
    }
    }
}

// ---- Submission -------------------------------------------------------------

using TextureVariant = std::variant<std::monostate, mce::TexturePtr, mce::ClientTexture, mce::ServerTexture>;

bool submit(ScreenContext& screen, QuadBuilder const& quads, mce::MaterialPtr const& material, bool doubleSided,
            mce::TexturePtr const* texture) {
    if (quads.vertices.empty() || !material.mRenderMaterialInfoPtr) return false;
    Tessellator batch(screen.tessellator.mBufferResourceService);
    auto const  perQuad = doubleSided ? 8u : 4u;
    auto const  total   = static_cast<unsigned>(quads.vertices.size() / 4) * perQuad;
    batch.begin({}, mce::PrimitiveMode::QuadList, static_cast<int>(total), false);
    auto const& v    = quads.vertices;
    auto        emit = [&](Vertex const& x) {
        batch.color(x.r, x.g, x.b, x.a);
        if (texture) batch.mNextUV[0] = std::optional<glm::vec2>{glm::vec2{x.u, x.v}};
        batch.vertex(x.x, x.y, x.z);
    };
    for (std::size_t i = 0; i + 3 < v.size(); i += 4) {
        for (std::size_t k = 0; k < 4; ++k) emit(v[i + k]);
        if (doubleSided) {
            for (std::size_t k = 4; k-- > 0;) emit(v[i + k]);
        }
    }
    auto mesh = batch.end(Tessellator::UploadMode::Buffered, "SubtleEffects", SupplementaryFieldAutoGenerationMode{});
    if (!mesh.isValid()) return false;
    if (texture) {
        mesh.renderMesh(screen, material, TextureVariant{*texture}, 0, total, OffscreenCaptureDescription{}, nullptr);
    } else {
        mesh.renderMesh(screen, material, gsl::span<mce::ClientTexture const*>{}, 0, total,
                        OffscreenCaptureDescription{}, nullptr);
    }
    return true;
}

// ---- Sprite atlas (render thread only) -------------------------------------

struct AtlasState {
    std::optional<mce::TexturePtr> texture;     // TexturePtr has no exported default constructor
    int                            attempts = 0; // uploads that never finished loading
    int                            waited   = 0; // frames since the last upload
};
AtlasState atlas;

ResourceLocation atlasLocation() {
    return ResourceLocation(Core::PathView{"subtleeffects/particles"}, ResourceFileSystem::Raw);
}

bool textureLoaded(mce::TexturePtr const& tex) {
    auto const& data = tex.mClientTexture.get();
    if (!data || data->mIsMissingTexture == IsMissingTexture::Yes) return false;
    auto const state = static_cast<unsigned char>(static_cast<TextureLoadState>(data->mTextureLoadState));
    return (state & static_cast<unsigned char>(TextureLoadState::LoadedBit)) != 0;
}

// Uploads the sprite atlas once and re-uploads it if the game drops it (for example
// after a resource pack reload). Gives up after three uploads that never load.
bool ensureAtlas(BaseActorRenderContext& context) {
    if (atlas.texture && textureLoaded(*atlas.texture)) {
        atlas.attempts = 0;
        atlas.waited   = 0;
        return true;
    }
    if (atlas.texture && atlas.waited < 120) {
        ++atlas.waited; // still loading
        return false;
    }
    if (atlas.attempts >= 3) return false;
    ++atlas.attempts;
    atlas.waited = 0;
    try {
        auto group = context.mMinecraftGame.getTextureGroup();
        if (!group) return false;
        auto       pixels = buildAtlas();
        mce::Image image(kAtlasWidth, kAtlasHeight, mce::ImageFormat::RGBA8Unorm, mce::ImageUsage::SRGB);
        image.setRawImage(mce::Blob(pixels.data(), pixels.size()));
        group->uploadTexture(atlasLocation(), cg::ImageBuffer(std::move(image)));
        atlas.texture.reset();
        atlas.texture.emplace(group->getTexture(atlasLocation(), false, std::nullopt, cg::TextureSetLayerType::Color));
        if (textureLoaded(*atlas.texture)) return true;
    } catch (...) {
        atlas.texture.reset();
    }
    if (atlas.attempts >= 3) self().getLogger().warn("Could not load the particle sprites; drawing plain shapes instead");
    return false;
}

mce::MaterialPtr findMaterial(char const* name) {
    for (auto* group : {&mce::RenderMaterialGroup::common(), &mce::RenderMaterialGroup::switchable()}) {
        mce::MaterialPtr material(*group, HashedString{name});
        if (material.mRenderMaterialInfoPtr) return material;
    }
    return mce::MaterialPtr(mce::RenderMaterialGroup::common(), HashedString{name});
}

std::optional<Basis> basisFor(LevelRendererPlayer const* renderer, BaseActorRenderContext& context) {
    {
        std::lock_guard lock(cameraMutex);
        if (camera && camera->renderer == renderer && Clock::now() - camera->captured <= kCameraLifetime) {
            return Basis{camera->right, camera->up, camera->forward};
        }
    }
    auto* player = context.mClientInstance.getLocalPlayer();
    if (!player) return std::nullopt;
    Vec const forward = normalized(toVec(player->getViewVector(context.mFrameAlpha)));
    Vec       right   = cross(forward, Vec{0.0f, 1.0f, 0.0f});
    if (length(right) < 1e-3f) right = Vec{1.0f, 0.0f, 0.0f};
    right = normalized(right);
    return Basis{right, normalized(cross(right, forward)), forward};
}

std::atomic_bool modeLogged{false};

void drawParticles(LevelRendererPlayer const* renderer, BaseActorRenderContext& context) {
    if (!context.mImpl) return;
    Vec const cameraPos = toVec(context.mImpl->mCameraPosition);
    if (!std::isfinite(cameraPos.x) || !std::isfinite(cameraPos.y) || !std::isfinite(cameraPos.z)) return;

    // Decide the drawing mode before taking the state lock: the atlas upload calls into the game.
    mce::MaterialPtr blend    = findMaterial("particles_blend");
    mce::MaterialPtr add      = findMaterial("particles_add");
    bool const       textured = texturesWanted.load() && blend.mRenderMaterialInfoPtr && add.mRenderMaterialInfoPtr
                       && ensureAtlas(context);
    if (!modeLogged.exchange(true)) {
        self().getLogger().info(
            "Drawing mode: {} (particles_blend {}, particles_add {})",
            textured ? "sprites" : "plain shapes",
            blend.mRenderMaterialInfoPtr ? "found" : "missing",
            add.mRenderMaterialInfoPtr ? "found" : "missing"
        );
    }

    QuadBuilder glow, soft;
    {
        std::lock_guard lock(stateMutex);
        auto const      now = Clock::now();
        float const     dt  = std::chrono::duration<float>(now - lastRender).count();
        lastRender          = now;
        particles.update(dt);
        if (!settings.enabled || particles.size() == 0) return;

        auto basis = basisFor(renderer, context);
        if (!basis) return;

        struct Item {
            Particle const* p;
            Vec             rel;
            float           depth;
        };
        std::vector<Item> items;
        items.reserve(particles.size());
        float const maxSq = kDrawDistance * kDrawDistance;
        for (auto const& p : particles.particles()) {
            Vec const rel = p.pos - cameraPos;
            if (dot(rel, rel) > maxSq) continue;
            float const depth = dot(rel, basis->forward);
            if (depth < -0.5f) continue; // behind the camera
            items.push_back({&p, rel, depth});
        }
        // Alpha blending composites far to near.
        std::sort(items.begin(), items.end(), [](Item const& a, Item const& b) { return a.depth > b.depth; });
        glow.vertices.reserve(items.size() * 8);
        soft.vertices.reserve(items.size() * 8);
        for (auto const& item : items) {
            if (textured) buildSprite(*item.p, item.rel, *basis, glow, soft);
            else buildShape(*item.p, item.rel, *basis, glow, soft);
        }
    }

    ScreenContext& screen = context.mScreenContext;
    if (textured) {
        submit(screen, soft, blend, false, &*atlas.texture);
        submit(screen, glow, add, false, &*atlas.texture);
        return;
    }
    mce::MaterialPtr lightning(mce::RenderMaterialGroup::common(), HashedString{"lightning"});
    bool             softDone = false;
    if (context.mClientInstance.getOptions().getGraphicsMode() == GraphicsMode::Fancy) {
        mce::MaterialPtr hologram(mce::RenderMaterialGroup::switchable(), HashedString{"holo_hand_pointer"});
        softDone = soft.vertices.empty() || submit(screen, soft, hologram, true, nullptr);
    }
    if (!softDone) submit(screen, soft, lightning, false, nullptr);
    submit(screen, glow, lightning, false, nullptr);
}

// ---------------------------------------------------------------------------
// Hooks

LL_TYPE_INSTANCE_HOOK(
    CaptureCamera,
    ll::memory::HookPriority::Highest,
    LevelRendererPlayer,
    &LevelRendererPlayer::setupCamera,
    void,
    mce::Camera& cam,
    float        alpha
) {
    origin(cam, alpha);
    if (!active.load()) return;
    if (cam.viewMatrixStack->stack->empty()) return;
    auto const& view = *cam.viewMatrixStack->top()._m;
    Vec const   right{view[0][0], view[1][0], view[2][0]};
    Vec const   up{view[0][1], view[1][1], view[2][1]};
    Vec const   forward{-view[0][2], -view[1][2], -view[2][2]};
    if (!std::isfinite(right.x) || !std::isfinite(up.y) || length(right) < 0.5f || length(up) < 0.5f) return;
    std::lock_guard lock(cameraMutex);
    camera = CameraFrame{this, Clock::now(), normalized(right), normalized(up), normalized(forward)};
}

LL_TYPE_INSTANCE_HOOK(
    RenderEffects,
    ll::memory::HookPriority::Normal,
    LevelRendererPlayer,
    &LevelRendererPlayer::$renderEntityEffects,
    void,
    BaseActorRenderContext& context
) {
    origin(context);
    if (!active.load()) return;
    try {
        drawParticles(this, context);
    } catch (std::exception const& error) {
        if (!renderErrorLogged.exchange(true)) self().getLogger().error("Rendering failed: {}", error.what());
    } catch (...) {
        if (!renderErrorLogged.exchange(true)) self().getLogger().error("Rendering failed");
    }
}

LL_TYPE_INSTANCE_HOOK(
    ActorEventHook,
    ll::memory::HookPriority::Normal,
    ClientNetworkHandler,
    &ClientNetworkHandler::$handle,
    void,
    NetworkIdentifier const& source,
    ActorEventPacket const&  packet
) {
    if (active.load() && packet.mEventId == ActorEvent::Hurt) {
        std::lock_guard lock(eventMutex);
        if (pendingHurts.size() < 64) pendingHurts.push_back(packet.mRuntimeId->rawID);
    }
    origin(source, packet);
}

LL_TYPE_INSTANCE_HOOK(
    LevelEventHook,
    ll::memory::HookPriority::Normal,
    ClientNetworkHandler,
    &ClientNetworkHandler::$handle,
    void,
    NetworkIdentifier const& source,
    LevelEventPacket const&  packet
) {
    if (active.load()) {
        auto const id = packet.mEventId;
        using LevelEvent = SharedTypes::Legacy::LevelEvent;
        if (id == static_cast<int>(LevelEvent::SoundAnvilUsed) || id == static_cast<int>(LevelEvent::SoundAnvilLand)) {
            std::lock_guard lock(eventMutex);
            if (pendingAnvils.size() < 32) pendingAnvils.push_back(toVec(packet.mPos));
        } else if (id == static_cast<int>(LevelEvent::SoundFizz)
                   || id == static_cast<int>(LevelEvent::ParticlesFizzEffect)) {
            std::lock_guard lock(eventMutex);
            if (pendingSteam.size() < 32) pendingSteam.push_back(toVec(packet.mPos));
        }
    }
    origin(source, packet);
}

void noteSound(SoundEvent type, Vec3 const& pos) {
    if (!active.load()) return;
    if (type == SoundEvent::AnvilUse) {
        std::lock_guard lock(eventMutex);
        if (pendingAnvils.size() < 32) pendingAnvils.push_back(toVec(pos));
    } else if (type == SoundEvent::Fizz || type == SoundEvent::ExtinguishFire) {
        std::lock_guard lock(eventMutex);
        if (pendingSteam.size() < 32) pendingSteam.push_back(toVec(pos));
    }
}

LL_TYPE_INSTANCE_HOOK(
    PlaySound,
    ll::memory::HookPriority::Normal,
    Level,
    &Level::$playSound,
    void,
    SoundEvent                  type,
    Vec3 const&                 pos,
    int                         data,
    ActorSoundIdentifier const& actorSoundIdentifier,
    bool                        isGlobal
) {
    noteSound(type, pos);
    origin(type, pos, data, actorSoundIdentifier, isGlobal);
}

LL_TYPE_INSTANCE_HOOK(
    PlaySoundInRegion,
    ll::memory::HookPriority::Normal,
    Level,
    &Level::$playSound,
    void,
    IConstBlockSource const&    region,
    SoundEvent                  type,
    Vec3 const&                 pos,
    int                         data,
    ActorSoundIdentifier const& actorSoundIdentifier,
    bool                        isGlobal
) {
    noteSound(type, pos);
    origin(region, type, pos, data, actorSoundIdentifier, isGlobal);
}

LL_TYPE_INSTANCE_HOOK(
    PlaySoundInDimension,
    ll::memory::HookPriority::Normal,
    Level,
    &Level::$playSound,
    void,
    DimensionType               dimension,
    SoundEvent                  type,
    Vec3 const&                 pos,
    int                         data,
    ActorSoundIdentifier const& actorSoundIdentifier,
    bool                        isGlobal
) {
    noteSound(type, pos);
    origin(dimension, type, pos, data, actorSoundIdentifier, isGlobal);
}

} // namespace

// ---------------------------------------------------------------------------
// Mod lifecycle

class Mod {
public:
    bool load() {
        configPath = self().getConfigDir() / "config.json";
        std::lock_guard lock(stateMutex);
        loadSettings();
        return true;
    }

    bool enable() {
        auto& logger = self().getLogger();
        cameraHooked = CaptureCamera::hook() == 0;
        renderHooked = RenderEffects::hook() == 0;
        if (!renderHooked) {
            logger.error("Could not hook the world renderer; SubtleEffects stays off");
            disable();
            return false;
        }
        if (!cameraHooked) logger.warn("Camera hook unavailable; using the player's view for billboards");

        actorEventHooked = ActorEventHook::hook() == 0;
        levelEventHooked = LevelEventHook::hook() == 0;
        soundHooked      = PlaySound::hook() == 0;
        soundRegionHooked    = PlaySoundInRegion::hook() == 0;
        soundDimensionHooked = PlaySoundInDimension::hook() == 0;
        if (!actorEventHooked) logger.warn("Hurt events unavailable; feathers rely on health changes");
        if (!levelEventHooked && !soundHooked && !soundRegionHooked && !soundDimensionHooked) {
            logger.warn("Anvil events unavailable; anvil sparks are off");
        }

        tickListener = ll::event::EventBus::getInstance().emplaceListener<ll::event::ClientLevelTickEvent>(
            [](ll::event::ClientLevelTickEvent& event) {
                if (!active.load()) return;
                try {
                    tick(event.level());
                } catch (std::exception const& error) {
                    if (!tickErrorLogged.exchange(true)) self().getLogger().error("Tick failed: {}", error.what());
                } catch (...) {
                    if (!tickErrorLogged.exchange(true)) self().getLogger().error("Tick failed");
                }
            },
            ll::event::EventPriority::Normal,
            ll::mod::NativeMod::current()
        );
        if (!tickListener) {
            logger.error("Could not register the client tick listener");
            disable();
            return false;
        }
        renderErrorLogged = false;
        tickErrorLogged   = false;
        active.store(true);
        logger.info("SubtleEffects enabled; settings in {}", configPath.string());
        return true;
    }

    bool disable() {
        active.store(false);
        if (tickListener) {
            ll::event::EventBus::getInstance().removeListener<ll::event::ClientLevelTickEvent>(std::exchange(tickListener, {}));
        }
        if (soundDimensionHooked) PlaySoundInDimension::unhook();
        if (soundRegionHooked) PlaySoundInRegion::unhook();
        if (soundHooked) PlaySound::unhook();
        if (levelEventHooked) LevelEventHook::unhook();
        if (actorEventHooked) ActorEventHook::unhook();
        if (renderHooked) RenderEffects::unhook();
        if (cameraHooked) CaptureCamera::unhook();
        cameraHooked = renderHooked = actorEventHooked = levelEventHooked = false;
        soundHooked = soundRegionHooked = soundDimensionHooked = false;

        std::lock_guard lock(stateMutex);
        particles.clear();
        sources.clear();
        tracked.clear();
        lastLevel = nullptr;
        std::lock_guard events(eventMutex);
        pendingSplats.clear();
        pendingHurts.clear();
        pendingAnvils.clear();
        pendingSteam.clear();
        std::lock_guard cameraLock(cameraMutex);
        camera.reset();
        return true;
    }

private:
    ll::event::ListenerPtr tickListener;
    bool cameraHooked = false, renderHooked = false, actorEventHooked = false, levelEventHooked = false;
    bool soundHooked = false, soundRegionHooked = false, soundDimensionHooked = false;
};

Mod entry;

} // namespace subtle

LL_REGISTER_MOD(subtle::Mod, subtle::entry)

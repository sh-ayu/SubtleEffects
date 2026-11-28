# SubtleEffects for LeviMC

[日本語](README.ja.md)

![SubtleEffects icon](assets/icon.png)

SubtleEffects adds small ambient details to Minecraft Bedrock. Fireflies drift over grass and flowers at night, campfires and fire throw embers, steam rises where lava meets water, chickens shed feathers when hit, sleeping players and mobs snore "Z"s, slimes leave splats where they land, and anvils spark when used.

Everything is drawn on your client. The mod adds no blocks or items, needs no resource pack, sends nothing to the server, and works on any world or server.

## Compatibility and installation

This release targets Minecraft Bedrock for Windows x64 **1.26.60.5** with **LeviLamina Client 26.60.9**.

In LeviLauncher, use [Install SubtleEffects](levilauncher://install/github.com/sh-ayu/SubtleEffects?version=0.1.0). For a manual install, download `SubtleEffects-client-windows-x64.zip` from [Releases](https://github.com/sh-ayu/SubtleEffects/releases), extract the `SubtleEffects` folder into your instance's `mods` folder, and start the game.

## Effects

| Effect | When it appears |
| --- | --- |
| Fireflies | At night in the Overworld, above grass, ferns and flowers, while it isn't raining. They fade in at dusk and out before dawn. |
| Campfire embers | Above lit campfires. Soul campfires throw blue embers. |
| Fire embers | Above fire and soul fire. |
| Steam | Where lava touches water, and when water puts out lava or fire. |
| Feathers | When a chicken takes damage. |
| Zzz | Above sleeping players and mobs (not yourself). |
| Slime splats | Where a slime lands. They fade after a few seconds. |
| Anvil sparks | When an anvil is used or lands. |

## Settings

SubtleEffects creates `mods/SubtleEffects/config/config.json` when it first loads. Changes are picked up within about two seconds, without a restart. If you use ModMenuBE, the same settings are available there.

| Key | Default | Description |
| --- | --- | --- |
| `enabled` | `true` | Show all effects. |
| `textures` | `true` | Draw the pixel-art sprites. Turn off to draw plain shapes. |
| `density` | `1.0` | How often effects spawn, from 0 to 4. |
| `maxParticles` | `600` | Total particle limit, from 50 to 4000. |
| `radius` | `14` | How far around you blocks are searched, from 4 to 32. |
| `fireflies` | `true` | Fireflies at night. |
| `maxFireflies` | `90` | Firefly limit, from 0 to 300. |
| `campfireEmbers` | `true` | Embers from campfires. |
| `fireEmbers` | `true` | Embers from fire. |
| `lavaSteam` | `true` | Steam where lava meets water. |
| `chickenFeathers` | `true` | Feathers from hurt chickens. |
| `sleepingZzz` | `true` | Zzz above sleepers. |
| `slimeTrails` | `true` | Slime landing splats. |
| `anvilSparks` | `true` | Sparks from anvils. |
| `debug` | `false` | Write particle and source counts to the log every 5 seconds. |

If you notice a frame-rate drop, lower `density`, `radius` or `maxParticles`.

## Build

Use xmake 3.x and clang-cl from a Windows x64 development environment.

```powershell
xmake f -m release -y
xmake build -y
```

The mod is staged in `bin/SubtleEffects/`. To run the unit tests for the particle simulation:

```powershell
xmake f -m release -y --with_mod=false
xmake build -y subtleeffects_tests
xmake run subtleeffects_tests
```

## Credits and license

Inspired by [Subtle Effects](https://modrinth.com/mod/subtle-effects) for Java Edition by MincraftEinstein. This is an independent, unofficial Bedrock implementation written from scratch. It is not affiliated with or endorsed by the original authors, and it contains none of their code, textures or sounds.

SubtleEffects is available under the [MIT License](LICENSE). See [third-party notices](THIRD_PARTY_NOTICES.md) for linked components.

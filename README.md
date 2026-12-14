# DangerAlert — POEFixer Plugin (PoE 2 1.0+)

Real-time combat danger overlay built on the official **POEFixer Plugin SDK v6** (`IMGUI_VERSION 1.93.0`).

## Features
- **Hostile Projectiles:** Marks incoming enemy and boss projectiles (`Metadata/Projectiles/...`) and projects live velocity-based trajectory lines ahead of them.
- **Boss & Rare Skill Telegraphs + Per-Boss Attack Profiles:** Renders 3D ground **Cones**, **Beam/Charge Lines**, **Target Circles**, and **Boss Novas** via editable per-boss profiles (`config/boss_profiles.json`), with cast-start aim locking for bosses that omit `DestX/DestY` (e.g. `TavakaiDreamBoss -> BossAttack2`) plus an overhead cast label and top-center Boss Cast Alert banner.
- **Volatiles, Bombs & Timed Hazards:** Highlights non-GroundEffect hazards (volatiles, on-death explosions, orbs, beams, traps, Delirium bombs) with customizable comma-separated keywords.
- **Live Diagnostics & Discovery:** Inspect nearby projectile, boss animation, and hazard metadata paths live in-game inside the **Danger Alert** settings tab.

## Install
1. Download `DangerAlert.zip` from the latest [GitHub Release](https://github.com/kokochan7/DangerAlert/releases/latest) (or the GitHub Actions build artifact).
2. Extract it into your POEFixer root folder so it creates `Plugins\DangerAlert\DangerAlert.dll`.
3. Restart POEFixer and enable **Danger Alert** in **Plugins → Plugin Manager**.

## Build
Pushing to `main` builds `DangerAlert.dll` (Release | x64) via GitHub Actions on `windows-2022`. Pushing a `v*` tag (e.g. `v1.0.0`) automatically publishes a GitHub Release with `DangerAlert.zip` attached.

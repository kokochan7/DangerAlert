// File: Plugins/DangerAlert/src/DangerAlert.cpp
//
// DangerAlert v1.1.0 — POEFixer Plugin SDK v6
//
// Real-time danger overlay for Path of Exile 2 (1.0+):
//   1. Hostile Projectiles: tracks incoming enemy/boss projectiles with markers
//      and live velocity-projected trajectory lines.
//   2. Boss & Rare Skill Telegraphs + Per-Boss Attack Profiles:
//      - Reads PoE2 1.0 Actor animations and ActorAction (bit 0x800) target cells
//      - Renders 3D ground Cones, Beam/Charge Lines, Target Circles, and Boss Novas
//      - Locks cast direction at cast start (using DestX/DestY when available, or
//        locking boss -> player direction when a cone/melee cast omits Dest)
//      - Editable per-boss profile table persisted in config/boss_profiles.json
//   3. Volatiles, Bombs & Timed Hazards: highlights non-GroundEffect hostile
//      hazards (volatiles, on-death explosions, orbs, beams, traps, etc.).
//   4. Live Diagnostics & Discovery: inspect nearby projectile, boss, and hazard
//      paths/animations/flags/dest live + 1-click "+ Cone" profile creation.

#include "../../../POEFixer/plugin_sdk/PluginSDK.h"
#include <imgui.h>

#include "BossProfiles.h"
#include "DangerAlertSettings.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

std::string WideToLowerAscii(const std::wstring& ws) {
    std::string out;
    out.reserve(ws.size());
    for (wchar_t ch : ws) {
        if (ch >= 0 && ch < 128) {
            out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
        } else {
            out.push_back('?');
        }
    }
    return out;
}

std::string WideToAscii(const std::wstring& ws) {
    std::string out;
    out.reserve(ws.size());
    for (wchar_t ch : ws) {
        out.push_back((ch >= 0 && ch < 128) ? static_cast<char>(ch) : '?');
    }
    return out;
}

std::string ToLowerAscii(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<char>(std::tolower(c)));
    }
    return out;
}

std::string ShortPathName(const std::string& path) {
    if (path.empty()) return {};
    size_t slash = path.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? path : path.substr(slash + 1);
    size_t dot = base.find('.');
    if (dot != std::string::npos) base.resize(dot);
    size_t at = base.find('@');
    if (at != std::string::npos) base.resize(at);
    if (base.size() > 32) base.resize(32);
    return base;
}

std::string CleanAnimationLabel(const std::string& anim) {
    if (anim.empty()) return {};
    std::string out;
    out.reserve(anim.size());
    for (char c : anim) {
        if (c == '_') out.push_back(' ');
        else out.push_back(c);
    }
    if (out.size() > 36) out.resize(36);
    return out;
}

bool IsIdleOrMoveAnimation(const std::string& anim) {
    if (anim.empty()) return true;
    std::string low = ToLowerAscii(anim);
    if (low == "idle" || low == "run" || low == "walk" || low == "wait" ||
        low == "none" || low == "death" || low == "dead" || low == "stun" ||
        low == "hit" || low == "flinch" || low == "stand" || low == "spawn") {
        return true;
    }
    if (low.rfind("idle", 0) == 0 || low.rfind("run", 0) == 0 ||
        low.rfind("walk", 0) == 0 || low.rfind("death", 0) == 0 ||
        low.rfind("stun", 0) == 0 || low.rfind("hit_", 0) == 0) {
        return true;
    }
    return false;
}

std::vector<std::string> SplitKeywords(const std::string& csv) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < csv.size()) {
        size_t comma = csv.find(',', i);
        size_t end = (comma == std::string::npos) ? csv.size() : comma;
        while (i < end && std::isspace(static_cast<unsigned char>(csv[i]))) ++i;
        while (end > i && std::isspace(static_cast<unsigned char>(csv[end - 1]))) --end;
        if (end > i) {
            out.push_back(ToLowerAscii(csv.substr(i, end - i)));
        }
        if (comma == std::string::npos) break;
        i = comma + 1;
    }
    return out;
}

ImU32 ApplyOpacity(const ImVec4& c, float globalOpacity, float alphaScale = 1.0f) {
    ImVec4 copy = c;
    copy.w = std::clamp(copy.w * globalOpacity * alphaScale, 0.0f, 1.0f);
    return ImGui::ColorConvertFloat4ToU32(copy);
}

ImU32 DarkOutlineColor(float alpha) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(0.0f, 0.0f, 0.0f, std::clamp(alpha, 0.0f, 0.9f)));
}

void DrawOutlinedText(ImDrawList* dl, ImVec2 pos, ImU32 color, float opacity, const char* text) {
    if (!text || !text[0]) return;
    const ImU32 shadow = DarkOutlineColor(0.85f * opacity);
    dl->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), shadow, text);
    dl->AddText(ImVec2(pos.x - 1.0f, pos.y), shadow, text);
    dl->AddText(ImVec2(pos.x + 1.0f, pos.y), shadow, text);
    dl->AddText(ImVec2(pos.x, pos.y - 1.0f), shadow, text);
    dl->AddText(pos, color, text);
}

} // namespace

class DangerAlertPlugin : public PluginSDK::Plugin {
public:
    const char* GetName() const override { return "Danger Alert"; }
    bool        WantsOverlay() const override { return true; }

    void OnEnable(bool /*isGameAttached*/) override {
        if (ctx()->ImGuiContext) {
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        }
        m_s.Load(DirectoryPath());
        m_profiles = BossProfileStore::Load(DirectoryPath());
        RebuildKeywordCache();
        ClearTracking();

        // POEFixer classifies projectiles and spell/effect entities as
        // EntityState::Useless and omits them unless SetIncludeSleepingEntities(true).
        ctx()->Overlay.SetIncludeSleepingEntities(true);

        ctx()->Log.Info("DangerAlert 1.1.0 enabled");
    }

    void OnDisable() override {
        ctx()->Overlay.SetIncludeSleepingEntities(false);
        SaveSettings();
        ClearTracking();
        m_discovery.clear();
        ctx()->Log.Info("DangerAlert 1.1.0 disabled");
    }

    void SaveSettings() override {
        m_s.Save(DirectoryPath());
        BossProfileStore::Save(DirectoryPath(), m_profiles);
    }

    void DrawSettings() override {
        if (ctx()->ImGuiContext) {
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        }

        if (!HostCompatible()) {
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.35f, 1.0f),
                               "This POEFixer version is too old for Danger Alert.");
            return;
        }

        bool dirtySettings = false;
        bool dirtyProfiles = false;

        if (ImGui::CollapsingHeader("Boss & Rare Skill Telegraphs", ImGuiTreeNodeFlags_DefaultOpen)) {
            dirtySettings |= ImGui::Checkbox("Track Unique Boss skills##da_boss_on", &m_s.BossSkillsEnabled);
            dirtySettings |= ImGui::Checkbox("Track Rare Elite skills##da_rare_on", &m_s.RareSkillsEnabled);
            dirtySettings |= ImGui::Checkbox("Use per-boss Cone / Line / Circle / Nova profiles##da_prof_on", &m_s.UseBossProfiles);
            dirtySettings |= ImGui::Checkbox("Fallback directional cone when boss omits target coords##da_fb_cone", &m_s.FallbackConeWhenNoDest);
            dirtySettings |= ImGui::Checkbox("Fill telegraph shapes (translucent)##da_fill_tel", &m_s.FillTelegraphs);
            dirtySettings |= ImGui::Checkbox("Draw 3D target circle at skill destination##da_skill_circ", &m_s.ShowTargetCircle);
            dirtySettings |= ImGui::Checkbox("Draw aim line from boss to target##da_skill_line", &m_s.ShowAimLine);
            dirtySettings |= ImGui::Checkbox("Show skill/animation name above boss##da_skill_lbl", &m_s.ShowOverheadCastLabel);
            dirtySettings |= ImGui::Checkbox("Show top-center Boss Cast Alert banner##da_boss_ban", &m_s.ShowTopBossBanner);
            dirtySettings |= ImGui::SliderFloat("Fallback cone length##da_fb_len", &m_s.FallbackConeLength, 120.0f, 900.0f, "%.0f");
            dirtySettings |= ImGui::SliderFloat("Fallback cone angle##da_fb_ang", &m_s.FallbackConeAngleDeg, 20.0f, 150.0f, "%.0f deg");
            dirtySettings |= ImGui::SliderFloat("Default boss target radius##da_boss_rad", &m_s.BossTargetRadiusWorld, 40.0f, 320.0f, "%.0f");
            dirtySettings |= ImGui::SliderFloat("Default rare target radius##da_rare_rad", &m_s.RareTargetRadiusWorld, 40.0f, 240.0f, "%.0f");
            dirtySettings |= ImGui::SliderFloat("Telegraph line width (px)##da_skill_w", &m_s.SkillLineThicknessPx, 1.0f, 8.0f, "%.1f px");
            dirtySettings |= ImGui::ColorEdit4("Default boss skill colour##da_boss_col", &m_s.BossSkillColor.x);
            dirtySettings |= ImGui::ColorEdit4("Default rare skill colour##da_rare_col", &m_s.RareSkillColor.x);
        }

        if (ImGui::CollapsingHeader("Per-Boss Attack Profiles (Cone / Line / Circle / Nova)")) {
            ImGui::TextWrapped("Rules are checked top-to-bottom (first match wins). Use '*' to match any boss or animation. "
                               "For Cone: Size=Length, Param=Angle(deg). For Line: Size=Length, Param=Width. "
                               "For Circle/Nova: Size=Radius.");
            if (ImGui::Button("+ Add profile##da_prof_add")) {
                BossAttackProfile np;
                np.Name = "Custom Boss Attack";
                np.BossMatch = "*";
                np.AnimMatch = "BossAttack";
                np.Shape = TelegraphShape::Cone;
                np.Size = 460.0f;
                np.Param = 65.0f;
                np.Color = ImVec4(1.0f, 0.25f, 0.08f, 0.92f);
                m_profiles.insert(m_profiles.begin(), std::move(np));
                dirtyProfiles = true;
            }
            ImGui::SameLine();
            if (ImGui::Button("Restore default profiles##da_prof_rst")) {
                m_profiles = BossProfileStore::BuildDefaults();
                dirtyProfiles = true;
            }

            if (ImGui::BeginTable("##da_prof_tbl", 8,
                                  ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                  ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                                  ImVec2(0.0f, 260.0f))) {
                ImGui::TableSetupColumn("On",    ImGuiTableColumnFlags_WidthFixed, 28.0f);
                ImGui::TableSetupColumn("Col",   ImGuiTableColumnFlags_WidthFixed, 32.0f);
                ImGui::TableSetupColumn("Shape", ImGuiTableColumnFlags_WidthFixed, 72.0f);
                ImGui::TableSetupColumn("Boss match", ImGuiTableColumnFlags_WidthFixed, 110.0f);
                ImGui::TableSetupColumn("Anim match", ImGuiTableColumnFlags_WidthFixed, 115.0f);
                ImGui::TableSetupColumn("Size",  ImGuiTableColumnFlags_WidthFixed, 68.0f);
                ImGui::TableSetupColumn("Ang/W", ImGuiTableColumnFlags_WidthFixed, 68.0f);
                ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 86.0f);
                ImGui::TableHeadersRow();

                int moveUpIdx = -1;
                int moveDownIdx = -1;
                int deleteIdx = -1;
                const char* const shapeItems[] = { "Cone", "Line", "Circle", "Nova" };

                for (int i = 0; i < static_cast<int>(m_profiles.size()); ++i) {
                    BossAttackProfile& r = m_profiles[static_cast<size_t>(i)];
                    ImGui::PushID(i);
                    ImGui::TableNextRow();

                    ImGui::TableNextColumn();
                    dirtyProfiles |= ImGui::Checkbox("##on", &r.Enabled);

                    ImGui::TableNextColumn();
                    dirtyProfiles |= ImGui::ColorEdit4("##col", &r.Color.x,
                                                       ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_AlphaPreviewHalf);

                    ImGui::TableNextColumn();
                    int sh = static_cast<int>(r.Shape);
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::Combo("##sh", &sh, shapeItems, 4)) {
                        r.Shape = static_cast<TelegraphShape>(sh);
                        dirtyProfiles = true;
                    }

                    ImGui::TableNextColumn();
                    char bBuf[96] = {};
                    std::strncpy(bBuf, r.BossMatch.c_str(), sizeof(bBuf) - 1);
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::InputText("##bm", bBuf, sizeof(bBuf))) {
                        r.BossMatch = bBuf;
                        dirtyProfiles = true;
                    }

                    ImGui::TableNextColumn();
                    char aBuf[96] = {};
                    std::strncpy(aBuf, r.AnimMatch.c_str(), sizeof(aBuf) - 1);
                    ImGui::SetNextItemWidth(-1.0f);
                    if (ImGui::InputText("##am", aBuf, sizeof(aBuf))) {
                        r.AnimMatch = aBuf;
                        dirtyProfiles = true;
                    }

                    ImGui::TableNextColumn();
                    ImGui::SetNextItemWidth(-1.0f);
                    dirtyProfiles |= ImGui::DragFloat("##sz", &r.Size, 5.0f, 40.0f, 1200.0f, "%.0f");

                    ImGui::TableNextColumn();
                    ImGui::SetNextItemWidth(-1.0f);
                    if (r.Shape == TelegraphShape::Cone) {
                        dirtyProfiles |= ImGui::DragFloat("##pm", &r.Param, 1.0f, 15.0f, 180.0f, "%.0f deg");
                    } else if (r.Shape == TelegraphShape::Line) {
                        dirtyProfiles |= ImGui::DragFloat("##pm", &r.Param, 2.0f, 30.0f, 400.0f, "%.0f w");
                    } else {
                        ImGui::TextDisabled("-");
                    }

                    ImGui::TableNextColumn();
                    if (ImGui::SmallButton("^") && i > 0) moveUpIdx = i;
                    ImGui::SameLine();
                    if (ImGui::SmallButton("v") && i + 1 < static_cast<int>(m_profiles.size())) moveDownIdx = i;
                    ImGui::SameLine();
                    if (ImGui::SmallButton("X")) deleteIdx = i;

                    ImGui::PopID();
                }
                ImGui::EndTable();

                if (moveUpIdx > 0) {
                    std::swap(m_profiles[static_cast<size_t>(moveUpIdx)], m_profiles[static_cast<size_t>(moveUpIdx - 1)]);
                    dirtyProfiles = true;
                } else if (moveDownIdx >= 0 && moveDownIdx + 1 < static_cast<int>(m_profiles.size())) {
                    std::swap(m_profiles[static_cast<size_t>(moveDownIdx)], m_profiles[static_cast<size_t>(moveDownIdx + 1)]);
                    dirtyProfiles = true;
                } else if (deleteIdx >= 0) {
                    m_profiles.erase(m_profiles.begin() + deleteIdx);
                    dirtyProfiles = true;
                }
            }
        }

        if (ImGui::CollapsingHeader("Hostile Projectiles")) {
            dirtySettings |= ImGui::Checkbox("Enable projectile markers##da_proj_on", &m_s.ProjectilesEnabled);
            dirtySettings |= ImGui::Checkbox("Skip friendly/player projectiles##da_proj_hostile", &m_s.ProjOnlyHostile);
            dirtySettings |= ImGui::Checkbox("Show projected flight path##da_proj_traj", &m_s.ProjShowTrajectory);
            dirtySettings |= ImGui::Checkbox("Show projectile names##da_proj_lbl", &m_s.ProjShowLabels);
            dirtySettings |= ImGui::SliderFloat("Marker size (px)##da_proj_rad", &m_s.ProjMarkerRadiusPx, 3.0f, 20.0f, "%.1f px");
            dirtySettings |= ImGui::SliderFloat("Trajectory length (world)##da_proj_len", &m_s.ProjLineLengthWorld, 80.0f, 900.0f, "%.0f");
            dirtySettings |= ImGui::SliderFloat("Trajectory width (px)##da_proj_w", &m_s.ProjLineThicknessPx, 1.0f, 6.0f, "%.1f px");
            dirtySettings |= ImGui::ColorEdit4("Projectile colour##da_proj_col", &m_s.ProjColor.x);
            dirtySettings |= ImGui::ColorEdit4("Trajectory colour##da_proj_lcol", &m_s.ProjLineColor.x);
        }

        if (ImGui::CollapsingHeader("Volatiles, Bombs & Timed Hazards")) {
            dirtySettings |= ImGui::Checkbox("Enable volatile & hazard alerts##da_haz_on", &m_s.HazardsEnabled);
            dirtySettings |= ImGui::Checkbox("Show hazard names##da_haz_lbl", &m_s.HazardShowLabels);
            dirtySettings |= ImGui::Checkbox("Show movement line on chasing orbs##da_haz_traj", &m_s.HazardShowTrajectory);
            dirtySettings |= ImGui::SliderFloat("Hazard ring radius##da_haz_rad", &m_s.HazardRadiusWorld, 35.0f, 250.0f, "%.0f");
            dirtySettings |= ImGui::SliderFloat("Hazard outline width (px)##da_haz_w", &m_s.HazardThicknessPx, 1.0f, 6.0f, "%.1f px");
            dirtySettings |= ImGui::ColorEdit4("Hazard colour##da_haz_col", &m_s.HazardColor.x);

            if (!m_kwBufInit) {
                std::strncpy(m_kwBuf, m_s.CustomHazardKeywords.c_str(), sizeof(m_kwBuf) - 1);
                m_kwBuf[sizeof(m_kwBuf) - 1] = '\0';
                m_kwBufInit = true;
            }
            if (ImGui::InputText("Hazard keywords (comma-separated)##da_haz_kw", m_kwBuf, sizeof(m_kwBuf))) {
                m_s.CustomHazardKeywords = m_kwBuf;
                RebuildKeywordCache();
                dirtySettings = true;
            }
        }

        if (ImGui::CollapsingHeader("Visibility & Performance")) {
            dirtySettings |= ImGui::Checkbox("Only while game window is active##da_fg", &m_s.OnlyWhenForeground);
            dirtySettings |= ImGui::Checkbox("Hide in towns and hideouts##da_town", &m_s.HideInTownHideout);
            dirtySettings |= ImGui::Checkbox("Hide while POEFixer menu is open##da_menu", &m_s.HideWhenMenuVisible);
            int opacityPct = static_cast<int>(std::lround(m_s.GlobalOpacity * 100.0f));
            if (ImGui::SliderInt("Global opacity##da_op", &opacityPct, 15, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp)) {
                m_s.GlobalOpacity = static_cast<float>(opacityPct) / 100.0f;
                dirtySettings = true;
            }
            dirtySettings |= ImGui::SliderInt("Entity scan interval##da_scan", &m_s.ScanIntervalMs, 16, 250, "%d ms");
            dirtySettings |= ImGui::SliderFloat("Max tracking distance##da_range", &m_s.MaxRangeWorld, 800.0f, 4500.0f, "%.0f");
            dirtySettings |= ImGui::SliderInt("Max projectiles drawn##da_maxp", &m_s.MaxProjectiles, 10, 200);
            dirtySettings |= ImGui::SliderInt("Max hazards drawn##da_maxh", &m_s.MaxHazards, 5, 100);
            dirtySettings |= ImGui::SliderInt("Circle smoothness##da_seg", &m_s.CircleSegments, 12, 40, "%d pts");

            if (ImGui::Button("Reset settings defaults##da_reset")) {
                m_s.ResetDefaults();
                std::strncpy(m_kwBuf, m_s.CustomHazardKeywords.c_str(), sizeof(m_kwBuf) - 1);
                m_kwBuf[sizeof(m_kwBuf) - 1] = '\0';
                RebuildKeywordCache();
                dirtySettings = true;
            }
        }

        if (ImGui::CollapsingHeader("Diagnostics & Live Discovery", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::Text("State: InGame=%d  FG=%d  Town=%d  ScanEntities=%d  LastScan=%.2f ms",
                        ctx()->Game.IsInGame() ? 1 : 0,
                        ctx()->Game.IsForeground() ? 1 : 0,
                        ctx()->Game.IsTownOrHideout() ? 1 : 0,
                        m_lastScanEntityCount,
                        m_lastScanMs);
            ImGui::Text("Tracked: %zu proj, %zu bosses/rares, %zu hazards | Drawn: %dP / %dM / %dH",
                        m_projectiles.size(), m_monsters.size(), m_hazards.size(),
                        m_drawnProj, m_drawnMonsters, m_drawnHazards);

            ImGui::Checkbox("Test ring on player##da_test_ring", &m_testRingOnPlayer);
            ImGui::SameLine();
            ImGui::Checkbox("Discover nearby##da_disc", &m_discoverEnabled);
            ImGui::SameLine();
            ImGui::Checkbox("Log ALL paths##da_disc_all", &m_discoverAll);
            ImGui::SameLine();
            if (ImGui::Button("Clear##da_disc_clr")) {
                m_discovery.clear();
            }

            if (m_discoverEnabled) {
                if (m_discovery.empty()) {
                    ImGui::TextDisabled("Nothing seen yet. Enter a combat zone to populate.");
                } else if (ImGui::BeginTable("##da_disc_tbl", 5,
                                             ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                             ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable,
                                             ImVec2(0.0f, 220.0f))) {
                    ImGui::TableSetupColumn("Kind",       ImGuiTableColumnFlags_WidthFixed, 68.0f);
                    ImGui::TableSetupColumn("React",      ImGuiTableColumnFlags_WidthFixed, 42.0f);
                    ImGui::TableSetupColumn("Anim/Flags/Dest", ImGuiTableColumnFlags_WidthFixed, 210.0f);
                    ImGui::TableSetupColumn("Metadata Path",   ImGuiTableColumnFlags_WidthStretch);
                    ImGui::TableSetupColumn("Add",        ImGuiTableColumnFlags_WidthFixed, 62.0f);
                    ImGui::TableHeadersRow();

                    int rowId = 0;
                    for (const auto& kv : m_discovery) {
                        const DiscoveryEntry& d = kv.second;
                        ImGui::PushID(rowId++);
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(d.Kind.c_str());
                        ImGui::TableNextColumn();
                        ImGui::Text("%d", d.Reaction);
                        ImGui::TableNextColumn();
                        if (!d.LastAnim.empty() || d.LastFlags != 0) {
                            ImGui::Text("%s (0x%X %d,%d)", d.LastAnim.c_str(), d.LastFlags, d.LastDestX, d.LastDestY);
                        } else {
                            ImGui::TextDisabled("-");
                        }
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(d.Path.c_str());
                        ImGui::TableNextColumn();
                        if ((d.Kind == "Boss" || d.Kind == "Rare") && !d.LastAnim.empty()) {
                            if (ImGui::SmallButton("+ Cone")) {
                                BossAttackProfile np;
                                np.Name = ShortPathName(d.Path) + " " + d.LastAnim;
                                np.BossMatch = ShortPathName(d.Path);
                                np.AnimMatch = d.LastAnim;
                                np.Shape = TelegraphShape::Cone;
                                np.Size = 480.0f;
                                np.Param = 68.0f;
                                np.Color = ImVec4(0.12f, 1.0f, 0.48f, 0.94f);
                                m_profiles.insert(m_profiles.begin(), std::move(np));
                                dirtyProfiles = true;
                            }
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndTable();
                }
            }
        }

        if (dirtySettings) m_s.Save(DirectoryPath());
        if (dirtyProfiles) BossProfileStore::Save(DirectoryPath(), m_profiles);
    }

    void DrawUI() override {
        m_drawnProj = 0;
        m_drawnMonsters = 0;
        m_drawnHazards = 0;

        if (!HostCompatible()) return;
        if (!ctx()->Game.IsInGame()) return;
        if (m_s.OnlyWhenForeground && !ctx()->Game.IsForeground()) return;
        if (m_s.HideInTownHideout && ctx()->Game.IsTownOrHideout()) return;
        if (m_s.HideWhenMenuVisible && ctx()->Game.IsMenuVisible()) return;

        if (ctx()->ImGuiContext) {
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(ctx()->ImGuiContext));
        }

        const uint64_t areaCounter = ctx()->Game.GetAreaChangeCounter();
        if (areaCounter != m_lastAreaCounter) {
            m_lastAreaCounter = areaCounter;
            ClearTracking();
        }

        const float conv = ResolveWorldToGrid();

        const auto now = std::chrono::steady_clock::now();
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_lastScanTime).count();
        if (elapsedMs >= m_s.ScanIntervalMs) {
            m_lastScanTime = now;
            RunEntityScan(conv);
        }

        ImDrawList* dl = ImGui::GetForegroundDrawList();
        if (!dl) dl = ImGui::GetBackgroundDrawList();
        if (!dl) return;

        const float timeSec = std::chrono::duration<float>(now.time_since_epoch()).count();

        // Fresh player world position for cast-start aim locking & test ring
        float playerX = 0.0f, playerY = 0.0f, playerZ = 0.0f;
        bool havePlayerPos = false;
        const PluginSDK::Entity player = ctx()->Entities.GetPlayer();
        if (player.IsValid) {
            playerX = player.WorldX;
            playerY = player.WorldY;
            playerZ = player.WorldZ;
            if (player.Components.Render != 0) {
                const PluginSDK::Render pr = ctx()->Components.ReadRender(player.Components.Render);
                if (pr.Valid) { playerX = pr.WorldX; playerY = pr.WorldY; playerZ = pr.WorldZ; }
            }
            if (playerX == 0.0f && playerY == 0.0f) {
                playerX = player.GridPositionX * conv;
                playerY = player.GridPositionY * conv;
            }
            havePlayerPos = (playerX != 0.0f || playerY != 0.0f);
        }

        if (m_testRingOnPlayer && havePlayerPos) {
            DrawWorldCircle(dl, playerX, playerY, playerZ, 120.0f, ImVec4(0.1f, 1.0f, 0.3f, 0.95f), 3.0f, true);
        }

        if (m_s.HazardsEnabled) {
            RenderHazards(dl, timeSec);
        }
        if (m_s.BossSkillsEnabled || m_s.RareSkillsEnabled || m_discoverEnabled) {
            RenderMonsterSkills(dl, conv, timeSec, havePlayerPos, playerX, playerY);
        }
        if (m_s.ProjectilesEnabled) {
            RenderProjectiles(dl);
        }
    }

private:
    struct TrackedProjectile {
        uint32_t    Id = 0;
        uintptr_t   RenderAddr = 0;
        uintptr_t   PositionedAddr = 0;
        float       X = 0.0f, Y = 0.0f, Z = 0.0f;
        bool        HasPos = false;
        float       VelX = 0.0f, VelY = 0.0f;
        bool        HasVelocity = false;
        std::string Label;
        uint64_t    LastSeenScan = 0;
    };

    struct TrackedMonster {
        uint32_t    Id = 0;
        uintptr_t   RenderAddr = 0;
        uintptr_t   ActorAddr = 0;
        uintptr_t   LifeAddr = 0;
        int         Rarity = 0;
        float       X = 0.0f, Y = 0.0f, Z = 0.0f;
        float       TerrainH = 0.0f;
        float       ModelBoundsZ = 0.0f;
        float       CastDirX = 1.0f, CastDirY = 0.0f;
        bool        HasCastDir = false;
        std::string ActiveAnim;
        std::string Label;
        std::string Path;
        std::string PathLower;
        uint64_t    LastSeenScan = 0;
    };

    struct TrackedHazard {
        uint32_t    Id = 0;
        uintptr_t   RenderAddr = 0;
        float       X = 0.0f, Y = 0.0f, Z = 0.0f;
        bool        HasPos = false;
        float       VelX = 0.0f, VelY = 0.0f;
        bool        HasVelocity = false;
        std::string Label;
        uint64_t    LastSeenScan = 0;
    };

    struct DiscoveryEntry {
        std::string Kind;
        std::string Path;
        int         Reaction = 0;
        std::string LastAnim;
        int         LastFlags = 0;
        int         LastDestX = 0;
        int         LastDestY = 0;
    };

    void ClearTracking() {
        for (const auto& kv : m_projectiles) ctx()->Entities.Unwatch(kv.first);
        for (const auto& kv : m_monsters)    ctx()->Entities.Unwatch(kv.first);
        for (const auto& kv : m_hazards)     ctx()->Entities.Unwatch(kv.first);
        m_projectiles.clear();
        m_monsters.clear();
        m_hazards.clear();
    }

    void RebuildKeywordCache() {
        m_hazardKeywords = SplitKeywords(m_s.CustomHazardKeywords);
    }

    float ResolveWorldToGrid() const {
        const float c = ctx()->Terrain.GetWorldToGridConvertor();
        return (c > 1.0f && c < 100.0f) ? c : 10.869565f;
    }

    bool MatchesHazardKeyword(const std::string& pathLower) const {
        for (const std::string& kw : m_hazardKeywords) {
            if (!kw.empty() && pathLower.find(kw) != std::string::npos) return true;
        }
        return false;
    }

    bool IsFriendlyEntity(const PluginSDK::Entity& e) const {
        if (e.EntityState == PluginSDK::EntityState::MonsterFriendly) return true;
        if (e.Components.Positioned != 0) {
            const PluginSDK::Positioned pos = ctx()->Components.ReadPositioned(e.Components.Positioned);
            if (pos.Valid) return pos.IsFriendly;
        }
        return (e.Reaction == 1);
    }

    void RecordDiscovery(const char* kind, const std::string& path, int reaction,
                         const std::string& anim = {}, int flags = 0, int dx = 0, int dy = 0) {
        if (!m_discoverEnabled || path.empty()) return;
        const std::string key = (std::string(kind) == "Boss" || std::string(kind) == "Rare") && !anim.empty()
                                    ? (path + "|" + anim)
                                    : path;
        auto it = m_discovery.find(key);
        if (it == m_discovery.end()) {
            if (m_discovery.size() >= 300) return;
            DiscoveryEntry d;
            d.Kind = kind;
            d.Path = path;
            d.Reaction = reaction;
            d.LastAnim = anim;
            d.LastFlags = flags;
            d.LastDestX = dx;
            d.LastDestY = dy;
            m_discovery.emplace(key, std::move(d));
        } else {
            if (!anim.empty()) it->second.LastAnim = anim;
            if (flags != 0)    it->second.LastFlags = flags;
            if (dx != 0 || dy != 0) { it->second.LastDestX = dx; it->second.LastDestY = dy; }
        }
    }

    void RunEntityScan(float conv) {
        const auto t0 = std::chrono::steady_clock::now();
        ++m_scanSeq;
        int totalSeen = 0;

        const PluginSDK::Entity player = ctx()->Entities.GetPlayer();
        float px = player.WorldX;
        float py = player.WorldY;
        if (player.IsValid && px == 0.0f && py == 0.0f) {
            px = player.GridPositionX * conv;
            py = player.GridPositionY * conv;
        }
        const bool havePlayer = player.IsValid && (px != 0.0f || py != 0.0f);
        const float maxRangeSq = m_s.MaxRangeWorld * m_s.MaxRangeWorld;

        ctx()->Entities.Enumerate([&](const PluginSDK::Entity& e) -> bool {
            ++totalSeen;
            if (!e.IsValid || e.IsSleeping) return true;
            if (e.EntityState == PluginSDK::EntityState::MonsterFriendly) return true;

            switch (e.EntityType) {
                case PluginSDK::EntityType::Chest:
                case PluginSDK::EntityType::NPC:
                case PluginSDK::EntityType::Player:
                case PluginSDK::EntityType::Shrine:
                case PluginSDK::EntityType::Item:
                case PluginSDK::EntityType::AreaTransition:
                case PluginSDK::EntityType::ExpeditionMarker:
                case PluginSDK::EntityType::ExpeditionRemnant:
                case PluginSDK::EntityType::AzmeriWisp:
                    return true;
                default:
                    break;
            }

            float ex = e.WorldX;
            float ey = e.WorldY;
            if (ex == 0.0f && ey == 0.0f && (e.GridPositionX != 0.0f || e.GridPositionY != 0.0f)) {
                ex = e.GridPositionX * conv;
                ey = e.GridPositionY * conv;
            }
            const bool havePos = (ex != 0.0f || ey != 0.0f);
            if (havePlayer && havePos) {
                const float dx = ex - px;
                const float dy = ey - py;
                if (dx * dx + dy * dy > maxRangeSq) return true;
            }

            // 1. Bosses (Rarity 3) & Rares (Rarity 2)
            if (e.EntityType == PluginSDK::EntityType::Monster) {
                if (e.Rarity >= 2 &&
                    e.EntityState != PluginSDK::EntityState::PinnacleBossHidden &&
                    (e.MaxHP <= 0 || e.CurrentHP > 0)) {
                    const bool wantThis = (e.Rarity >= 3 && m_s.BossSkillsEnabled) ||
                                          (e.Rarity == 2 && m_s.RareSkillsEnabled);
                    if ((wantThis || m_discoverEnabled) && !IsFriendlyEntity(e)) {
                        auto it = m_monsters.find(e.Id);
                        if (it == m_monsters.end()) {
                            if (static_cast<int>(m_monsters.size()) < m_s.MaxMonsters) {
                                ctx()->Entities.Watch(e.Id);
                                TrackedMonster m;
                                m.Id           = e.Id;
                                m.Path         = WideToAscii(e.Path);
                                m.PathLower    = ToLowerAscii(m.Path);
                                m.Label        = ShortPathName(m.Path);
                                m.RenderAddr   = e.Components.Render ? e.Components.Render : e.RenderComponentAddress;
                                m.ActorAddr    = e.Components.Actor;
                                m.LifeAddr     = e.Components.Life;
                                m.Rarity       = e.Rarity;
                                m.X            = ex;
                                m.Y            = ey;
                                m.Z            = e.WorldZ;
                                m.TerrainH     = e.TerrainHeight;
                                m.ModelBoundsZ = e.ModelBoundsZ;
                                m.LastSeenScan = m_scanSeq;
                                m_monsters.emplace(e.Id, std::move(m));
                            }
                        } else {
                            TrackedMonster& m = it->second;
                            if (e.Components.Render) m.RenderAddr = e.Components.Render;
                            else if (e.RenderComponentAddress && !m.RenderAddr) m.RenderAddr = e.RenderComponentAddress;
                            if (e.Components.Actor)  m.ActorAddr  = e.Components.Actor;
                            if (e.Components.Life)   m.LifeAddr   = e.Components.Life;
                            m.Rarity       = e.Rarity;
                            m.LastSeenScan = m_scanSeq;
                        }
                    }
                }
            }

            if (e.Path.empty()) return true;
            const std::string pathLow = WideToLowerAscii(e.Path);

            if (m_discoverEnabled && m_discoverAll) {
                RecordDiscovery("Entity", WideToAscii(e.Path), e.Reaction);
            }

            // 2. Hostile Projectiles
            if (m_s.ProjectilesEnabled &&
                (pathLow.find("/projectiles/") != std::string::npos ||
                 pathLow.find("projectile") != std::string::npos)) {
                if (!m_s.ProjOnlyHostile || !IsFriendlyEntity(e)) {
                    auto it = m_projectiles.find(e.Id);
                    if (it == m_projectiles.end()) {
                        if (static_cast<int>(m_projectiles.size()) < m_s.MaxProjectiles) {
                            ctx()->Entities.Watch(e.Id);
                            TrackedProjectile p;
                            p.Id             = e.Id;
                            p.RenderAddr     = e.Components.Render ? e.Components.Render : e.RenderComponentAddress;
                            p.PositionedAddr = e.Components.Positioned;
                            p.X              = ex;
                            p.Y              = ey;
                            p.Z              = e.WorldZ;
                            p.HasPos         = havePos;
                            p.Label          = ShortPathName(WideToAscii(e.Path));
                            p.LastSeenScan   = m_scanSeq;
                            m_projectiles.emplace(e.Id, std::move(p));
                        }
                    } else {
                        if (e.Components.Render) it->second.RenderAddr = e.Components.Render;
                        else if (e.RenderComponentAddress && !it->second.RenderAddr) it->second.RenderAddr = e.RenderComponentAddress;
                        it->second.LastSeenScan = m_scanSeq;
                    }
                    RecordDiscovery("Projectile", WideToAscii(e.Path), e.Reaction);
                }
                return true;
            }

            // 3. Volatiles, Bombs & Timed Hazards
            if (m_s.HazardsEnabled) {
                const bool isGroundPatch =
                    pathLow.find("ground_effects") != std::string::npos ||
                    pathLow.find("servergroundeffect") != std::string::npos;
                if (!isGroundPatch) {
                    const bool isDeliriumBomb = (e.EntityType == PluginSDK::EntityType::DeliriumBomb);
                    const bool isKeywordMatch = MatchesHazardKeyword(pathLow);
                    const bool isTimedHostile = (e.Components.DiesAfterTime != 0 &&
                                                 e.EntityType != PluginSDK::EntityType::Monster &&
                                                 e.Reaction < 0);
                    if (isDeliriumBomb || isKeywordMatch || isTimedHostile) {
                        if (e.EntityType == PluginSDK::EntityType::Monster &&
                            e.Rarity >= 2 && !isDeliriumBomb &&
                            pathLow.find("volatile") == std::string::npos &&
                            pathLow.find("bomb") == std::string::npos) {
                            return true;
                        }
                        if (!IsFriendlyEntity(e)) {
                            auto it = m_hazards.find(e.Id);
                            if (it == m_hazards.end()) {
                                if (static_cast<int>(m_hazards.size()) < m_s.MaxHazards) {
                                    ctx()->Entities.Watch(e.Id);
                                    TrackedHazard h;
                                    h.Id           = e.Id;
                                    h.RenderAddr   = e.Components.Render ? e.Components.Render : e.RenderComponentAddress;
                                    h.X            = ex;
                                    h.Y            = ey;
                                    h.Z            = e.WorldZ;
                                    h.HasPos       = havePos;
                                    h.Label        = ShortPathName(WideToAscii(e.Path));
                                    h.LastSeenScan = m_scanSeq;
                                    m_hazards.emplace(e.Id, std::move(h));
                                }
                            } else {
                                if (e.Components.Render) it->second.RenderAddr = e.Components.Render;
                                else if (e.RenderComponentAddress && !it->second.RenderAddr) it->second.RenderAddr = e.RenderComponentAddress;
                                it->second.LastSeenScan = m_scanSeq;
                            }
                            RecordDiscovery("Hazard", WideToAscii(e.Path), e.Reaction);
                        }
                    }
                }
            }

            return true;
        });

        for (auto it = m_projectiles.begin(); it != m_projectiles.end(); ) {
            if (it->second.LastSeenScan != m_scanSeq) {
                ctx()->Entities.Unwatch(it->first);
                it = m_projectiles.erase(it);
            } else ++it;
        }
        for (auto it = m_monsters.begin(); it != m_monsters.end(); ) {
            if (it->second.LastSeenScan != m_scanSeq) {
                ctx()->Entities.Unwatch(it->first);
                it = m_monsters.erase(it);
            } else ++it;
        }
        for (auto it = m_hazards.begin(); it != m_hazards.end(); ) {
            if (it->second.LastSeenScan != m_scanSeq) {
                ctx()->Entities.Unwatch(it->first);
                it = m_hazards.erase(it);
            } else ++it;
        }

        m_lastScanEntityCount = totalSeen;
        const auto t1 = std::chrono::steady_clock::now();
        m_lastScanMs = std::chrono::duration<float, std::milli>(t1 - t0).count();
    }

    // Projects a 3D ground circle
    void DrawWorldCircle(ImDrawList* dl, float wx, float wy, float wz, float radiusWorld,
                         const ImVec4& color, float thickness, bool fill) {
        const int segs = std::clamp(m_s.CircleSegments, 12, 48);
        ImVec2 pts[49];
        int validCount = 0;
        for (int i = 0; i < segs; ++i) {
            const float a = (2.0f * kPi * static_cast<float>(i)) / static_cast<float>(segs);
            const float px = wx + std::cos(a) * radiusWorld;
            const float py = wy + std::sin(a) * radiusWorld;
            float sx = 0.0f, sy = 0.0f;
            if (!ctx()->Render.WorldToScreen(px, py, wz, sx, sy)) continue;
            pts[validCount++] = ImVec2(sx, sy);
        }
        if (validCount < 3) return;

        if (fill) {
            dl->AddConvexPolyFilled(pts, validCount, ApplyOpacity(color, m_s.GlobalOpacity, 0.24f));
        }
        dl->AddPolyline(pts, validCount, DarkOutlineColor(0.75f * m_s.GlobalOpacity),
                        ImDrawFlags_Closed, thickness + 2.0f);
        dl->AddPolyline(pts, validCount, ApplyOpacity(color, m_s.GlobalOpacity, 1.0f),
                        ImDrawFlags_Closed, thickness);
    }

    // Projects a 3D ground directional cone/wedge starting at (wx, wy, wz) along (dirX, dirY)
    void DrawWorldCone(ImDrawList* dl, float wx, float wy, float wz,
                       float dirX, float dirY, float lengthWorld, float fullAngleDeg,
                       const ImVec4& color, float thickness, bool fill) {
        const float baseAngle = std::atan2(dirY, dirX);
        const float halfRad = std::clamp(fullAngleDeg, 10.0f, 180.0f) * 0.5f * kDegToRad;
        const int arcSegs = std::clamp(m_s.CircleSegments, 12, 36);

        ImVec2 pts[40];
        int n = 0;
        float ox = 0.0f, oy = 0.0f;
        if (!ctx()->Render.WorldToScreen(wx, wy, wz, ox, oy)) return;
        pts[n++] = ImVec2(ox, oy);

        for (int i = 0; i <= arcSegs && n < 40; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(arcSegs);
            const float a = baseAngle - halfRad + (2.0f * halfRad) * t;
            const float px = wx + std::cos(a) * lengthWorld;
            const float py = wy + std::sin(a) * lengthWorld;
            float sx = 0.0f, sy = 0.0f;
            if (!ctx()->Render.WorldToScreen(px, py, wz, sx, sy)) continue;
            pts[n++] = ImVec2(sx, sy);
        }
        if (n < 3) return;

        if (fill) {
            // Triangle fan from apex (always convex for <= 180 deg)
            const ImU32 fillCol = ApplyOpacity(color, m_s.GlobalOpacity, 0.26f);
            for (int i = 1; i + 1 < n; ++i) {
                dl->AddTriangleFilled(pts[0], pts[i], pts[i + 1], fillCol);
            }
        }
        dl->AddPolyline(pts, n, DarkOutlineColor(0.80f * m_s.GlobalOpacity),
                        ImDrawFlags_Closed, thickness + 2.5f);
        dl->AddPolyline(pts, n, ApplyOpacity(color, m_s.GlobalOpacity, 1.0f),
                        ImDrawFlags_Closed, thickness);

        // Subtle centerline showing exact aim axis
        float cx = 0.0f, cy = 0.0f;
        if (ctx()->Render.WorldToScreen(wx + dirX * lengthWorld, wy + dirY * lengthWorld, wz, cx, cy)) {
            dl->AddLine(pts[0], ImVec2(cx, cy), ApplyOpacity(color, m_s.GlobalOpacity, 0.65f), 1.5f);
        }
    }

    // Projects a 3D ground rectangular corridor / beam starting at (wx, wy, wz) along (dirX, dirY)
    void DrawWorldLineBox(ImDrawList* dl, float wx, float wy, float wz,
                          float dirX, float dirY, float lengthWorld, float widthWorld,
                          const ImVec4& color, float thickness, bool fill) {
        const float halfW = (std::max)(widthWorld * 0.5f, 15.0f);
        const float perpX = -dirY * halfW;
        const float perpY =  dirX * halfW;
        const float endX  = wx + dirX * lengthWorld;
        const float endY  = wy + dirY * lengthWorld;

        const float corners[4][2] = {
            { wx   + perpX, wy   + perpY },
            { endX + perpX, endY + perpY },
            { endX - perpX, endY - perpY },
            { wx   - perpX, wy   - perpY },
        };
        ImVec2 pts[4];
        for (int i = 0; i < 4; ++i) {
            if (!ctx()->Render.WorldToScreen(corners[i][0], corners[i][1], wz, pts[i].x, pts[i].y)) {
                return;
            }
        }
        if (fill) {
            dl->AddConvexPolyFilled(pts, 4, ApplyOpacity(color, m_s.GlobalOpacity, 0.28f));
        }
        dl->AddPolyline(pts, 4, DarkOutlineColor(0.80f * m_s.GlobalOpacity),
                        ImDrawFlags_Closed, thickness + 2.5f);
        dl->AddPolyline(pts, 4, ApplyOpacity(color, m_s.GlobalOpacity, 1.0f),
                        ImDrawFlags_Closed, thickness);

        float sx0 = 0.0f, sy0 = 0.0f, sx1 = 0.0f, sy1 = 0.0f;
        if (ctx()->Render.WorldToScreen(wx, wy, wz, sx0, sy0) &&
            ctx()->Render.WorldToScreen(endX, endY, wz, sx1, sy1)) {
            dl->AddLine(ImVec2(sx0, sy0), ImVec2(sx1, sy1),
                        ApplyOpacity(color, m_s.GlobalOpacity, 0.70f), 1.5f);
        }
    }

    void RenderProjectiles(ImDrawList* dl) {
        for (auto& kv : m_projectiles) {
            if (m_drawnProj >= m_s.MaxProjectiles) break;
            TrackedProjectile& p = kv.second;

            if (p.RenderAddr == 0) {
                if (auto wc = ctx()->Entities.GetWatchedComponents(p.Id)) {
                    p.RenderAddr = wc->Render;
                    if (wc->Positioned) p.PositionedAddr = wc->Positioned;
                }
            }

            if (p.RenderAddr != 0) {
                const PluginSDK::Render r = ctx()->Components.ReadRender(p.RenderAddr);
                if (r.Valid) {
                    if (p.HasPos) {
                        const float dx = r.WorldX - p.X;
                        const float dy = r.WorldY - p.Y;
                        const float distSq = dx * dx + dy * dy;
                        if (distSq > 0.25f && distSq < 500000.0f) {
                            const float invLen = 1.0f / std::sqrt(distSq);
                            const float nx = dx * invLen;
                            const float ny = dy * invLen;
                            if (!p.HasVelocity) {
                                p.VelX = nx;
                                p.VelY = ny;
                                p.HasVelocity = true;
                            } else {
                                p.VelX = p.VelX * 0.65f + nx * 0.35f;
                                p.VelY = p.VelY * 0.65f + ny * 0.35f;
                                const float vlen = std::hypot(p.VelX, p.VelY);
                                if (vlen > 0.001f) { p.VelX /= vlen; p.VelY /= vlen; }
                            }
                        }
                    }
                    p.X = r.WorldX;
                    p.Y = r.WorldY;
                    p.Z = r.WorldZ;
                    p.HasPos = true;
                }
            }

            if (!p.HasPos) continue;
            float sx = 0.0f, sy = 0.0f;
            if (!ctx()->Render.WorldToScreen(p.X, p.Y, p.Z, sx, sy)) continue;
            ++m_drawnProj;

            if (m_s.ProjShowTrajectory && p.HasVelocity) {
                const float ex = p.X + p.VelX * m_s.ProjLineLengthWorld;
                const float ey = p.Y + p.VelY * m_s.ProjLineLengthWorld;
                float esx = 0.0f, esy = 0.0f;
                if (ctx()->Render.WorldToScreen(ex, ey, p.Z, esx, esy)) {
                    dl->AddLine(ImVec2(sx, sy), ImVec2(esx, esy),
                                DarkOutlineColor(0.7f * m_s.GlobalOpacity),
                                m_s.ProjLineThicknessPx + 2.0f);
                    dl->AddLine(ImVec2(sx, sy), ImVec2(esx, esy),
                                ApplyOpacity(m_s.ProjLineColor, m_s.GlobalOpacity),
                                m_s.ProjLineThicknessPx);
                    dl->AddCircleFilled(ImVec2(esx, esy), m_s.ProjLineThicknessPx + 1.5f,
                                        ApplyOpacity(m_s.ProjLineColor, m_s.GlobalOpacity));
                }
            }

            const float rad = m_s.ProjMarkerRadiusPx;
            dl->AddCircleFilled(ImVec2(sx, sy), rad + 2.0f, DarkOutlineColor(0.85f * m_s.GlobalOpacity));
            dl->AddCircleFilled(ImVec2(sx, sy), rad, ApplyOpacity(m_s.ProjColor, m_s.GlobalOpacity));
            dl->AddCircle(ImVec2(sx, sy), rad + 3.0f, ApplyOpacity(m_s.ProjColor, m_s.GlobalOpacity, 0.7f), 16, 1.5f);

            if (m_s.ProjShowLabels && !p.Label.empty()) {
                DrawOutlinedText(dl, ImVec2(sx + rad + 5.0f, sy - 7.0f),
                                 ApplyOpacity(m_s.ProjColor, m_s.GlobalOpacity),
                                 m_s.GlobalOpacity, p.Label.c_str());
            }
        }
    }

    void RenderMonsterSkills(ImDrawList* dl, float conv, float timeSec,
                             bool havePlayerPos, float playerX, float playerY) {
        std::string topBossBannerText;
        ImVec4 topBannerColor = m_s.BossSkillColor;

        for (auto& kv : m_monsters) {
            if (m_drawnMonsters >= m_s.MaxMonsters) break;
            TrackedMonster& m = kv.second;

            if (m.ActorAddr == 0 || m.RenderAddr == 0 || m.LifeAddr == 0) {
                if (auto wc = ctx()->Entities.GetWatchedComponents(m.Id)) {
                    if (wc->Render) m.RenderAddr = wc->Render;
                    if (wc->Actor)  m.ActorAddr  = wc->Actor;
                    if (wc->Life)   m.LifeAddr   = wc->Life;
                }
            }

            const bool isBoss = (m.Rarity >= 3);
            if (isBoss && !m_s.BossSkillsEnabled && !m_discoverEnabled) continue;
            if (!isBoss && !m_s.RareSkillsEnabled && !m_discoverEnabled) continue;

            if (m.LifeAddr != 0) {
                const PluginSDK::Life life = ctx()->Components.ReadLife(m.LifeAddr);
                if (life.Valid && life.Health.Total > 0 && life.Health.Current <= 0) continue;
            }

            if (m.RenderAddr != 0) {
                const PluginSDK::Render r = ctx()->Components.ReadRender(m.RenderAddr);
                if (r.Valid) {
                    m.X = r.WorldX;
                    m.Y = r.WorldY;
                    m.Z = r.WorldZ;
                    m.TerrainH = r.TerrainHeight;
                    m.ModelBoundsZ = r.ModelBoundsZ;
                }
            }

            if (m.ActorAddr == 0) continue;

            const PluginSDK::Actor actor = ctx()->Components.ReadActor(m.ActorAddr);
            const PluginSDK::ActorAction action = ctx()->Components.ReadActorAction(m.ActorAddr);

            const bool usingAbility = action.Valid && action.IsUsingAbility();
            const std::string curAnim = actor.Valid ? actor.AnimationName : std::string();
            const bool attackAnim   = !IsIdleOrMoveAnimation(curAnim);

            if (m_discoverEnabled) {
                RecordDiscovery(isBoss ? "Boss" : "Rare", m.Path, -1,
                                curAnim,
                                action.Valid ? action.Flags : 0,
                                action.Valid ? action.DestX : 0,
                                action.Valid ? action.DestY : 0);
            }

            if ((isBoss && !m_s.BossSkillsEnabled) || (!isBoss && !m_s.RareSkillsEnabled)) continue;
            if (!usingAbility && !attackAnim) {
                m.ActiveAnim.clear();
                m.HasCastDir = false;
                continue;
            }

            ++m_drawnMonsters;

            // Compute skill destination world point when available
            const bool hasDest = action.Valid && (action.DestX != 0 || action.DestY != 0);
            float tx = m.X, ty = m.Y, tz = m.Z;
            bool destFarFromBoss = false;
            if (hasDest) {
                tx = static_cast<float>(action.DestX) * conv;
                ty = static_cast<float>(action.DestY) * conv;
                const float destH = ctx()->Terrain.GetTerrainHeight(action.DestX, action.DestY);
                if (destH != 0.0f && m.TerrainH != 0.0f) {
                    const float sign = (std::fabs(m.Z - m.TerrainH) <= std::fabs(m.Z + m.TerrainH)) ? 1.0f : -1.0f;
                    tz = m.Z + (destH - m.TerrainH) * sign;
                }
                const float ddx = tx - m.X;
                const float ddy = ty - m.Y;
                const float dlen = std::hypot(ddx, ddy);
                if (dlen > 15.0f) {
                    m.CastDirX = ddx / dlen;
                    m.CastDirY = ddy / dlen;
                    m.HasCastDir = true;
                    destFarFromBoss = true;
                }
            }

            // Lock cast direction toward player at cast start when boss omits DestX/DestY
            const bool newCast = (curAnim != m.ActiveAnim);
            if (newCast) {
                m.ActiveAnim = curAnim;
                if (!destFarFromBoss && havePlayerPos) {
                    const float pdx = playerX - m.X;
                    const float pdy = playerY - m.Y;
                    const float plen = std::hypot(pdx, pdy);
                    if (plen > 5.0f) {
                        m.CastDirX = pdx / plen;
                        m.CastDirY = pdy / plen;
                        m.HasCastDir = true;
                    }
                }
            } else if (!m.HasCastDir && havePlayerPos) {
                const float pdx = playerX - m.X;
                const float pdy = playerY - m.Y;
                const float plen = std::hypot(pdx, pdy);
                if (plen > 5.0f) {
                    m.CastDirX = pdx / plen;
                    m.CastDirY = pdy / plen;
                    m.HasCastDir = true;
                }
            }

            // Match per-boss attack profile
            const BossAttackProfile* prof = nullptr;
            if (m_s.UseBossProfiles) {
                prof = BossProfileStore::FindMatch(m_profiles, m.PathLower, ToLowerAscii(curAnim));
            }

            const ImVec4 col = prof ? prof->Color : (isBoss ? m_s.BossSkillColor : m_s.RareSkillColor);
            const float pulse = 1.0f + 0.05f * std::sin(timeSec * 12.0f);

            float bsx = 0.0f, bsy = 0.0f;
            const bool bossOnScreen = ctx()->Render.WorldToScreen(m.X, m.Y, m.Z, bsx, bsy);

            // Render matched profile shape OR smart fallback
            if (prof) {
                switch (prof->Shape) {
                    case TelegraphShape::Cone:
                        if (m.HasCastDir) {
                            DrawWorldCone(dl, m.X, m.Y, m.Z, m.CastDirX, m.CastDirY,
                                          prof->Size, prof->Param, col, m_s.SkillLineThicknessPx, m_s.FillTelegraphs);
                        }
                        break;
                    case TelegraphShape::Line:
                        if (m.HasCastDir) {
                            DrawWorldLineBox(dl, m.X, m.Y, m.Z, m.CastDirX, m.CastDirY,
                                             prof->Size, prof->Param, col, m_s.SkillLineThicknessPx, m_s.FillTelegraphs);
                        }
                        break;
                    case TelegraphShape::Nova:
                        DrawWorldCircle(dl, m.X, m.Y, m.Z, prof->Size * pulse,
                                        col, m_s.SkillLineThicknessPx, m_s.FillTelegraphs);
                        break;
                    case TelegraphShape::Circle: {
                        const float cx = destFarFromBoss ? tx : (m.HasCastDir ? m.X + m.CastDirX * 180.0f : m.X);
                        const float cy = destFarFromBoss ? ty : (m.HasCastDir ? m.Y + m.CastDirY * 180.0f : m.Y);
                        const float cz = destFarFromBoss ? tz : m.Z;
                        DrawWorldCircle(dl, cx, cy, cz, prof->Size * pulse,
                                        col, m_s.SkillLineThicknessPx, m_s.FillTelegraphs);
                        float tsx = 0.0f, tsy = 0.0f;
                        if (ctx()->Render.WorldToScreen(cx, cy, cz, tsx, tsy)) {
                            if (m_s.ShowAimLine && bossOnScreen) {
                                dl->AddLine(ImVec2(bsx, bsy), ImVec2(tsx, tsy),
                                            DarkOutlineColor(0.8f * m_s.GlobalOpacity), m_s.SkillLineThicknessPx + 2.0f);
                                dl->AddLine(ImVec2(bsx, bsy), ImVec2(tsx, tsy),
                                            ApplyOpacity(col, m_s.GlobalOpacity), m_s.SkillLineThicknessPx);
                            }
                            const float xSz = 8.0f;
                            const ImU32 c32 = ApplyOpacity(col, m_s.GlobalOpacity);
                            dl->AddLine(ImVec2(tsx - xSz, tsy - xSz), ImVec2(tsx + xSz, tsy + xSz), c32, 2.5f);
                            dl->AddLine(ImVec2(tsx - xSz, tsy + xSz), ImVec2(tsx + xSz, tsy - xSz), c32, 2.5f);
                        }
                        break;
                    }
                }
            } else {
                // No specific profile matched
                if (destFarFromBoss && (m_s.ShowAimLine || m_s.ShowTargetCircle)) {
                    const float targetRadius = isBoss ? m_s.BossTargetRadiusWorld : m_s.RareTargetRadiusWorld;
                    float tsx = 0.0f, tsy = 0.0f;
                    const bool targetOnScreen = ctx()->Render.WorldToScreen(tx, ty, tz, tsx, tsy);

                    if (m_s.ShowTargetCircle) {
                        DrawWorldCircle(dl, tx, ty, tz, targetRadius * pulse,
                                        col, m_s.SkillLineThicknessPx, m_s.FillTelegraphs);
                        if (targetOnScreen) {
                            const float xSz = 8.0f;
                            const ImU32 c32 = ApplyOpacity(col, m_s.GlobalOpacity);
                            dl->AddLine(ImVec2(tsx - xSz, tsy - xSz), ImVec2(tsx + xSz, tsy + xSz), c32, 2.5f);
                            dl->AddLine(ImVec2(tsx - xSz, tsy + xSz), ImVec2(tsx + xSz, tsy - xSz), c32, 2.5f);
                        }
                    }
                    if (m_s.ShowAimLine && bossOnScreen && targetOnScreen) {
                        dl->AddLine(ImVec2(bsx, bsy), ImVec2(tsx, tsy),
                                    DarkOutlineColor(0.8f * m_s.GlobalOpacity),
                                    m_s.SkillLineThicknessPx + 2.5f);
                        dl->AddLine(ImVec2(bsx, bsy), ImVec2(tsx, tsy),
                                    ApplyOpacity(col, m_s.GlobalOpacity),
                                    m_s.SkillLineThicknessPx);
                    }
                } else if (m_s.FallbackConeWhenNoDest && m.HasCastDir) {
                    // Fallback directional cone for bosses/rares casting without DestX/DestY
                    const float len = isBoss ? m_s.FallbackConeLength : (m_s.FallbackConeLength * 0.7f);
                    DrawWorldCone(dl, m.X, m.Y, m.Z, m.CastDirX, m.CastDirY,
                                  len, m_s.FallbackConeAngleDeg, col, m_s.SkillLineThicknessPx, m_s.FillTelegraphs);
                }
            }

            const std::string skillName = prof && !prof->Name.empty()
                                              ? prof->Name
                                              : (!curAnim.empty() ? CleanAnimationLabel(curAnim) : std::string("CASTING"));

            if (m_s.ShowOverheadCastLabel && bossOnScreen) {
                char buf[96];
                std::snprintf(buf, sizeof(buf), "[%s] %s", isBoss ? "BOSS" : "RARE", skillName.c_str());
                const ImVec2 sz = ImGui::CalcTextSize(buf);
                const float lx = bsx - sz.x * 0.5f;
                const float ly = bsy - 62.0f;
                dl->AddRectFilled(ImVec2(lx - 5.0f, ly - 3.0f),
                                  ImVec2(lx + sz.x + 5.0f, ly + sz.y + 3.0f),
                                  DarkOutlineColor(0.72f * m_s.GlobalOpacity), 4.0f);
                dl->AddRect(ImVec2(lx - 5.0f, ly - 3.0f),
                            ImVec2(lx + sz.x + 5.0f, ly + sz.y + 3.0f),
                            ApplyOpacity(col, m_s.GlobalOpacity), 4.0f, 0, 1.5f);
                DrawOutlinedText(dl, ImVec2(lx, ly),
                                 ApplyOpacity(col, m_s.GlobalOpacity),
                                 m_s.GlobalOpacity, buf);
            }

            if (isBoss && m_s.ShowTopBossBanner && topBossBannerText.empty()) {
                topBossBannerText = "BOSS CAST: " + m.Label + "  ->  " + skillName;
                topBannerColor = col;
            }
        }

        if (!topBossBannerText.empty()) {
            const PluginSDK::ScreenSize ss = ctx()->Game.GetScreenSize();
            if (ss.Width > 100.0f && ss.Height > 100.0f) {
                const ImVec2 sz = ImGui::CalcTextSize(topBossBannerText.c_str());
                const float bx = (ss.Width - sz.x) * 0.5f;
                const float by = 78.0f;
                dl->AddRectFilled(ImVec2(bx - 14.0f, by - 7.0f),
                                  ImVec2(bx + sz.x + 14.0f, by + sz.y + 7.0f),
                                  ImGui::ColorConvertFloat4ToU32(ImVec4(0.14f, 0.02f, 0.02f, 0.85f * m_s.GlobalOpacity)),
                                  6.0f);
                dl->AddRect(ImVec2(bx - 14.0f, by - 7.0f),
                            ImVec2(bx + sz.x + 14.0f, by + sz.y + 7.0f),
                            ApplyOpacity(topBannerColor, m_s.GlobalOpacity),
                            6.0f, 0, 2.0f);
                DrawOutlinedText(dl, ImVec2(bx, by),
                                 ApplyOpacity(ImVec4(1.0f, 0.92f, 0.75f, 1.0f), m_s.GlobalOpacity),
                                 m_s.GlobalOpacity, topBossBannerText.c_str());
            }
        }
    }

    void RenderHazards(ImDrawList* dl, float timeSec) {
        const float pulse = 1.0f + 0.08f * std::sin(timeSec * 10.0f);

        for (auto& kv : m_hazards) {
            if (m_drawnHazards >= m_s.MaxHazards) break;
            TrackedHazard& h = kv.second;

            if (h.RenderAddr == 0) {
                if (auto wc = ctx()->Entities.GetWatchedComponents(h.Id)) {
                    h.RenderAddr = wc->Render;
                }
            }

            if (h.RenderAddr != 0) {
                const PluginSDK::Render r = ctx()->Components.ReadRender(h.RenderAddr);
                if (r.Valid) {
                    if (h.HasPos) {
                        const float dx = r.WorldX - h.X;
                        const float dy = r.WorldY - h.Y;
                        const float distSq = dx * dx + dy * dy;
                        if (distSq > 0.25f && distSq < 500000.0f) {
                            const float invLen = 1.0f / std::sqrt(distSq);
                            const float nx = dx * invLen;
                            const float ny = dy * invLen;
                            if (!h.HasVelocity) {
                                h.VelX = nx;
                                h.VelY = ny;
                                h.HasVelocity = true;
                            } else {
                                h.VelX = h.VelX * 0.7f + nx * 0.3f;
                                h.VelY = h.VelY * 0.7f + ny * 0.3f;
                                const float vlen = std::hypot(h.VelX, h.VelY);
                                if (vlen > 0.001f) { h.VelX /= vlen; h.VelY /= vlen; }
                            }
                        }
                    }
                    h.X = r.WorldX;
                    h.Y = r.WorldY;
                    h.Z = r.WorldZ;
                    h.HasPos = true;
                }
            }

            if (!h.HasPos) continue;
            float sx = 0.0f, sy = 0.0f;
            if (!ctx()->Render.WorldToScreen(h.X, h.Y, h.Z, sx, sy)) continue;
            ++m_drawnHazards;

            DrawWorldCircle(dl, h.X, h.Y, h.Z, m_s.HazardRadiusWorld * pulse,
                            m_s.HazardColor, m_s.HazardThicknessPx, m_s.FillTelegraphs);

            if (m_s.HazardShowTrajectory && h.HasVelocity) {
                const float ex = h.X + h.VelX * 220.0f;
                const float ey = h.Y + h.VelY * 220.0f;
                float esx = 0.0f, esy = 0.0f;
                if (ctx()->Render.WorldToScreen(ex, ey, h.Z, esx, esy)) {
                    dl->AddLine(ImVec2(sx, sy), ImVec2(esx, esy),
                                DarkOutlineColor(0.75f * m_s.GlobalOpacity), 4.0f);
                    dl->AddLine(ImVec2(sx, sy), ImVec2(esx, esy),
                                ApplyOpacity(m_s.HazardColor, m_s.GlobalOpacity), 2.0f);
                }
            }

            if (m_s.HazardShowLabels && !h.Label.empty()) {
                const ImVec2 sz = ImGui::CalcTextSize(h.Label.c_str());
                DrawOutlinedText(dl, ImVec2(sx - sz.x * 0.5f, sy - 8.0f),
                                 ApplyOpacity(m_s.HazardColor, m_s.GlobalOpacity),
                                 m_s.GlobalOpacity, h.Label.c_str());
            }
        }
    }

    DangerAlertSettings m_s;
    std::vector<BossAttackProfile> m_profiles;
    std::vector<std::string> m_hazardKeywords;

    std::unordered_map<uint32_t, TrackedProjectile> m_projectiles;
    std::unordered_map<uint32_t, TrackedMonster>    m_monsters;
    std::unordered_map<uint32_t, TrackedHazard>     m_hazards;

    uint64_t m_lastAreaCounter = 0;
    uint64_t m_scanSeq = 0;
    std::chrono::steady_clock::time_point m_lastScanTime{};
    float m_lastScanMs = 0.0f;
    int   m_lastScanEntityCount = 0;
    int   m_drawnProj = 0;
    int   m_drawnMonsters = 0;
    int   m_drawnHazards = 0;

    bool m_testRingOnPlayer = false;
    bool m_discoverEnabled = false;
    bool m_discoverAll = false;
    std::unordered_map<std::string, DiscoveryEntry> m_discovery;
    char m_kwBuf[512] = {};
    bool m_kwBufInit = false;
};

// ----------------------------------------------------------------------------
// SDK v6 factory exports & plugin metadata
// ----------------------------------------------------------------------------

extern "C" PLUGIN_API PluginSDK::Plugin* CreatePlugin() {
    return new DangerAlertPlugin();
}

extern "C" PLUGIN_API void DestroyPlugin(PluginSDK::Plugin* p) {
    delete p;
}

POEFIXER_PLUGIN_INFO(
    "DangerAlert",
    "Danger Alert",
    "1.1.0",
    "kokochan7",
    "Tracks hostile projectiles, per-boss directional cones/beams/slams/novas, and volatile/bomb hazards.")

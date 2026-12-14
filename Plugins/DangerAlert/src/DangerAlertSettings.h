// File: Plugins/DangerAlert/src/DangerAlertSettings.h
//
// Persistent settings for DangerAlert (POEFixer SDK v6).
// Saved to <PluginDirectory>/config/settings.json without external JSON deps.

#pragma once

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

struct DangerAlertSettings {
    // Visibility
    bool OnlyWhenForeground  = true;
    bool HideInTownHideout   = true;
    bool HideWhenMenuVisible = false;

    // 1. Hostile Projectiles
    bool   ProjectilesEnabled     = true;
    bool   ProjOnlyHostile        = true;   // skip friendly/player projectiles
    bool   ProjShowTrajectory     = true;   // projected velocity line
    bool   ProjShowLabels         = false;  // short projectile name
    float  ProjMarkerRadiusPx     = 7.0f;
    float  ProjLineLengthWorld    = 360.0f;
    float  ProjLineThicknessPx    = 2.5f;
    ImVec4 ProjColor              = { 1.00f, 0.15f, 0.55f, 0.95f }; // vivid magenta
    ImVec4 ProjLineColor          = { 1.00f, 0.35f, 0.10f, 0.80f }; // bright orange-red

    // 2. Boss & Rare Active Skill Telegraphs
    bool   BossSkillsEnabled      = true;
    bool   RareSkillsEnabled      = true;
    bool   ShowTargetCircle       = true;   // 3D ground ring at skill target (DestX, DestY)
    bool   ShowAimLine            = true;   // line from monster to target
    bool   ShowOverheadCastLabel  = true;   // animation/cast text above monster
    bool   ShowTopBossBanner      = true;   // HUD banner when a Unique boss casts
    bool   UseBossProfiles        = true;   // match per-boss Cone/Line/Circle/Nova profiles
    bool   FallbackConeWhenNoDest = true;   // draw directional cone toward cast direction when Dest is unset
    bool   FillTelegraphs         = true;   // translucent fill inside cones/lines/circles
    float  FallbackConeLength     = 420.0f;
    float  FallbackConeAngleDeg   = 65.0f;
    float  BossTargetRadiusWorld  = 135.0f;
    float  RareTargetRadiusWorld  = 90.0f;
    float  SkillLineThicknessPx   = 3.5f;
    ImVec4 BossSkillColor         = { 1.00f, 0.20f, 0.08f, 0.95f }; // bright crimson-orange
    ImVec4 RareSkillColor         = { 1.00f, 0.80f, 0.10f, 0.90f }; // bright gold

    // 3. Volatiles, Bombs & Timed Hazards
    bool   HazardsEnabled         = true;
    bool   HazardShowLabels       = true;
    bool   HazardShowTrajectory   = true;
    float  HazardRadiusWorld      = 95.0f;
    float  HazardThicknessPx      = 2.5f;
    ImVec4 HazardColor            = { 1.00f, 0.05f, 0.85f, 0.92f }; // hot neon pink
    std::string CustomHazardKeywords = "volatile,ondeath,explosion,bomb,meteor,laser,beam,geyser,spike,orb,mine,trap,hazard,daemon";

    // Performance & Range
    int    ScanIntervalMs         = 50;
    float  MaxRangeWorld          = 2600.0f;
    int    MaxProjectiles         = 80;
    int    MaxHazards             = 40;
    int    MaxMonsters            = 24;
    int    CircleSegments         = 24;
    float  GlobalOpacity          = 1.0f;

    void ResetDefaults() {
        *this = DangerAlertSettings{};
    }

    void Save(const std::filesystem::path& directory) const;
    void Load(const std::filesystem::path& directory);
};

namespace DangerAlertJson {

inline std::string Escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (unsigned char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '"':  out += "\\\""; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (c >= 0x20) out.push_back(static_cast<char>(c));
                break;
        }
    }
    return out;
}

inline void WriteColor(std::ofstream& out, const char* key, const ImVec4& c, bool comma = true) {
    char buf[160];
    std::snprintf(buf, sizeof(buf), "  \"%s\": [%.4f, %.4f, %.4f, %.4f]%s\n",
                  key, c.x, c.y, c.z, c.w, comma ? "," : "");
    out << buf;
}

inline size_t FindValueStart(const std::string& text, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = text.find(needle);
    if (pos == std::string::npos) return std::string::npos;
    pos = text.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::string::npos;
    ++pos;
    while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos]))) ++pos;
    return pos;
}

inline bool ReadBool(const std::string& text, const char* key, bool fallback) {
    size_t pos = FindValueStart(text, key);
    if (pos == std::string::npos) return fallback;
    if (text.compare(pos, 4, "true") == 0)  return true;
    if (text.compare(pos, 5, "false") == 0) return false;
    return fallback;
}

inline int ReadInt(const std::string& text, const char* key, int fallback, int lo, int hi) {
    size_t pos = FindValueStart(text, key);
    if (pos == std::string::npos) return fallback;
    char* end = nullptr;
    long v = std::strtol(text.c_str() + pos, &end, 10);
    if (end == text.c_str() + pos) return fallback;
    return std::clamp(static_cast<int>(v), lo, hi);
}

inline float ReadFloat(const std::string& text, const char* key, float fallback, float lo, float hi) {
    size_t pos = FindValueStart(text, key);
    if (pos == std::string::npos) return fallback;
    char* end = nullptr;
    float v = std::strtof(text.c_str() + pos, &end);
    if (end == text.c_str() + pos) return fallback;
    return std::clamp(v, lo, hi);
}

inline ImVec4 ReadColor(const std::string& text, const char* key, const ImVec4& fallback) {
    size_t pos = FindValueStart(text, key);
    if (pos == std::string::npos || pos >= text.size() || text[pos] != '[') return fallback;
    float vals[4] = { fallback.x, fallback.y, fallback.z, fallback.w };
    const char* p = text.c_str() + pos + 1;
    for (int i = 0; i < 4; ++i) {
        while (*p && (std::isspace(static_cast<unsigned char>(*p)) || *p == ',')) ++p;
        char* end = nullptr;
        float v = std::strtof(p, &end);
        if (end == p) return fallback;
        vals[i] = std::clamp(v, 0.0f, 1.0f);
        p = end;
    }
    return ImVec4(vals[0], vals[1], vals[2], vals[3]);
}

inline std::string ReadString(const std::string& text, const char* key, const std::string& fallback) {
    size_t pos = FindValueStart(text, key);
    if (pos == std::string::npos || pos >= text.size() || text[pos] != '"') return fallback;
    ++pos;
    std::string out;
    while (pos < text.size()) {
        char c = text[pos++];
        if (c == '\\' && pos < text.size()) {
            char esc = text[pos++];
            switch (esc) {
                case '\\': out.push_back('\\'); break;
                case '"':  out.push_back('"');  break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                default:   out.push_back(esc);  break;
            }
        } else if (c == '"') {
            return out;
        } else {
            out.push_back(c);
        }
    }
    return fallback;
}

} // namespace DangerAlertJson

inline void DangerAlertSettings::Save(const std::filesystem::path& directory) const {
    if (directory.empty()) return;
    std::filesystem::path p = directory / "config" / "settings.json";
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::trunc);
    if (!out.is_open()) return;

    out << "{\n";
    out << "  \"version\": 1,\n";
    out << "  \"OnlyWhenForeground\": "  << (OnlyWhenForeground  ? "true" : "false") << ",\n";
    out << "  \"HideInTownHideout\": "   << (HideInTownHideout   ? "true" : "false") << ",\n";
    out << "  \"HideWhenMenuVisible\": " << (HideWhenMenuVisible ? "true" : "false") << ",\n";

    out << "  \"ProjectilesEnabled\": "  << (ProjectilesEnabled  ? "true" : "false") << ",\n";
    out << "  \"ProjOnlyHostile\": "     << (ProjOnlyHostile     ? "true" : "false") << ",\n";
    out << "  \"ProjShowTrajectory\": "  << (ProjShowTrajectory  ? "true" : "false") << ",\n";
    out << "  \"ProjShowLabels\": "      << (ProjShowLabels      ? "true" : "false") << ",\n";
    out << "  \"ProjMarkerRadiusPx\": "  << ProjMarkerRadiusPx  << ",\n";
    out << "  \"ProjLineLengthWorld\": " << ProjLineLengthWorld << ",\n";
    out << "  \"ProjLineThicknessPx\": " << ProjLineThicknessPx << ",\n";
    DangerAlertJson::WriteColor(out, "ProjColor", ProjColor);
    DangerAlertJson::WriteColor(out, "ProjLineColor", ProjLineColor);

    out << "  \"BossSkillsEnabled\": "     << (BossSkillsEnabled     ? "true" : "false") << ",\n";
    out << "  \"RareSkillsEnabled\": "     << (RareSkillsEnabled     ? "true" : "false") << ",\n";
    out << "  \"ShowTargetCircle\": "      << (ShowTargetCircle      ? "true" : "false") << ",\n";
    out << "  \"ShowAimLine\": "           << (ShowAimLine           ? "true" : "false") << ",\n";
    out << "  \"ShowOverheadCastLabel\": "  << (ShowOverheadCastLabel  ? "true" : "false") << ",\n";
    out << "  \"ShowTopBossBanner\": "      << (ShowTopBossBanner      ? "true" : "false") << ",\n";
    out << "  \"UseBossProfiles\": "        << (UseBossProfiles        ? "true" : "false") << ",\n";
    out << "  \"FallbackConeWhenNoDest\": " << (FallbackConeWhenNoDest ? "true" : "false") << ",\n";
    out << "  \"FillTelegraphs\": "         << (FillTelegraphs         ? "true" : "false") << ",\n";
    out << "  \"FallbackConeLength\": "     << FallbackConeLength     << ",\n";
    out << "  \"FallbackConeAngleDeg\": "   << FallbackConeAngleDeg   << ",\n";
    out << "  \"BossTargetRadiusWorld\": "  << BossTargetRadiusWorld  << ",\n";
    out << "  \"RareTargetRadiusWorld\": " << RareTargetRadiusWorld << ",\n";
    out << "  \"SkillLineThicknessPx\": "  << SkillLineThicknessPx  << ",\n";
    DangerAlertJson::WriteColor(out, "BossSkillColor", BossSkillColor);
    DangerAlertJson::WriteColor(out, "RareSkillColor", RareSkillColor);

    out << "  \"HazardsEnabled\": "       << (HazardsEnabled       ? "true" : "false") << ",\n";
    out << "  \"HazardShowLabels\": "     << (HazardShowLabels     ? "true" : "false") << ",\n";
    out << "  \"HazardShowTrajectory\": " << (HazardShowTrajectory ? "true" : "false") << ",\n";
    out << "  \"HazardRadiusWorld\": "    << HazardRadiusWorld    << ",\n";
    out << "  \"HazardThicknessPx\": "    << HazardThicknessPx    << ",\n";
    DangerAlertJson::WriteColor(out, "HazardColor", HazardColor);
    out << "  \"CustomHazardKeywords\": \"" << DangerAlertJson::Escape(CustomHazardKeywords) << "\",\n";

    out << "  \"ScanIntervalMs\": "  << ScanIntervalMs  << ",\n";
    out << "  \"MaxRangeWorld\": "   << MaxRangeWorld   << ",\n";
    out << "  \"MaxProjectiles\": "  << MaxProjectiles  << ",\n";
    out << "  \"MaxHazards\": "      << MaxHazards      << ",\n";
    out << "  \"MaxMonsters\": "     << MaxMonsters     << ",\n";
    out << "  \"CircleSegments\": "  << CircleSegments  << ",\n";
    out << "  \"GlobalOpacity\": "   << GlobalOpacity   << "\n";
    out << "}\n";
}

inline void DangerAlertSettings::Load(const std::filesystem::path& directory) {
    if (directory.empty()) return;
    std::filesystem::path p = directory / "config" / "settings.json";
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return;
    std::ifstream in(p);
    if (!in.is_open()) return;
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    if (text.empty()) return;

    using namespace DangerAlertJson;
    OnlyWhenForeground    = ReadBool(text, "OnlyWhenForeground",    OnlyWhenForeground);
    HideInTownHideout     = ReadBool(text, "HideInTownHideout",     HideInTownHideout);
    HideWhenMenuVisible   = ReadBool(text, "HideWhenMenuVisible",   HideWhenMenuVisible);

    ProjectilesEnabled    = ReadBool(text, "ProjectilesEnabled",    ProjectilesEnabled);
    ProjOnlyHostile       = ReadBool(text, "ProjOnlyHostile",       ProjOnlyHostile);
    ProjShowTrajectory    = ReadBool(text, "ProjShowTrajectory",    ProjShowTrajectory);
    ProjShowLabels        = ReadBool(text, "ProjShowLabels",        ProjShowLabels);
    ProjMarkerRadiusPx    = ReadFloat(text, "ProjMarkerRadiusPx",   ProjMarkerRadiusPx,  2.0f, 30.0f);
    ProjLineLengthWorld   = ReadFloat(text, "ProjLineLengthWorld",  ProjLineLengthWorld, 40.0f, 1200.0f);
    ProjLineThicknessPx   = ReadFloat(text, "ProjLineThicknessPx",  ProjLineThicknessPx, 1.0f, 10.0f);
    ProjColor             = ReadColor(text, "ProjColor",            ProjColor);
    ProjLineColor         = ReadColor(text, "ProjLineColor",        ProjLineColor);

    BossSkillsEnabled     = ReadBool(text, "BossSkillsEnabled",     BossSkillsEnabled);
    RareSkillsEnabled     = ReadBool(text, "RareSkillsEnabled",     RareSkillsEnabled);
    ShowTargetCircle      = ReadBool(text, "ShowTargetCircle",      ShowTargetCircle);
    ShowAimLine           = ReadBool(text, "ShowAimLine",           ShowAimLine);
    ShowOverheadCastLabel  = ReadBool(text,  "ShowOverheadCastLabel",  ShowOverheadCastLabel);
    ShowTopBossBanner      = ReadBool(text,  "ShowTopBossBanner",      ShowTopBossBanner);
    UseBossProfiles        = ReadBool(text,  "UseBossProfiles",        UseBossProfiles);
    FallbackConeWhenNoDest = ReadBool(text,  "FallbackConeWhenNoDest", FallbackConeWhenNoDest);
    FillTelegraphs         = ReadBool(text,  "FillTelegraphs",         FillTelegraphs);
    FallbackConeLength     = ReadFloat(text, "FallbackConeLength",     FallbackConeLength,   80.0f, 1200.0f);
    FallbackConeAngleDeg   = ReadFloat(text, "FallbackConeAngleDeg",   FallbackConeAngleDeg, 15.0f, 180.0f);
    BossTargetRadiusWorld  = ReadFloat(text, "BossTargetRadiusWorld",  BossTargetRadiusWorld, 30.0f, 400.0f);
    RareTargetRadiusWorld = ReadFloat(text, "RareTargetRadiusWorld", RareTargetRadiusWorld, 30.0f, 300.0f);
    SkillLineThicknessPx  = ReadFloat(text, "SkillLineThicknessPx",  SkillLineThicknessPx,  1.0f, 10.0f);
    BossSkillColor        = ReadColor(text, "BossSkillColor",        BossSkillColor);
    RareSkillColor        = ReadColor(text, "RareSkillColor",        RareSkillColor);

    HazardsEnabled        = ReadBool(text, "HazardsEnabled",        HazardsEnabled);
    HazardShowLabels      = ReadBool(text, "HazardShowLabels",      HazardShowLabels);
    HazardShowTrajectory  = ReadBool(text, "HazardShowTrajectory",  HazardShowTrajectory);
    HazardRadiusWorld     = ReadFloat(text, "HazardRadiusWorld",    HazardRadiusWorld, 25.0f, 350.0f);
    HazardThicknessPx     = ReadFloat(text, "HazardThicknessPx",    HazardThicknessPx, 1.0f, 10.0f);
    HazardColor           = ReadColor(text, "HazardColor",          HazardColor);
    CustomHazardKeywords  = ReadString(text, "CustomHazardKeywords", CustomHazardKeywords);

    ScanIntervalMs        = ReadInt(text,   "ScanIntervalMs",       ScanIntervalMs,  16, 500);
    MaxRangeWorld         = ReadFloat(text, "MaxRangeWorld",        MaxRangeWorld,   500.0f, 6000.0f);
    MaxProjectiles        = ReadInt(text,   "MaxProjectiles",       MaxProjectiles,  10, 250);
    MaxHazards            = ReadInt(text,   "MaxHazards",           MaxHazards,      5,  150);
    MaxMonsters           = ReadInt(text,   "MaxMonsters",          MaxMonsters,     4,  80);
    CircleSegments        = ReadInt(text,   "CircleSegments",       CircleSegments,  12, 48);
    GlobalOpacity         = ReadFloat(text, "GlobalOpacity",        GlobalOpacity,   0.1f, 1.0f);
}

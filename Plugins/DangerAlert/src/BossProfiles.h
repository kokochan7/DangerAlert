// File: Plugins/DangerAlert/src/BossProfiles.h
//
// Per-boss attack telegraph profiles (Cone / Line / Circle / Nova) for DangerAlert.
// Persists to <PluginDirectory>/config/boss_profiles.json without external JSON deps.

#pragma once

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

enum class TelegraphShape : int {
    Cone   = 0,  // Directional 3D ground wedge from boss (Size = length, Param = full angle deg)
    Line   = 1,  // Directional 3D beam/charge corridor (Size = length, Param = full width world)
    Circle = 2,  // 3D ground AoE circle at target Dest (Size = radius)
    Nova   = 3,  // 3D ground AoE circle centered on boss (Size = radius)
};

inline const char* TelegraphShapeName(TelegraphShape s) {
    switch (s) {
        case TelegraphShape::Cone:   return "Cone";
        case TelegraphShape::Line:   return "Line";
        case TelegraphShape::Circle: return "Circle";
        case TelegraphShape::Nova:   return "Nova";
        default:                     return "Cone";
    }
}

inline TelegraphShape TelegraphShapeFromString(const std::string& s) {
    std::string low;
    low.reserve(s.size());
    for (unsigned char c : s) low.push_back(static_cast<char>(std::tolower(c)));
    if (low == "line" || low == "beam") return TelegraphShape::Line;
    if (low == "circle" || low == "slam") return TelegraphShape::Circle;
    if (low == "nova" || low == "self") return TelegraphShape::Nova;
    return TelegraphShape::Cone;
}

struct BossAttackProfile {
    bool           Enabled   = true;
    std::string    Name;       // Human label shown in banner/UI
    std::string    BossMatch;  // Case-insensitive substring of boss path ("*" = any)
    std::string    AnimMatch;  // Case-insensitive substring of animation name ("*" = any)
    TelegraphShape Shape     = TelegraphShape::Cone;
    float          Size      = 450.0f; // Length (Cone/Line) or Radius (Circle/Nova) in world units
    float          Param     = 65.0f;  // Angle in degrees (Cone) or Width in world units (Line)
    ImVec4         Color     = { 1.0f, 0.20f, 0.08f, 0.92f };
};

namespace BossProfileStore {

inline std::string ToLower(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) out.push_back(static_cast<char>(std::tolower(c)));
    return out;
}

inline std::string EscapeJson(const std::string& s) {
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

inline bool SubstringMatches(const std::string& haystackLower, const std::string& pattern) {
    if (pattern.empty() || pattern == "*") return true;
    return haystackLower.find(ToLower(pattern)) != std::string::npos;
}

inline const BossAttackProfile* FindMatch(const std::vector<BossAttackProfile>& profiles,
                                          const std::string& bossPathLower,
                                          const std::string& animLower) {
    for (const auto& p : profiles) {
        if (!p.Enabled) continue;
        if (!SubstringMatches(bossPathLower, p.BossMatch)) continue;
        if (!SubstringMatches(animLower, p.AnimMatch)) continue;
        return &p;
    }
    return nullptr;
}

inline std::vector<BossAttackProfile> BuildDefaults() {
    const ImVec4 cBossRed   = { 1.00f, 0.16f, 0.10f, 0.94f };
    const ImVec4 cJadeWarn  = { 0.12f, 1.00f, 0.48f, 0.94f };
    const ImVec4 cBeamGold  = { 1.00f, 0.58f, 0.08f, 0.94f };
    const ImVec4 cNovaMag   = { 1.00f, 0.10f, 0.55f, 0.92f };
    const ImVec4 cViolet    = { 0.80f, 0.20f, 1.00f, 0.92f };
    const ImVec4 cConeOrng  = { 1.00f, 0.35f, 0.08f, 0.90f };

    return {
        // --- Tavakai / Dream Tavakai / Conquerors Tavakai (Act 4 & Act 6) ---
        { true, "Tavakai Jade Cone",    "Tavakai",   "BossAttack2", TelegraphShape::Cone,   480.0f,  68.0f, cJadeWarn },
        { true, "Tavakai Sunder Cone",  "Tavakai",   "sunder",      TelegraphShape::Cone,   520.0f,  65.0f, cJadeWarn },
        { true, "Tavakai Breath",       "Tavakai",   "breath",      TelegraphShape::Cone,   500.0f,  58.0f, cConeOrng },
        { true, "Tavakai Beam",         "Tavakai",   "beam",        TelegraphShape::Line,   660.0f, 115.0f, cBeamGold },
        { true, "Tavakai Charge",       "Tavakai",   "charge",      TelegraphShape::Line,   540.0f, 130.0f, cBossRed  },
        { true, "Tavakai Slam",         "Tavakai",   "slam",        TelegraphShape::Circle, 210.0f,   0.0f, cBossRed  },

        // --- The Beast (Act 6 / Endgame) ---
        { true, "Beast Breath Cone",    "Beast",     "breath",      TelegraphShape::Cone,   520.0f,  72.0f, cBossRed  },
        { true, "Beast Beam",           "Beast",     "beam",        TelegraphShape::Line,   700.0f, 125.0f, cBeamGold },
        { true, "Beast Slam",           "Beast",     "slam",        TelegraphShape::Circle, 235.0f,   0.0f, cBossRed  },
        { true, "Beast Nova",           "Beast",     "nova",        TelegraphShape::Nova,   320.0f,   0.0f, cNovaMag  },

        // --- Arbiter of Ash / Divinity (Pinnacle) ---
        { true, "Arbiter Flame Beam",   "Arbiter",   "beam",        TelegraphShape::Line,   760.0f, 135.0f, cBeamGold },
        { true, "Arbiter Corridor",     "Arbiter",   "slash",       TelegraphShape::Line,   700.0f, 145.0f, cBossRed  },
        { true, "Arbiter Meteor",       "Arbiter",   "meteor",      TelegraphShape::Circle, 260.0f,   0.0f, cBossRed  },
        { true, "Arbiter Slam",         "Arbiter",   "slam",        TelegraphShape::Circle, 240.0f,   0.0f, cBossRed  },

        // --- Doryani (Act 3 / Act 6 / Endgame) ---
        { true, "Doryani Laser",        "Doryani",   "laser",       TelegraphShape::Line,   700.0f, 115.0f, cBeamGold },
        { true, "Doryani Beam",         "Doryani",   "beam",        TelegraphShape::Line,   700.0f, 115.0f, cBeamGold },
        { true, "Doryani Slam",         "Doryani",   "slam",        TelegraphShape::Circle, 215.0f,   0.0f, cBossRed  },

        // --- Breach / Xesht / Tul & Ash ---
        { true, "Breach Wave Cone",     "Breach",    "wave",        TelegraphShape::Cone,   500.0f,  75.0f, cViolet   },
        { true, "Breach Beam",          "Breach",    "beam",        TelegraphShape::Line,   660.0f, 120.0f, cViolet   },
        { true, "Breach Slam",          "Breach",    "slam",        TelegraphShape::Circle, 235.0f,   0.0f, cViolet   },

        // --- Atziri / Vaal Architect / Kulemak / Precursor / King in the Mists ---
        { true, "Atziri Flameblast",    "Atziri",    "flameblast",  TelegraphShape::Circle, 260.0f,   0.0f, cBossRed  },
        { true, "Atziri Spear Line",    "Atziri",    "spear",       TelegraphShape::Line,   660.0f,  95.0f, cBeamGold },
        { true, "Architect Slam",       "Architect", "slam",        TelegraphShape::Circle, 220.0f,   0.0f, cBossRed  },
        { true, "Kulemak Beam",         "Kulemak",   "beam",        TelegraphShape::Line,   650.0f, 115.0f, cJadeWarn },
        { true, "Kulemak Slam",         "Kulemak",   "slam",        TelegraphShape::Circle, 210.0f,   0.0f, cJadeWarn },
        { true, "Precursor Beam",       "Precursor", "beam",        TelegraphShape::Line,   680.0f, 115.0f, cViolet   },
        { true, "Precursor Slam",       "Precursor", "slam",        TelegraphShape::Circle, 220.0f,   0.0f, cViolet   },
        { true, "King Wave Cone",       "Voodoo",    "wave",        TelegraphShape::Cone,   460.0f,  70.0f, cNovaMag  },

        // --- Generic Fallbacks (Any Boss / Elite by Animation Keyword) ---
        { true, "Cone: Breath",         "*",         "breath",      TelegraphShape::Cone,   460.0f,  65.0f, cConeOrng },
        { true, "Cone: Sunder",         "*",         "sunder",      TelegraphShape::Cone,   480.0f,  60.0f, cConeOrng },
        { true, "Cone: Cleave",         "*",         "cleave",      TelegraphShape::Cone,   350.0f,  85.0f, cConeOrng },
        { true, "Cone: Sweep",          "*",         "sweep",       TelegraphShape::Cone,   370.0f,  95.0f, cConeOrng },
        { true, "Cone: Wave",           "*",         "wave",        TelegraphShape::Cone,   460.0f,  70.0f, cConeOrng },
        { true, "Cone: Spray/Vomit",    "*",         "vomit",       TelegraphShape::Cone,   420.0f,  65.0f, cConeOrng },
        { true, "Line: Beam",           "*",         "beam",        TelegraphShape::Line,   650.0f, 110.0f, cBeamGold },
        { true, "Line: Laser",          "*",         "laser",       TelegraphShape::Line,   650.0f, 110.0f, cBeamGold },
        { true, "Line: Charge",         "*",         "charge",      TelegraphShape::Line,   520.0f, 120.0f, cBossRed  },
        { true, "Line: Dash/Lunge",     "*",         "lunge",       TelegraphShape::Line,   460.0f, 110.0f, cBossRed  },
        { true, "Circle: Slam",         "*",         "slam",        TelegraphShape::Circle, 190.0f,   0.0f, cBossRed  },
        { true, "Nova: AoE Ring",       "*",         "nova",        TelegraphShape::Nova,   260.0f,   0.0f, cNovaMag  },
        { true, "Nova: Roar/Stomp",     "*",         "roar",        TelegraphShape::Nova,   280.0f,   0.0f, cNovaMag  },
    };
}

inline void Save(const std::filesystem::path& directory, const std::vector<BossAttackProfile>& profiles) {
    if (directory.empty()) return;
    std::filesystem::path p = directory / "config" / "boss_profiles.json";
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream out(p, std::ios::trunc);
    if (!out.is_open()) return;

    out << "{\n  \"version\": 1,\n  \"profiles\": [\n";
    for (size_t i = 0; i < profiles.size(); ++i) {
        const auto& r = profiles[i];
        char numBuf[192];
        std::snprintf(numBuf, sizeof(numBuf),
                      "      \"size\": %.1f,\n      \"param\": %.1f,\n"
                      "      \"color\": [%.4f, %.4f, %.4f, %.4f]\n",
                      r.Size, r.Param, r.Color.x, r.Color.y, r.Color.z, r.Color.w);
        out << "    {\n";
        out << "      \"enabled\": "    << (r.Enabled ? "true" : "false") << ",\n";
        out << "      \"name\": \""     << EscapeJson(r.Name) << "\",\n";
        out << "      \"bossMatch\": \"" << EscapeJson(r.BossMatch) << "\",\n";
        out << "      \"animMatch\": \"" << EscapeJson(r.AnimMatch) << "\",\n";
        out << "      \"shape\": \""    << TelegraphShapeName(r.Shape) << "\",\n";
        out << numBuf;
        out << "    }" << (i + 1 < profiles.size() ? "," : "") << "\n";
    }
    out << "  ]\n}\n";
}

namespace detail {

inline size_t FindVal(const std::string& obj, const char* key) {
    const std::string needle = std::string("\"") + key + "\"";
    size_t pos = obj.find(needle);
    if (pos == std::string::npos) return std::string::npos;
    pos = obj.find(':', pos + needle.size());
    if (pos == std::string::npos) return std::string::npos;
    ++pos;
    while (pos < obj.size() && std::isspace(static_cast<unsigned char>(obj[pos]))) ++pos;
    return pos;
}

inline bool ReadBool(const std::string& obj, const char* key, bool fb) {
    size_t pos = FindVal(obj, key);
    if (pos == std::string::npos) return fb;
    if (obj.compare(pos, 4, "true") == 0) return true;
    if (obj.compare(pos, 5, "false") == 0) return false;
    return fb;
}

inline float ReadFloat(const std::string& obj, const char* key, float fb, float lo, float hi) {
    size_t pos = FindVal(obj, key);
    if (pos == std::string::npos) return fb;
    char* end = nullptr;
    float v = std::strtof(obj.c_str() + pos, &end);
    if (end == obj.c_str() + pos) return fb;
    return std::clamp(v, lo, hi);
}

inline std::string ReadStr(const std::string& obj, const char* key, const std::string& fb) {
    size_t pos = FindVal(obj, key);
    if (pos == std::string::npos || pos >= obj.size() || obj[pos] != '"') return fb;
    ++pos;
    std::string out;
    while (pos < obj.size()) {
        char c = obj[pos++];
        if (c == '\\' && pos < obj.size()) {
            char esc = obj[pos++];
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
    return fb;
}

inline ImVec4 ReadColor(const std::string& obj, const char* key, const ImVec4& fb) {
    size_t pos = FindVal(obj, key);
    if (pos == std::string::npos || pos >= obj.size() || obj[pos] != '[') return fb;
    float vals[4] = { fb.x, fb.y, fb.z, fb.w };
    const char* p = obj.c_str() + pos + 1;
    for (int i = 0; i < 4; ++i) {
        while (*p && (std::isspace(static_cast<unsigned char>(*p)) || *p == ',')) ++p;
        char* end = nullptr;
        float v = std::strtof(p, &end);
        if (end == p) return fb;
        vals[i] = std::clamp(v, 0.0f, 1.0f);
        p = end;
    }
    return ImVec4(vals[0], vals[1], vals[2], vals[3]);
}

} // namespace detail

inline std::vector<BossAttackProfile> Load(const std::filesystem::path& directory) {
    if (directory.empty()) return BuildDefaults();
    std::filesystem::path p = directory / "config" / "boss_profiles.json";
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) {
        auto defs = BuildDefaults();
        Save(directory, defs);
        return defs;
    }
    std::ifstream in(p);
    if (!in.is_open()) return BuildDefaults();
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    size_t arrPos = text.find("\"profiles\"");
    if (arrPos == std::string::npos) return BuildDefaults();
    arrPos = text.find('[', arrPos);
    if (arrPos == std::string::npos) return BuildDefaults();

    std::vector<BossAttackProfile> out;
    size_t pos = arrPos + 1;
    while (pos < text.size()) {
        size_t objStart = text.find('{', pos);
        if (objStart == std::string::npos) break;
        // Find matching closing brace while skipping string literals
        int depth = 0;
        bool inStr = false;
        size_t objEnd = std::string::npos;
        for (size_t i = objStart; i < text.size(); ++i) {
            char c = text[i];
            if (inStr) {
                if (c == '\\' && i + 1 < text.size()) { ++i; continue; }
                if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == '{') ++depth;
                else if (c == '}') {
                    --depth;
                    if (depth == 0) { objEnd = i; break; }
                }
            }
        }
        if (objEnd == std::string::npos) break;
        const std::string obj = text.substr(objStart, objEnd - objStart + 1);
        BossAttackProfile r;
        r.Enabled   = detail::ReadBool(obj, "enabled", true);
        r.Name      = detail::ReadStr(obj, "name", "Boss Attack");
        r.BossMatch = detail::ReadStr(obj, "bossMatch", "*");
        r.AnimMatch = detail::ReadStr(obj, "animMatch", "*");
        r.Shape     = TelegraphShapeFromString(detail::ReadStr(obj, "shape", "Cone"));
        r.Size      = detail::ReadFloat(obj, "size", 450.0f, 40.0f, 1500.0f);
        r.Param     = detail::ReadFloat(obj, "param", 65.0f, 0.0f, 360.0f);
        r.Color     = detail::ReadColor(obj, "color", ImVec4(1.0f, 0.2f, 0.1f, 0.92f));
        out.push_back(std::move(r));
        pos = objEnd + 1;
    }
    return out;
}

} // namespace BossProfileStore

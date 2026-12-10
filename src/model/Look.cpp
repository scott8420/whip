#include "model/Look.hpp"

#include <algorithm>
#include <cctype>
#include <set>

// model/Look.cpp -- PageStates, the tint list, the sidebar as data. No GTK.

namespace whip::model::look {

const char* name(State s) {
    switch (s) {
        case State::Start:   return "start";
        case State::Running: return "running";
        case State::Results: return "results";
    }
    return "start";
}

bool PageStates::begin() {
    if (m_state != State::Start) return false;
    m_state = State::Running;
    return true;
}
bool PageStates::finish() {
    if (m_state != State::Running) return false;
    m_state = State::Results;
    return true;
}
bool PageStates::stop() {
    if (m_state != State::Running) return false;
    m_state = State::Start;
    return true;
}
bool PageStates::reset() {
    if (m_state != State::Results) return false;
    m_state = State::Start;
    return true;
}

const std::vector<std::string>& tints() {
    static const std::vector<std::string> t = {
        "magenta", "green", "orange", "sky",    "rose",  "amber",
        "violet",  "lime",  "teal",   "indigo", "slate", "emerald",
    };
    return t;
}

bool is_tint(std::string_view t) {
    const auto& all = tints();
    return std::find(all.begin(), all.end(), t) != all.end();
}

TintPalette tint_palette(std::string_view t) {
    // Read off resources/look.css (the tint rules); the selftest checks every
    // tint has one.
    struct Row { const char* name; TintPalette p; };
    static const Row rows[] = {
        {"magenta", {"#e84ca6", "#3a1d6e", "#2a1446", "#c43fd6"}},
        {"green",   {"#4ade80", "#0f3d2e", "#0b2a1f", "#22c55e"}},
        {"orange",  {"#fb923c", "#4a2511", "#2e160b", "#f97316"}},
        {"sky",     {"#38bdf8", "#0c2f4a", "#0a2236", "#0ea5e9"}},
        {"rose",    {"#fb7185", "#4a1525", "#2e0d17", "#f43f5e"}},
        {"amber",   {"#fbbf24", "#4a3510", "#2e210b", "#f59e0b"}},
        {"violet",  {"#a78bfa", "#2a1d5e", "#1a1240", "#8b5cf6"}},
        {"lime",    {"#a3e635", "#22330d", "#16220a", "#84cc16"}},
        {"teal",    {"#2dd4bf", "#10394a", "#0c2734", "#14b8a6"}},
        {"indigo",  {"#638cff", "#1e2659", "#151a40", "#6366f1"}},
        {"slate",   {"#94a3b8", "#1e293b", "#0f172a", "#64748b"}},
        {"emerald", {"#34d399", "#0b3b2e", "#062a20", "#10b981"}},
    };
    for (const auto& r : rows)
        if (t == r.name) return r.p;
    return rows[10].p;
}

std::vector<NavEntry> whip_nav() {
    // Pages arrive as they get built (ARC). Each page's colours are the
    // user's to change (model/Theme.hpp); the tint here is only the default.
    return {
        {true,  "",        "",                              "DISKS",    ""},
        {false, "drives",  "drive-harddisk-symbolic",       "Drives",   "sky"},
        {false, "probe",   "drive-removable-media-symbolic", "USB probe", "teal"},
        {false, "iso",     "media-optical-symbolic",        "Write ISO", "orange"},
        {false, "health",  "emblem-ok-symbolic",            "Health",   "green"},
        {false, "usage",   "view-grid-symbolic",            "Usage",    "amber"},
        {false, "fstab",   "drive-harddisk-system-symbolic", "Start-up", "indigo"},
        {true,  "",        "",                              "WHIP",     ""},
        {false, "colours", "preferences-color-symbolic",    "Colours", "violet"},
    };
}

std::vector<std::string> lint(const std::vector<NavEntry>& nav) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    int items = 0;
    for (const auto& e : nav) {
        if (e.section) {
            if (e.title.empty()) out.push_back("a section with no title");
            continue;
        }
        ++items;
        if (e.id.empty()) { out.push_back("an item with no id (\"" + e.title + "\")"); continue; }
        if (!seen.insert(e.id).second) out.push_back("duplicate id \"" + e.id + "\"");
        if (!is_tint(e.tint)) out.push_back("\"" + e.id + "\": unknown tint \"" + e.tint + "\"");
        if (e.title.empty()) out.push_back("\"" + e.id + "\": no title");
    }
    if (items == 0) out.push_back("no items");
    return out;
}

std::vector<std::string> css_tints(std::string_view css) {
    std::vector<std::string> out;
    const std::string_view key = "window.look.tint-";
    std::size_t at = 0;
    while ((at = css.find(key, at)) != std::string_view::npos) {
        std::size_t b = at + key.size();
        std::size_t e = b;
        while (e < css.size() && (std::isalnum(static_cast<unsigned char>(css[e])) || css[e] == '_')) ++e;
        // Only the window rule itself: the next non-blank is '{'.
        std::size_t k = e;
        while (k < css.size() && css[k] == ' ') ++k;
        if (k < css.size() && css[k] == '{') {
            std::string t(css.substr(b, e - b));
            if (std::find(out.begin(), out.end(), t) == out.end()) out.push_back(t);
        }
        at = e;
    }
    return out;
}

bool css_comment_has_double_hyphen(std::string_view css) {
    std::size_t at = 0;
    while ((at = css.find("/*", at)) != std::string_view::npos) {
        std::size_t end = css.find("*/", at + 2);
        if (end == std::string_view::npos) end = css.size();
        if (css.substr(at, end - at).find("--") != std::string_view::npos) return true;
        at = end;
    }
    return false;
}

}  // namespace whip::model::look

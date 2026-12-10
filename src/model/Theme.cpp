#include "model/Usage.hpp"
#include "model/Theme.hpp"
#include "model/Look.hpp"

#include "json.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

// model/Theme.cpp -- the roles, the store, the file, the stylesheet. No GTK.

namespace whip::model {

namespace {

int hexval(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

Rgb must(const char* hex) { return parse_hex(hex).value_or(Rgb{}); }

std::string rgba(Rgb c, double a) {
    char buf[48];
    std::snprintf(buf, sizeof buf, "rgba(%d,%d,%d,%.2f)", c.r, c.g, c.b, a);
    return buf;
}

std::vector<Role> build_roles() {
    std::vector<Role> out;
    out.push_back({"window.base", "Window", "Background behind the pages", must("#1b1530")});
    out.push_back({"window.text", "Window", "Text",                        must("#f4f1fb")});
    out.push_back({"window.pill", "Window", "Sidebar selection",           must("#ffffff")});

    for (const auto& e : look::whip_nav()) {
        if (e.section) continue;
        const auto p = look::tint_palette(e.tint);
        const std::string g = e.title + " page";
        const std::string b = "page." + e.id + ".";
        out.push_back({b + "glow",   g, "Glow (top corner)",  must(p.glow)});
        out.push_back({b + "top",    g, "Gradient top",       must(p.top)});
        out.push_back({b + "bottom", g, "Gradient bottom",    must(p.bottom)});
        out.push_back({b + "accent", g, "Buttons",            must(p.accent)});
    }

    // The drive map. One per colour_key() (model/Drives.hpp), plus free space.
    const char* G = "Drive map";
    out.push_back({"fs.ext4",  G, "ext2 / ext3 / ext4",   must("#38bdf8")});
    out.push_back({"fs.btrfs", G, "Btrfs",                must("#a78bfa")});
    out.push_back({"fs.xfs",   G, "XFS",                  must("#2dd4bf")});
    out.push_back({"fs.vfat",  G, "FAT (EFI, USB sticks)", must("#fbbf24")});
    out.push_back({"fs.ntfs",  G, "NTFS",                 must("#60a5fa")});
    out.push_back({"fs.exfat", G, "exFAT",                must("#fb923c")});
    out.push_back({"fs.f2fs",  G, "F2FS",                 must("#34d399")});
    out.push_back({"fs.apfs",  G, "APFS / HFS+ (Apple)",  must("#cbd5e1")});
    out.push_back({"fs.swap",  G, "Swap",                 must("#f87171")});
    out.push_back({"fs.luks",  G, "Encrypted (LUKS)",     must("#e84ca6")});
    out.push_back({"fs.lvm",   G, "LVM",                  must("#a3e635")});
    out.push_back({"fs.iso",   G, "ISO image (a written stick)", must("#e879f9")});
    out.push_back({"fs.other", G, "Anything else",        must("#94a3b8")});
    out.push_back({"fs.free",  G, "Free space",           must("#3a3550")});

    // s007: the usage map, one per model::Kind.
    const char* U = "Usage map";
    const std::pair<Kind, const char*> kinds[] = {
        {Kind::Video, "#f472b6"},   {Kind::Image, "#38bdf8"},    {Kind::Audio, "#a78bfa"},
        {Kind::Archive, "#fbbf24"}, {Kind::DiskImage, "#fb923c"}, {Kind::Document, "#4ade80"},
        {Kind::Code, "#2dd4bf"},    {Kind::Program, "#f87171"},  {Kind::System, "#64748b"},
        {Kind::Other, "#94a3b8"},
    };
    for (const auto& [k, hex] : kinds)
        out.push_back({"usage." + std::string(kind_id(k)), U, std::string(kind_title(k)), must(hex)});
    return out;
}

}  // namespace

std::optional<Rgb> parse_hex(std::string_view s) {
    if (!s.empty() && s.front() == '#') s.remove_prefix(1);
    if (s.size() == 3) {
        int v[3];
        for (int i = 0; i < 3; ++i) if ((v[i] = hexval(s[std::size_t(i)])) < 0) return std::nullopt;
        return Rgb{std::uint8_t(v[0] * 17), std::uint8_t(v[1] * 17), std::uint8_t(v[2] * 17)};
    }
    if (s.size() != 6) return std::nullopt;
    int v[6];
    for (int i = 0; i < 6; ++i) if ((v[i] = hexval(s[std::size_t(i)])) < 0) return std::nullopt;
    return Rgb{std::uint8_t(v[0] * 16 + v[1]), std::uint8_t(v[2] * 16 + v[3]),
               std::uint8_t(v[4] * 16 + v[5])};
}

std::string to_hex(Rgb c) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

Rgb mix(Rgb a, Rgb b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    auto m = [t](std::uint8_t x, std::uint8_t y) {
        return std::uint8_t(std::lround(x + (y - x) * t));
    };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b)};
}

const std::vector<Role>& roles() {
    static const std::vector<Role> r = build_roles();
    return r;
}

const Role* find_role(std::string_view id) {
    for (const auto& r : roles())
        if (r.id == id) return &r;
    return nullptr;
}

// ── the store ──────────────────────────────────────────────────────────────

std::optional<Rgb> Theme::get(const Id& id) const {
    const Role* r = find_role(id);
    if (!r) return std::nullopt;
    if (auto it = m_set.find(id); it != m_set.end()) return it->second;
    return r->def;
}

void Theme::put(const Id& id, const std::optional<Rgb>& v) {
    const Role* r = find_role(id);
    if (!r) return;
    if (m_loading == 0 && m_door && !m_door()) ++m_strays;
    if (!v || *v == r->def) m_set.erase(id);
    else                    m_set[id] = *v;
    if (m_on_put) m_on_put(id);
}

Rgb Theme::colour(std::string_view id) const {
    if (auto it = m_set.find(id); it != m_set.end()) return it->second;
    if (const Role* r = find_role(id)) return r->def;
    return {};
}

bool Theme::is_default(std::string_view id) const { return m_set.find(id) == m_set.end(); }

std::vector<Theme::Id> Theme::changed() const {
    std::vector<Id> out;
    for (const auto& r : roles())   // in role order, not map order
        if (!is_default(r.id)) out.push_back(r.id);
    return out;
}

std::string Theme::to_json() const {
    nlohmann::ordered_json colours = nlohmann::ordered_json::object();
    for (const auto& id : changed()) colours[id] = to_hex(m_set.at(id));
    nlohmann::ordered_json root;
    root["version"] = 1;
    root["colours"] = colours;
    return root.dump(2) + "\n";
}

bool Theme::from_json(std::string_view text, std::string* error) {
    auto root = nlohmann::json::parse(text, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        if (error) *error = "not a JSON object";
        return false;
    }
    std::string bad;
    Loading loading(*this);
    m_set.clear();
    if (auto it = root.find("colours"); it != root.end() && it->is_object()) {
        for (const auto& [id, val] : it->items()) {
            const Role* r = find_role(id);
            std::optional<Rgb> c;
            if (val.is_string()) c = parse_hex(val.get<std::string>());
            if (!r || !c) {
                if (!bad.empty()) bad += ", ";
                bad += id;
                continue;
            }
            if (!(*c == r->def)) m_set[id] = *c;
        }
    }
    if (error) *error = bad.empty() ? std::string{} : "skipped: " + bad;
    return true;
}

// ── the stylesheet ─────────────────────────────────────────────────────────

std::string theme_css(const Theme& t, const std::vector<std::string>& pages) {
    const Rgb base = t.colour("window.base");
    const Rgb text = t.colour("window.text");
    const Rgb pill = t.colour("window.pill");
    const Rgb black{0, 0, 0}, white{255, 255, 255};

    std::string css;
    css += "/* Whip: the user's colours, laid over look.css (model/Theme.cpp). */\n";
    css += "window.look { background-color: " + to_hex(base) + "; color: " + to_hex(text) + "; }\n";
    css += "window.look headerbar { color: " + to_hex(text) + "; }\n";
    css += "window.look .hero-title, window.look .hero-big, window.look .card-title,"
           " window.look .card-big { color: " + to_hex(text) + "; }\n";
    css += "window.look .hero-sub, window.look .hero-caption, window.look .card-sub,"
           " window.look .dim { color: " + rgba(text, 0.68) + "; }\n";
    css += "window.look .sidebar-pane row { color: " + rgba(text, 0.80) + "; }\n";
    css += "window.look .sidebar-pane row:selected { background-color: " + rgba(pill, 0.16) +
           "; color: " + to_hex(text) + "; }\n";

    for (const auto& id : pages) {
        const std::string b = "page." + id + ".";
        const Rgb glow   = t.colour(b + "glow");
        const Rgb top    = t.colour(b + "top");
        const Rgb bottom = t.colour(b + "bottom");
        const Rgb accent = t.colour(b + "accent");
        // look.css runs top -> a lighter middle -> bottom; the middle is made
        // from the top and the glow so the user picks three, not four.
        const Rgb middle = mix(mix(top, white, 0.06), glow, 0.12);
        const std::string w = "window.look.page-" + id;
        css += w + " {\n  background-image: radial-gradient(circle at 75% 15%, " + rgba(glow, 0.50) +
               ", transparent 55%),\n    linear-gradient(160deg, " + to_hex(top) + " 0%, " +
               to_hex(middle) + " 55%, " + to_hex(bottom) + " 100%);\n}\n";
        css += w + " button.orb {\n  background-image: linear-gradient(160deg, " +
               to_hex(mix(accent, white, 0.45)) + " 0%, " + to_hex(accent) + " 55%, " +
               to_hex(mix(accent, black, 0.35)) + " 100%);\n  box-shadow: 0 0 0 6px rgba(255,255,255,0.10), 0 10px 40px " +
               rgba(glow, 0.50) + ";\n}\n";
        css += w + " button.act {\n  background-image: linear-gradient(160deg, " +
               to_hex(mix(accent, white, 0.45)) + " 0%, " + to_hex(mix(accent, black, 0.15)) +
               " 100%);\n  box-shadow: 0 6px 22px " + rgba(glow, 0.35) + ";\n}\n";
        // A button that destroys data is red on every page, whatever the theme.
        css += w + " button.act.destructive-action {\n  background-image: linear-gradient(160deg, "
               "#fca5a5 0%, #dc2626 100%);\n  box-shadow: 0 6px 22px rgba(248,113,113,0.35);\n}\n";
        css += w + " .accent-text { color: " + to_hex(mix(accent, white, 0.35)) + "; }\n";
    }
    return css;
}

}  // namespace whip::model

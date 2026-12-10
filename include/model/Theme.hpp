#pragma once
// model/Theme.hpp -- the user's own colours. GTK-free.
//
// Whip is a utility you keep open, so its colours are yours (Scott, s001: "allow
// for custom colors for the theme like rouster"). Every colour the look paints
// with that is worth changing is a ROLE: an id, a heading it sits under on the
// Colours page, a title, and a default. The Theme holds the roles' current
// values; the UI turns them into a stylesheet (theme_css) and the drive map
// reads the filesystem roles directly.
//
// The Theme is an undo STORE (model/Undo.hpp's contract): Id = role id,
// Value = Rgb. get() always answers (a role never goes missing); put(nullopt)
// puts a role back to its default. Every change goes through the journal's one
// door -- a write outside it is counted as a stray and the selftest fails.
//
// Saved as ~/.config/whip/colours.json, only the roles that differ from their
// default, so a default changed in a later Whip reaches everyone who never
// touched that colour.

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace whip::model {

struct Rgb {
    std::uint8_t r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const = default;
};

// "#1b1530" / "1b1530" / "#abc" -> Rgb; anything else -> nullopt.
std::optional<Rgb> parse_hex(std::string_view s);
// Rgb -> "#1b1530" (lower case).
std::string to_hex(Rgb c);
// a .. b by t in [0,1] -- used to derive a button's darker end from its accent.
Rgb mix(Rgb a, Rgb b, double t);

struct Role {
    std::string id;       // "page.drives.top", "fs.ext4"
    std::string group;    // the Colours page heading
    std::string title;    // the row's words
    Rgb         def;
};

// Every role, in Colours-page order. A page's four roles are
// page.<id>.{glow,top,bottom,accent}, for every page in whip_nav().
const std::vector<Role>& roles();
const Role* find_role(std::string_view id);

class Theme {
public:
    using Id    = std::string;
    using Value = Rgb;

    // ── the journal's contract ──────────────────────────────────────────────
    std::optional<Rgb> get(const Id& id) const;           // nullopt only for an unknown id
    void put(const Id& id, const std::optional<Rgb>& v);  // nullopt: back to the default

    Rgb  colour(std::string_view id) const;   // the default's colour for an unknown id: black
    bool is_default(std::string_view id) const;
    std::vector<Id> changed() const;          // ids that differ from their default

    // ── the one-door guard ──────────────────────────────────────────────────
    void set_door(std::function<bool()> open) { m_door = std::move(open); }
    int  strays() const { return m_strays; }
    // A load is not a user choice and is not undoable: say so, by scope.
    struct Loading {
        explicit Loading(Theme& t) : m_t(t) { ++m_t.m_loading; }
        ~Loading() { --m_t.m_loading; }
        Theme& m_t;
    };
    // Called after every put: the UI re-applies the stylesheet and saves.
    void set_on_put(std::function<void(const Id&)> f) { m_on_put = std::move(f); }

    // ── the file ────────────────────────────────────────────────────────────
    std::string to_json() const;
    // Unknown ids and bad colours are skipped (and named in `error`); what is
    // good is kept. Returns false only when the text is not a JSON object.
    bool from_json(std::string_view text, std::string* error = nullptr);

private:
    std::map<std::string, Rgb, std::less<>> m_set;   // only non-defaults
    std::function<bool()>                   m_door;
    std::function<void(const Id&)>          m_on_put;
    int m_strays = 0;
    int m_loading = 0;
};

// The stylesheet that lays the theme over resources/look.css: each page's
// gradient, orb and act button (window.look.page-<id>), the sidebar's
// selection pill and the window's base. Loaded at a priority above look.css.
// `pages` are the page ids (from whip_nav()).
std::string theme_css(const Theme& t, const std::vector<std::string>& pages);

}  // namespace whip::model

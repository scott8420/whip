#include "UsagePage.hpp"
#include "Log.hpp"

#include <giomm/appinfo.h>
#include <giomm/menu.h>
#include <glibmm/convert.h>
#include <glibmm/main.h>
#include <glibmm/markup.h>
#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/stringlist.h>

#include <algorithm>
#include <cmath>
#include <functional>

namespace whip {

namespace W = widgets;

struct UsagePage::Job {
    model::ScanProgress progress;
    std::atomic<bool>   finished{false};
    std::shared_ptr<model::ScanResult> result;
};

namespace {

Gtk::Label* label(const std::string& name, const std::string& text, const char* cls = nullptr) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, name, text);
    l->set_xalign(0);
    l->set_wrap(true);
    if (cls) l->add_css_class(cls);
    return l;
}

void set_rgb(const Cairo::RefPtr<Cairo::Context>& cr, model::Rgb c, double a = 1.0) {
    cr->set_source_rgba(c.r / 255.0, c.g / 255.0, c.b / 255.0, a);
}

std::string thousands(std::uint64_t v) {
    std::string s = std::to_string(v);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(std::size_t(i), ",");
    return s;
}

}  // namespace

// ── the map ────────────────────────────────────────────────────────────────

class UsageMap : public Gtk::DrawingArea {
public:
    explicit UsageMap(const model::Theme& theme) : m_theme(theme) {
        set_name("usage.map");
        set_hexpand(true);
        set_vexpand(true);
        set_content_height(360);
        set_focusable(true);
        set_draw_func(sigc::mem_fun(*this, &UsageMap::draw));
        auto click = Gtk::GestureClick::create();
        click->set_button(0);
        click->signal_pressed().connect([this, c = click.get()](int, double x, double y) {
            grab_focus();
            const int t = hit(x, y);
            if (c->get_current_button() == 3) { if (t >= 0) m_sig_menu.emit(t, x, y); }
            else if (t >= 0) m_sig_activate.emit(t);
        });
        add_controller(click);
        auto motion = Gtk::EventControllerMotion::create();
        motion->signal_motion().connect([this](double x, double y) {
            const int t = hit(x, y);
            if (t != m_hover) { m_hover = t; queue_draw(); m_sig_hover.emit(t); }
        });
        motion->signal_leave().connect([this] { m_hover = -1; queue_draw(); m_sig_hover.emit(-1); });
        add_controller(motion);
    }

    void set(const model::UsageNode* folder) {
        m_folder = folder;
        m_tiles = folder ? model::tiles_for(*folder) : std::vector<model::Tile>{};
        m_hover = -1;
        m_w = -1;
        queue_draw();
    }
    const std::vector<model::Tile>& tiles() const { return m_tiles; }
    // A tile's rectangle, for aiming a popover.
    Gdk::Rectangle tile_rect(int t) const {
        if (t < 0 || t >= int(m_rects.size())) return {};
        const auto& r = m_rects[std::size_t(t)];
        return Gdk::Rectangle(int(r.x), int(r.y), int(r.w), int(r.h));
    }

    sigc::signal<void(int)>& signal_activate() { return m_sig_activate; }
    sigc::signal<void(int, double, double)>& signal_menu() { return m_sig_menu; }
    sigc::signal<void(int)>& signal_hover() { return m_sig_hover; }

private:
    void place(int w, int h) {
        std::vector<double> weights;
        for (const auto& t : m_tiles) weights.push_back(double(t.bytes));
        m_rects = model::squarify(weights, {2, 2, double(w - 4), double(h - 4)});
        m_w = w;
        m_h = h;
    }
    int hit(double x, double y) const {
        for (std::size_t i = 0; i < m_rects.size(); ++i) {
            const auto& r = m_rects[i];
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return int(i);
        }
        return -1;
    }
    model::Rgb colour(model::Kind k) const { return m_theme.colour("usage." + std::string(model::kind_id(k))); }

    void tile(const Cairo::RefPtr<Cairo::Context>& cr, const model::Rect& r, model::Kind k, double alpha) {
        set_rgb(cr, colour(k), alpha);
        cr->rectangle(r.x, r.y, r.w, r.h);
        cr->fill();
        // A soft cushion: light top-left, dark bottom-right.
        auto g = Cairo::LinearGradient::create(r.x, r.y, r.x + r.w, r.y + r.h);
        g->add_color_stop_rgba(0, 1, 1, 1, 0.16);
        g->add_color_stop_rgba(0.5, 1, 1, 1, 0.0);
        g->add_color_stop_rgba(1, 0, 0, 0, 0.22);
        cr->set_source(g);
        cr->rectangle(r.x, r.y, r.w, r.h);
        cr->fill();
    }

    void words(const Cairo::RefPtr<Cairo::Context>& cr, const model::Rect& r, const std::string& markup) {
        auto layout = create_pango_layout("");
        layout->set_markup(markup);
        layout->set_width(int(std::max(0.0, r.w - 10) * PANGO_SCALE));
        layout->set_ellipsize(Pango::EllipsizeMode::END);
        int lw = 0, lh = 0;
        layout->get_pixel_size(lw, lh);
        if (lh > r.h - 4) return;
        cr->set_source_rgba(0, 0, 0, 0.5);
        cr->move_to(r.x + 6, r.y + 4);
        layout->show_in_cairo_context(cr);
        cr->set_source_rgba(1, 1, 1, 0.96);
        cr->move_to(r.x + 5, r.y + 3);
        layout->show_in_cairo_context(cr);
    }

    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
        if (!m_folder || m_tiles.empty()) {
            auto layout = create_pango_layout(m_folder ? "This folder is empty." : "Choose a filesystem and press Scan.");
            int lw = 0, lh = 0;
            layout->get_pixel_size(lw, lh);
            cr->set_source_rgba(1, 1, 1, 0.6);
            cr->move_to((w - lw) / 2.0, (h - lh) / 2.0);
            layout->show_in_cairo_context(cr);
            return;
        }
        if (w != m_w || h != m_h || m_rects.size() != m_tiles.size()) place(w, h);
        for (std::size_t i = 0; i < m_tiles.size(); ++i) {
            const auto& t = m_tiles[i];
            const auto& r = m_rects[i];
            tile(cr, r, t.kind, t.child < 0 ? 0.45 : 0.9);
            // A folder big enough shows what is inside it, one level down.
            const model::UsageNode* c = t.child >= 0 ? &m_folder->children[std::size_t(t.child)] : nullptr;
            if (c && c->dir && r.w > 70 && r.h > 50) {
                const model::Rect in{r.x + 3, r.y + 20, r.w - 6, r.h - 23};
                const auto sub = model::tiles_for(*c, 0.01);
                std::vector<double> ws;
                for (const auto& s : sub) ws.push_back(double(s.bytes));
                const auto rs = model::squarify(ws, in);
                for (std::size_t k = 0; k < sub.size(); ++k) {
                    tile(cr, rs[k], sub[k].kind, 0.75);
                    cr->set_source_rgba(0, 0, 0, 0.35);
                    cr->set_line_width(1);
                    cr->rectangle(rs[k].x + 0.5, rs[k].y + 0.5, rs[k].w - 1, rs[k].h - 1);
                    cr->stroke();
                }
            }
            // The seam and the words.
            cr->set_source_rgba(0, 0, 0, 0.55);
            cr->set_line_width(1.5);
            cr->rectangle(r.x + 0.75, r.y + 0.75, r.w - 1.5, r.h - 1.5);
            cr->stroke();
            if (r.w > 46 && r.h > 18) {
                const std::string name = (t.dir ? "\U0001F4C1 " : "") + t.name;
                std::string m = "<b>" + Glib::Markup::escape_text(name) + "</b>";
                if (r.h > 36 && !(c && c->dir && r.w > 70 && r.h > 50))
                    m += "\n<small>" + Glib::Markup::escape_text(model::human_size(t.bytes)) + "</small>";
                else
                    m += "  <small>" + Glib::Markup::escape_text(model::human_size(t.bytes)) + "</small>";
                words(cr, r, m);
            }
            if (int(i) == m_hover) {
                cr->set_source_rgba(1, 1, 1, 0.95);
                cr->set_line_width(2.5);
                cr->rectangle(r.x + 1.5, r.y + 1.5, r.w - 3, r.h - 3);
                cr->stroke();
            }
        }
    }

    const model::Theme&         m_theme;
    const model::UsageNode*     m_folder = nullptr;
    std::vector<model::Tile>    m_tiles;
    std::vector<model::Rect>    m_rects;
    int                         m_w = -1, m_h = -1;
    int                         m_hover = -1;
    sigc::signal<void(int)>              m_sig_activate;
    sigc::signal<void(int, double, double)> m_sig_menu;
    sigc::signal<void(int)>              m_sig_hover;
};

// ── the page ───────────────────────────────────────────────────────────────

UsagePage::UsagePage(const model::Theme& theme)
    : W::Box("usage.page", Gtk::Orientation::VERTICAL, 6),
      m_theme(theme),
      m_title("usage.title", "Usage"),
      m_sub("usage.sub", "What fills a filesystem: every folder as a rectangle as big as the space it takes, "
                         "coloured by the kind of files in it. Click a folder to go in."),
      m_scan("usage.scan", "Scan"),
      m_cancel("usage.cancel", "Stop"),
      m_progress("usage.progress"),
      m_up("usage.up"),
      m_where("usage.where"),
      m_words("usage.words"),
      m_side("usage.side", Gtk::Orientation::VERTICAL, 4),
      m_hover("usage.hover") {
    set_margin_top(18);
    auto* top = Gtk::make_managed<W::Box>(W::unregistered, "usage.top", Gtk::Orientation::VERTICAL, 2);
    m_title.add_css_class("hero-title");
    m_title.set_xalign(0);
    m_sub.add_css_class("hero-sub");
    m_sub.set_xalign(0);
    m_sub.set_wrap(true);
    top->append(m_title);
    top->append(m_sub);
    top->set_margin_start(32);
    top->set_margin_end(32);
    top->set_margin_bottom(8);
    append(*top);

    auto* body = Gtk::make_managed<W::Box>(W::unregistered, "usage.body", Gtk::Orientation::VERTICAL, 8);
    body->set_margin_start(28);
    body->set_margin_end(28);
    body->set_margin_bottom(20);
    body->set_vexpand(true);

    auto* row = Gtk::make_managed<W::Box>(W::unregistered, "usage.row", Gtk::Orientation::HORIZONTAL, 10);
    m_mount_list = Gtk::make_managed<Gtk::DropDown>(Gtk::StringList::create({}));
    m_mount_list->set_name("usage.mount");
    m_mount_list->set_hexpand(true);
    m_mount_list->property_selected().signal_changed().connect([this] {
        if (m_job) return;
        const auto* m = chosen();
        auto it = m ? m_done.find(m->point) : m_done.end();
        m_result = it == m_done.end() ? nullptr : it->second;
        m_path.clear();
        show_folder();
    });
    row->append(*m_mount_list);
    m_scan.add_css_class("act");
    m_scan.signal_clicked().connect(sigc::mem_fun(*this, &UsagePage::start_scan));
    row->append(m_scan);
    m_cancel.add_css_class("ghost");
    m_cancel.set_visible(false);
    m_cancel.signal_clicked().connect([this] { if (m_job) m_job->progress.cancel = true; });
    row->append(m_cancel);
    body->append(*row);

    m_bar.set_name("usage.bar");
    m_bar.set_visible(false);
    body->append(m_bar);
    m_progress.set_xalign(0);
    m_progress.add_css_class("dim");
    m_progress.set_visible(false);
    body->append(m_progress);
    m_words.set_xalign(0);
    m_words.set_wrap(true);
    m_words.add_css_class("dim");
    body->append(m_words);

    auto* path = Gtk::make_managed<W::Box>(W::unregistered, "usage.pathrow", Gtk::Orientation::HORIZONTAL, 8);
    m_up.set_icon_name("go-up-symbolic");
    m_up.add_css_class("ghost");
    m_up.add_css_class("small");
    m_up.set_tooltip_text("Up a folder (Backspace)");
    m_up.signal_clicked().connect(sigc::mem_fun(*this, &UsagePage::go_up));
    path->append(m_up);
    m_where.set_xalign(0);
    m_where.set_hexpand(true);
    m_where.set_ellipsize(Pango::EllipsizeMode::START);
    m_where.add_css_class("card-title");
    path->append(m_where);
    body->append(*path);

    auto* split = Gtk::make_managed<W::Box>(W::unregistered, "usage.split", Gtk::Orientation::HORIZONTAL, 12);
    split->set_vexpand(true);
    m_map = Gtk::make_managed<UsageMap>(m_theme);
    split->append(*m_map);
    auto* side_scroll = Gtk::make_managed<W::ScrolledWindow>(W::unregistered, "usage.side.scroll");
    side_scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    side_scroll->set_size_request(300, -1);
    side_scroll->set_hexpand(false);   // its labels would otherwise pull the space from the map
    side_scroll->set_child(m_side);
    split->append(*side_scroll);
    body->append(*split);
    m_hover.set_xalign(0);
    m_hover.add_css_class("dim");
    body->append(m_hover);
    append(*body);

    m_map->signal_activate().connect(sigc::mem_fun(*this, &UsagePage::go_in));
    m_map->signal_menu().connect(sigc::mem_fun(*this, &UsagePage::on_menu));
    m_map->signal_hover().connect([this](int t) {
        if (t < 0 || t >= int(m_map->tiles().size())) { m_hover.set_text(""); return; }
        const auto& tile = m_map->tiles()[std::size_t(t)];
        m_hover.set_text(tile.name + " — " + model::tile_words(tile) +
                         (tile.dir ? ". Click to go in." : ""));
    });

    // Right-click menu, owned here: usage.* actions.
    m_actions = Gio::SimpleActionGroup::create();
    m_actions->add_action("open", [this] {
        std::string p = tile_path(m_menu_tile);
        const auto& tiles = m_map->tiles();
        if (m_menu_tile >= 0 && m_menu_tile < int(tiles.size()) && !tiles[std::size_t(m_menu_tile)].dir)
            p = folder_path();   // a file, or the small files: its folder
        try { Gio::AppInfo::launch_default_for_uri(Glib::filename_to_uri(p)); }
        catch (const Glib::Error& e) {
            if (auto lg = log::get(log::Area::Shell)) lg->warn("couldn't open {}: {}", p, e.what());
        }
    });
    m_actions->add_action("copy", [this] { m_sig_copy.emit(tile_path(m_menu_tile)); });
    m_actions->add_action("in", [this] { go_in(m_menu_tile); });
    m_actions->add_action("up", sigc::mem_fun(*this, &UsagePage::go_up));
    insert_action_group("usage", m_actions);
    m_menu.set_has_arrow(true);
    m_menu.set_parent(*m_map);

    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect([this](guint k, guint, Gdk::ModifierType) {
        if (k == GDK_KEY_BackSpace) { go_up(); return true; }
        return false;
    }, false);
    m_map->add_controller(keys);
    show_folder();
}

UsagePage::~UsagePage() {
    m_poll.disconnect();
    if (m_job) m_job->progress.cancel = true;
    if (m_worker.joinable()) m_worker.join();
    if (m_menu.get_parent()) m_menu.unparent();
}

void UsagePage::repaint_colours() { m_map->queue_draw(); show_folder(); }

void UsagePage::set_drives(const std::vector<model::Drive>& drives) {
    std::string keep;
    if (const auto* m = chosen()) keep = m->point;
    if (!m_want.empty()) keep = m_want;
    std::vector<Mount> mounts;
    std::function<void(const model::Volume&)> walk = [&](const model::Volume& v) {
        for (const auto& mp : v.mounts) {
            if (mp.empty() || mp[0] != '/') continue;   // [SWAP]
            Mount m;
            m.point = mp;
            m.device = v.path;
            if (v.fsused) m.used = *v.fsused;
            m.words = mp + "  —  " + (v.label.empty() ? v.name : v.label) +
                      (v.fstype.empty() ? "" : ", " + v.fstype);
            if (v.fsused && v.fsavail)
                m.words += ", " + model::human_size(*v.fsused) + " used of " + model::human_size(*v.fsused + *v.fsavail);
            mounts.push_back(std::move(m));
        }
        for (const auto& c : v.children) walk(c);
    };
    for (const auto& d : drives) walk(d.dev);
    std::sort(mounts.begin(), mounts.end(), [](const Mount& a, const Mount& b) { return a.point < b.point; });
    bool same = mounts.size() == m_mounts.size();
    for (std::size_t i = 0; same && i < mounts.size(); ++i)
        same = mounts[i].point == m_mounts[i].point && mounts[i].device == m_mounts[i].device;
    // Scans of mounts that are gone (a stick pulled out) are dropped.
    for (auto it = m_done.begin(); it != m_done.end();)
        it = std::any_of(mounts.begin(), mounts.end(), [&](const Mount& m) { return m.point == it->first; })
                 ? std::next(it) : m_done.erase(it);
    m_mounts = std::move(mounts);
    if (same && m_want.empty()) return;   // keep the list (and the drop-down's state) still
    std::vector<Glib::ustring> names;
    guint sel = 0;
    for (std::size_t i = 0; i < m_mounts.size(); ++i) {
        names.push_back(m_mounts[i].words);
        if (m_mounts[i].point == keep) sel = guint(i);
    }
    m_mount_list->set_model(Gtk::StringList::create(names));
    if (!m_mounts.empty()) m_mount_list->set_selected(sel);
    if (!m_want.empty() && sel < m_mounts.size() && m_mounts[sel].point == m_want) {
        m_want.clear();
        if (!m_done.count(m_mounts[sel].point)) start_scan();
    }
    m_scan.set_sensitive(!m_mounts.empty() && !m_job);
}

void UsagePage::show_mount(const std::string& mount) {
    for (std::size_t i = 0; i < m_mounts.size(); ++i)
        if (m_mounts[i].point == mount) {
            if (m_job) return;
            m_mount_list->set_selected(guint(i));
            if (!m_done.count(mount)) start_scan();
            return;
        }
    m_want = mount;   // the next reading will have it
}

const UsagePage::Mount* UsagePage::chosen() const {
    const guint i = m_mount_list ? m_mount_list->get_selected() : GTK_INVALID_LIST_POSITION;
    return i < m_mounts.size() ? &m_mounts[i] : nullptr;
}

// ── scanning ───────────────────────────────────────────────────────────────

void UsagePage::start_scan() {
    const auto* m = chosen();
    if (!m || m_job) return;
    m_scanning = m->point;
    m_job = std::make_shared<Job>();
    if (m_worker.joinable()) m_worker.join();
    if (auto lg = log::get(log::Area::Io)) lg->info("usage: scanning {}", m_scanning);
    m_worker = std::thread([job = m_job, path = m_scanning] {
        job->result = std::make_shared<model::ScanResult>(model::scan_usage(path, job->progress));
        job->finished = true;
    });
    m_scan.set_sensitive(false);
    m_mount_list->set_sensitive(false);
    m_cancel.set_visible(true);
    m_bar.set_visible(true);
    m_progress.set_visible(true);
    m_progress.set_text("Looking…");
    m_poll = Glib::signal_timeout().connect(sigc::mem_fun(*this, &UsagePage::tick), 150);
}

bool UsagePage::tick() {
    if (!m_job) return false;
    if (m_job->finished) { finished(); return false; }
    const std::uint64_t used = chosen() ? chosen()->used : 0;
    const std::uint64_t b = m_job->progress.bytes.load();
    if (used > 0) m_bar.set_fraction(std::min(1.0, double(b) / double(used)));
    else m_bar.pulse();
    m_progress.set_text(thousands(m_job->progress.files.load()) + " files, " + model::human_size(b) + " so far");
    return true;
}

void UsagePage::finished() {
    auto job = m_job;
    if (m_worker.joinable()) m_worker.join();
    m_job.reset();
    m_poll.disconnect();
    m_scan.set_sensitive(!m_mounts.empty());
    m_scan.set_label("Scan again");
    m_mount_list->set_sensitive(true);
    m_cancel.set_visible(false);
    m_bar.set_visible(false);
    m_progress.set_visible(false);
    if (auto lg = log::get(log::Area::Io))
        lg->info("usage: {} done: {} files, {} bytes, {} unreadable, {} other fs, cancelled={}", m_scanning,
                 job->result->root.files, job->result->root.bytes, job->result->unreadable, job->result->other_fs,
                 job->result->cancelled);
    m_done[m_scanning] = job->result;
    const auto* m = chosen();
    if (m && m->point == m_scanning) {
        m_result = job->result;
        m_path.clear();
        show_folder();
    }
}

// ── moving around ──────────────────────────────────────────────────────────

const model::UsageNode* UsagePage::folder() const {
    if (!m_result) return nullptr;
    const model::UsageNode* n = &m_result->root;
    for (int i : m_path) {
        if (i < 0 || i >= int(n->children.size())) return n;
        n = &n->children[std::size_t(i)];
    }
    return n;
}

std::string UsagePage::folder_path() const {
    if (!m_result) return {};
    std::string p = m_result->root.name;
    const model::UsageNode* n = &m_result->root;
    for (int i : m_path) {
        n = &n->children[std::size_t(i)];
        p += (p.ends_with('/') ? "" : "/") + n->name;
    }
    return p;
}

std::string UsagePage::tile_path(int t) const {
    const auto& tiles = m_map->tiles();
    const auto* f = folder();
    if (!f || t < 0 || t >= int(tiles.size()) || tiles[std::size_t(t)].child < 0) return folder_path();
    const auto& c = f->children[std::size_t(tiles[std::size_t(t)].child)];
    if (c.small) return folder_path();
    const std::string base = folder_path();
    return base + (base.ends_with('/') ? "" : "/") + c.name;
}

void UsagePage::go_in(int t) {
    const auto& tiles = m_map->tiles();
    if (t < 0 || t >= int(tiles.size()) || !tiles[std::size_t(t)].dir || tiles[std::size_t(t)].child < 0) return;
    m_path.push_back(tiles[std::size_t(t)].child);
    show_folder();
}

void UsagePage::go_up() {
    if (m_path.empty()) return;
    m_path.pop_back();
    show_folder();
}

void UsagePage::show_folder() {
    const auto* f = folder();
    m_map->set(f);
    m_up.set_sensitive(!m_path.empty());
    m_where.set_text(f ? folder_path() + "  ·  " + model::human_size(f->bytes) : "");
    const auto* m = chosen();
    if (m_result) m_words.set_text(model::usage_words(*m_result, m ? m->used : 0));
    else m_words.set_text(m ? "Not scanned yet. Scan reads every folder you may read; it can take a minute "
                              "on a big drive. Nothing is changed." : "No mounted filesystems.");
    m_hover.set_text(f ? "Hover over a rectangle for its size; right-click for more." : "");

    // The side list: the biggest items here, then the kinds.
    while (auto* c = m_side.get_first_child()) m_side.remove(*c);
    if (!f) return;
    m_side.append(*label("usage.side.head", "Biggest here", "card-title"));
    const auto& tiles = m_map->tiles();
    for (std::size_t i = 0; i < tiles.size() && i < 14; ++i) {
        const auto& t = tiles[i];
        const std::string nm = "usage.side." + std::to_string(i);
        auto* b = Gtk::make_managed<W::Button>(W::unregistered, nm);
        b->add_css_class("flat");
        auto* rowb = Gtk::make_managed<W::Box>(W::unregistered, nm + ".row", Gtk::Orientation::HORIZONTAL, 8);
        auto* dot = Gtk::make_managed<Gtk::DrawingArea>();
        dot->set_content_width(10);
        dot->set_content_height(10);
        dot->set_valign(Gtk::Align::CENTER);
        const model::Rgb col = m_theme.colour("usage." + std::string(model::kind_id(t.kind)));
        dot->set_draw_func([col](const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
            set_rgb(cr, col);
            cr->arc(w / 2.0, h / 2.0, std::min(w, h) / 2.0, 0, 2 * M_PI);
            cr->fill();
        });
        rowb->append(*dot);
        auto* n = label(nm + ".name", (t.dir ? "\U0001F4C1 " : "") + t.name);
        n->set_wrap(false);
        n->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
        n->set_hexpand(true);
        rowb->append(*n);
        const double pct = f->bytes ? 100.0 * double(t.bytes) / double(f->bytes) : 0;
        char pbuf[16];
        std::snprintf(pbuf, sizeof pbuf, "%.0f%%", pct);
        auto* sz = label(nm + ".size", model::human_size(t.bytes) + "  " + pbuf, "dim");
        sz->set_wrap(false);
        rowb->append(*sz);
        b->set_child(*rowb);
        b->set_sensitive(t.dir && t.child >= 0);
        b->set_tooltip_text(model::tile_words(t));
        b->signal_clicked().connect([this, i] { go_in(int(i)); });
        m_side.append(*b);
    }
    // Kinds in this folder.
    auto* kh = label("usage.side.kinds", "What it is", "card-title");
    kh->set_margin_top(10);
    m_side.append(*kh);
    std::vector<std::pair<std::uint64_t, int>> kinds;
    for (int k = 0; k < model::kKinds; ++k)
        if (f->by_kind[std::size_t(k)] > 0) kinds.push_back({f->by_kind[std::size_t(k)], k});
    std::sort(kinds.rbegin(), kinds.rend());
    for (const auto& [bytes, k] : kinds) {
        const std::string nm = "usage.kind." + std::to_string(k);
        auto* r = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::HORIZONTAL, 8);
        auto* dot = Gtk::make_managed<Gtk::DrawingArea>();
        dot->set_content_width(10);
        dot->set_content_height(10);
        dot->set_valign(Gtk::Align::CENTER);
        const model::Rgb col = m_theme.colour("usage." + std::string(model::kind_id(model::Kind(k))));
        dot->set_draw_func([col](const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
            set_rgb(cr, col);
            cr->arc(w / 2.0, h / 2.0, std::min(w, h) / 2.0, 0, 2 * M_PI);
            cr->fill();
        });
        r->append(*dot);
        auto* n = label(nm + ".name", std::string(model::kind_title(model::Kind(k))));
        n->set_hexpand(true);
        r->append(*n);
        auto* sz = label(nm + ".size", model::human_size(bytes), "dim");
        sz->set_wrap(false);
        r->append(*sz);
        r->set_margin_start(10);
        m_side.append(*r);
    }
}

void UsagePage::on_menu(int t, double x, double y) {
    m_menu_tile = t;
    const auto& tiles = m_map->tiles();
    const bool dir = t >= 0 && t < int(tiles.size()) && tiles[std::size_t(t)].dir && tiles[std::size_t(t)].child >= 0;
    auto menu = Gio::Menu::create();
    auto a = Gio::Menu::create();
    if (dir) a->append("Go in", "usage.in");
    a->append(dir ? "Open in Files" : "Open its folder in Files", "usage.open");
    a->append("Copy path", "usage.copy");
    menu->append_section(a);
    if (!m_path.empty()) {
        auto b = Gio::Menu::create();
        b->append("Up a folder", "usage.up");
        menu->append_section(b);
    }
    m_menu.set_menu_model(menu);
    m_menu.set_pointing_to(Gdk::Rectangle(int(x), int(y), 1, 1));
    m_menu.popup();
}

}  // namespace whip

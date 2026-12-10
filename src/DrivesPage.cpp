#include "DrivesPage.hpp"
#include "DiskMap.hpp"

#include <gtkmm/gestureclick.h>
#include <gtkmm/separator.h>

namespace whip {

namespace {

namespace W = widgets;

Gtk::Label* label(const std::string& name, const std::string& text, const char* cls = nullptr) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, name, text);
    l->set_xalign(0);
    if (cls) l->add_css_class(cls);
    return l;
}

std::string drive_icon(const model::Drive& d) {
    if (d.dev.type == "rom") return "media-optical-symbolic";
    if (d.tran == "usb" || d.removable) return "drive-removable-media-symbolic";
    return "drive-harddisk-symbolic";
}

// One line under a slice's name: what is on it, and where it is mounted.
std::string what_line(const model::Segment& s) {
    if (s.kind == model::SegKind::Free) return "Unallocated";
    const model::Volume* v = s.vol;
    const model::Volume* in = model::innermost(v);
    std::string fs;
    if (v->fstype == "crypto_LUKS") fs = in == v ? "Encrypted (locked)" : "Encrypted → " + in->fstype;
    else if (v->fstype == "LVM2_member") fs = "LVM";
    else fs = v->fstype.empty() ? (v->parttypename.empty() ? "Unknown" : v->parttypename) : v->fstype;
    if (!in->fsver.empty() && in->fstype == fs) fs += " " + in->fsver;
    const std::string m = model::mount_point(*v);
    return m.empty() ? fs : fs + "  ·  " + m;
}

std::string name_line(const model::Segment& s) {
    if (s.kind == model::SegKind::Free) return "Free space";
    const model::Volume* v = s.vol;
    const model::Volume* in = model::innermost(v);
    std::string n = v->name;
    const std::string& lab = !in->label.empty() ? in->label : v->partlabel;
    if (!lab.empty()) n += "  —  " + lab;
    return n;
}

std::string usage_line(const model::Segment& s) {
    if (s.kind == model::SegKind::Free || !s.vol) return {};
    const model::Volume* in = model::innermost(s.vol);
    if (!in->fsavail) return {};
    return model::human_size(*in->fsavail) + " free";
}

}  // namespace

struct DrivesPage::Card {
    Gtk::Box*              box = nullptr;
    Gtk::Box*              head = nullptr;
    DiskMap*               map = nullptr;
    std::vector<Gtk::Box*> rows;
    std::vector<Swatch*>   swatches;
    std::vector<model::Segment> segs;   // point into m_drives, which stays put until the next show()
};

DrivesPage::DrivesPage(const model::Theme& theme)
    : W::Box("drives.page", Gtk::Orientation::VERTICAL, 6),
      m_theme(theme),
      m_title("drives.title", "Drives"),
      m_sub("drives.sub"),
      m_scroll("drives.scroll"),
      m_list("drives.list", Gtk::Orientation::VERTICAL, 16) {
    set_margin_top(18);
    m_title.add_css_class("hero-title");
    m_title.set_xalign(0);
    m_title.set_margin_start(32);
    m_sub.add_css_class("hero-sub");
    m_sub.set_xalign(0);
    m_sub.set_margin_start(32);
    m_sub.set_margin_bottom(8);
    append(m_title);
    append(m_sub);

    m_list.set_margin_start(28);
    m_list.set_margin_end(28);
    m_list.set_margin_bottom(28);
    m_scroll.set_child(m_list);
    m_scroll.set_vexpand(true);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    append(m_scroll);
}

DrivesPage::~DrivesPage() = default;

const model::Drive* DrivesPage::drive(int i) const {
    return i >= 0 && i < int(m_drives.size()) ? &m_drives[std::size_t(i)] : nullptr;
}

const model::Segment* DrivesPage::segment(Target t) const {
    if (t.drive < 0 || t.drive >= int(m_cards.size()) || t.seg < 0) return nullptr;
    const auto& segs = m_cards[std::size_t(t.drive)]->segs;
    return t.seg < int(segs.size()) ? &segs[std::size_t(t.seg)] : nullptr;
}

void DrivesPage::show(std::vector<model::Drive> drives, const std::string& error) {
    // Remember the selection by device, not by index: a USB stick plugged in
    // above it moves every index.
    std::string keep_dev, keep_part;
    if (const auto* d = drive(m_sel.drive)) {
        keep_dev = d->dev.path;
        if (const auto* s = segment(m_sel); s && s->vol) keep_part = s->vol->path;
    }

    while (auto* c = m_list.get_first_child()) m_list.remove(*c);
    m_cards.clear();
    m_drives.clear();
    for (auto& d : drives)
        if (model::shown(d)) m_drives.push_back(std::move(d));
    m_sel = {};

    if (!error.empty()) {
        m_sub.set_text("Couldn't read the drives.");
        auto* l = label("drives.error", error, "stop");
        l->set_wrap(true);
        m_list.append(*l);
        return;
    }

    std::uint64_t total = 0;
    for (const auto& d : m_drives) total += d.dev.size;
    m_sub.set_text(m_drives.empty() ? "No drives found."
                   : std::to_string(m_drives.size()) + (m_drives.size() == 1 ? " drive, " : " drives, ") +
                         model::human_size(total) + " in all. Right-click anything for what you can do.");

    for (int i = 0; i < int(m_drives.size()); ++i) build_card(i);

    for (int i = 0; i < int(m_drives.size()); ++i) {
        if (m_drives[std::size_t(i)].dev.path != keep_dev) continue;
        Target t{i, -1};
        const auto& segs = m_cards[std::size_t(i)]->segs;
        for (int s = 0; s < int(segs.size()); ++s)
            if (segs[std::size_t(s)].vol && segs[std::size_t(s)].vol->path == keep_part) t.seg = s;
        select(t);
    }
}

void DrivesPage::build_card(int index) {
    const model::Drive& d = m_drives[std::size_t(index)];
    auto card = std::make_unique<Card>();
    const std::string nm = "drives.card" + std::to_string(index);

    card->box = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::VERTICAL, 10);
    card->box->add_css_class("card");

    // ── heading: icon, title + facts, size ─────────────────────────────────
    card->head = Gtk::make_managed<W::Box>(W::unregistered, nm + ".head", Gtk::Orientation::HORIZONTAL, 12);
    auto* icon = Gtk::make_managed<W::Image>(W::unregistered, nm + ".icon");
    icon->set_from_icon_name(drive_icon(d));
    icon->set_pixel_size(32);
    card->head->append(*icon);

    auto* words = Gtk::make_managed<W::Box>(W::unregistered, nm + ".words", Gtk::Orientation::VERTICAL, 2);
    words->set_hexpand(true);
    words->append(*label(nm + ".name", model::drive_title(d), "card-title"));
    std::string facts = d.dev.path;
    if (auto b = model::bus_label(d.tran); !b.empty()) facts += "  ·  " + b;
    if (d.dev.type != "rom") facts += "  ·  " + model::table_label(d.pttype);
    if (d.removable) facts += "  ·  removable";
    if (d.readonly) facts += "  ·  read-only";
    words->append(*label(nm + ".facts", facts, "card-sub"));
    card->head->append(*words);
    card->head->append(*label(nm + ".size", model::human_size(d.dev.size), "card-big"));

    auto head_click = Gtk::GestureClick::create();
    head_click->set_button(3);
    head_click->signal_pressed().connect([this, index, h = card->head](int, double x, double y) {
        select({index, -1});
        m_sig_menu.emit({index, -1}, *h, x, y);
    });
    card->head->add_controller(head_click);
    card->box->append(*card->head);

    // ── the map ────────────────────────────────────────────────────────────
    card->map = Gtk::make_managed<DiskMap>(m_theme);
    card->map->set_name(nm + ".map");
    card->map->set_drive(&d);
    card->map->signal_select().connect([this, index](int seg) { select({index, seg}); });
    card->map->signal_menu().connect([this, index, m = card->map](int seg, double x, double y) {
        m_sig_menu.emit({index, seg}, *m, x, y);
    });
    card->box->append(*card->map);

    // ── one row per slice ──────────────────────────────────────────────────
    card->segs = model::layout(d);
    const auto& segs = card->segs;
    for (int s = 0; s < int(segs.size()); ++s) {
        const auto& seg = segs[std::size_t(s)];
        const std::string rn = nm + ".row" + std::to_string(s);
        auto* row = Gtk::make_managed<W::Box>(W::unregistered, rn, Gtk::Orientation::HORIZONTAL, 10);
        row->add_css_class("part-row");

        const std::string role = seg.kind == model::SegKind::Free || !seg.vol
                                     ? "fs.free" : "fs." + model::colour_key(*model::innermost(seg.vol));
        auto* sw = Gtk::make_managed<Swatch>(m_theme, role, 12);
        row->append(*sw);
        card->swatches.push_back(sw);

        auto* col = Gtk::make_managed<W::Box>(W::unregistered, rn + ".col", Gtk::Orientation::VERTICAL, 0);
        col->set_hexpand(true);
        col->append(*label(rn + ".name", name_line(seg), "part-name"));
        col->append(*label(rn + ".what", what_line(seg), "dim"));
        row->append(*col);

        if (auto u = usage_line(seg); !u.empty()) {
            auto* ul = label(rn + ".use", u, "dim");
            ul->set_valign(Gtk::Align::CENTER);
            row->append(*ul);
        }
        auto* size = label(rn + ".size", model::human_size(seg.size), "part-size");
        size->set_width_chars(9);
        size->set_xalign(1);
        size->set_valign(Gtk::Align::CENTER);
        row->append(*size);

        auto click = Gtk::GestureClick::create();
        click->set_button(0);
        click->signal_pressed().connect([this, index, s, row, c = click.get()](int, double x, double y) {
            select({index, s});
            if (c->get_current_button() == 3) m_sig_menu.emit({index, s}, *row, x, y);
        });
        row->add_controller(click);

        card->box->append(*row);
        card->rows.push_back(row);
    }

    m_list.append(*card->box);
    m_cards.push_back(std::move(card));
}

void DrivesPage::select(Target t) {
    m_sel = t;
    for (int i = 0; i < int(m_cards.size()); ++i) {
        auto& c = *m_cards[std::size_t(i)];
        c.map->set_selected(i == t.drive ? t.seg : -1);
        for (int s = 0; s < int(c.rows.size()); ++s) {
            if (i == t.drive && s == t.seg) c.rows[std::size_t(s)]->add_css_class("selected");
            else                            c.rows[std::size_t(s)]->remove_css_class("selected");
        }
        if (i == t.drive && t.seg < 0) c.box->add_css_class("selected");
        else                           c.box->remove_css_class("selected");
    }
}

void DrivesPage::repaint_colours() {
    for (auto& c : m_cards) {
        c->map->queue_draw();
        for (auto* s : c->swatches) s->queue_draw();
    }
}

}  // namespace whip

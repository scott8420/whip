#include "DetailsPanel.hpp"
#include "model/Format.hpp"
#include "model/Help.hpp"

#include <gtkmm/grid.h>
#include <gtkmm/image.h>

namespace whip {

namespace {
namespace W = widgets;
}

DetailsPanel::DetailsPanel()
    : W::Box("details.panel", Gtk::Orientation::VERTICAL, 0),
      m_scroll("details.scroll"),
      m_body("details.body", Gtk::Orientation::VERTICAL, 8) {
    add_css_class("details-panel");
    set_size_request(340, -1);
    m_body.set_margin(18);
    m_scroll.set_child(m_body);
    m_scroll.set_vexpand(true);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    append(m_scroll);
    show_none(0);
}

void DetailsPanel::clear() {
    while (auto* c = m_body.get_first_child()) m_body.remove(*c);
}

void DetailsPanel::heading(const std::string& icon, const std::string& title, const std::string& sub) {
    auto* row = Gtk::make_managed<W::Box>(W::unregistered, "details.head", Gtk::Orientation::HORIZONTAL, 10);
    auto* img = Gtk::make_managed<W::Image>(W::unregistered, "details.icon");
    img->set_from_icon_name(icon);
    img->set_pixel_size(32);
    img->set_valign(Gtk::Align::START);
    row->append(*img);
    auto* col = Gtk::make_managed<W::Box>(W::unregistered, "details.head.col", Gtk::Orientation::VERTICAL, 2);
    auto* t = Gtk::make_managed<W::Label>(W::unregistered, "details.title", title);
    t->add_css_class("card-title");
    t->set_xalign(0);
    t->set_wrap(true);
    col->append(*t);
    if (!sub.empty()) {
        auto* s = Gtk::make_managed<W::Label>(W::unregistered, "details.sub", sub);
        s->add_css_class("card-sub");
        s->set_xalign(0);
        s->set_wrap(true);
        col->append(*s);
    }
    row->append(*col);
    m_body.append(*row);
}

void DetailsPanel::section(const std::string& title) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, "details.section", title);
    l->add_css_class("colour-group");
    l->add_css_class("accent-text");
    l->set_xalign(0);
    m_body.append(*l);
}

void DetailsPanel::para(const std::string& text, const char* cls) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, "details.para", text);
    l->set_xalign(0);
    l->set_wrap(true);
    l->set_max_width_chars(40);
    l->set_selectable(true);
    l->set_focusable(false);
    if (cls) l->add_css_class(cls);
    m_body.append(*l);
}

void DetailsPanel::facts(const std::vector<model::Fact>& rows) {
    auto* g = Gtk::make_managed<Gtk::Grid>();
    g->set_name("details.facts");
    g->set_column_spacing(12);
    g->set_row_spacing(4);
    int r = 0;
    for (const auto& f : rows) {
        auto* k = Gtk::make_managed<W::Label>(W::unregistered, "details.fact.k", f.label);
        k->add_css_class("dim");
        k->set_xalign(0);
        k->set_valign(Gtk::Align::START);
        auto* v = Gtk::make_managed<W::Label>(W::unregistered, "details.fact.v", f.value);
        v->set_xalign(0);
        v->set_wrap(true);
        v->set_wrap_mode(Pango::WrapMode::WORD_CHAR);
        v->set_max_width_chars(26);
        v->set_selectable(true);
        v->set_focusable(false);
        g->attach(*k, 0, r);
        g->attach(*v, 1, r);
        ++r;
    }
    m_body.append(*g);
}

void DetailsPanel::warning(const std::string& text) {
    auto* box = Gtk::make_managed<W::Box>(W::unregistered, "details.warning", Gtk::Orientation::HORIZONTAL, 10);
    box->add_css_class("warning-banner");
    auto* img = Gtk::make_managed<W::Image>(W::unregistered, "details.warning.icon");
    img->set_from_icon_name("dialog-warning-symbolic");
    img->set_pixel_size(24);
    img->set_valign(Gtk::Align::START);
    box->append(*img);
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, "details.warning.text", text);
    l->set_xalign(0);
    l->set_wrap(true);
    l->set_max_width_chars(36);
    box->append(*l);
    m_body.append(*box);
}

void DetailsPanel::button(const std::string& label, const std::string& action, bool danger) {
    auto* b = Gtk::make_managed<W::Button>(W::unregistered, "details.button." + action, label);
    b->add_css_class(danger ? "act" : "ghost");
    if (danger) b->add_css_class("destructive-action");
    b->set_halign(Gtk::Align::START);
    b->signal_clicked().connect([this, action] { m_sig_action.emit(action); });
    m_body.append(*b);
}

void DetailsPanel::show_none(int drives) {
    clear();
    heading("dialog-information-symbolic", "Reading the map",
            drives == 1 ? "1 drive" : std::to_string(drives) + " drives");
    para("Each bar is one drive, left to right as the data sits on it. Each slice is a "
         "partition, as wide as its share of the drive (tiny ones still get a sliver you "
         "can click).");
    section("Colours");
    para("The colour says which filesystem a partition holds: blue ext4, violet Btrfs, "
         "teal XFS, yellow FAT, orange exFAT, pink encrypted. Change any of them on the "
         "Colours page.");
    section("Solid, light, hatched");
    para("On a mounted partition the solid part is what's used and the lighter part is "
         "free. Hatched grey is space no partition uses.");
    section("Doing things");
    para("Click a drive's name or any slice to see everything about it here. Right-click "
         "for what you can do with it. A removable drive (a USB stick) can be formatted: "
         "select it and press Format.");
}

void DetailsPanel::show_drive(const model::Drive& d, const std::string& refuse_why,
                              const std::pair<std::string, std::string>* health) {
    clear();
    const std::string icon = d.tran == "usb" || d.removable ? "drive-removable-media-symbolic"
                                                           : "drive-harddisk-symbolic";
    heading(icon, model::drive_title(d), d.dev.path + "  ·  " + model::human_size(d.dev.size));
    if (auto w = model::apple_warning(d); !w.empty()) warning(w);
    facts(model::drive_facts(d));
    if (const auto notes = model::drive_notes(d); !notes.empty()) {
        section("What this means");
        for (const auto& n : notes) para(n);
    }
    if (health) {
        section("Health: " + health->first);
        para(health->second);
        button("Open on the Health page", "health", false);
    }
    section("What you can do");
    if (refuse_why.empty()) {
        para("Format it: erase everything and start fresh with the format you pick. You'll "
             "see what is lost and what it becomes before anything happens.");
        button("Format or split drive…", "format", true);
        para("Or write a downloaded ISO to it (Fedora, Ubuntu…) to start a PC from it.");
        button("Write an ISO to this drive…", "iso", false);
    } else {
        para("Formatting: " + refuse_why, "dim");
    }
    para("Right-click the drive's name for copy actions.", "dim");
}

void DetailsPanel::show_segment(const model::Drive& d, const model::Segment& s,
                                const std::string& refuse_why) {
    clear();
    if (s.kind == model::SegKind::Free) {
        heading("list-add-symbolic", "Free space", model::human_size(s.size) + " on " + d.dev.path);
    } else {
        const model::Volume* in = model::innermost(s.vol);
        const std::string& lab = !in->label.empty() ? in->label : s.vol->partlabel;
        heading("drive-harddisk-system-symbolic", lab.empty() ? s.vol->name : lab,
                s.vol->path + "  ·  " + model::human_size(s.size));
    }
    if (auto w = model::apple_warning(d); !w.empty()) warning(w);
    facts(model::segment_facts(d, s));
    if (const auto notes = model::segment_notes(d, s); !notes.empty()) {
        section("What this is");
        for (const auto& n : notes) para(n);
    }
    if (s.kind != model::SegKind::Free && s.vol) {
        const model::Volume* in = model::innermost(s.vol);
        const auto h = model::fs_help(in->fstype);
        section("About " + h.name);
        para(h.what);
        if (!h.good_for.empty()) para("Good for: " + h.good_for);
        if (!h.watch_out.empty()) para("Watch out: " + h.watch_out, "note");
        if (in != s.vol) {
            const auto outer = model::fs_help(s.vol->fstype);
            section("About " + outer.name);
            para(outer.what);
        }
    }
    section("What you can do");
    bool any = false;
    if (s.kind == model::SegKind::Free && refuse_why.empty()) {
        if (const auto why = model::new_part_refuse(d, s, true); why.empty()) {
            button("New partition here…", "new");
            any = true;
        } else {
            para(why, "dim");
        }
    }
    if (s.vol && !model::mount_point(*s.vol).empty()) {
        button("Open in Files", "open");
        button("Show what fills it", "usage");
        any = true;
    }
    if (s.vol && !model::innermost(s.vol)->uuid.empty()) { button("Copy UUID", "copy-uuid"); any = true; }
    if (refuse_why.empty())
        if (const model::Volume* fsv = model::mountable(s.vol)) {
            if (fsv->mounts.empty()) button("Mount", "mount");
            else {
                button("Unmount", "unmount");
                button("Force unmount…", "force-unmount", true);
            }
            any = true;
        }
    if (refuse_why.empty() && s.kind == model::SegKind::Partition && s.vol) {
        button("Delete partition…", "delete", true);
        any = true;
    }
    if (refuse_why.empty()) {
        button("Format or split the whole drive…", "format", true);
        any = true;
    }
    if (!any) para("Nothing yet: resizing and new partitions come with the partition editor.", "dim");
}

}  // namespace whip

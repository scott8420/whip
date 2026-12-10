#include "FstabPage.hpp"

#include <glibmm/markup.h>
#include <gtkmm/gestureclick.h>

namespace whip {

namespace {

namespace W = widgets;

Gtk::Label* label(const std::string& name, const std::string& text, const char* cls = nullptr) {
    auto* l = Gtk::make_managed<W::Label>(W::unregistered, name, text);
    l->set_xalign(0);
    l->set_wrap(true);
    if (cls && *cls) l->add_css_class(cls);
    return l;
}

Gtk::Label* chip(const std::string& name, const std::string& text, const std::string& cls) {
    auto* c = label(name, text, "status-chip");
    c->set_wrap(false);
    if (!cls.empty()) c->add_css_class(cls);
    c->set_valign(Gtk::Align::CENTER);
    return c;
}

// The line itself, in a fixed-width face, selectable.
Gtk::Label* raw_line(const std::string& name, const std::string& text) {
    auto* l = label(name, "", "dim");
    l->set_markup("<tt>" + Glib::Markup::escape_text(text) + "</tt>");
    l->set_selectable(true);
    l->set_wrap_mode(Pango::WrapMode::CHAR);
    return l;
}

}  // namespace

FstabPage::FstabPage()
    : W::Box("fstab.page", Gtk::Orientation::VERTICAL, 6),
      m_title("fstab.title", "Start-up"),
      m_sub("fstab.sub"),
      m_add("fstab.add", "Add a drive…"),
      m_save("fstab.save", "Save…"),
      m_discard("fstab.discard", "Discard changes"),
      m_copy("fstab.copy", "Copy fstab"),
      m_reread("fstab.reread", "Read again"),
      m_note("fstab.note"),
      m_scroll("fstab.scroll"),
      m_list("fstab.list", Gtk::Orientation::VERTICAL, 14) {
    set_margin_top(18);
    auto* top = Gtk::make_managed<W::Box>(W::unregistered, "fstab.top", Gtk::Orientation::HORIZONTAL, 12);
    auto* words = Gtk::make_managed<W::Box>(W::unregistered, "fstab.words", Gtk::Orientation::VERTICAL, 2);
    words->set_hexpand(true);
    m_title.add_css_class("hero-title");
    m_title.set_xalign(0);
    m_sub.add_css_class("hero-sub");
    m_sub.set_xalign(0);
    m_sub.set_wrap(true);
    words->append(m_title);
    words->append(m_sub);
    top->append(*words);
    top->set_margin_start(32);
    top->set_margin_end(32);
    append(*top);

    auto* bar = Gtk::make_managed<W::Box>(W::unregistered, "fstab.bar", Gtk::Orientation::HORIZONTAL, 10);
    bar->set_margin_start(32);
    bar->set_margin_end(32);
    bar->set_margin_top(6);
    m_add.add_css_class("ghost");
    m_add.set_tooltip_text("Mount a drive at a folder every time the computer starts");
    m_save.add_css_class("act");
    m_save.set_tooltip_text("Show what will change, then write it to /etc/fstab (asks for your password)");
    m_discard.add_css_class("ghost");
    m_discard.set_tooltip_text("Put every line back as the file has it (Ctrl+Z brings the changes back)");
    m_copy.add_css_class("ghost");
    m_copy.set_tooltip_text("The file as it would be saved, to paste into a message");
    m_reread.add_css_class("ghost");
    m_reread.set_tooltip_text("Read /etc/fstab again");
    bar->append(m_add);
    auto* gap = Gtk::make_managed<W::Box>(W::unregistered, "fstab.gap", Gtk::Orientation::HORIZONTAL, 0);
    gap->set_hexpand(true);
    bar->append(*gap);
    bar->append(m_copy);
    bar->append(m_reread);
    bar->append(m_discard);
    bar->append(m_save);
    append(*bar);
    m_add.signal_clicked().connect([this] { m_sig_add.emit(); });
    m_save.signal_clicked().connect([this] { m_sig_save.emit(); });
    m_discard.signal_clicked().connect([this] { m_sig_discard.emit(); });
    m_copy.signal_clicked().connect([this] { m_sig_copy.emit(); });
    m_reread.signal_clicked().connect([this] { m_sig_reread.emit(); });

    m_note.set_xalign(0);
    m_note.set_wrap(true);
    m_note.set_margin_start(32);
    m_note.set_margin_end(32);
    m_note.set_visible(false);
    append(m_note);

    m_list.set_margin_start(28);
    m_list.set_margin_end(28);
    m_list.set_margin_top(8);
    m_list.set_margin_bottom(28);
    m_scroll.set_child(m_list);
    m_scroll.set_vexpand(true);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    append(m_scroll);
}

void FstabPage::set_note(const std::string& text, const std::string& cls) {
    for (const char* c : {"ok", "note", "stop", "dim"}) m_note.remove_css_class(c);
    m_note.set_text(text);
    m_note.add_css_class(cls.empty() ? "dim" : cls);
    m_note.set_visible(!text.empty());
}

void FstabPage::set_busy(bool busy) {
    m_busy = busy;
    m_save.set_sensitive(!m_busy && m_dirty && m_can_save);
    m_discard.set_sensitive(!m_busy && m_dirty);
    m_add.set_sensitive(!m_busy);
    m_reread.set_sensitive(!m_busy);
}

void FstabPage::show(const model::FstabDraft& draft, const std::vector<model::Drive>& drives,
                     const std::vector<std::string>& mounted, const std::string& error,
                     const std::string& fixture) {
    while (auto* c = m_list.get_first_child()) m_list.remove(*c);
    const auto changes = draft.changes();
    m_dirty = !changes.empty();
    m_can_save = error.empty() && fixture.empty();
    const auto entries = draft.entries();

    std::string sub;
    if (!error.empty()) {
        sub = error;
    } else {
        sub = "What " + (fixture.empty() ? std::string("/etc/fstab") : fixture) +
              " mounts when the computer starts: " + std::to_string(entries.size()) +
              (entries.size() == 1 ? " line." : " lines.");
        if (m_dirty)
            sub += "  " + std::to_string(changes.size()) + (changes.size() == 1 ? " change" : " changes") +
                   " not saved yet: Save writes " + (changes.size() == 1 ? "it" : "them") + ", Ctrl+Z takes " +
                   (changes.size() == 1 ? "it" : "them") + " back.";
        else
            sub += "  Changes wait here until you Save, and Ctrl+Z undoes any of them.";
        if (!fixture.empty()) sub += "  (A test file: Save is off.)";
    }
    m_sub.set_text(sub);
    m_save.set_label(m_dirty ? "Save " + std::to_string(changes.size()) +
                                   (changes.size() == 1 ? " change…" : " changes…")
                             : "Save…");
    m_copy.set_sensitive(error.empty());
    set_busy(m_busy);

    for (const auto& [id, e] : entries) card(draft, id, e, drives, mounted, false);
    const auto gone = draft.removed();
    if (!gone.empty()) {
        m_list.append(*label("fstab.removed.title", "Removed (not saved yet; Ctrl+Z brings a line back)", "accent-text"));
        for (const auto& [id, e] : gone) card(draft, id, e, drives, mounted, true);
    }
    if (entries.empty() && gone.empty() && error.empty())
        m_list.append(*label("fstab.empty", "The file has no mount lines. “Add a drive…” makes the first one.", "dim"));
}

void FstabPage::card(const model::FstabDraft& draft, int id, const model::FstabEntry& e,
                     const std::vector<model::Drive>& drives, const std::vector<std::string>& mounted,
                     bool removed) {
    const std::string nm = "fstab.card" + std::to_string(id);
    const auto w = model::describe(e, drives, mounted);
    const auto base = draft.base_entry(id);

    auto* box = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::VERTICAL, 6);
    box->add_css_class("card");
    if (removed) box->set_opacity(0.55);

    auto* head = Gtk::make_managed<W::Box>(W::unregistered, nm + ".head", Gtk::Orientation::HORIZONTAL, 12);
    auto* icon = Gtk::make_managed<W::Image>(W::unregistered, nm + ".icon");
    const model::Where where = model::find_volume(e.spec, drives);
    const bool removable = where.drive >= 0 && (drives[std::size_t(where.drive)].removable ||
                                                drives[std::size_t(where.drive)].tran == "usb");
    icon->set_from_icon_name(e.type == "swap"         ? "media-flash-symbolic"
                             : model::no_device(e)    ? "folder-symbolic"
                             : removable              ? "drive-removable-media-symbolic"
                             : w.system               ? "drive-harddisk-system-symbolic"
                                                      : "drive-harddisk-symbolic");
    icon->set_pixel_size(28);
    head->append(*icon);
    auto* words = Gtk::make_managed<W::Box>(W::unregistered, nm + ".words", Gtk::Orientation::VERTICAL, 2);
    words->set_hexpand(true);
    auto* t = label(nm + ".title", w.title, "card-title");
    t->set_wrap(false);
    t->set_ellipsize(Pango::EllipsizeMode::MIDDLE);
    words->append(*t);
    words->append(*label(nm + ".what", w.what, "card-sub"));
    head->append(*words);
    if (removed) head->append(*chip(nm + ".chip.removed", "Will be removed", "stop"));
    else if (!base) head->append(*chip(nm + ".chip.new", "New", "note"));
    else if (!model::same_line(*base, e)) head->append(*chip(nm + ".chip.changed", "Changed", "note"));
    if (w.system) head->append(*chip(nm + ".chip.system", "Needed to start", "dim"));
    head->append(*chip(nm + ".chip.status", w.status, w.status_class));
    if (!removed && !w.locked) {
        auto* b = Gtk::make_managed<W::Button>(W::unregistered, nm + ".change", "Change…");
        b->add_css_class("ghost");
        b->add_css_class("small");
        b->set_valign(Gtk::Align::CENTER);
        b->signal_clicked().connect([this, id] { m_sig_change.emit(id); });
        head->append(*b);
    }
    box->append(*head);

    if (!w.options.empty()) {
        std::string o;
        for (const auto& s : w.options) o += (o.empty() ? "" : "  ·  ") + s;
        box->append(*label(nm + ".opts", o));
    }
    for (std::size_t k = 0; k < w.warnings.size(); ++k)
        box->append(*label(nm + ".warn" + std::to_string(k), "• " + w.warnings[k], "note"));
    if (w.locked) box->append(*label(nm + ".locked", w.why_locked, "dim"));
    if (base && !removed && !model::same_line(*base, e))
        box->append(*raw_line(nm + ".was", "was:  " + model::entry_line(*base)));
    box->append(*raw_line(nm + ".line", model::entry_line(e)));

    auto click = Gtk::GestureClick::create();
    click->set_button(3);
    click->set_propagation_phase(Gtk::PropagationPhase::CAPTURE);
    click->signal_pressed().connect([this, id, box, c = click.get()](int, double x, double y) {
        c->set_state(Gtk::EventSequenceState::CLAIMED);
        m_sig_menu.emit(id, *box, x, y);
    });
    box->add_controller(click);
    auto dbl = Gtk::GestureClick::create();
    dbl->set_button(1);
    dbl->signal_pressed().connect([this, id, removed, locked = w.locked](int n, double, double) {
        if (n == 2 && !removed && !locked) m_sig_change.emit(id);
    });
    box->add_controller(dbl);
    m_list.append(*box);
}

}  // namespace whip

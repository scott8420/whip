#include "ColoursPage.hpp"

#include <gtkmm/colordialogbutton.h>
#include <gtkmm/gestureclick.h>

#include <algorithm>
#include <cmath>

namespace whip {

namespace {

namespace W = widgets;

Gdk::RGBA to_rgba(model::Rgb c) {
    Gdk::RGBA r;
    r.set_rgba(c.r / 255.0, c.g / 255.0, c.b / 255.0, 1.0);
    return r;
}

model::Rgb from_rgba(const Gdk::RGBA& c) {
    auto u = [](double v) { return std::uint8_t(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)); };
    return {u(c.get_red()), u(c.get_green()), u(c.get_blue())};
}

}  // namespace

ColoursPage::ColoursPage(const model::Theme& theme)
    : W::Box("colours.page", Gtk::Orientation::VERTICAL, 6),
      m_theme(theme),
      m_dialog(Gtk::ColorDialog::create()),
      m_title("colours.title", "Colours"),
      m_sub("colours.sub", "Every colour Whip paints with is yours. Ctrl+Z takes a change back."),
      m_reset_all("colours.reset_all", "Reset all"),
      m_scroll("colours.scroll"),
      m_list("colours.list", Gtk::Orientation::VERTICAL, 2) {
    m_dialog->set_with_alpha(false);
    m_dialog->set_modal(true);

    set_margin_top(18);
    auto* top = Gtk::make_managed<W::Box>(W::unregistered, "colours.top", Gtk::Orientation::HORIZONTAL, 12);
    auto* words = Gtk::make_managed<W::Box>(W::unregistered, "colours.words", Gtk::Orientation::VERTICAL, 2);
    words->set_hexpand(true);
    m_title.add_css_class("hero-title");
    m_title.set_xalign(0);
    m_sub.add_css_class("hero-sub");
    m_sub.set_xalign(0);
    m_sub.set_wrap(true);
    words->append(m_title);
    words->append(m_sub);
    top->append(*words);
    m_reset_all.add_css_class("ghost");
    m_reset_all.set_valign(Gtk::Align::CENTER);
    m_reset_all.signal_clicked().connect([this] { m_sig_reset_all.emit(); });
    top->append(m_reset_all);
    top->set_margin_start(32);
    top->set_margin_end(32);
    top->set_margin_bottom(8);
    append(*top);

    std::string group;
    for (const auto& role : model::roles()) {
        if (role.group != group) {
            group = role.group;
            auto* h = Gtk::make_managed<W::Label>(W::unregistered, "colours.group." + group, group);
            h->set_xalign(0);
            h->add_css_class("colour-group");
            h->add_css_class("accent-text");
            m_list.append(*h);
        }
        const std::string nm = "colours.row." + role.id;
        auto* row = Gtk::make_managed<W::Box>(W::unregistered, nm, Gtk::Orientation::HORIZONTAL, 12);
        row->add_css_class("colour-row");

        auto* title = Gtk::make_managed<W::Label>(W::unregistered, nm + ".title", role.title);
        title->set_xalign(0);
        title->set_hexpand(true);
        row->append(*title);

        Row r;
        r.mark = Gtk::make_managed<W::Label>(W::unregistered, nm + ".mark", "changed");
        r.mark->add_css_class("colour-changed");
        r.mark->set_valign(Gtk::Align::CENTER);
        row->append(*r.mark);

        r.hex = Gtk::make_managed<W::Label>(W::unregistered, nm + ".hex");
        r.hex->add_css_class("mono");
        r.hex->add_css_class("dim");
        r.hex->set_width_chars(8);
        r.hex->set_valign(Gtk::Align::CENTER);
        row->append(*r.hex);

        r.button = Gtk::make_managed<Gtk::ColorDialogButton>(m_dialog);
        r.button->set_name(nm + ".button");
        r.button->set_valign(Gtk::Align::CENTER);
        r.button->property_rgba().signal_changed().connect([this, id = role.id, b = r.button] {
            if (m_painting) return;
            m_sig_pick.emit(id, from_rgba(b->get_rgba()));
        });
        row->append(*r.button);

        auto click = Gtk::GestureClick::create();
        click->set_button(3);
        click->signal_pressed().connect([this, id = role.id, row](int, double x, double y) {
            m_sig_menu.emit(id, *row, x, y);
        });
        row->add_controller(click);

        m_rows[role.id] = r;
        m_list.append(*row);
    }

    m_list.set_margin_start(28);
    m_list.set_margin_end(28);
    m_list.set_margin_bottom(28);
    m_scroll.set_child(m_list);
    m_scroll.set_vexpand(true);
    m_scroll.set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    append(m_scroll);

    refresh();
}

void ColoursPage::refresh() {
    m_painting = true;
    bool any = false;
    for (auto& [id, r] : m_rows) {
        const model::Rgb c = m_theme.colour(id);
        if (!(from_rgba(r.button->get_rgba()) == c)) r.button->set_rgba(to_rgba(c));
        r.hex->set_text(model::to_hex(c));
        const bool changed = !m_theme.is_default(id);
        r.mark->set_visible(changed);
        any = any || changed;
    }
    m_reset_all.set_sensitive(any);
    m_painting = false;
}

}  // namespace whip

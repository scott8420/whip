#include "DiskMap.hpp"

#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/gestureclick.h>
#include <glibmm/markup.h>
#include <pangomm/layout.h>

#include <algorithm>
#include <cmath>

namespace whip {

namespace {

void set_rgb(const Cairo::RefPtr<Cairo::Context>& cr, model::Rgb c, double a = 1.0) {
    cr->set_source_rgba(c.r / 255.0, c.g / 255.0, c.b / 255.0, a);
}

void rounded(const Cairo::RefPtr<Cairo::Context>& cr, double x, double y, double w, double h, double r) {
    r = std::min({r, w / 2, h / 2});
    cr->begin_new_sub_path();
    cr->arc(x + w - r, y + r,     r, -M_PI / 2, 0);
    cr->arc(x + w - r, y + h - r, r, 0,         M_PI / 2);
    cr->arc(x + r,     y + h - r, r, M_PI / 2,  M_PI);
    cr->arc(x + r,     y + r,     r, M_PI,      3 * M_PI / 2);
    cr->close_path();
}

std::string role_for(const model::Segment& s) {
    if (s.kind == model::SegKind::Free || !s.vol) return "fs.free";
    return "fs." + model::colour_key(*model::innermost(s.vol));
}

}  // namespace

DiskMap::DiskMap(const model::Theme& theme) : m_theme(theme) {
    set_content_height(kHeight);
    set_hexpand(true);
    set_focusable(true);
    set_draw_func(sigc::mem_fun(*this, &DiskMap::draw));

    auto click = Gtk::GestureClick::create();
    click->set_button(0);   // any button
    click->signal_pressed().connect([this, c = click.get()](int, double x, double y) {
        const int seg = hit(x);
        if (seg < 0) return;
        grab_focus();
        set_selected(seg);
        m_sig_select.emit(seg);
        if (c->get_current_button() == 3) m_sig_menu.emit(seg, x, y);
    });
    add_controller(click);

    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        [this](guint key, guint, Gdk::ModifierType mods) {
            const bool shift = (mods & Gdk::ModifierType::SHIFT_MASK) == Gdk::ModifierType::SHIFT_MASK;
            if (m_segs.empty()) return false;
            if (key == GDK_KEY_Left || key == GDK_KEY_Right) {
                int s = m_sel < 0 ? 0 : m_sel + (key == GDK_KEY_Left ? -1 : 1);
                s = std::clamp(s, 0, int(m_segs.size()) - 1);
                set_selected(s);
                m_sig_select.emit(s);
                return true;
            }
            if (key == GDK_KEY_Menu || (shift && key == GDK_KEY_F10)) {
                const int s = m_sel < 0 ? 0 : m_sel;
                const auto r = slice_rect(s);
                m_sig_menu.emit(s, r.get_x() + r.get_width() / 2.0, r.get_y() + r.get_height() / 2.0);
                return true;
            }
            return false;
        },
        false);
    add_controller(keys);
}

void DiskMap::set_drive(const model::Drive* d) {
    m_drive = d;
    m_segs = d ? model::layout(*d) : std::vector<model::Segment>{};
    m_sel = -1;
    m_width = 0;
    queue_draw();
}

void DiskMap::set_selected(int seg) {
    if (seg >= int(m_segs.size())) seg = -1;
    if (seg == m_sel) return;
    m_sel = seg;
    queue_draw();
}

void DiskMap::place(int w) {
    m_width = w;
    m_x.assign(m_segs.size() + 1, 0.0);
    if (m_segs.empty() || !m_drive) return;
    const double total = double(std::max<std::uint64_t>(m_drive->dev.size, 1));
    const double free_px = std::max(0.0, double(w) - double(kMinSlice) * double(m_segs.size()));
    double x = 0;
    for (std::size_t i = 0; i < m_segs.size(); ++i) {
        m_x[i] = x;
        x += kMinSlice + free_px * (double(m_segs[i].size) / total);
    }
    // Rounding and overlaps can leave the sum a little off the width: stretch.
    const double k = x > 0 ? double(w) / x : 1.0;
    for (auto& e : m_x) e *= k;
    m_x.back() = w;
}

int DiskMap::hit(double x) const {
    for (std::size_t i = 0; i + 1 < m_x.size(); ++i)
        if (x >= m_x[i] && x < m_x[i + 1]) return int(i);
    return m_segs.empty() ? -1 : int(m_segs.size()) - 1;
}

Gdk::Rectangle DiskMap::slice_rect(int seg) const {
    if (seg < 0 || seg + 1 >= int(m_x.size())) return {0, 0, get_width(), get_height()};
    return {int(m_x[std::size_t(seg)]), 0, int(m_x[std::size_t(seg) + 1] - m_x[std::size_t(seg)]),
            get_height()};
}

void DiskMap::draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    if (w != m_width || m_x.size() != m_segs.size() + 1) place(w);
    const double pad = 2, H = h - 2 * pad, R = 12;

    // The whole bar is clipped to one rounded pill; slices are plain inside it.
    cr->save();
    rounded(cr, pad, pad, w - 2 * pad, H, R);
    cr->clip();

    for (std::size_t i = 0; i < m_segs.size(); ++i) {
        const auto& s = m_segs[i];
        const double x0 = m_x[i], x1 = m_x[i + 1], sw = x1 - x0;
        const model::Rgb c = m_theme.colour(role_for(s));

        if (s.kind == model::SegKind::Free) {
            set_rgb(cr, c, 0.85);
            cr->rectangle(x0, pad, sw, H);
            cr->fill();
            // Hatching: free space reads as "nothing here" at a glance.
            cr->save();
            cr->rectangle(x0, pad, sw, H);
            cr->clip();
            cr->set_source_rgba(1, 1, 1, 0.07);
            cr->set_line_width(3);
            for (double k = x0 - H; k < x1; k += 10) {
                cr->move_to(k, pad + H);
                cr->line_to(k + H, pad);
            }
            cr->stroke();
            cr->restore();
        } else {
            // Light: the whole slice; solid: the used part of a mounted fs.
            set_rgb(cr, c, 0.45);
            cr->rectangle(x0, pad, sw, H);
            cr->fill();
            const model::Volume* in = model::innermost(s.vol);
            double used = 1.0;
            if (in && in->fsused && in->fsavail && (*in->fsused + *in->fsavail) > 0)
                used = double(*in->fsused) / double(*in->fsused + *in->fsavail);
            set_rgb(cr, c, 0.95);
            cr->rectangle(x0, pad, sw * used, H);
            cr->fill();
        }
        // A thin dark seam between slices.
        if (i > 0) {
            cr->set_source_rgba(0, 0, 0, 0.45);
            cr->rectangle(x0 - 0.75, pad, 1.5, H);
            cr->fill();
        }
        // Words, when they fit: the name, then the size.
        if (sw > 56) {
            std::string top = s.kind == model::SegKind::Free ? "Free"
                              : (s.vol ? s.vol->name : std::string{});
            if (s.kind != model::SegKind::Free && s.vol) {
                const auto* in = model::innermost(s.vol);
                if (!in->label.empty()) top = in->label;
                else if (!s.vol->partlabel.empty()) top = s.vol->partlabel;
            }
            auto layout = create_pango_layout("");
            layout->set_markup("<b>" + Glib::Markup::escape_text(top) + "</b>\n<small>" +
                               Glib::Markup::escape_text(model::human_size(s.size)) + "</small>");
            layout->set_width(int((sw - 12) * PANGO_SCALE));
            layout->set_ellipsize(Pango::EllipsizeMode::END);
            int lw = 0, lh = 0;
            layout->get_pixel_size(lw, lh);
            if (lh <= H) {
                cr->set_source_rgba(0, 0, 0, 0.45);
                cr->move_to(x0 + 7, pad + (H - lh) / 2 + 1);
                layout->show_in_cairo_context(cr);
                cr->set_source_rgba(1, 1, 1, 0.95);
                cr->move_to(x0 + 6, pad + (H - lh) / 2);
                layout->show_in_cairo_context(cr);
            }
        }
    }

    // Glass: a soft highlight over the top half.
    auto glass = Cairo::LinearGradient::create(0, pad, 0, pad + H);
    glass->add_color_stop_rgba(0.0, 1, 1, 1, 0.28);
    glass->add_color_stop_rgba(0.48, 1, 1, 1, 0.06);
    glass->add_color_stop_rgba(0.52, 1, 1, 1, 0.0);
    glass->add_color_stop_rgba(1.0, 0, 0, 0, 0.18);
    cr->set_source(glass);
    cr->paint();
    cr->restore();

    // The rim, and the selected slice's ring.
    rounded(cr, pad, pad, w - 2 * pad, H, R);
    cr->set_source_rgba(1, 1, 1, 0.18);
    cr->set_line_width(1);
    cr->stroke();
    if (m_sel >= 0 && m_sel + 1 < int(m_x.size())) {
        const double x0 = m_x[std::size_t(m_sel)], x1 = m_x[std::size_t(m_sel) + 1];
        rounded(cr, x0 + 1.5, pad + 1.5, x1 - x0 - 3, H - 3, 9);
        cr->set_source_rgba(1, 1, 1, has_focus() ? 1.0 : 0.8);
        cr->set_line_width(2.5);
        cr->stroke();
    }
}

// ── Swatch ─────────────────────────────────────────────────────────────────

Swatch::Swatch(const model::Theme& theme, std::string role, int px)
    : m_theme(theme), m_role(std::move(role)) {
    set_content_width(px);
    set_content_height(px);
    set_valign(Gtk::Align::CENTER);
    set_draw_func([this](const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
        const double r = std::min(w, h) / 2.0;
        cr->arc(w / 2.0, h / 2.0, r - 0.5, 0, 2 * M_PI);
        set_rgb(cr, m_theme.colour(m_role));
        cr->fill_preserve();
        cr->set_source_rgba(1, 1, 1, 0.25);
        cr->set_line_width(1);
        cr->stroke();
    });
}

}  // namespace whip

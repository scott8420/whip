#pragma once
#include "model/Drives.hpp"
#include "model/Theme.hpp"

#include <gtkmm/drawingarea.h>
#include <sigc++/signal.h>

#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// DiskMap -- one drive drawn as a glassy bar, a slice per segment (model::
// layout), coloured by what the slice holds (the Theme's "fs.*" roles). The
// used part of a mounted filesystem is drawn solid, the rest of it lighter, so
// the map is also a quick "how full" read.
//
// It draws and it reports; it decides nothing. A click selects a slice
// (signal_select), a right-click or Menu / Shift+F10 asks for the slice's menu
// (signal_menu, with the point to aim the popover at). Left / Right move the
// selection when it has the keyboard.
//
// Widths: every slice gets at least kMinSlice pixels, so a 1 MB EFI partition
// on a 2 TB disk is still something you can click; the rest is shared by size.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class DiskMap : public Gtk::DrawingArea {
public:
    static constexpr int kMinSlice = 10;
    static constexpr int kHeight   = 58;

    DiskMap(const model::Theme& theme);

    // The drive must outlive the map's use of it (the Shell keeps both).
    void set_drive(const model::Drive* d);
    void set_selected(int seg);           // -1: none
    int  selected() const { return m_sel; }
    int  count() const { return int(m_segs.size()); }

    // Slice rectangles in widget pixels, for aiming a popover.
    Gdk::Rectangle slice_rect(int seg) const;

    sigc::signal<void(int)>&                 signal_select() { return m_sig_select; }
    sigc::signal<void(int, double, double)>& signal_menu()   { return m_sig_menu; }

private:
    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    void place(int w);                    // m_x from m_segs and the width
    int  hit(double x) const;

    const model::Theme&         m_theme;
    const model::Drive*         m_drive = nullptr;
    std::vector<model::Segment> m_segs;
    std::vector<double>         m_x;      // m_segs.size() + 1 edges
    int                         m_sel = -1;
    int                         m_width = 0;

    sigc::signal<void(int)>                 m_sig_select;
    sigc::signal<void(int, double, double)> m_sig_menu;
};

// A small round swatch in a theme colour (the partition rows' legend dot).
class Swatch : public Gtk::DrawingArea {
public:
    Swatch(const model::Theme& theme, std::string role, int px = 12);
    void set_role(std::string role) { m_role = std::move(role); queue_draw(); }
private:
    const model::Theme& m_theme;
    std::string         m_role;
};

}  // namespace whip

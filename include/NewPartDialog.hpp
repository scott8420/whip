#pragma once
#include "widgets/Widgets.hpp"
#include "model/Format.hpp"
#include "model/Theme.hpp"

#include <gtkmm/dropdown.h>
#include <gtkmm/entry.h>
#include <gtkmm/spinbutton.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/window.h>
#include <sigc++/signal.h>

#include <string>

// ─────────────────────────────────────────────────────────────────────────────
// NewPartDialog (s004) -- a new partition in a free space on a removable
// drive: size (or all of the space), format, name, the drive's map after,
// then Create. Nothing is erased (it only uses free space), so no tick-box;
// it still can't be undone by Ctrl+Z -- deleting the partition is the undo,
// and the dialog says so.
//
// The dialog only builds the plan; signal_create hands it to the Shell,
// which runs it through UDisks (the one door) and re-reads.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class DiskMap;

class NewPartDialog : public Gtk::Window {
public:
    NewPartDialog(Gtk::Window& parent, const model::Theme& theme, model::Drive drive, model::Segment free);

    sigc::signal<void(model::PlannedPart)>& signal_create() { return m_sig_create; }

private:
    void update();

    const model::Theme& m_theme;
    model::Drive        m_drive;
    model::Segment      m_free;
    model::Drive        m_after;
    model::PlannedPart  m_pp;

    Gtk::SpinButton*  m_size = nullptr;
    Gtk::CheckButton* m_all = nullptr;
    Gtk::DropDown*    m_fs = nullptr;
    Gtk::Entry*       m_label = nullptr;
    Gtk::Label*       m_note = nullptr;
    Gtk::Button*      m_go = nullptr;
    DiskMap*          m_map = nullptr;

    sigc::signal<void(model::PlannedPart)> m_sig_create;
};

}  // namespace whip

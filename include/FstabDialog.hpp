#pragma once
#include "widgets/Widgets.hpp"
#include "model/Drives.hpp"
#include "model/Fstab.hpp"

#include <gtkmm/checkbutton.h>
#include <gtkmm/dropdown.h>
#include <gtkmm/entry.h>
#include <gtkmm/window.h>
#include <sigc++/signal.h>

#include <optional>
#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// FstabDialog (s008) -- one start-up mount, added or changed. The fields are
// the line's own (what, where, format, options), and the options also come
// as ticks in plain words ("Start even if it's missing" = nofail). Below: the
// line as it will be written, and anything wrong with it. A line the computer
// needs to start (/, /boot, /home, swap...) takes a tick before it can be
// kept.
//
// Keep only changes the DRAFT (signal_keep -> the Shell's journal: one Ctrl+Z
// step). Nothing is written until Save on the page.
//
// FstabSaveDialog -- what Save will do: each change in words with its lines,
// findmnt's check of the new file, where the copy of the old file goes.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class FstabDialog : public Gtk::Window {
public:
    struct Choice {
        std::string       title;    // "Lexar (sda1) · exFAT · 64 GB"
        model::FstabEntry entry;    // the suggestion for it
    };
    // Add: `was` empty, `choices` the drives that can be added (`pick` first).
    // Change: `was` the entry, `choices` empty.
    FstabDialog(Gtk::Window& parent, std::vector<model::Drive> drives, std::vector<model::FstabEntry> others,
                std::optional<model::FstabEntry> was, std::vector<Choice> choices, int pick);

    sigc::signal<void(model::FstabEntry)>& signal_keep() { return m_sig_keep; }

private:
    void from_entry(const model::FstabEntry& e);   // fields + ticks
    void ticks_from_opts();
    void opts_from_ticks(Gtk::CheckButton* which);
    model::FstabEntry entry() const;
    void update();

    std::vector<model::Drive>        m_drives;
    std::vector<model::FstabEntry>   m_others;
    std::optional<model::FstabEntry> m_was;
    std::vector<Choice>              m_choices;
    double                           m_order = 0;
    int                              m_fields = 6;
    bool                             m_quiet = false;   // filling fields: don't echo

    Gtk::DropDown*    m_pick = nullptr;
    Gtk::Entry*       m_spec = nullptr;
    Gtk::Entry*       m_dir = nullptr;
    Gtk::Entry*       m_type = nullptr;
    Gtk::Entry*       m_opts = nullptr;
    Gtk::CheckButton* m_nofail = nullptr;
    Gtk::CheckButton* m_wait = nullptr;
    Gtk::CheckButton* m_auto = nullptr;
    Gtk::CheckButton* m_noauto = nullptr;
    Gtk::CheckButton* m_ro = nullptr;
    Gtk::CheckButton* m_show = nullptr;
    Gtk::CheckButton* m_fsck = nullptr;
    Gtk::CheckButton* m_sure = nullptr;
    Gtk::Label*       m_line = nullptr;
    Gtk::Label*       m_problems = nullptr;
    Gtk::Button*      m_go = nullptr;

    sigc::signal<void(model::FstabEntry)> m_sig_keep;
};

class FstabSaveDialog : public Gtk::Window {
public:
    // `checks`: findmnt's problems in words ("" -> it found none);
    // `checked`: false when findmnt couldn't run.
    FstabSaveDialog(Gtk::Window& parent, const std::vector<model::FstabDraft::Change>& changes,
                    const std::vector<std::string>& checks, bool checked, const std::string& backup);

    sigc::signal<void()>& signal_save() { return m_sig_save; }

private:
    sigc::signal<void()> m_sig_save;
};

}  // namespace whip

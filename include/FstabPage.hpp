#pragma once
#include "widgets/Widgets.hpp"
#include "model/Drives.hpp"
#include "model/Fstab.hpp"

#include <sigc++/signal.h>

#include <string>
#include <vector>

// ─────────────────────────────────────────────────────────────────────────────
// FstabPage -- "Start-up" (s008): what /etc/fstab mounts when the computer
// starts, one card per line, in plain words: what it is, where it is, whether
// it is plugged in and mounted now, each option in a sentence, and what could
// go wrong (a USB drive with no "nofail" stops start-up when it's missing).
//
// The page shows the Shell's DRAFT. Add / change / remove only change the
// draft (each one Ctrl+Z step); "Save…" shows what will change and hands it
// to UDisks2. Cards that changed wear a "Changed" / "New" chip; removed lines
// are listed underneath until Save (or Ctrl+Z brings them back).
//
// Like the other pages it reads and writes nothing itself: buttons and
// right-click go up to the Shell.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class FstabPage : public widgets::Box {
public:
    FstabPage();

    // Everything the page shows. `error`: the file couldn't be read.
    // `fixture`: the file is WHIP_FSTAB_FILE, not /etc/fstab (Save is off).
    void show(const model::FstabDraft& draft, const std::vector<model::Drive>& drives,
              const std::vector<std::string>& mounted, const std::string& error, const std::string& fixture);
    // A line under the buttons: what Save did, or what went wrong.
    // cls: "ok" / "note" / "stop" / "" (dim). It stays until the next note.
    void set_note(const std::string& text, const std::string& cls);
    void set_busy(bool busy);

    sigc::signal<void()>& signal_add() { return m_sig_add; }
    sigc::signal<void()>& signal_save() { return m_sig_save; }
    sigc::signal<void()>& signal_discard() { return m_sig_discard; }
    sigc::signal<void()>& signal_copy() { return m_sig_copy; }
    sigc::signal<void()>& signal_reread() { return m_sig_reread; }
    sigc::signal<void(int)>& signal_change() { return m_sig_change; }
    // (entry id, widget to aim at, x, y)
    sigc::signal<void(int, Gtk::Widget&, double, double)>& signal_menu() { return m_sig_menu; }

private:
    void card(const model::FstabDraft& draft, int id, const model::FstabEntry& e,
              const std::vector<model::Drive>& drives, const std::vector<std::string>& mounted, bool removed);

    widgets::Label          m_title;
    widgets::Label          m_sub;
    widgets::Button         m_add;
    widgets::Button         m_save;
    widgets::Button         m_discard;
    widgets::Button         m_copy;
    widgets::Button         m_reread;
    widgets::Label          m_note;
    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_list;
    bool                    m_busy = false;
    bool                    m_dirty = false;
    bool                    m_can_save = true;

    sigc::signal<void()>                                  m_sig_add, m_sig_save, m_sig_discard, m_sig_copy, m_sig_reread;
    sigc::signal<void(int)>                               m_sig_change;
    sigc::signal<void(int, Gtk::Widget&, double, double)> m_sig_menu;
};

}  // namespace whip

#pragma once
#include "widgets/Widgets.hpp"
#include "model/Drives.hpp"
#include "model/Help.hpp"

#include <sigc++/signal.h>

#include <string>

// ─────────────────────────────────────────────────────────────────────────────
// DetailsPanel -- the right side of the Drives page: everything about what is
// selected, in plain words (Scott, s002: "in-depth help and info in a right
// panel of selection").
//
//   nothing selected  how to read the map: the colours, solid vs light,
//                     hatching, and what right-click does
//   a drive           its warning (the Mac's own drive...), its facts, what
//                     its bus / table / kind mean, and what you can do
//   a slice           its facts, what its filesystem IS (model::fs_help),
//                     what its partition type is for, notes, what you can do
//
// Every sentence comes from model/Help (tested headless). The panel rebuilds
// its contents per selection; the buttons report upward (signal_action) and
// the Shell does the work, exactly like the right-click menu.
// ─────────────────────────────────────────────────────────────────────────────
namespace whip {

class DetailsPanel : public widgets::Box {
public:
    DetailsPanel();

    void show_none(int drives);
    // refuse_why: model::refuse() for this drive ("" = it can be formatted).
    // `health`: (chip, words) from the Health page, or null while unread.
    void show_drive(const model::Drive& d, const std::string& refuse_why,
                    const std::pair<std::string, std::string>* health = nullptr);
    void show_segment(const model::Drive& d, const model::Segment& s, const std::string& refuse_why);

    // "format", "open", "copy-uuid", "copy-path"
    sigc::signal<void(std::string)>& signal_action() { return m_sig_action; }

private:
    void clear();
    void heading(const std::string& icon, const std::string& title, const std::string& sub);
    void section(const std::string& title);
    void para(const std::string& text, const char* cls = nullptr);
    void facts(const std::vector<model::Fact>& rows);
    void warning(const std::string& text);
    void button(const std::string& label, const std::string& action, bool danger = false);

    widgets::ScrolledWindow m_scroll;
    widgets::Box            m_body;
    sigc::signal<void(std::string)> m_sig_action;
};

}  // namespace whip

#pragma once
// model/View.hpp -- how the window is laid out, kept between runs. GTK-free.
//
// Scott (s003): "can the drive be collapsible so to gain space in the
// window?" Each drive card folds to its heading. Whip remembers the choice per
// drive -- by serial number when the drive has one (so a stick stays folded
// whichever port it lands on), else by device path -- in
// ~/.config/whip/view.json. Only choices are saved; a drive with no saved
// choice uses its default: the Mac's tiny firmware namespaces start folded,
// everything else starts open.
//
// View state, not data: folding is NOT an undo step (docs/undo.md). It costs
// nothing to unfold again, and Ctrl+Z undoing a fold would surprise more than
// help.

#include "model/Drives.hpp"

#include <map>
#include <string>
#include <string_view>

namespace whip::model {

// "serial:4C530001230717117353" or "path:/dev/sdb".
std::string fold_key(const Drive& d);
// What a drive does with no saved choice.
bool fold_default(const Drive& d);

class Folds {
public:
    bool folded(const Drive& d) const;
    void set(const Drive& d, bool folded);   // saved only when it differs from the default
    const std::map<std::string, bool>& choices() const { return m_choices; }

    std::string to_json() const;
    // Unknown keys are ignored; a broken file gives false (and keeps nothing).
    bool from_json(std::string_view text, std::string* why = nullptr);

private:
    std::map<std::string, bool> m_choices;
};

}  // namespace whip::model

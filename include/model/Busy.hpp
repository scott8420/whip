#pragma once
// model/Busy.hpp -- who is keeping a drive busy. GTK-free.
//
// Scott (s003c): "it will not unmount and we should have that available or a
// force unmount." Linux refuses to unmount a filesystem while any program
// has a file open on it, or is "standing in" one of its folders (a terminal
// cd'd into it, a Files window showing it). Saying WHICH program turns
// "target is busy" into something you can fix: close that window.
//
// The scan reads /proc/<pid>/{cwd,root,exe,fd/*} links (what `fuser -m` and
// `lsof` read). An ordinary user can only read their own processes' links:
// the rest are counted, not named, and the words say so. The /proc root is
// a parameter so the selftest drives fake trees.

#include <string>
#include <vector>

namespace whip::model {

struct Holder {
    int         pid = 0;
    std::string name;    // /proc/<pid>/comm: "nautilus", "bash"
    std::string how;     // "is showing the folder /run/media/scott/USB"
};

struct BusyReport {
    std::vector<Holder> holders;
    int unreadable = 0;   // processes whose links we may not read (other users')
};

// Every process holding a file or folder under any of `mounts`, or one of
// the device nodes in `devices` ("/dev/sda1") open. Whip's own process is
// left out unless `include_self`.
BusyReport find_holders(const std::vector<std::string>& mounts, const std::vector<std::string>& devices,
                        const std::string& proc_root = "/proc", bool include_self = false);

// Plain words: "Files (nautilus, process 2231) is showing the folder ...".
// "" when nothing was found and nothing was hidden.
std::string busy_words(const BusyReport& r);

// A friendlier name for well-known programs: nautilus -> Files.
std::string program_words(const std::string& comm);

// What Force unmount does, and why it is a last resort -- said before it runs.
std::string force_unmount_warning();

}  // namespace whip::model

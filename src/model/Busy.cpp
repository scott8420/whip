#include "model/Busy.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>

#include <unistd.h>

// model/Busy.cpp -- /proc links -> who holds a mount. No GTK.

namespace whip::model {

namespace fs = std::filesystem;

namespace {

std::string link(const fs::path& p) {
    std::error_code ec;
    const auto t = fs::read_symlink(p, ec);
    return ec ? std::string{} : t.string();
}

bool under(const std::string& path, const std::string& mount) {
    if (mount.empty() || path.empty()) return false;
    if (path == mount) return true;
    const std::string m = mount.back() == '/' ? mount : mount + "/";
    return path.rfind(m, 0) == 0;
}

// A link's target may end in " (deleted)".
std::string clean(std::string p) {
    const std::string tail = " (deleted)";
    if (p.size() > tail.size() && p.compare(p.size() - tail.size(), tail.size(), tail) == 0)
        p.erase(p.size() - tail.size());
    return p;
}

}  // namespace

std::string program_words(const std::string& comm) {
    static const std::map<std::string, std::string> known = {
        {"nautilus", "Files"}, {"gnome-terminal-", "Terminal"}, {"gnome-terminal-server", "Terminal"},
        {"ptyxis", "Terminal"}, {"ptyxis-agent", "Terminal"}, {"kgx", "Console"},
        {"bash", "a terminal shell (bash)"}, {"zsh", "a terminal shell (zsh)"}, {"fish", "a terminal shell (fish)"},
        {"tracker-miner-f", "GNOME's file indexer (Tracker)"}, {"localsearch-3", "GNOME's file indexer (LocalSearch)"},
        {"localsearch", "GNOME's file indexer (LocalSearch)"}, {"gvfsd-trash", "the Trash service (gvfs)"},
        {"gvfs-udisks2-vo", "the desktop's drive service (gvfs)"}, {"firefox", "Firefox"},
        {"code", "VS Code"}, {"eog", "Image Viewer"}, {"loupe", "Image Viewer"}, {"totem", "Videos"},
        {"evince", "Document Viewer"}, {"papers", "Document Viewer"}, {"gedit", "Text Editor"},
        {"gnome-text-edit", "Text Editor"}, {"rhythmbox", "Rhythmbox"}, {"vlc", "VLC"}, {"mpv", "mpv"},
        {"rsync", "rsync (a copy)"}, {"cp", "a copy (cp)"}, {"mv", "a move (mv)"}, {"dd", "dd"},
    };
    const auto it = known.find(comm);
    return it == known.end() ? comm : it->second;
}

BusyReport find_holders(const std::vector<std::string>& mounts, const std::vector<std::string>& devices,
                        const std::string& proc_root, bool include_self) {
    BusyReport r;
    std::error_code ec;
    const int self = int(::getpid());
    for (const auto& e : fs::directory_iterator(proc_root, ec)) {
        const std::string pid_s = e.path().filename().string();
        if (pid_s.empty() || !std::all_of(pid_s.begin(), pid_s.end(), ::isdigit)) continue;
        const int pid = std::stoi(pid_s);
        if (pid == self && !include_self) continue;

        auto hit = [&](const std::string& target) -> std::string {
            const std::string t = clean(target);
            for (const auto& m : mounts)
                if (under(t, m)) return t;
            for (const auto& d : devices)
                if (t == d) return t;
            return {};
        };
        std::string how;
        bool readable = false;
        if (auto c = link(e.path() / "cwd"); !c.empty()) {
            readable = true;
            if (auto h = hit(c); !h.empty()) how = "is working in the folder " + h;
        }
        if (how.empty())
            if (auto x = link(e.path() / "exe"); !x.empty())
                if (auto h = hit(x); !h.empty()) how = "is a program running from " + h;
        if (how.empty()) {
            std::error_code ec2;
            fs::directory_iterator fds(e.path() / "fd", ec2);
            if (!ec2) {
                readable = true;
                for (const auto& fd : fds) {
                    const auto h = hit(link(fd.path()));
                    if (h.empty()) continue;
                    const bool dev = std::find(devices.begin(), devices.end(), h) != devices.end();
                    const bool dir = !dev && std::find(mounts.begin(), mounts.end(), h) != mounts.end();
                    how = dev ? "has the device " + h + " open" :
                          dir ? "is showing the folder " + h : "has the file " + h + " open";
                    break;
                }
            }
        }
        if (!readable) { ++r.unreadable; continue; }
        if (how.empty()) continue;
        std::ifstream comm(e.path() / "comm");
        std::string name;
        std::getline(comm, name);
        r.holders.push_back({pid, name, how});
    }
    std::sort(r.holders.begin(), r.holders.end(), [](const Holder& a, const Holder& b) { return a.pid < b.pid; });
    return r;
}

std::string busy_words(const BusyReport& r) {
    std::string s;
    if (!r.holders.empty()) {
        s = r.holders.size() == 1 ? "This program is using it:\n" : "These programs are using it:\n";
        for (const auto& h : r.holders) {
            const std::string w = program_words(h.name);
            s += "  • " + w + (w == h.name ? "" : " (" + h.name + ")") + ", process " +
                 std::to_string(h.pid) + ", " + h.how + "\n";
        }
        s += "Close those (or cd out of the folder in a terminal), then try again.";
    } else {
        s = "No program of yours is using it.";
        if (r.unreadable > 0)
            s += " Programs of other users and of the system can't be checked from here (in a "
                 "terminal, `sudo fuser -vm <the mount point>` lists them).";
        else
            s += " It may have been a moment's work (an indexer, a thumbnailer): try again.";
    }
    return s;
}

std::string force_unmount_warning() {
    return "Force unmount takes the drive away from every program using it, at once. Anything "
           "they were still writing is lost, and a file being saved can be left broken. Linux "
           "finishes the unmount once they let go -- until then the drive still counts as busy, "
           "so it can't be formatted or ejected yet. Use it when you're sure nothing is being "
           "copied to the drive.";
}

}  // namespace whip::model

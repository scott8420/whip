#include "model/Fstab.hpp"
#include "model/Help.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <set>

// model/Fstab.cpp -- /etc/fstab read, described, checked and drafted. No GTK.

namespace whip::model {

namespace {

bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

std::vector<std::string_view> fields_of(std::string_view line) {
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && blank(line[i])) ++i;
        if (i >= line.size()) break;
        std::size_t b = i;
        while (i < line.size() && !blank(line[i])) ++i;
        out.push_back(line.substr(b, i - b));
    }
    return out;
}

bool starts(std::string_view s, std::string_view p) { return s.substr(0, p.size()) == p; }

const char* type_words(std::string_view t) {
    if (t == "btrfs") return "Btrfs";
    if (t == "ext4") return "ext4";
    if (t == "ext3") return "ext3";
    if (t == "ext2") return "ext2";
    if (t == "xfs") return "XFS";
    if (t == "vfat") return "FAT";
    if (t == "exfat") return "exFAT";
    if (t == "ntfs3" || t == "ntfs" || t == "ntfs-3g") return "NTFS";
    if (t == "f2fs") return "F2FS";
    if (t == "swap") return "Swap";
    if (t == "tmpfs") return "Kept in memory (tmpfs), emptied at shutdown";
    if (t == "iso9660") return "ISO image";
    if (t == "auto") return "Any format (auto)";
    return nullptr;
}

std::string with_unit(std::string v) {
    // systemd time spans: "10s", "1min", "90" (seconds).
    if (!v.empty() && std::all_of(v.begin(), v.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)); }))
        return v + " seconds";
    if (v.size() > 1 && v.back() == 's' && std::isdigit(static_cast<unsigned char>(v[v.size() - 2])))
        return v.substr(0, v.size() - 1) + " seconds";
    if (v.size() > 3 && v.ends_with("min")) return v.substr(0, v.size() - 3) + " minutes";
    return v;
}

const Volume* find_in(const Volume& v, std::string_view spec) {
    auto hit = [&](const Volume& x) {
        if (spec.empty()) return false;
        if (!x.path.empty() && spec == x.path) return true;
        if (starts(spec, "UUID=")) return !x.uuid.empty() && spec.substr(5) == x.uuid;
        if (starts(spec, "LABEL=")) return !x.label.empty() && spec.substr(6) == x.label;
        if (starts(spec, "PARTLABEL=")) return !x.partlabel.empty() && spec.substr(10) == x.partlabel;
        if (starts(spec, "/dev/disk/by-uuid/")) return !x.uuid.empty() && spec.substr(18) == x.uuid;
        if (starts(spec, "/dev/disk/by-label/")) return !x.label.empty() && spec.substr(19) == fstab_escape(x.label);
        if (!x.name.empty() && spec == "/dev/" + x.name) return true;
        return false;
    };
    if (hit(v)) return &v;
    for (const auto& c : v.children)
        if (const Volume* r = find_in(c, spec)) return r;
    return nullptr;
}

bool on_mac_drive(const FstabEntry& e, const std::vector<Drive>& drives) {
    const Where w = find_volume(e.spec, drives);
    return w.drive >= 0 && is_apple_boot_drive(drives[std::size_t(w.drive)]);
}

}  // namespace

bool same_line(const FstabEntry& a, const FstabEntry& b) {
    return a.spec == b.spec && a.dir == b.dir && a.type == b.type && a.opts == b.opts &&
           a.freq == b.freq && a.passno == b.passno;
}

std::string fstab_unescape(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    auto oct = [](char c, char hi) { return c >= '0' && c <= hi; };
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 3 < s.size() && oct(s[i + 1], '3') && oct(s[i + 2], '7') && oct(s[i + 3], '7')) {
            out += char((s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0'));
            i += 3;
            continue;
        }
        out += s[i];
    }
    return out;
}

std::string fstab_escape(std::string_view s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case ' ':  out += "\\040"; break;
            case '\t': out += "\\011"; break;
            case '\n': out += "\\012"; break;
            case '\\': out += "\\134"; break;
            default:   out += c;
        }
    }
    return out;
}

std::string entry_line(const FstabEntry& e) {
    return fstab_escape(e.spec) + " " + fstab_escape(e.dir) + " " + fstab_escape(e.type) + " " +
           fstab_escape(e.opts) + " " + std::to_string(e.freq) + " " + std::to_string(e.passno);
}

FstabFile parse_fstab(std::string_view text) {
    FstabFile f;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t nl = text.find('\n', at);
        if (nl == std::string_view::npos) nl = text.size();
        f.lines.emplace_back(text.substr(at, nl - at));
        at = nl + 1;
    }
    for (std::size_t i = 0; i < f.lines.size(); ++i) {
        const auto fl = fields_of(f.lines[i]);
        if (fl.empty() || fl[0][0] == '#') { f.line_entry.push_back(-1); continue; }
        if (fl.size() < 3) {
            f.line_entry.push_back(-1);
            f.bad_lines.push_back(int(i + 1));
            continue;
        }
        FstabEntry e;
        e.spec = fstab_unescape(fl[0]);
        e.dir = fstab_unescape(fl[1]);
        e.type = fstab_unescape(fl[2]);
        e.opts = fl.size() > 3 ? fstab_unescape(fl[3]) : "defaults";
        e.freq = fl.size() > 4 ? std::atoi(std::string(fl[4]).c_str()) : 0;
        e.passno = fl.size() > 5 ? std::atoi(std::string(fl[5]).c_str()) : 0;
        e.fields = int(std::min<std::size_t>(fl.size(), 6));
        e.order = double(i);
        f.line_entry.push_back(int(f.entries.size()));
        f.entries.push_back(std::move(e));
    }
    return f;
}

// ── options ─────────────────────────────────────────────────────────────────

std::vector<std::string> split_opts(std::string_view opts) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while (at <= opts.size()) {
        std::size_t c = opts.find(',', at);
        if (c == std::string_view::npos) c = opts.size();
        if (c > at) out.emplace_back(opts.substr(at, c - at));
        at = c + 1;
    }
    return out;
}

namespace {
std::string key_of(std::string_view o) {
    const auto eq = o.find('=');
    return std::string(eq == std::string_view::npos ? o : o.substr(0, eq));
}
std::string join_opts(std::vector<std::string> v) {
    // An empty list means "defaults"; "defaults" is kept only in first place.
    if (v.empty()) return "defaults";
    if (v.size() > 1) v.erase(std::remove(v.begin() + 1, v.end(), std::string("defaults")), v.end());
    std::string out;
    for (const auto& o : v) out += (out.empty() ? "" : ",") + o;
    return out;
}
}  // namespace

bool has_opt(std::string_view opts, std::string_view name) {
    for (const auto& o : split_opts(opts))
        if (o == name || key_of(o) == name) return true;
    return false;
}

std::string opt_value(std::string_view opts, std::string_view key) {
    for (const auto& o : split_opts(opts))
        if (key_of(o) == key && o.size() > key.size()) return o.substr(key.size() + 1);
    return {};
}

std::string set_opt(std::string_view opts, std::string_view name, bool on) {
    auto v = split_opts(opts);
    const bool had = std::find(v.begin(), v.end(), std::string(name)) != v.end();
    if (on && !had) v.emplace_back(name);
    if (!on) v.erase(std::remove(v.begin(), v.end(), std::string(name)), v.end());
    return join_opts(std::move(v));
}

std::string set_opt_value(std::string_view opts, std::string_view key, std::string_view value) {
    auto v = split_opts(opts);
    bool done = false;
    for (auto it = v.begin(); it != v.end();) {
        if (key_of(*it) == key) {
            if (value.empty() || done) { it = v.erase(it); continue; }
            *it = std::string(key) + "=" + std::string(value);
            done = true;
        }
        ++it;
    }
    if (!done && !value.empty()) v.push_back(std::string(key) + "=" + std::string(value));
    return join_opts(std::move(v));
}

std::string option_words(std::string_view o) {
    const std::string k = key_of(o);
    const std::string v = o.size() > k.size() ? std::string(o.substr(k.size() + 1)) : std::string{};
    if (o == "defaults" || o == "rw" || o == "auto" || o == "sw" || o == "relatime" || o == "utf8" ||
        k == "iocharset" || k == "codepage" || k == "shortname")
        return {};
    if (o == "ro") return "Read-only";
    if (o == "nofail") return "Start-up carries on if it's missing";
    if (o == "noauto") return "Not mounted at start-up, only when asked";
    if (o == "x-systemd.automount") return "Mounted the first time something opens the folder";
    if (k == "x-systemd.device-timeout") return "Start-up waits at most " + with_unit(v) + " for it";
    if (k == "x-systemd.idle-timeout") return "Unmounted again after " + with_unit(v) + " unused";
    if (k == "x-systemd.mount-timeout") return "Gives up mounting after " + with_unit(v);
    if (o == "noatime") return "Doesn't note when files are read (less wear, a little faster)";
    if (o == "strictatime") return "Notes every time a file is read";
    if (k == "compress" || k == "compress-force") {
        std::string alg = v, lvl;
        if (auto c = v.find(':'); c != std::string::npos) { alg = v.substr(0, c); lvl = v.substr(c + 1); }
        return std::string(k == "compress-force" ? "Always compressed" : "Compressed") + " (" + alg +
               (lvl.empty() ? "" : ", level " + lvl) + ")";
    }
    if (k == "subvol") return "Btrfs subvolume “" + (v.starts_with("/") ? v.substr(1) : v) + "”";
    if (k == "subvolid") return "Btrfs subvolume number " + v;
    if (k == "umask" || k == "dmask" || k == "fmask") {
        std::string what = k == "umask" ? "" : k == "dmask" ? " (folders)" : " (files)";
        std::string m = v;
        while (m.size() > 3 && m[0] == '0') m.erase(0, 1);
        if (m == "077") return "Only its owner can open it" + what;
        if (m == "022") return "Everyone can read it; only its owner can change it" + what;
        if (m == "002") return "Owner and group can change it; everyone can read" + what;
        if (m == "000" || m == "0") return "Everyone can read and change it" + what;
        return "Permission mask " + v + what;
    }
    if (k == "uid") return "Files belong to user number " + v;
    if (k == "gid") return "Files belong to group number " + v;
    if (o == "user") return "Any user may mount it (and only they unmount it)";
    if (o == "users") return "Any user may mount and unmount it";
    if (o == "owner") return "The device's owner may mount it";
    if (o == "noexec") return "Programs on it can't be run";
    if (o == "exec") return "Programs on it can be run";
    if (o == "nosuid") return "Programs on it can't gain extra rights (no set-user-id)";
    if (o == "nodev") return "Device files on it are ignored";
    if (o == "discard") return "Tells the SSD about freed space as it goes";
    if (o == "ssd") return "Tuned for an SSD";
    if (o == "x-gvfs-show") return "Shown in Files' sidebar";
    if (o == "x-gvfs-hide") return "Hidden from Files' sidebar";
    if (k == "x-gvfs-name") return "Called “" + fstab_unescape(v) + "” in Files";
    if (k == "x-gvfs-icon" || k == "x-gvfs-symbolic-icon") return "Its icon in Files: " + v;
    if (o == "errors=remount-ro") return "Turns read-only if the disk reports errors";
    if (k == "pri") return "Swap priority " + v;
    if (k == "size") return "At most " + v + " of memory";
    if (k == "mode") return "Permissions " + v;
    if (k == "context") return "SELinux label " + v;
    if (k == "x-systemd.requires" || k == "x-systemd.after") return "Waits for " + v;
    if (o == "_netdev") return "Needs the network first";
    if (o == "x-systemd.growfs") return "Grows to fill its partition at start-up";
    if (o == "x-initrd.mount") return "Mounted early, before the system starts";
    if (o == "lazytime") return "Notes times in memory, writes them later";
    return std::string(o);
}

// ── what an entry is ────────────────────────────────────────────────────────

bool is_system_dir(std::string_view dir) {
    static const char* const sys[] = {"/", "/boot", "/boot/efi", "/efi", "/home", "/usr", "/var",
                                      "/var/log", "/var/lib", "/var/home", "/sysroot", "/etc"};
    for (const char* s : sys)
        if (dir == s) return true;
    return false;
}

bool is_system(const FstabEntry& e) {
    return is_system_dir(e.dir) || e.type == "swap";
}

Where find_volume(std::string_view spec, const std::vector<Drive>& drives) {
    for (std::size_t i = 0; i < drives.size(); ++i)
        if (const Volume* v = find_in(drives[i].dev, spec)) return {int(i), v};
    return {};
}

bool no_device(const FstabEntry& e) {
    static const char* const pseudo[] = {"tmpfs", "proc", "sysfs", "devpts", "devtmpfs", "cgroup", "cgroup2",
                                         "nfs", "nfs4", "cifs", "smb3", "sshfs", "fuse.sshfs", "none",
                                         "bind", "overlay", "efivarfs", "securityfs", "debugfs", "hugetlbfs",
                                         "mqueue", "binfmt_misc", "configfs", "fusectl", "tracefs", "pstore",
                                         "ramfs", "autofs", "9p", "virtiofs", "zram"};
    for (const char* p : pseudo)
        if (e.type == p) return true;
    if (has_opt(e.opts, "bind") || has_opt(e.opts, "rbind")) return true;
    if (e.spec.find(':') != std::string::npos && !starts(e.spec, "/")) return true;   // host:/path
    return false;
}

EntryWords describe(const FstabEntry& e, const std::vector<Drive>& drives,
                    const std::vector<std::string>& mounted) {
    EntryWords w;
    w.system = is_system(e) || on_mac_drive(e, drives);
    const bool swap = e.type == "swap";
    if (swap) w.title = "Swap (spare memory on disk)";
    else if (e.dir == "/") w.title = "Your system  /";
    else if (e.dir == "/home") w.title = "Your files  /home";
    else if (e.dir == "/boot") w.title = "Start-up files  /boot";
    else if (e.dir == "/boot/efi" || e.dir == "/efi") w.title = "The firmware's start-up partition  " + e.dir;
    else if (e.dir == "/var") w.title = "System data  /var";
    else w.title = e.dir;

    const Where where = no_device(e) ? Where{} : find_volume(e.spec, drives);
    std::string what;
    if (const char* t = type_words(e.type)) what = t;
    else what = e.type;
    if (auto sv = opt_value(e.opts, "subvol"); !sv.empty())
        what += ", subvolume “" + (sv.starts_with("/") ? sv.substr(1) : sv) + "”";
    if (where.vol) {
        const Drive& d = drives[std::size_t(where.drive)];
        what += ", on " + drive_title(d) + " (" + where.vol->name + ")";
    } else if (!no_device(e)) {
        what += ", on " + e.spec;
    } else if (e.type != "tmpfs") {
        what += ", from " + e.spec;
    }
    w.what = what;

    const bool is_mounted = std::find(mounted.begin(), mounted.end(), e.dir) != mounted.end();
    const bool nofail = has_opt(e.opts, "nofail");
    const bool lazy = has_opt(e.opts, "noauto") || has_opt(e.opts, "x-systemd.automount");
    if (swap) {
        w.status = where.vol || no_device(e) ? "In use when the system wants it" : "Not plugged in";
        w.status_class = where.vol ? "ok" : "dim";
        if (e.spec.starts_with("/") && !e.spec.starts_with("/dev/")) {   // a swap file
            w.status = "A swap file";
            w.status_class = "dim";
        }
    } else if (is_mounted) {
        w.status = "Mounted now";
        w.status_class = "ok";
    } else if (no_device(e)) {
        w.status = "Not mounted";
        w.status_class = "dim";
    } else if (where.vol) {
        w.status = lazy ? "Plugged in, mounts when opened" : "Plugged in, not mounted";
        w.status_class = "note";
    } else {
        w.status = "Not plugged in";
        w.status_class = "dim";
    }

    for (const auto& o : split_opts(e.opts)) {
        if (o.starts_with("subvol=")) continue;   // already in `what`
        const std::string ow = option_words(o);
        if (!ow.empty()) w.options.push_back(ow);
    }
    if (e.passno > 0 && !swap) w.options.push_back(e.passno == 1 ? "Checked first at start-up (fsck)"
                                                                  : "Checked at start-up (fsck)");

    if (e.fields < 6) {
        w.locked = true;
        w.why_locked = "This line has " + std::to_string(e.fields) +
                       " of the six fields, and UDisks only finds a line by all six, so Whip can't change it. "
                       "Adding “ 0 0” at its end by hand unlocks it.";
    }
    if (!no_device(e) && !swap && !nofail && !lazy && !w.system) {
        if (!where.vol)
            w.warnings.push_back("This drive isn't plugged in, and the line has no “nofail”: if it's missing at "
                                 "start-up, the computer waits, then stops at an emergency prompt.");
        else if (drives[std::size_t(where.drive)].removable || drives[std::size_t(where.drive)].tran == "usb")
            w.warnings.push_back("It's a removable drive with no “nofail”: start the computer without it and "
                                 "start-up stops at an emergency prompt.");
    }
    if (where.vol && e.type != "auto" && !swap) {
        const std::string want = mount_type(where.vol->fstype);
        const bool ntfs = (e.type == "ntfs" || e.type == "ntfs3" || e.type == "ntfs-3g") && want == "ntfs3";
        if (!want.empty() && want != e.type && !ntfs)
            w.warnings.push_back("The drive holds " + where.vol->fstype + ", but this line says " + e.type +
                                 ": it won't mount like this.");
    }
    if (starts(e.spec, "/dev/sd") || starts(e.spec, "/dev/nvme") || starts(e.spec, "/dev/mmcblk") ||
        starts(e.spec, "/dev/vd"))
        w.warnings.push_back("Named by " + e.spec + ", which can change when drives are plugged in a different "
                             "order. UUID= always finds the same one.");
    return w;
}

// ── a new entry ─────────────────────────────────────────────────────────────

std::string mount_type(std::string_view fs) {
    if (fs == "ntfs") return "ntfs3";
    static const char* const ok[] = {"ext2", "ext3", "ext4", "btrfs", "xfs", "vfat", "exfat", "f2fs",
                                     "iso9660", "udf", "swap", "bcachefs", "jfs", "reiserfs", "nilfs2"};
    for (const char* t : ok)
        if (fs == t) return t;
    return {};
}

std::string folder_name(std::string_view label) {
    std::string out;
    bool dash = false;
    for (char c : label) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '_' || c == '.' || u >= 0x80) {
            if (dash && !out.empty()) out += '-';
            out += c;
            dash = false;
        } else {
            dash = true;
        }
    }
    while (!out.empty() && out.front() == '.') out.erase(0, 1);
    return out;
}

std::string cannot_add(const Volume& v, const Drive& d) {
    if (is_apple_boot_drive(d))
        return "This is the Mac's own drive. Fedora's lines for it are already in fstab, and Whip won't add more.";
    if (v.fstype.empty()) return "There's no filesystem on it to mount.";
    if (v.fstype == "crypto_LUKS") return "It's encrypted. Unlock it first, then add what's inside.";
    if (v.fstype == "LVM2_member") return "It's part of LVM. Add one of its volumes instead.";
    if (v.fstype == "swap") return "That's swap. Swap isn't mounted at a folder.";
    if (v.fstype == "apfs" || v.fstype == "hfsplus" || v.fstype == "hfs")
        return "That's Apple's own format, which Linux can't mount reliably.";
    if (mount_type(v.fstype).empty()) return "Whip doesn't know how to mount " + v.fstype + ".";
    if (v.uuid.empty()) return "It has no UUID to find it by.";
    return {};
}

FstabEntry suggest_entry(const Volume& v, const Drive& d, unsigned uid, unsigned gid,
                         const std::vector<std::string>& taken) {
    FstabEntry e;
    e.spec = "UUID=" + v.uuid;
    std::string base = folder_name(!v.label.empty() ? v.label : !v.partlabel.empty() ? v.partlabel : "");
    if (base.empty()) base = v.uuid.substr(0, std::min<std::size_t>(8, v.uuid.size()));
    if (base.empty()) base = v.name;
    std::string dir = "/mnt/" + base;
    for (int n = 2; std::find(taken.begin(), taken.end(), dir) != taken.end(); ++n)
        dir = "/mnt/" + base + "-" + std::to_string(n);
    e.dir = dir;
    e.type = mount_type(v.fstype);
    std::string o = "nofail,x-systemd.device-timeout=10s";
    if (e.type == "vfat" || e.type == "exfat" || e.type == "ntfs3")
        o += ",uid=" + std::to_string(uid) + ",gid=" + std::to_string(gid) + ",umask=022";
    if (e.type == "iso9660" || e.type == "udf") o += ",ro";
    if (d.removable || d.tran == "usb") o += ",x-gvfs-show";
    e.opts = o;
    e.freq = 0;
    e.passno = (e.type == "ext4" || e.type == "ext3" || e.type == "ext2") ? 2 : 0;
    e.fields = 6;
    return e;
}

Check check_entry(const FstabEntry& e, const std::vector<FstabEntry>& others,
                  const std::optional<FstabEntry>& was, const std::vector<Drive>& drives) {
    Check c;
    const bool swap = e.type == "swap";
    if (e.spec.empty()) c.errors.push_back("Say what to mount (a UUID=…, LABEL=… or /dev/… name).");
    if (e.type.empty()) c.errors.push_back("Say its format (the type), or “auto”.");
    if (!swap && (e.dir.empty() || e.dir[0] != '/'))
        c.errors.push_back("The folder must start with /, like /mnt/data.");
    if (!swap && e.dir.size() > 1 && e.dir.back() == '/')
        c.errors.push_back("Leave the / off the end of the folder.");
    for (const char* p : {"/proc", "/sys", "/dev", "/run"})
        if (e.dir == p || starts(e.dir, std::string(p) + "/"))
            c.errors.push_back(e.dir + " belongs to the running system; pick a folder like /mnt/… instead.");
    for (char ch : e.opts + e.type + e.spec)
        if (ch == ' ' || ch == '\t' || ch == '\n') {
            c.errors.push_back("The device, the type and the options can't hold spaces (separate options with commas).");
            break;
        }
    if (e.opts.empty()) c.errors.push_back("Options can't be empty: use “defaults”.");
    if (!swap && e.dir != "none")
        for (const auto& o : others)
            if (o.dir == e.dir) {
                c.errors.push_back("Another line already mounts something at " + e.dir + ".");
                break;
            }
    if (!was && is_system_dir(e.dir))
        c.errors.push_back(e.dir + " is one of the computer's own mounts; Whip won't add a line for it.");
    if (was && is_system(*was) && was->dir != e.dir)
        c.errors.push_back("Moving " + was->dir + " to another folder would stop the computer starting.");
    if (was && is_system(*was) && has_opt(e.opts, "noauto") && !has_opt(was->opts, "noauto"))
        c.errors.push_back("“noauto” on " + was->dir + " would leave the system without it at start-up.");

    if (!no_device(e)) {
        const Where w = find_volume(e.spec, drives);
        if (!w.vol) c.warnings.push_back("Nothing plugged in now matches " + e.spec + ". Check it's the right one.");
        else if (!swap && e.type != "auto") {
            const std::string want = mount_type(w.vol->fstype);
            const bool ntfs = (e.type == "ntfs" || e.type == "ntfs-3g") && want == "ntfs3";
            if (!want.empty() && want != e.type && !ntfs)
                c.errors.push_back("That drive holds " + w.vol->fstype + ", not " + e.type + ".");
        }
        if (w.vol && is_apple_boot_drive(drives[std::size_t(w.drive)]) && !was)
            c.errors.push_back("That's on the Mac's own drive; Whip won't add lines for it.");
        if (!swap && !is_system(e) && !has_opt(e.opts, "nofail") && !has_opt(e.opts, "noauto"))
            c.warnings.push_back("Without “nofail”, start-up stops at an emergency prompt if this drive is missing.");
        for (const auto& o : others)
            if (o.spec == e.spec && !has_opt(e.opts, "subvol") && !has_opt(e.opts, "subvolid") && !swap) {
                c.warnings.push_back("Another line (" + o.dir + ") mounts the same drive.");
                break;
            }
    }
    if (starts(e.spec, "/dev/sd") || starts(e.spec, "/dev/nvme") || starts(e.spec, "/dev/mmcblk"))
        c.warnings.push_back(e.spec + " can name a different drive another day; UUID= is safer.");
    if (was && is_system(*was) && !same_line(*was, e))
        c.warnings.push_back("This is one of the mounts the computer needs to start. A mistake here can leave it "
                             "unable to start until the line is fixed from a rescue system.");
    return c;
}

std::vector<std::string> findmnt_words(std::string_view out) {
    std::vector<std::string> w;
    std::string target;
    std::size_t at = 0;
    while (at < out.size()) {
        std::size_t nl = out.find('\n', at);
        if (nl == std::string_view::npos) nl = out.size();
        std::string_view line = out.substr(at, nl - at);
        at = nl + 1;
        if (line.empty()) continue;
        if (!blank(line[0])) {
            if (line.find("parse error") == std::string_view::npos) target = std::string(line);
            else if (!starts(line, "0 parse errors")) {
                // "1 parse errors, 0 errors, 0 warnings": the count line. Only
                // the parse count matters here; the rest come one by one.
                if (!starts(line, "0 ")) w.push_back("findmnt couldn't read part of the new file.");
            }
            continue;
        }
        std::size_t b = line.find('[');
        if (b == std::string_view::npos || b + 3 >= line.size()) continue;
        const char kind = line[b + 1];
        if (kind != 'E' && kind != 'W') continue;
        std::string msg(line.substr(b + 4));
        if (msg.starts_with("unreachable on boot required target"))
            msg = "the folder doesn't exist yet. That's fine: it is made when the drive mounts.";
        else if (msg.starts_with("unreachable on boot required source"))
            msg = "the drive (" + msg.substr(msg.find(':') + 2) +
                  ") isn't plugged in, and start-up would wait for it.";
        w.push_back(target + ": " + msg);
    }
    return w;
}

// ── the draft ───────────────────────────────────────────────────────────────

std::optional<FstabEntry> FstabDraft::get(const Id& id) const {
    auto it = m_now.find(id);
    if (it == m_now.end()) return std::nullopt;
    return it->second;
}

void FstabDraft::put(const Id& id, const std::optional<FstabEntry>& v) {
    if (m_door && !m_door()) ++m_stray;
    if (v) m_now[id] = *v;
    else m_now.erase(id);
    if (id >= m_next) m_next = id + 1;
}

void FstabDraft::load(FstabFile f) {
    m_file = std::move(f);
    m_now.clear();
    m_base.clear();
    m_next = 1;
    for (const auto& e : m_file.entries) {
        m_base[m_next] = e;
        m_now[m_next] = e;
        ++m_next;
    }
}

void FstabDraft::reload(FstabFile f) {
    const std::map<Id, FstabEntry> old_now = std::move(m_now), old_base = std::move(m_base);
    std::set<Id> used;
    m_file = std::move(f);
    m_now.clear();
    m_base.clear();
    auto find = [&](const std::map<Id, FstabEntry>& in, const FstabEntry& e) -> Id {
        for (const auto& [k, v] : in)
            if (!used.count(k) && same_line(v, e)) return k;
        return 0;
    };
    for (const auto& e : m_file.entries) {
        // A line the draft has (saved, or never changed): it IS the draft now.
        if (Id id = find(old_now, e)) {
            used.insert(id);
            m_base[id] = e;
            m_now[id] = e;
            continue;
        }
        // A line as it was before an edit that isn't saved yet: the file is
        // the base, the edit (or the removal) stays in the draft.
        if (Id id = find(old_base, e)) {
            used.insert(id);
            m_base[id] = e;
            if (auto n = old_now.find(id); n != old_now.end()) {
                FstabEntry keep = n->second;
                keep.order = e.order;
                m_now[id] = keep;
            }
            continue;
        }
        // Someone else's line.
        const Id id = m_next++;
        used.insert(id);
        m_base[id] = e;
        m_now[id] = e;
    }
    // Lines added in the draft and not saved yet stay, at the end.
    for (const auto& [id, e] : old_now)
        if (!used.count(id) && !old_base.count(id)) {
            FstabEntry keep = e;
            keep.order = end_order();
            m_now[id] = keep;
        }
}

std::vector<std::pair<FstabDraft::Id, FstabEntry>> FstabDraft::entries() const {
    std::vector<std::pair<Id, FstabEntry>> out(m_now.begin(), m_now.end());
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
        return a.second.order < b.second.order || (a.second.order == b.second.order && a.first < b.first);
    });
    return out;
}

std::vector<FstabEntry> FstabDraft::others(Id except) const {
    std::vector<FstabEntry> out;
    for (const auto& [id, e] : m_now)
        if (id != except) out.push_back(e);
    return out;
}

double FstabDraft::end_order() const {
    double m = double(m_file.lines.size());
    for (const auto& [id, e] : m_now) m = std::max(m, e.order + 1);
    return m;
}

std::vector<std::pair<FstabDraft::Id, FstabEntry>> FstabDraft::removed() const {
    std::vector<std::pair<Id, FstabEntry>> out;
    for (const auto& [id, e] : m_base)
        if (!m_now.count(id)) out.emplace_back(id, e);
    return out;
}

std::optional<FstabEntry> FstabDraft::base_entry(Id id) const {
    auto it = m_base.find(id);
    if (it == m_base.end()) return std::nullopt;
    return it->second;
}

std::string FstabDraft::Change::words() const {
    const FstabEntry& e = after ? *after : *before;
    const std::string where = e.type == "swap" ? "swap (" + e.spec + ")" : e.dir;
    switch (kind) {
        case Kind::Remove: return "Remove " + where;
        case Kind::Update: return "Change " + (before && before->dir != e.dir ? before->dir + " → " : "") + where;
        case Kind::Add:    return "Add " + where;
    }
    return {};
}

std::vector<FstabDraft::Change> FstabDraft::changes() const {
    std::vector<Change> rm, up, add;
    for (const auto& [id, b] : m_base) {
        auto n = m_now.find(id);
        if (n == m_now.end()) rm.push_back({Change::Kind::Remove, b, std::nullopt});
        else if (!same_line(b, n->second)) up.push_back({Change::Kind::Update, b, n->second});
    }
    for (const auto& [id, e] : entries())
        if (!m_base.count(id)) add.push_back({Change::Kind::Add, std::nullopt, e});
    std::vector<Change> out = std::move(rm);
    out.insert(out.end(), up.begin(), up.end());
    out.insert(out.end(), add.begin(), add.end());
    return out;
}

std::string FstabDraft::preview() const {
    const auto ch = changes();
    std::set<int> drop;
    for (const auto& c : ch)
        if (c.before) drop.insert(int(c.before->order));
    std::string out;
    for (std::size_t i = 0; i < m_file.lines.size(); ++i) {
        if (drop.count(int(i))) continue;
        // A file that ends in "\n" splits into a last empty line: no extra one.
        if (i + 1 == m_file.lines.size() && m_file.lines[i].empty()) break;
        out += m_file.lines[i] + "\n";
    }
    for (const auto& c : ch)
        if (c.after) out += entry_line(*c.after) + "\n";
    return out;
}

}  // namespace whip::model

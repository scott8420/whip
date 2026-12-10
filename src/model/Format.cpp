#include "model/Format.hpp"
#include "model/Help.hpp"

#include <algorithm>
#include <cctype>

// model/Format.cpp -- the format choices, the checks, the plan. No GTK, no disks.

namespace whip::model {

namespace {
constexpr std::uint64_t MB  = 1000ull * 1000ull;
constexpr std::uint64_t MiB = 1024ull * 1024ull;

// Cut to `max` bytes without splitting a UTF-8 sequence.
std::string cut_utf8(std::string s, std::size_t max) {
    if (s.size() <= max) return s;
    std::size_t n = max;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) --n;
    s.resize(n);
    return s;
}

std::string trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}
}  // namespace

const std::vector<FormatChoice>& format_choices() {
    static const std::vector<FormatChoice> v = {
        {FsKind::ExFat, "exfat", "exFAT", "For sticks you share with anyone",
         "Windows, macOS, Linux, most newer TVs and cameras",
         "Made by Microsoft for flash drives, and built into every current Windows, macOS "
         "and Linux. Big files are fine, so an 8 GB video or an ISO image fits.",
         "No journal and no file permissions. Some older TVs, car stereos and consoles "
         "don't read it -- use FAT32 for those.",
         "0x07", "mkfs.exfat", "exfatprogs", 11, 0, true},
        {FsKind::Fat32, "vfat", "FAT32", "For old or simple devices",
         "Everything: every computer, TV, car stereo, camera, game console, BIOS",
         "The oldest format still in use, and the one every device understands. Pick it "
         "when the stick goes into something that isn't a computer.",
         "No file can be 4 GB or bigger, so most ISO images and long videos won't fit. "
         "Labels are UPPER CASE, up to 11 letters.",
         "0x0c", "mkfs.vfat", "dosfstools", 11, 0, false},
        {FsKind::Ntfs, "ntfs", "NTFS", "For drives that live on Windows",
         "Windows; Linux reads and writes; macOS can only read",
         "Windows' own filesystem: journaled, with permissions, no file-size limit. "
         "Good for a backup drive for a Windows PC.",
         "A Mac can't write to it. Slower than exFAT on small sticks.",
         "0x07", "mkfs.ntfs", "ntfsprogs", 128, 0, false},
        {FsKind::Ext4, "ext4", "ext4", "Linux only: the safe classic",
         "Linux (Windows and macOS need extra software)",
         "The standard Linux filesystem for fifteen years: journaled, so pulling the stick "
         "out mid-write rarely hurts it, and it keeps Linux file permissions and owners.",
         "Other systems can't read it. On a stick, Whip makes you its owner so you can "
         "write to it without sudo.",
         "0x83", "mkfs.ext4", "e2fsprogs", 16, 0, false},
        {FsKind::Btrfs, "btrfs", "Btrfs", "Linux only: snapshots and compression",
         "Linux (Fedora's own default)",
         "Fedora's default filesystem. Copy-on-write, with checksums on every block so it "
         "notices corruption, transparent compression, and snapshots.",
         "Linux only. Needs at least 114 MB. More machinery than a stick usually needs.",
         "0x83", "mkfs.btrfs", "btrfs-progs", 255, 114 * MB, false},
        {FsKind::Xfs, "xfs", "XFS", "Linux only: big files, big drives",
         "Linux (RHEL's default)",
         "A fast journaling filesystem built for large files and large disks: video, "
         "disk images, backups on a big external drive.",
         "Linux only. Can grow but never shrink. Needs at least 300 MB; labels up to 12 "
         "characters.",
         "0x83", "mkfs.xfs", "xfsprogs", 12, 300 * MB, false},
        {FsKind::F2fs, "f2fs", "F2FS", "Linux only: made for flash",
         "Linux and Android",
         "The Flash-Friendly File System, from Samsung: laid out the way USB sticks and SD "
         "cards like to be written, which can make it faster and gentler on cheap flash. "
         "Android phones use it.",
         "Linux and Android only. Younger than ext4, and its repair tool is less mature.",
         "0x83", "mkfs.f2fs", "f2fs-tools", 255, 0, false},
    };
    return v;
}

const FormatChoice* find_choice(std::string_view id) {
    for (const auto& c : format_choices())
        if (c.id == id) return &c;
    return nullptr;
}

std::string refuse(const Drive& d, bool allow_loop) {
    if (d.dev.size == 0) return "The drive reports no size (no medium?).";
    if (d.dev.type == "rom") return "Optical drives can't be formatted here.";
    if (d.readonly) return "The drive is read-only.";
    if (is_apple_boot_drive(d)) return "This is the Mac's own drive, shared with macOS.";
    if (is_apple_helper(d)) return "This is a hidden area of the Mac's SSD, kept for its firmware.";
    if (is_system(d)) return "The running system lives on this drive.";
    const bool loop = d.dev.type == "loop";
    if (loop && !allow_loop) return "Loop devices are files, not drives.";
    if (!loop && !d.removable && d.tran != "usb")
        return "Only removable and USB drives can be formatted for now; internal disks "
               "wait for the partition editor.";
    return {};
}

std::string too_small(const Drive& d, const FormatChoice& c) {
    if (c.min_size && d.dev.size < c.min_size + MiB)
        return c.title + " needs at least " + human_size(c.min_size) + "; this drive is " +
               human_size(d.dev.size) + ".";
    return {};
}

std::string clean_label(const FormatChoice& c, std::string_view label) {
    std::string s = trim(std::string(label));
    std::string out;
    const std::string_view banned_fat = "\"*/:<>?\\|+,.;=[]";
    const std::string_view banned_ms  = "\"*/:<>?\\|";
    for (char ch : s) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x20) continue;
        if (c.kind == FsKind::Fat32) {
            if (banned_fat.find(ch) != std::string_view::npos || u >= 0x80) continue;
            out += char(std::toupper(u));
        } else if (c.kind == FsKind::ExFat || c.kind == FsKind::Ntfs) {
            if (banned_ms.find(ch) != std::string_view::npos) continue;
            out += ch;
        } else {
            out += ch;
        }
    }
    return trim(cut_utf8(out, std::size_t(c.label_max)));
}

FormatPlan make_plan(const Drive& d, const FormatChoice& c, std::string_view label) {
    return {d.dev.path, d.dev.name, c.id, clean_label(c, label), d.dev.size};
}

std::vector<std::string> erases(const Drive& d) {
    std::vector<std::string> out;
    auto line = [&](const Volume& v) {
        const Volume* in = innermost(&v);
        std::string s = v.name;
        if (!in->label.empty()) s += " -- " + in->label;
        if (!in->fstype.empty()) s += ", " + fs_help(in->fstype).name;
        if (in->fsused) s += ", " + human_size(*in->fsused) + " used";
        else s += ", " + human_size(v.size);
        out.push_back(s);
    };
    const auto parts = d.partitions();
    if (parts.empty()) {
        if (!d.dev.fstype.empty()) line(d.dev);
    } else {
        for (const Volume* p : parts)
            if (p->size >= MiB || !p->fstype.empty()) line(*p);
    }
    return out;
}

Drive preview(const Drive& d, const FormatPlan& p) {
    Drive n = d;
    n.pttype = "dos";
    n.dev.fstype.clear();
    n.dev.label.clear();
    n.dev.uuid.clear();
    n.dev.mounts.clear();
    n.dev.children.clear();
    Volume part;
    part.name = d.dev.name + (std::isdigit(static_cast<unsigned char>(d.dev.name.back())) ? "p1" : "1");
    part.path = "/dev/" + part.name;
    part.type = "part";
    part.fstype = p.fs;
    part.label = p.label;
    part.start = MiB;
    part.has_start = true;
    part.size = d.dev.size > MiB ? d.dev.size - MiB : 0;
    if (const auto* c = find_choice(p.fs))
        part.parttypename = c->mbr_type == "0x0c" ? "W95 FAT32 (LBA)"
                          : c->mbr_type == "0x07" ? "HPFS/NTFS/exFAT" : "Linux";
    n.dev.children.push_back(part);
    return n;
}

std::vector<std::string> steps(const Drive& d, const FormatPlan& p) {
    std::vector<std::string> s;
    for (const auto& m : mounted_volumes(d)) s.push_back("Unmount " + m);
    s.push_back("Write a new MBR partition table on " + p.drive_path + " (this erases it)");
    const auto* c = find_choice(p.fs);
    s.push_back("Make one partition filling the drive, formatted " + (c ? c->title : p.fs) +
                (p.label.empty() ? std::string{} : ", labelled \"" + p.label + "\""));
    return s;
}

std::string udisks_block_path(std::string_view name) {
    std::string out = "/org/freedesktop/UDisks2/block_devices/";
    static const char* hex = "0123456789abcdef";
    for (char ch : name) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (std::isalnum(u)) out += ch;
        else { out += '_'; out += hex[u >> 4]; out += hex[u & 15]; }
    }
    return out;
}

std::vector<std::string> mounted_volumes(const Drive& d) {
    std::vector<std::string> out;
    auto walk = [&](auto& self, const Volume& v) -> void {
        for (const auto& c : v.children) self(self, c);
        if (!v.mounts.empty() && v.fstype != "swap") out.push_back(v.path);
    };
    walk(walk, d.dev);
    return out;
}

std::vector<std::string> mount_points_under(const Volume& v) {
    std::vector<std::string> out = v.mounts;
    for (const auto& c : v.children)
        for (auto& m : mount_points_under(c)) out.push_back(std::move(m));
    return out;
}

const Volume* mountable(const Volume* v) {
    const Volume* in = innermost(v);
    if (!in || in->fstype.empty()) return nullptr;
    if (in->fstype == "crypto_LUKS" || in->fstype == "LVM2_member" || in->fstype == "swap") return nullptr;
    return in;
}

std::vector<std::string> device_paths_under(const Volume& v) {
    std::vector<std::string> out;
    if (!v.path.empty()) out.push_back(v.path);
    for (const auto& c : v.children)
        for (auto& p : device_paths_under(c)) out.push_back(std::move(p));
    return out;
}

}  // namespace whip::model

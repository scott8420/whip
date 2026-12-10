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

std::vector<std::string> parse_proc_filesystems(std::string_view text) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while (at < text.size()) {
        std::size_t end = text.find('\n', at);
        if (end == std::string_view::npos) end = text.size();
        std::string line(text.substr(at, end - at));
        at = end + 1;
        const auto tab = line.rfind('\t');
        std::string name = trim(tab == std::string::npos ? line : line.substr(tab + 1));
        if (!name.empty()) out.push_back(name);
    }
    return out;
}

std::string kernel_blocker(const FormatChoice& c, const KernelInfo& k) {
    // F2FS's block must be the kernel's page size; mkfs.f2fs makes 4 KB
    // blocks, and Apple Silicon kernels use 16 KB pages.
    if (c.kind == FsKind::F2fs && k.page_size != 4096)
        return "This computer's Linux uses " + std::to_string(k.page_size / 1024) +
               " KB memory pages (Apple Silicon does), and F2FS can only be opened where its block "
               "size matches the page size. The F2FS tools here make 4 KB blocks, so the result "
               "would open on a PC but not on this Mac -- and an F2FS stick made on a PC won't open "
               "here either. Btrfs, XFS and ext4 don't have this problem.";
    // NTFS can be served by ntfs3 or by ntfs-3g (FUSE): don't second-guess it.
    if (c.kind == FsKind::Ntfs) return {};
    const std::string name = c.kind == FsKind::Fat32 ? "vfat" : c.id;
    auto has = [&](const std::vector<std::string>& v) { return std::find(v.begin(), v.end(), name) != v.end(); };
    if (has(k.loaded) || !k.modules_known || has(k.modules)) return {};
    return "This computer's Linux has no " + c.title + " driver, so it couldn't open the result.";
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
    return make_split_plan(d, "dos", {{c.id, std::string(label), 0}});
}

std::uint64_t usable_bytes(const Drive& d, std::string_view table) {
    const std::uint64_t reserve = MiB + (table == "gpt" ? MiB : 0);
    return d.dev.size > reserve ? (d.dev.size - reserve) / MiB * MiB : 0;
}

std::string suggest_table(std::size_t parts) { return parts <= 4 ? "dos" : "gpt"; }

FormatPlan make_split_plan(const Drive& d, std::string_view table, const std::vector<PartSpec>& specs) {
    FormatPlan p;
    p.drive_path = d.dev.path;
    p.drive_name = d.dev.name;
    p.size = d.dev.size;
    p.table = std::string(table);
    const std::uint64_t end = MiB + usable_bytes(d, table);
    std::uint64_t at = MiB;
    for (std::size_t i = 0; i < specs.size(); ++i) {
        const auto& sp = specs[i];
        PlannedPart pp;
        pp.fs = sp.fs;
        const FormatChoice* c = find_choice(sp.fs);
        pp.label = c ? clean_label(*c, sp.label) : sp.label;
        pp.offset = at;
        pp.rest = sp.size == 0;
        pp.size = pp.rest ? (end > at ? end - at : 0) : sp.size / MiB * MiB;
        at += pp.size;
        p.parts.push_back(pp);
    }
    if (!p.parts.empty()) {
        p.fs = p.parts[0].fs;
        p.label = p.parts[0].label;
    }
    return p;
}

std::vector<std::pair<int, std::string>> split_problems(const Drive& d, const FormatPlan& p) {
    std::vector<std::pair<int, std::string>> out;
    if (p.parts.empty()) out.push_back({-1, "Add at least one partition."});
    if (int(p.parts.size()) > kMaxSplitParts)
        out.push_back({-1, "Whip makes at most " + std::to_string(kMaxSplitParts) + " partitions."});
    if (p.table == "dos" && p.parts.size() > 4)
        out.push_back({-1, "An MBR table holds 4 partitions. Choose GPT for more."});
    if (p.table == "dos" && d.dev.size > 2199023255552ull)
        out.push_back({-1, "MBR can't address more than 2 TiB. Choose GPT."});
    const std::uint64_t end = MiB + usable_bytes(d, p.table);
    for (int i = 0; i < int(p.parts.size()); ++i) {
        const auto& pp = p.parts[std::size_t(i)];
        const FormatChoice* c = find_choice(pp.fs);
        if (!c) { out.push_back({i, "Unknown format \"" + pp.fs + "\"."}); continue; }
        if (pp.rest && i + 1 != int(p.parts.size()))
            out.push_back({i, "Only the last partition can take \"the rest\"."});
        if (pp.size < MiB) { out.push_back({i, "No room left for this one."}); continue; }
        if (pp.offset + pp.size > end)
            out.push_back({i, "Runs " + human_size(pp.offset + pp.size - end) + " past the end of the drive."});
        const std::uint64_t floor = std::max<std::uint64_t>(c->min_size, 16 * MiB);
        if (pp.size < floor)
            out.push_back({i, c->title + " needs at least " + human_size(floor) + "."});
        if (c->kind == FsKind::Fat32 && pp.size > 2199023255552ull)
            out.push_back({i, "FAT32 partitions stop at 2 TiB."});
    }
    return out;
}

std::string gpt_type(const FormatChoice& c) {
    return c.mbr_type == "0x83" ? "0fc63daf-8483-4772-8e79-3d69d8477de4"    // Linux filesystem
                                : "ebd0a0a2-b9e5-4433-87c0-68b6b72699c7";   // Microsoft basic data
}

std::string erase_line(const Volume& v) {
    const Volume* in = innermost(&v);
    std::string s = v.name;
    if (!in->label.empty()) s += " -- " + in->label;
    if (!in->fstype.empty()) s += ", " + fs_help(in->fstype).name;
    if (in->fsused) s += ", " + human_size(*in->fsused) + " used";
    else s += ", " + human_size(v.size);
    return s;
}

std::string new_part_refuse(const Drive& d, const Segment& free, bool allow_loop) {
    if (auto why = refuse(d, allow_loop); !why.empty()) return why;
    if (free.kind != SegKind::Free) return "That isn't free space.";
    if (d.pttype.empty()) return "The drive has no partition table yet: use Format or split first.";
    if (d.pttype == "dos" && d.partitions().size() >= 4)
        return "An MBR table holds 4 partitions and this drive has 4. Split it again with GPT for more.";
    if (free.size < 16 * MiB) return "Only " + human_size(free.size) + " here: too small for a partition.";
    return {};
}

PlannedPart plan_new_part(const Drive& d, const Segment& free, const PartSpec& spec) {
    PlannedPart pp;
    pp.fs = spec.fs;
    const FormatChoice* c = find_choice(spec.fs);
    pp.label = c ? clean_label(*c, spec.label) : spec.label;
    pp.offset = (std::max(free.offset, MiB) + MiB - 1) / MiB * MiB;
    std::uint64_t end = (free.offset + free.size) / MiB * MiB;
    if (d.pttype == "gpt" && free.offset + free.size >= d.dev.size && end > MiB) end -= MiB;  // the backup table
    const std::uint64_t room = end > pp.offset ? end - pp.offset : 0;
    pp.rest = spec.size == 0 || spec.size / MiB * MiB >= room;
    pp.size = pp.rest ? room : spec.size / MiB * MiB;
    return pp;
}

std::string new_part_problem(const Drive& d, const Segment& free, const PlannedPart& pp) {
    (void)d;
    const FormatChoice* c = find_choice(pp.fs);
    if (!c) return "Unknown format \"" + pp.fs + "\".";
    const std::uint64_t floor = std::max<std::uint64_t>(c->min_size, 16 * MiB);
    if (pp.size < floor) return c->title + " needs at least " + human_size(floor) + ".";
    if (pp.offset + pp.size > free.offset + free.size) return "Bigger than the free space.";
    return {};
}

std::string delete_refuse(const Drive& d, const Segment& s, bool allow_loop) {
    if (auto why = refuse(d, allow_loop); !why.empty()) return why;
    if (s.kind != SegKind::Partition || !s.vol) return "Only a partition can be deleted.";
    return {};
}

std::vector<std::string> erases(const Drive& d) {
    std::vector<std::string> out;
    auto line = [&](const Volume& v) { out.push_back(erase_line(v)); };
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
    n.pttype = p.table;
    n.dev.fstype.clear();
    n.dev.label.clear();
    n.dev.uuid.clear();
    n.dev.mounts.clear();
    n.dev.fsused.reset();
    n.dev.fsavail.reset();
    n.dev.children.clear();
    const bool digit = !d.dev.name.empty() && std::isdigit(static_cast<unsigned char>(d.dev.name.back()));
    for (std::size_t i = 0; i < p.parts.size(); ++i) {
        const auto& pp = p.parts[i];
        Volume part;
        part.name = d.dev.name + (digit ? "p" : "") + std::to_string(i + 1);
        part.path = "/dev/" + part.name;
        part.type = "part";
        part.fstype = pp.fs;
        part.label = pp.label;
        part.start = pp.offset;
        part.has_start = true;
        part.size = pp.size;
        if (const auto* c = find_choice(pp.fs)) {
            if (p.table == "gpt")
                part.parttypename = c->mbr_type == "0x83" ? "Linux filesystem" : "Microsoft basic data";
            else
                part.parttypename = c->mbr_type == "0x0c" ? "W95 FAT32 (LBA)"
                                  : c->mbr_type == "0x07" ? "HPFS/NTFS/exFAT" : "Linux";
        }
        n.dev.children.push_back(part);
    }
    return n;
}

std::vector<std::string> steps(const Drive& d, const FormatPlan& p) {
    std::vector<std::string> s;
    for (const auto& m : mounted_volumes(d)) s.push_back("Unmount " + m);
    s.push_back("Write a new " + std::string(p.table == "gpt" ? "GPT" : "MBR") + " partition table on " +
                p.drive_path + " (this erases it)");
    for (std::size_t i = 0; i < p.parts.size(); ++i) {
        const auto& pp = p.parts[i];
        const auto* c = find_choice(pp.fs);
        const std::string fs = c ? c->title : pp.fs;
        const std::string lab = pp.label.empty() ? std::string{} : ", labelled \"" + pp.label + "\"";
        if (p.parts.size() == 1 && pp.rest)
            s.push_back("Make one partition filling the drive, formatted " + fs + lab);
        else
            s.push_back("Make partition " + std::to_string(i + 1) + ": " + human_size(pp.size) + ", " + fs + lab);
    }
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

#include "model/Help.hpp"

#include <algorithm>
#include <cstdio>

// model/Help.cpp -- the words. No GTK.

namespace whip::model {

namespace {

std::string offset_words(std::uint64_t bytes) {
    // Exact enough to compare with gparted / fdisk: MiB with no decimals.
    char buf[64];
    std::snprintf(buf, sizeof buf, "%llu MiB", (unsigned long long)(bytes / (1024ull * 1024ull)));
    return buf;
}

std::string join(const std::vector<std::string>& v, const char* sep) {
    std::string s;
    for (const auto& x : v) {
        if (!s.empty()) s += sep;
        s += x;
    }
    return s;
}

}  // namespace

FsHelp fs_help(std::string_view t) {
    if (t == "ext4" || t == "ext3" || t == "ext2")
        return {t == "ext4" ? "ext4" : std::string(t),
                "The standard Linux filesystem: journaled, mature, and fast. Fedora used it "
                "for years before switching to Btrfs.",
                "Linux system and data partitions; Linux-only USB drives that need file "
                "permissions.",
                "Windows and macOS can't read it without extra software."};
    if (t == "btrfs")
        return {"Btrfs",
                "Fedora's default filesystem. Copy-on-write: it can take instant snapshots, "
                "compress files as it writes them, and split one partition into subvolumes "
                "(Fedora puts / and /home in one Btrfs partition as two subvolumes).",
                "Linux systems, especially with snapshots for rollback.",
                "Linux only. Its free-space figure counts differently from other "
                "filesystems because of snapshots and compression."};
    if (t == "xfs")
        return {"XFS",
                "A high-performance journaling filesystem from SGI, the default on RHEL.",
                "Big files and big disks: media, servers.",
                "It can grow but never shrink. Linux only."};
    if (t == "vfat" || t == "fat" || t == "msdos")
        return {"FAT32",
                "The oldest filesystem still everywhere: every computer, camera, TV, car "
                "stereo and game console can read and write it. Your EFI System Partition "
                "is FAT32 because the firmware only understands FAT.",
                "Small USB sticks and SD cards that must work in anything; the EFI partition.",
                "No single file can be 4 GB or larger, so most ISO images and long videos "
                "won't fit. No permissions, no journal: pull it out mid-write and files can "
                "be damaged."};
    if (t == "exfat")
        return {"exFAT",
                "Microsoft's successor to FAT32 for flash drives. Windows, macOS and Linux "
                "all read and write it out of the box.",
                "USB sticks and SD cards you move between Windows, Mac and Linux, with "
                "files of any size.",
                "No journal and no permissions; some older TVs and car stereos don't know it."};
    if (t == "ntfs" || t == "ntfs3")
        return {"NTFS",
                "Windows' own filesystem: journaled, with permissions and large-file support.",
                "Drives that live mostly on Windows machines; external backup drives for "
                "Windows.",
                "macOS reads it but can't write to it. Linux reads and writes it fine."};
    if (t == "f2fs")
        return {"F2FS",
                "The Flash-Friendly File System, from Samsung: it writes the way flash "
                "memory likes to be written. Android phones use it for their data partition.",
                "USB sticks and SD cards used with Linux or Android.",
                "Linux and Android only; its repair tool is less mature than ext4's."};
    if (t == "swap")
        return {"Swap",
                "Not a filesystem: space the kernel uses as overflow memory, and for "
                "hibernation. Fedora normally uses zram (swap in compressed RAM) instead.",
                "Hibernation; machines short of RAM.", ""};
    if (t == "crypto_LUKS")
        return {"LUKS (encrypted)",
                "Linux's standard disk encryption. Everything inside is unreadable without the "
                "passphrase; once unlocked, a normal filesystem appears inside it.",
                "Laptops, anything that might be lost or stolen.",
                "Forget the passphrase and the data is gone for good."};
    if (t == "LVM2_member")
        return {"LVM physical volume",
                "A piece of a Logical Volume Manager pool. LVM joins disks or partitions "
                "into one pool and carves flexible volumes out of it.",
                "Systems that resize or span volumes across disks.", ""};
    if (t == "apfs")
        return {"APFS",
                "Apple's filesystem, used by macOS. On an Apple Silicon Mac running Fedora, "
                "the APFS partitions are macOS itself, its boot data (iBoot) and its "
                "recovery system.",
                "macOS.",
                "Linux can't safely write it. Leave Apple's partitions alone: the Mac needs "
                "iBootSystemContainer and RecoveryOSContainer to start at all."};
    if (t == "hfsplus")
        return {"HFS+",
                "Apple's filesystem before APFS (Mac OS Extended).",
                "Older Macs and Time Machine drives.",
                "Linux writes it only without journaling; treat it as read-only."};
    if (t == "iso9660" || t == "udf")
        return {t == "udf" ? "UDF" : "ISO 9660",
                "A read-only disc image filesystem. A USB stick written from an ISO (Fedora "
                "Live, Windows installer) shows up this way.",
                "Installers and live systems.",
                "Read-only; to reuse the stick, format it."};
    if (t == "zfs_member")
        return {"ZFS", "Part of a ZFS pool.", "Servers and NAS boxes.", "Not built into Fedora's kernel."};
    if (t.empty())
        return {"Nothing recognised",
                "No filesystem Linux recognises: empty, wiped, or something private to "
                "another system.",
                "", ""};
    return {std::string(t), "A " + std::string(t) + " filesystem.", "", ""};
}

std::string part_type_help(std::string_view p) {
    if (p == "EFI System")
        return "The firmware starts the computer from here: it holds the boot loaders "
               "(GRUB, shim, Windows Boot Manager). Deleting it makes the machine unbootable.";
    if (p == "Linux extended boot")
        return "Fedora's /boot: the kernels and the initramfs the boot loader loads.";
    if (p == "Linux filesystem" || p == "Linux root (x86-64)" || p == "Linux root (ARM-64)")
        return "A partition marked for a Linux filesystem.";
    if (p == "Linux swap") return "A partition marked as Linux swap space.";
    if (p == "Linux LVM") return "A partition marked for LVM.";
    if (p == "Microsoft basic data")
        return "Windows' general partition type: NTFS, FAT and exFAT volumes use it.";
    if (p == "Microsoft reserved")
        return "A small, empty partition Windows sets aside on every GPT disk. Leave it.";
    if (p == "Windows recovery environment")
        return "Windows' recovery tools. Windows repair and reset need it.";
    if (p == "BIOS boot")
        return "A tiny partition GRUB uses on GPT disks that boot in old BIOS mode.";
    if (p.find("Apple") != std::string_view::npos)
        return "Apple's partition type. On an Apple Silicon Mac these hold macOS and the "
               "data the Mac needs to start.";
    if (p == "W95 FAT32 (LBA)" || p == "W95 FAT32") return "An MBR partition marked for FAT32.";
    if (p == "HPFS/NTFS/exFAT") return "An MBR partition marked for NTFS or exFAT.";
    if (p == "Linux") return "An MBR partition marked for a Linux filesystem.";
    return {};
}

std::vector<Fact> drive_facts(const Drive& d) {
    std::vector<Fact> f;
    auto add = [&](const char* l, std::string v) { if (!v.empty()) f.push_back({l, std::move(v)}); };
    add("Model", d.model);
    add("Device", d.dev.path);
    add("Connected by", bus_label(d.tran));
    add("Size", human_size(d.dev.size) + "  (" + std::to_string(d.dev.size) + " bytes)");
    if (d.dev.type != "rom") add("Partition table", table_label(d.pttype));
    add("Storage", d.dev.type == "rom" ? "Optical" : d.rotational ? "Spinning disk" : "Solid state");
    add("Serial number", d.serial);
    std::vector<std::string> flags;
    if (d.removable) flags.push_back("removable");
    if (d.readonly) flags.push_back("read-only");
    if (is_system(d)) flags.push_back("holds the running system");
    add("Notes", join(flags, ", "));
    return f;
}

std::vector<std::string> drive_notes(const Drive& d) {
    std::vector<std::string> n;
    if (d.tran == "nvme")
        n.push_back("NVMe is flash storage on the PCIe bus: the fastest kind of drive a "
                    "computer has.");
    else if (d.tran == "usb")
        n.push_back("Plugged in over USB. Unmount (eject) it before pulling it out, or "
                    "writes still in memory can be lost.");
    else if (d.tran == "sata")
        n.push_back(d.rotational ? "A SATA hard disk: spinning platters, big and cheap, "
                                   "slower than flash."
                                 : "A SATA SSD: flash storage on the older SATA bus.");
    if (d.pttype == "gpt")
        n.push_back("GPT is the modern partition table: up to 128 partitions, any disk size, "
                    "and a backup copy at the end of the disk.");
    else if (d.pttype == "dos")
        n.push_back("MBR (also called DOS) is the old partition table: four partitions (more "
                    "through an \"extended\" one), disks up to 2 TB. Still the most "
                    "compatible choice for USB sticks.");
    else if (d.dev.type == "disk" && d.partitions().empty() && !d.dev.fstype.empty())
        n.push_back("No partition table: the filesystem fills the whole device. Cameras and "
                    "some sticks come this way.");
    if (is_system(d) && !is_apple_boot_drive(d))
        n.push_back("The running system lives on this drive, so Whip won't format it.");
    if (d.readonly) n.push_back("The drive says it is read-only: nothing can be written to it.");
    return n;
}

std::vector<Fact> segment_facts(const Drive& d, const Segment& s) {
    std::vector<Fact> f;
    auto add = [&](const char* l, std::string v) { if (!v.empty()) f.push_back({l, std::move(v)}); };
    if (s.kind == SegKind::Free) {
        add("Where", "On " + d.dev.path);
        add("Starts at", offset_words(s.offset));
        add("Ends at", offset_words(s.offset + s.size));
        add("Size", human_size(s.size));
        return f;
    }
    const Volume* v = s.vol;
    const Volume* in = innermost(v);
    add("Device", v->path);
    if (in != v) add("Unlocked as", in->path);
    add("Label", !in->label.empty() ? in->label : std::string{});
    add("Partition name", v->partlabel);
    std::string fs = fs_help(in->fstype).name;
    if (!in->fsver.empty()) fs += " " + in->fsver;
    if (in != v) fs += "  (inside " + fs_help(v->fstype).name + ")";
    add("Filesystem", fs);
    add("Partition type", v->parttypename);
    if (s.kind == SegKind::Partition) {
        add("Starts at", offset_words(s.offset));
        add("Ends at", offset_words(s.offset + s.size));
    }
    add("Size", human_size(s.size) + "  (" + std::to_string(s.size) + " bytes)");
    if (in->fsused && in->fsavail) {
        const auto total = *in->fsused + *in->fsavail;
        const int pct = total ? int((*in->fsused * 100 + total / 2) / total) : 0;
        add("Used", human_size(*in->fsused) + "  (" + std::to_string(pct) + "%)");
        add("Free", human_size(*in->fsavail));
    }
    std::vector<std::string> mounts;
    for (const Volume* x = v;; x = &x->children.front()) {
        for (const auto& m : x->mounts) mounts.push_back(m);
        if (x->children.size() != 1) break;
    }
    add("Mounted at", join(mounts, ", "));
    add("UUID", in->uuid);
    return f;
}

std::vector<std::string> segment_notes(const Drive& d, const Segment& s) {
    std::vector<std::string> n;
    if (s.kind == SegKind::Free) {
        n.push_back("Space no partition uses. A new partition could go here.");
        if (d.partitions().empty() && d.dev.fstype.empty())
            n.push_back(d.pttype.empty() ? "The whole drive is empty: no partition table, no filesystem."
                                         : "The drive has a partition table (" + table_label(d.pttype) +
                                               ") but no partitions yet.");
        return n;
    }
    const Volume* v = s.vol;
    const Volume* in = innermost(v);
    if (v->fstype == "crypto_LUKS")
        n.push_back(in == v ? "Encrypted and locked: what is inside can't be seen until it "
                              "is unlocked with its passphrase."
                            : "Encrypted, and unlocked right now: the " +
                                  fs_help(in->fstype).name + " filesystem inside is in use.");
    if (auto a = apple_part_role(d, *v); !a.empty()) n.push_back(a);
    else if (auto p = part_type_help(v->parttypename); !p.empty()) n.push_back(p);
    if (is_system(*v)) n.push_back("Part of the running system: Whip won't change it while it is in use.");
    else if (!mount_point(*v).empty())
        n.push_back("Mounted: its files are open at " + mount_point(*v) + ".");
    if (in->fsused && in->fsavail) {
        const auto total = *in->fsused + *in->fsavail;
        if (total && *in->fsavail * 10 < total) n.push_back("Less than a tenth of it is free.");
    }
    return n;
}

bool is_system(const Volume& v) {
    static const char* sys[] = {"/", "/boot", "/boot/efi", "/efi", "/home", "/usr", "/var", "[SWAP]"};
    for (const auto& m : v.mounts)
        for (const char* s : sys)
            if (m == s) return true;
    for (const auto& c : v.children)
        if (is_system(c)) return true;
    return false;
}

bool is_system(const Drive& d) { return is_system(d.dev); }

namespace {
bool apple_model(const Drive& d) { return d.model.rfind("APPLE SSD", 0) == 0; }
}  // namespace

bool is_apple_boot_drive(const Drive& d) {
    for (const Volume* p : d.partitions()) {
        if (p->partlabel == "iBootSystemContainer" || p->partlabel == "RecoveryOSContainer" ||
            p->label == "iBootSystemContainer" || p->label == "RecoveryOSContainer")
            return true;
        if (p->fstype == "apfs" && apple_model(d)) return true;
    }
    return false;
}

bool is_apple_helper(const Drive& d) {
    if (!apple_model(d) || d.tran != "nvme") return false;
    if (!d.partitions().empty()) return false;
    // nvme0n1 is the disk; n2, n3... are the firmware's namespaces.
    const auto at = d.dev.name.rfind('n');
    return at != std::string::npos && at + 1 < d.dev.name.size() && d.dev.name.substr(at + 1) != "1" &&
           d.dev.size < 1000ull * 1000ull * 1000ull;
}

std::string apple_warning(const Drive& d) {
    if (is_apple_boot_drive(d))
        return "This is your Mac's own drive, shared by macOS and Fedora. Apple's partitions "
               "(iBootSystemContainer, macOS, RecoveryOSContainer and the small APFS one Asahi "
               "uses to start Fedora) are what the Mac needs to power on at all. Don't delete, "
               "move, resize or format anything here: a mistake can leave the Mac unable to "
               "start, and fixing it means a DFU restore from another Mac. Change partitions "
               "on this drive only with Asahi's own tools or from macOS. Whip won't change it.";
    if (is_apple_helper(d))
        return "Not a real drive: one of the small hidden areas Apple's SSD keeps for its "
               "firmware. Leave it alone. Whip won't change it.";
    return {};
}

std::string apple_part_role(const Drive& d, const Volume& v) {
    if (!is_apple_boot_drive(d)) return {};
    const std::string& n = !v.partlabel.empty() ? v.partlabel : v.label;
    if (n == "iBootSystemContainer")
        return "Apple's boot container: the Mac's boot policy and firmware data for every "
               "operating system installed. Without it the Mac can't choose what to start.";
    if (n == "RecoveryOSContainer")
        return "macOS Recovery: the system the Mac falls back to when nothing else boots. It "
               "is also how you'd repair the boot setup.";
    if (v.fstype == "apfs") {
        if (v.size >= 20ull * 1000ull * 1000ull * 1000ull)
            return "macOS: its system and your Mac files live in this APFS container.";
        return "Asahi's boot stub: a tiny macOS-side container the Mac's startup picker "
               "uses to start Fedora (it holds m1n1, the first loader). Remove it and Fedora "
               "no longer starts.";
    }
    if (v.fstype == "vfat")
        return "Fedora's EFI partition: U-Boot hands over to GRUB from here.";
    for (const auto& m : v.mounts)
        if (m == "/boot") return "Fedora's /boot: kernels and initramfs.";
    if (v.fstype == "btrfs") return "Fedora itself: / and /home as Btrfs subvolumes.";
    return {};
}

}  // namespace whip::model

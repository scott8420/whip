#include "model/Drives.hpp"

#include "json.hpp"

#include <algorithm>
#include <cstdio>

// model/Drives.cpp -- lsblk JSON -> Drive, and the drive map's layout. No GTK.

namespace whip::model {

namespace {

using json = nlohmann::json;

std::string str(const json& o, const char* key) {
    auto it = o.find(key);
    if (it == o.end() || it->is_null()) return {};
    if (it->is_string()) return it->get<std::string>();
    return it->dump();
}

std::optional<std::uint64_t> num(const json& o, const char* key) {
    auto it = o.find(key);
    if (it == o.end() || it->is_null()) return std::nullopt;
    if (it->is_number_unsigned()) return it->get<std::uint64_t>();
    if (it->is_number_integer()) {
        auto v = it->get<std::int64_t>();
        return v < 0 ? std::nullopt : std::optional<std::uint64_t>(std::uint64_t(v));
    }
    if (it->is_string()) {
        const auto s = it->get<std::string>();
        if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) return std::nullopt;
        try { return std::stoull(s); } catch (...) { return std::nullopt; }
    }
    return std::nullopt;
}

bool flag(const json& o, const char* key) {
    auto it = o.find(key);
    if (it == o.end() || it->is_null()) return false;
    if (it->is_boolean()) return it->get<bool>();
    if (it->is_number()) return it->get<int>() != 0;
    if (it->is_string()) return it->get<std::string>() == "1";
    return false;
}

Volume volume(const json& o) {
    Volume v;
    v.name         = str(o, "name");
    v.path         = str(o, "path");
    v.type         = str(o, "type");
    v.fstype       = str(o, "fstype");
    v.fsver        = str(o, "fsver");
    v.label        = str(o, "label");
    v.uuid         = str(o, "uuid");
    v.partlabel    = str(o, "partlabel");
    v.parttypename = str(o, "parttypename");
    v.size         = num(o, "size").value_or(0);
    if (auto s = num(o, "start")) { v.start = *s * 512ull; v.has_start = true; }
    v.fsused  = num(o, "fsused");
    v.fsavail = num(o, "fsavail");
    if (auto it = o.find("mountpoints"); it != o.end() && it->is_array()) {
        for (const auto& m : *it)
            if (m.is_string() && !m.get<std::string>().empty()) v.mounts.push_back(m.get<std::string>());
    } else if (auto m = str(o, "mountpoint"); !m.empty()) {
        v.mounts.push_back(m);   // lsblk before 2.37 had only the singular column
    }
    if (auto it = o.find("children"); it != o.end() && it->is_array())
        for (const auto& c : *it) v.children.push_back(volume(c));
    return v;
}

}  // namespace

std::vector<const Volume*> Drive::partitions() const {
    std::vector<const Volume*> out;
    for (const auto& c : dev.children)
        if (c.type == "part") out.push_back(&c);
    std::stable_sort(out.begin(), out.end(),
                     [](const Volume* a, const Volume* b) { return a->start < b->start; });
    return out;
}

// s005: lsblk passes a filesystem's label / UUID bytes through as they are.
// An image with junk there (or a damaged stick) gives bytes that aren't
// UTF-8, and the JSON parser then refuses the WHOLE reading -- every drive
// gone because of one label. Each bad byte becomes U+FFFD instead.
std::string clean_utf8(std::string_view in) {
    std::string out;
    out.reserve(in.size());
    std::size_t i = 0;
    while (i < in.size()) {
        const auto c = static_cast<unsigned char>(in[i]);
        std::size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
        bool ok = len > 0 && i + len <= in.size();
        for (std::size_t k = 1; ok && k < len; ++k) ok = (static_cast<unsigned char>(in[i + k]) & 0xC0) == 0x80;
        if (ok && len == 2) ok = c >= 0xC2;                                     // no overlong
        if (ok && len == 3) {
            const auto c1 = static_cast<unsigned char>(in[i + 1]);
            ok = !(c == 0xE0 && c1 < 0xA0) && !(c == 0xED && c1 >= 0xA0);       // overlong, surrogates
        }
        if (ok && len == 4) {
            const auto c1 = static_cast<unsigned char>(in[i + 1]);
            ok = c <= 0xF4 && !(c == 0xF0 && c1 < 0x90) && !(c == 0xF4 && c1 >= 0x90);
        }
        if (ok) { out.append(in.substr(i, len)); i += len; }
        else    { out += "\xEF\xBF\xBD"; ++i; }
    }
    return out;
}

std::vector<Drive> parse_lsblk(std::string_view text, std::string* error) {
    std::vector<Drive> out;
    json root = json::parse(clean_utf8(text), nullptr, false);
    if (root.is_discarded()) {
        if (error) *error = "lsblk's output is not JSON";
        return {};
    }
    auto it = root.find("blockdevices");
    if (it == root.end() || !it->is_array()) {
        if (error) *error = "lsblk's output has no \"blockdevices\" list";
        return {};
    }
    for (const auto& o : *it) {
        Drive d;
        d.dev        = volume(o);
        d.model      = str(o, "model");
        d.serial     = str(o, "serial");
        d.tran       = str(o, "tran");
        d.pttype     = str(o, "pttype");
        d.removable  = flag(o, "rm");
        d.readonly   = flag(o, "ro");
        d.rotational = flag(o, "rota");
        // lsblk pads some models with trailing blanks.
        while (!d.model.empty() && d.model.back() == ' ') d.model.pop_back();
        out.push_back(std::move(d));
    }
    if (error) error->clear();
    return out;
}

std::string hidden_why(const Drive& d, bool loops) {
    if (d.dev.size == 0) return "no size (no medium, or an unused device)";
    if (d.dev.type == "loop") return loops ? std::string{} : "a loop device (WHIP_SHOW_LOOP=1 shows them)";
    if (d.dev.type != "disk" && d.dev.type != "rom") return "type \"" + d.dev.type + "\"";
    if (d.dev.name.rfind("zram", 0) == 0) return "zram (swap in RAM)";
    return {};
}

bool shown(const Drive& d, bool loops) { return hidden_why(d, loops).empty(); }

std::vector<Segment> layout(const Drive& d, std::uint64_t min_free) {
    std::vector<Segment> out;
    const std::uint64_t total = d.dev.size;
    const auto parts = d.partitions();
    if (parts.empty()) {
        if (!d.dev.fstype.empty() || !d.dev.children.empty() || !d.dev.mounts.empty())
            out.push_back({SegKind::Whole, 0, total, &d.dev});
        else
            out.push_back({SegKind::Free, 0, total, nullptr});
        return out;
    }
    std::uint64_t cursor = 0;
    for (const Volume* p : parts) {
        // An MBR extended partition is a 1 KiB placeholder in lsblk; its
        // logical partitions follow as siblings. Nothing to draw for it.
        if (p->size < min_free && p->fstype.empty()) continue;
        if (p->start > cursor && p->start - cursor > min_free)
            out.push_back({SegKind::Free, cursor, p->start - cursor, nullptr});
        out.push_back({SegKind::Partition, p->start, p->size, p});
        cursor = std::max(cursor, p->start + p->size);
    }
    if (total > cursor && total - cursor > min_free)
        out.push_back({SegKind::Free, cursor, total - cursor, nullptr});
    return out;
}

std::string human_size(std::uint64_t bytes) {
    static const char* units[] = {"B", "kB", "MB", "GB", "TB", "PB", "EB"};
    if (bytes < 1000) return std::to_string(bytes) + " B";
    double v = double(bytes);
    int u = 0;
    while (v >= 1000.0 && u < 6) { v /= 1000.0; ++u; }
    char buf[32];
    if (v >= 100.0 || v == double(std::uint64_t(v)))
        std::snprintf(buf, sizeof buf, "%.0f %s", v, units[u]);
    else
        std::snprintf(buf, sizeof buf, "%.1f %s", v, units[u]);
    return buf;
}

std::string drive_title(const Drive& d) {
    if (!d.model.empty()) return d.model;
    if (d.dev.type == "rom") return "Optical drive";
    if (d.removable) return "Removable drive";
    return "Disk";
}

std::string bus_label(std::string_view t) {
    if (t == "nvme")   return "NVMe";
    if (t == "sata")   return "SATA";
    if (t == "ata")    return "ATA";
    if (t == "usb")    return "USB";
    if (t == "virtio") return "VirtIO";
    if (t == "mmc")    return "SD / MMC";
    if (t == "scsi" || t == "sas") return "SCSI";
    if (t == "spi")    return "SPI";
    return std::string(t);
}

std::string table_label(std::string_view p) {
    if (p == "gpt") return "GPT";
    if (p == "dos") return "MBR";
    if (p.empty())  return "No partition table";
    return std::string(p);
}

const Volume* innermost(const Volume* v) {
    if (!v) return nullptr;
    while (v->fstype.empty() || v->fstype == "crypto_LUKS" || v->fstype == "LVM2_member") {
        if (v->children.size() != 1) break;
        v = &v->children.front();
    }
    return v;
}

std::string mount_point(const Volume& v) {
    if (!v.mounts.empty()) return v.mounts.front();
    for (const auto& c : v.children)
        if (auto m = mount_point(c); !m.empty()) return m;
    return {};
}

std::string colour_key(const Volume& v) {
    const std::string& f = v.fstype;
    if (f == "ext4" || f == "ext3" || f == "ext2") return "ext4";
    if (f == "btrfs") return "btrfs";
    if (f == "xfs")   return "xfs";
    if (f == "vfat" || f == "fat" || f == "msdos") return "vfat";
    if (f == "ntfs" || f == "ntfs3") return "ntfs";
    if (f == "exfat") return "exfat";
    if (f == "f2fs")  return "f2fs";
    if (f == "apfs" || f == "hfsplus") return "apfs";
    if (f == "swap")  return "swap";
    if (f == "crypto_LUKS") return "luks";
    if (f == "LVM2_member") return "lvm";
    if (f == "iso9660" || f == "udf") return "iso";   // s005: a written ISO
    return "other";
}

}  // namespace whip::model

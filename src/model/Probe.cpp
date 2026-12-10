#include "model/Probe.hpp"
#include "model/Drives.hpp"
#include "model/Help.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <regex>

// model/Probe.cpp -- sysfs -> UsbStorage -> Verdict. No GTK.

namespace whip::model {

namespace fs = std::filesystem;

namespace {

std::string read1(const fs::path& p) {
    std::ifstream f(p);
    std::string s;
    std::getline(f, s);
    // sysfs pads: "version" is " 2.10", SCSI "model" is "Ultra Fit       ".
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}

int to_int(const std::string& s) {
    try { return s.empty() ? 0 : int(std::stod(s)); } catch (...) { return 0; }
}

// "2-1:1.0" -> "2-1"
std::string port_of(const std::string& iface) { return iface.substr(0, iface.find(':')); }

}  // namespace

std::string usb_controller(const std::string& sys_root, const std::string& bus) {
    std::error_code ec;
    const auto real = fs::canonical(fs::path(sys_root) / "bus/usb/devices" / ("usb" + bus), ec);
    return ec ? std::string{} : real.parent_path().string();
}

std::vector<UsbStorage> probe_usb(const std::string& sys_root) {
    std::vector<UsbStorage> out;
    const fs::path usb = fs::path(sys_root) / "bus/usb/devices";
    std::error_code ec;
    if (!fs::is_directory(usb, ec)) return out;

    // Block devices by the interface they hang under.
    struct Blk { std::string name, real; };
    std::vector<Blk> blocks;
    for (const auto& e : fs::directory_iterator(fs::path(sys_root) / "block", ec)) {
        std::error_code ec2;
        const auto real = fs::canonical(e.path(), ec2);
        blocks.push_back({e.path().filename().string(), ec2 ? std::string{} : real.string()});
    }

    for (const auto& e : fs::directory_iterator(usb, ec)) {
        const std::string name = e.path().filename().string();
        if (name.find(':') == std::string::npos) continue;              // a device, not an interface
        if (read1(e.path() / "bInterfaceClass") != "08") continue;      // not mass storage
        UsbStorage u;
        u.iface = name;
        u.port = port_of(name);
        u.protocol = read1(e.path() / "bInterfaceProtocol");
        std::error_code ec2;
        if (fs::exists(e.path() / "driver", ec2))
            u.driver = fs::canonical(e.path() / "driver", ec2).filename().string();
        const fs::path dev = usb / u.port;
        u.vendor_id    = read1(dev / "idVendor");
        u.product_id   = read1(dev / "idProduct");
        u.manufacturer = read1(dev / "manufacturer");
        u.product      = read1(dev / "product");
        u.serial       = read1(dev / "serial");
        u.speed_mbps   = to_int(read1(dev / "speed"));
        u.usb_version  = read1(dev / "version");
        u.controller   = usb_controller(sys_root, u.port.substr(0, u.port.find('-')));

        // The SCSI host usb-storage / uas made under the interface.
        const fs::path real_iface = fs::canonical(e.path(), ec2);
        for (const auto& h : fs::directory_iterator(ec2 ? e.path() : real_iface, ec2)) {
            const std::string hn = h.path().filename().string();
            if (hn.rfind("host", 0) == 0) u.scsi_host = to_int(hn.substr(4));
        }
        // The disk, if one appeared: its real path runs through the interface.
        const std::string needle = "/" + name + "/";
        for (const auto& b : blocks) {
            if (b.real.find(needle) == std::string::npos) continue;
            u.block = b.name;
            const fs::path bp = fs::path(sys_root) / "block" / b.name;
            u.block_size = std::uint64_t(std::max(0.0, std::stod("0" + read1(bp / "size")))) * 512ull;
            u.removable = read1(bp / "removable") == "1";
            u.scsi_vendor = read1(bp / "device/vendor");
            u.scsi_model = read1(bp / "device/model");
            break;
        }
        out.push_back(std::move(u));
    }
    std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.iface < b.iface; });
    return out;
}

std::string usb_title(const UsbStorage& u) {
    std::string t = u.manufacturer;
    if (!u.product.empty()) t += (t.empty() ? "" : " ") + u.product;
    if (t.empty() && !u.scsi_model.empty())
        t = (u.scsi_vendor.empty() ? "" : u.scsi_vendor + " ") + u.scsi_model;
    if (t.empty()) t = "USB storage " + u.vendor_id + ":" + u.product_id;
    return t;
}

std::string speed_words(int m) {
    switch (m) {
        case 1:     return "USB 1.0 (1.5 Mb/s)";
        case 12:    return "USB 1.1 (12 Mb/s)";
        case 480:   return "USB 2 (480 Mb/s)";
        case 5000:  return "USB 3 (5 Gb/s)";
        case 10000: return "USB 3.1 (10 Gb/s)";
        case 20000: return "USB 3.2 (20 Gb/s)";
        default:    return m > 0 ? std::to_string(m) + " Mb/s" : std::string{};
    }
}

std::string speed_note(const UsbStorage& u) {
    if (u.speed_mbps > 0 && u.speed_mbps <= 12)
        return "It connected at " + speed_words(u.speed_mbps) +
               ", far below what any stick should manage: a bad cable or adapter, a dirty "
               "plug, or a failing stick that fell back to the slowest mode.";
    const bool usb3_device = !u.usb_version.empty() && u.usb_version[0] >= '3';
    if (usb3_device && u.speed_mbps == 480)
        return "It is a USB 3 stick running at USB 2 speed: the port, hub or USB-C adapter "
               "is USB 2 only, or the plug isn't fully in.";
    return {};
}

Verdict verdict(const UsbStorage& u) {
    if (u.driver.empty())
        return {Health::NoDriver, "No driver",
                "Linux sees a USB storage device but no driver took it. That is unusual: "
                "usb-storage normally takes every stick.",
                "Unplug it, wait five seconds, plug it into another port. If the kernel log "
                "below mentions \"blacklisted\" or an error, that is the reason."};
    if (u.block.empty())
        return {Health::NoDisk, "No disk appeared",
                "The stick talks over USB (the kernel found it and the storage driver took "
                "it), but it never answered as a disk. Usually its controller or its flash "
                "has failed; sometimes it is still waking up.",
                "Wait ten seconds and probe again. If nothing changes, try another port "
                "without a hub. A stick that does this repeatedly is dying: copy anything "
                "you can off it and retire it."};
    if (u.block_size == 0)
        return {Health::NoMedium, "Disk with no space",
                "It shows up as /dev/" + u.block + " but reports 0 bytes. The controller "
                "works, but it can't reach its flash memory. Cheap sticks end this way when "
                "the flash wears out. (A card reader with no card in it looks the same.)",
                "If it's a card reader, put a card in. If it's a stick, it can't be "
                "repaired by formatting: the flash isn't answering at all."};
    return {Health::Works, "Works",
            "It is /dev/" + u.block + ", " + human_size(u.block_size) + ", and appears on "
            "the Drives page.",
            ""};
}

std::vector<std::string> kernel_lines(std::string_view log, const UsbStorage& u, std::size_t max) {
    std::vector<std::string> keys = {"usb " + u.port + ":", " " + u.iface + ":"};
    if (u.scsi_host >= 0) {
        keys.push_back("scsi host" + std::to_string(u.scsi_host) + ":");
        keys.push_back(" " + std::to_string(u.scsi_host) + ":0:0:");
    }
    if (!u.block.empty()) {
        keys.push_back("[" + u.block + "]");
        keys.push_back(" " + u.block + ":");
    }
    std::vector<std::string> hits;
    std::size_t start = 0;
    while (start <= log.size()) {
        std::size_t end = log.find('\n', start);
        if (end == std::string_view::npos) end = log.size();
        const std::string line(log.substr(start, end - start));
        start = end + 1;
        bool hit = false;
        for (const auto& k : keys)
            if (line.find(k) != std::string::npos) { hit = true; break; }
        if (!hit) continue;
        // A (re)connect starts the story over.
        if (line.find("usb " + u.port + ":") != std::string::npos &&
            line.find("new ") != std::string::npos && line.find("USB device") != std::string::npos)
            hits.clear();
        hits.push_back(line);
        if (end == log.size()) break;
    }
    if (hits.size() > max) hits.erase(hits.begin(), hits.end() - std::ptrdiff_t(max));
    return hits;
}

namespace {
std::string volume_line(const Volume& v) {
    const Volume* in = innermost(&v);
    std::string r = v.name + ": ";
    if (v.fstype == "crypto_LUKS")
        r += in == &v ? "encrypted (locked)" : "encrypted, inside: " + fs_help(in->fstype).name;
    else if (v.fstype.empty())
        r += "no filesystem (nothing a computer can read; format it to use it)";
    else {
        const std::string nm = fs_help(v.fstype).name;
        r += nm.empty() ? v.fstype : nm;
        if (!v.fsver.empty() && v.fsver != nm) r += " " + v.fsver;
    }
    if (!in->label.empty()) r += ", label \"" + in->label + "\"";
    r += ", " + human_size(v.size);
    const std::string m = mount_point(v);
    r += m.empty() ? ", not mounted" : ", mounted at " + m;
    return r;
}
}  // namespace

std::vector<std::string> format_lines(const Drive& d) {
    std::vector<std::string> out;
    const auto parts = d.partitions();
    if (parts.empty()) {
        if (!d.dev.fstype.empty()) out.push_back(volume_line(d.dev) + " (on the whole stick, no partition table)");
        else out.push_back("Blank: no partitions and no filesystem. Format it to use it.");
        return out;
    }
    for (const Volume* p : parts) out.push_back(volume_line(*p));
    return out;
}

const std::vector<std::string>* formats_of(const FormatMap& m, const std::string& block) {
    for (const auto& [b, lines] : m)
        if (b == block) return &lines;
    return nullptr;
}

std::string probe_report_one(const UsbStorage& u, std::string_view log, const FormatMap& formats) {
    const Verdict v = verdict(u);
    std::string r = usb_title(u) + "  [" + v.headline + "]\n";
    r += "  " + v.explain + "\n";
    if (!v.try_next.empty()) r += "  Try: " + v.try_next + "\n";
    r += "  Port " + u.port + ", id " + u.vendor_id + ":" + u.product_id;
    if (!u.serial.empty()) r += ", serial " + u.serial;
    r += "\n  Speed: " + (u.speed_mbps ? speed_words(u.speed_mbps) : std::string("unknown"));
    if (!u.usb_version.empty()) r += ", device says USB " + u.usb_version;
    r += "\n";
    if (auto n = speed_note(u); !n.empty()) r += "  " + n + "\n";
    r += "  Driver: " + (u.driver.empty() ? std::string("none") : u.driver);
    r += u.protocol == "62" ? " (UAS)" : u.protocol == "50" ? " (bulk-only)" : "";
    r += "\n  Disk: " + (u.block.empty() ? std::string("none")
                                          : "/dev/" + u.block + ", " + std::to_string(u.block_size) + " bytes");
    if (!u.scsi_model.empty()) r += " (" + u.scsi_vendor + " " + u.scsi_model + ")";
    r += "\n";
    if (const auto* f = formats_of(formats, u.block)) {
        r += "  On it:\n";
        for (const auto& l : *f) r += "    " + l + "\n";
    }
    const auto k = kernel_lines(log, u);
    if (!k.empty()) {
        r += "  Kernel log:\n";
        for (const auto& l : k) r += "    " + l + "\n";
    }
    return r;
}

std::vector<std::string> usb_errors(std::string_view log, std::size_t max) {
    static const char* const signs[] = {
        "error -71", "error -110", "error -32", "error -62", "read/64, error", "read/8, error",
        "unable to enumerate", "connect-debounce failed", "cannot reset", "Cannot enable",
        "not accepting address", "device not accepting", "over-current", "Device not responding",
        "cannot disable", "can't set config",
    };
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start < log.size()) {
        std::size_t end = log.find('\n', start);
        if (end == std::string_view::npos) end = log.size();
        const std::string_view line = log.substr(start, end - start);
        start = end + 1;
        if (line.find("usb") == std::string_view::npos) continue;
        for (const char* s : signs)
            if (line.find(s) != std::string_view::npos) { out.emplace_back(line); break; }
    }
    if (out.size() > max) out.erase(out.begin(), out.end() - std::ptrdiff_t(max));
    return out;
}

std::vector<std::string> error_ports(const std::vector<std::string>& errors) {
    static const std::regex dev(R"(usb (\d+-[\d.]+):)");
    static const std::regex hub(R"(usb usb(\d+)-port([\d.]+):)");
    std::vector<std::string> out;
    for (const auto& l : errors) {
        std::smatch m;
        std::string p;
        if (std::regex_search(l, m, hub)) p = m[1].str() + "-" + m[2].str();
        else if (std::regex_search(l, m, dev)) p = m[1].str();
        if (!p.empty() && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    }
    return out;
}

std::string error_hint_impl(const std::vector<std::string>& errors, const std::vector<UsbStorage>& found,
                            const std::vector<std::pair<std::string, std::string>>& port_ctrl) {
    if (port_ctrl.empty()) return {};
    std::string where;
    for (std::size_t i = 0; i < port_ctrl.size(); ++i)
        where += (i == 0 ? "" : i + 1 == port_ctrl.size() ? " and " : ", ") + port_ctrl[i].first;
    std::string r = port_ctrl.size() == 1
        ? "All " + std::to_string(errors.size()) + " lines are on USB port " + where + "."
        : "The lines are on USB ports " + where + ".";
    // A stick that works right now in the same socket clears the socket.
    for (const auto& [port, ctrl] : port_ctrl) {
        if (ctrl.empty()) continue;
        for (const auto& u : found) {
            if (u.controller != ctrl || verdict(u).health != Health::Works) continue;
            return r + " " + usb_title(u) + " works on port " + u.port + ", and " + port + " and " +
                   u.port + " are the same socket: Linux gives each socket one name for USB 2 and "
                   "one for USB 3. So the socket is fine; the fault is in the plug of the stick "
                   "that failed there.";
        }
    }
    if (port_ctrl.size() == 1)
        r += " Try that stick in a different socket: if the errors follow the stick, its plug is "
             "the fault; if they stay with this socket, the socket is.";
    else
        r += " More than one socket, so the sockets are probably fine: the fault follows the stick.";
    return r;
}

std::string probe_report(const std::vector<UsbStorage>& all, std::string_view log,
                         const std::string& log_note, const FormatMap& formats) {
    std::string r = "Whip USB probe: " + std::to_string(all.size()) +
                    (all.size() == 1 ? " USB storage device\n" : " USB storage devices\n");
    if (!log_note.empty()) r += "(" + log_note + ")\n";
    for (const auto& u : all) r += "\n" + probe_report_one(u, log, formats);
    if (const auto e = usb_errors(log); !e.empty()) {
        r += "\nPlugged in but never answered (USB errors in the kernel log):\n";
        for (const auto& l : e) r += "    " + l + "\n";
    }
    return r;
}

std::string probe_signature(const std::vector<UsbStorage>& all) {
    std::string s;
    for (const auto& u : all)
        s += u.iface + "|" + u.driver + "|" + u.block + "|" + std::to_string(u.block_size) + ";";
    return s;
}

}  // namespace whip::model

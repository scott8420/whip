#pragma once
// model/Probe.hpp -- the USB probe: every USB storage device the kernel has
// seen, whether or not it became a drive, and why not. GTK-free.
//
// Scott (s003): "i have 2 that work and 2 that don't. is there a way to probe?
// ... i mean in the app". A stick that never becomes a drive is invisible to
// lsblk and UDisks2, but the kernel still saw it on the USB bus. So the probe
// reads sysfs, which any user can read:
//
//   /sys/bus/usb/devices/<port>              the USB device: ids, maker,
//                                            product, serial, speed
//   /sys/bus/usb/devices/<port>:<cfg>.<if>   its interfaces; class 08 is
//                                            mass storage; `driver` links to
//                                            usb-storage or uas when bound
//   /sys/block/<sdX> -> .../<port>:<if>/...  the disk it became, if any;
//                                            `size` in 512-byte sectors
//
// and turns each device into a Verdict in plain words, with the kernel-log
// lines about it (journalctl -k / dmesg, read by the UI side) as evidence.
//
// The sysfs root is a parameter so the selftest drives fake trees.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace whip::model {

enum class Health { Works, NoMedium, NoDisk, NoDriver };

struct UsbStorage {
    std::string port;          // "2-1" (bus 2, port 1); hubs: "2-1.3"
    std::string iface;         // "2-1:1.0", the mass-storage interface
    std::string vendor_id;     // "0781"
    std::string product_id;    // "5583"
    std::string manufacturer;  // "SanDisk" (what the stick says; may be empty)
    std::string product;       // "Ultra Fit"
    std::string serial;
    int         speed_mbps = 0;   // 12 / 480 / 5000 / 10000 / 20000
    std::string usb_version;      // "2.10", "3.20"
    std::string driver;           // "usb-storage", "uas", "" (none bound)
    std::string protocol;         // "50" bulk-only, "62" UAS
    int         scsi_host = -1;   // the SCSI host usb-storage made (-1: none)
    std::string block;            // "sdb" or ""
    std::uint64_t block_size = 0; // bytes
    std::string scsi_vendor;      // /sys/block/sdX/device/vendor
    std::string scsi_model;       // /sys/block/sdX/device/model
    bool removable = false;
    // The USB controller the stick hangs under (the real path above its
    // root hub). On a Mac each USB-C socket is one controller with two
    // buses, one for USB 2 and one for USB 3, so 1-1 and 2-1 can be the
    // same socket.
    std::string controller;
};

// Every USB mass-storage interface under `sys_root` ("/sys"), sorted by port.
// A device with two storage interfaces (rare) gives two entries.
std::vector<UsbStorage> probe_usb(const std::string& sys_root = "/sys");

struct Verdict {
    Health      health;
    std::string headline;      // "Works" / "No disk appeared" ...
    std::string explain;       // what that means, in plain words
    std::string try_next;      // what to do about it ("" when nothing)
};

Verdict verdict(const UsbStorage& u);

// "SanDisk Ultra Fit", else the SCSI model, else "USB storage 0781:5583".
std::string usb_title(const UsbStorage& u);
// "USB 3 (5 Gb/s)", "USB 2 (480 Mb/s)", "USB 1.1 (12 Mb/s)", "" when unknown.
std::string speed_words(int mbps);
// A plain sentence about the speed when it is worth saying (a USB 3 stick on
// USB 2 speed, a stick at 12 Mb/s), else "".
std::string speed_note(const UsbStorage& u);

// The kernel-log lines about this device, oldest first, at most `max`:
// lines naming its port ("usb 2-1:", "usb-storage 2-1:1.0:"), its SCSI host
// ("scsi host3:", "sd 3:0:0:0:"), or its block device ("[sdb]", " sdb:").
// Only lines since the LAST time this port was (re)connected ("new ... USB
// device"), so an old stick on the same port doesn't muddle the story.
std::vector<std::string> kernel_lines(std::string_view log, const UsbStorage& u,
                                      std::size_t max = 14);

// Scott (s003): his two dual A/C sticks fail on their USB-C end and work on
// their USB-A end. A stick that fails at the plug never becomes a USB device,
// so it has no card -- but the kernel still logs the attempt against the
// PORT ("usb 3-1: device descriptor read/64, error -71", "usb usb3-port1:
// connect-debounce failed", "unable to enumerate USB device"). These are the
// last `max` such lines in the log, oldest first, so the page can show them
// under "Plugged in but never answered".
std::vector<std::string> usb_errors(std::string_view log, std::size_t max = 12);

// The ports usb_errors() lines name, first seen first: "usb 1-1: ..." ->
// "1-1", "usb usb4-port1: ..." -> "4-1".
std::vector<std::string> error_ports(const std::vector<std::string>& errors);
// The controller of USB bus `bus` ("1"): the real path above /sys/bus/usb/devices/usb1.
std::string usb_controller(const std::string& sys_root, const std::string& bus);
// What the error ports say, in plain words (Scott s003a: every error was on
// 1-1 while his Lexar worked on 2-1 -- the same USB-C socket, USB 2 and
// USB 3 halves). `ctrl_of` maps a bus to its controller (usb_controller in
// the app; a table in the selftest). "" when there is nothing to say.
template <class F>
std::string error_hint(const std::vector<std::string>& errors, const std::vector<UsbStorage>& found,
                       F ctrl_of);

// What is on a drive, one line per partition (s003b, Scott: "why doesn't
// tell me what format it is?"): "sda1: exFAT, label "STICK", 61.9 GB,
// mounted at /run/media/scott/STICK". A drive with a filesystem on the
// whole disk gives one line for the disk; a blank drive says so.
struct Drive;
std::vector<std::string> format_lines(const Drive& d);

// Everything the probe found, as plain text to paste into a message: each
// stick's verdict, facts and kernel lines. `log_note` is said when the kernel
// log couldn't be read ("" when it could).
// Includes usb_errors() at the end when there are any.
// `formats` (optional): format_lines per block name ("sda").
using FormatMap = std::vector<std::pair<std::string, std::vector<std::string>>>;
std::string probe_report(const std::vector<UsbStorage>& all, std::string_view log,
                         const std::string& log_note, const FormatMap& formats = {});
std::string probe_report_one(const UsbStorage& u, std::string_view log, const FormatMap& formats = {});
const std::vector<std::string>* formats_of(const FormatMap& m, const std::string& block);

// A short fingerprint of what is plugged in (ports, disks, sizes, drivers):
// the page probes again by itself when this changes.
std::string probe_signature(const std::vector<UsbStorage>& all);

std::string error_hint_impl(const std::vector<std::string>& errors, const std::vector<UsbStorage>& found,
                            const std::vector<std::pair<std::string, std::string>>& port_ctrl);

template <class F>
std::string error_hint(const std::vector<std::string>& errors, const std::vector<UsbStorage>& found,
                       F ctrl_of) {
    std::vector<std::pair<std::string, std::string>> pc;
    for (const auto& p : error_ports(errors)) pc.emplace_back(p, ctrl_of(p.substr(0, p.find('-'))));
    return error_hint_impl(errors, found, pc);
}

}  // namespace whip::model

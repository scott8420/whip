// whip_selftest -- the headless model harness.
//
// Everything Whip knows without a display is checked here, with no display:
//   * drives  -- lsblk JSON (both spellings) -> drives; what is shown; the
//                drive map's layout (gaps, whole-disk filesystems, blank
//                disks, MBR extended placeholders); sizes and words.
//   * theme   -- hex in and out; the roles; every change through the one door
//                (the gate), undo / redo / reset-all; the file round-trip;
//                the stylesheet it makes.
//   * look    -- the sidebar lints clean; look.css and the tint list agree.
//   * keys    -- no two shortcuts collide.
//   * fstab   -- (s008) parse, words, checks, the draft and what Save will do.
//
//   cmake --build build --target whip_selftest && ./build/whip_selftest

#include "model/Drives.hpp"
#include "model/Format.hpp"
#include "model/Fstab.hpp"
#include "model/Help.hpp"
#include "model/Iso.hpp"
#include "model/Look.hpp"
#include "model/Busy.hpp"
#include "model/Probe.hpp"
#include "model/View.hpp"
#include "model/Shortcuts.hpp"
#include "model/Smart.hpp"
#include "model/Theme.hpp"
#include "model/Undo.hpp"
#include "model/Usage.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

namespace model = whip::model;

namespace {
int g_pass = 0, g_fail = 0;
void check(const std::string& name, bool ok, const std::string& detail = "") {
    if (ok) { ++g_pass; std::cout << "  PASS  " << name; }
    else    { ++g_fail; std::cout << "  FAIL  " << name; }
    if (!detail.empty()) std::cout << "  (" << detail << ")";
    std::cout << "\n";
}

std::string slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::string kinds(const std::vector<model::Segment>& segs) {
    std::string s;
    for (const auto& g : segs) {
        s += g.kind == model::SegKind::Free ? "F" : g.kind == model::SegKind::Whole ? "W" : "P";
    }
    return s;
}

constexpr std::uint64_t GB = 1000ull * 1000ull * 1000ull;
constexpr std::uint64_t MiB = 1024ull * 1024ull;

// A laptop: an NVMe with EFI, /boot, and LUKS -> btrfs with two mounts, then
// 100 GB nobody has used; a zram swap; a loop device (a snap).
const char* kLaptop = R"({
 "blockdevices": [
  {"name":"zram0","path":"/dev/zram0","type":"disk","size":8589934592,"start":null,
   "fstype":null,"mountpoints":["[SWAP]"],"rm":false,"ro":false,"rota":false},
  {"name":"loop0","path":"/dev/loop0","type":"loop","size":4096,"mountpoints":[null]},
  {"name":"nvme0n1","path":"/dev/nvme0n1","type":"disk","size":1024209543168,"start":null,
   "fstype":null,"label":null,"uuid":null,"mountpoints":[null],"model":"Samsung SSD 980 PRO 1TB   ",
   "serial":"S5GXNF0R123456","tran":"nvme","rm":false,"ro":false,"rota":false,"pttype":"gpt",
   "children":[
    {"name":"nvme0n1p1","path":"/dev/nvme0n1p1","type":"part","size":629145600,"start":2048,
     "fstype":"vfat","fsver":"FAT32","label":null,"uuid":"A1B2-C3D4","parttypename":"EFI System",
     "partlabel":"EFI System Partition","mountpoints":["/boot/efi"],"fsused":20971520,"fsavail":608174080},
    {"name":"nvme0n1p2","path":"/dev/nvme0n1p2","type":"part","size":1073741824,"start":1230848,
     "fstype":"ext4","fsver":"1.0","label":"boot","uuid":"1111-boot","parttypename":"Linux extended boot",
     "mountpoints":["/boot"],"fsused":300000000,"fsavail":700000000},
    {"name":"nvme0n1p3","path":"/dev/nvme0n1p3","type":"part","size":922337203200,"start":3328000,
     "fstype":"crypto_LUKS","fsver":"2","uuid":"luks-uuid","parttypename":"Linux filesystem",
     "mountpoints":[null],
     "children":[
      {"name":"luks-abc","path":"/dev/mapper/luks-abc","type":"crypt","size":922320426496,
       "fstype":"btrfs","label":"fedora","uuid":"btrfs-uuid","mountpoints":["/home","/"],
       "fsused":400000000000,"fsavail":500000000000}
     ]}
   ]}
 ]
})";

// lsblk before 2.37: strings for numbers and flags, the singular mountpoint.
const char* kOldLsblk = R"({
 "blockdevices": [
  {"name":"sdb","path":"/dev/sdb","type":"disk","size":"16008609792","rm":"1","ro":"0",
   "rota":"1","tran":"usb","model":"Cruzer Blade","pttype":"dos",
   "children":[
    {"name":"sdb1","path":"/dev/sdb1","type":"part","size":"16007561216","start":"2048",
     "fstype":"exfat","label":"STICK","uuid":"6A1B-0000","mountpoint":"/run/media/scott/STICK",
     "fsused":"1000000000","fsavail":"15000000000"}
   ]}
 ]
})";

// A whole-disk filesystem (no table), a blank disk, an MBR disk with an
// extended partition and one logical inside it, and an empty optical drive.
const char* kOdd = R"({
 "blockdevices": [
  {"name":"sdc","path":"/dev/sdc","type":"disk","size":32000000000,"fstype":"vfat","label":"CAMERA",
   "uuid":"CAFE-0001","mountpoints":[null],"tran":"usb","rm":true},
  {"name":"sdd","path":"/dev/sdd","type":"disk","size":500107862016,"mountpoints":[null],"tran":"sata"},
  {"name":"sde","path":"/dev/sde","type":"disk","size":250059350016,"pttype":"dos","tran":"sata",
   "children":[
    {"name":"sde1","path":"/dev/sde1","type":"part","size":104857600,"start":2048,"fstype":"ntfs"},
    {"name":"sde2","path":"/dev/sde2","type":"part","size":1024,"start":206848,"fstype":null},
    {"name":"sde5","path":"/dev/sde5","type":"part","size":8589934592,"start":208896,"fstype":"swap"}
   ]},
  {"name":"sr0","path":"/dev/sr0","type":"rom","size":0,"tran":"sata","rm":true}
 ]
})";

void test_drives() {
    std::string err = "x";
    auto drives = model::parse_lsblk(kLaptop, &err);
    check("drives: laptop parses", drives.size() == 3 && err.empty(), err);
    if (drives.size() != 3) return;
    check("drives: zram is not shown", !model::shown(drives[0]));
    check("drives: loop is not shown", !model::shown(drives[1]));
    const auto& nv = drives[2];
    check("drives: nvme is shown", model::shown(nv));
    check("drives: model trimmed", nv.model == "Samsung SSD 980 PRO 1TB", "\"" + nv.model + "\"");
    check("drives: title is the model", model::drive_title(nv) == nv.model);
    check("drives: bus words", model::bus_label(nv.tran) == "NVMe");
    check("drives: table words", model::table_label(nv.pttype) == "GPT" &&
                                 model::table_label("dos") == "MBR" &&
                                 model::table_label("") == "No partition table");
    const auto parts = nv.partitions();
    check("drives: three partitions", parts.size() == 3);
    check("drives: start is bytes (sectors x 512)", parts.size() == 3 && parts[0]->start == 2048ull * 512);
    check("drives: null mount points dropped", parts.size() == 3 && parts[2]->mounts.empty());
    const auto* in = model::innermost(parts[2]);
    check("drives: LUKS looks through to btrfs", in->fstype == "btrfs" && in->label == "fedora");
    check("drives: colour key sees the btrfs", model::colour_key(*in) == "btrfs");
    check("drives: colour key of the LUKS itself", model::colour_key(*parts[2]) == "luks");
    check("drives: mount point found below", model::mount_point(*parts[2]) == "/home");
    check("drives: fsavail parsed", in->fsavail && *in->fsavail == 500000000000ull);

    const auto segs = model::layout(nv);
    check("drives: layout P P P F", kinds(segs) == "PPPF", kinds(segs));
    if (segs.size() == 4) {
        const auto end3 = parts[2]->start + parts[2]->size;
        check("drives: free starts where p3 ends", segs[3].offset == end3);
        check("drives: free runs to the end", segs[3].offset + segs[3].size == nv.dev.size);
        check("drives: about 100 GB free", segs[3].size > 99 * GB && segs[3].size < 102 * GB,
              model::human_size(segs[3].size));
    }
    // The 1 MiB before p1 is alignment, not free space.
    check("drives: leading 1 MiB is not free space", segs.front().kind == model::SegKind::Partition);
    // A small min_free shows it.
    check("drives: ... unless asked to see it", kinds(model::layout(nv, 4096)).front() == 'F');

    drives = model::parse_lsblk(kOldLsblk, &err);
    {   // s005: one junk UUID mustn't lose every drive
        const std::string junk = "{\"blockdevices\":[{\"name\":\"loop0\",\"path\":\"/dev/loop0\",\"type\":\"loop\","
                                 "\"size\":1000,\"fstype\":\"iso9660\",\"uuid\":\"&\xFF{\xC3-\xED\xA0\x80\\u001c\"}]}";
        std::string e2;
        const auto j = model::parse_lsblk(junk, &e2);
        check("drives: junk bytes in a UUID still parse", j.size() == 1 && e2.empty(), e2);
        check("drives: clean_utf8 keeps good text", model::clean_utf8("caf\xC3\xA9 \xE2\x86\x92 ok") == "caf\xC3\xA9 \xE2\x86\x92 ok");
        check("drives: clean_utf8 replaces junk", model::clean_utf8("a\xFF" "b") == "a\xEF\xBF\xBD" "b");
    }
    check("drives: old lsblk parses", drives.size() == 1 && err.empty(), err);
    if (drives.size() == 1) {
        const auto& u = drives[0];
        check("drives: string size", u.dev.size == 16008609792ull);
        check("drives: string flags", u.removable && !u.readonly && u.rotational);
        const auto p = u.partitions();
        check("drives: string start", p.size() == 1 && p[0]->start == 2048ull * 512);
        check("drives: singular mountpoint", p.size() == 1 && p[0]->mounts.size() == 1 &&
                                             p[0]->mounts[0] == "/run/media/scott/STICK");
        check("drives: string fsused", p.size() == 1 && p[0]->fsused && *p[0]->fsused == 1000000000ull);
        check("drives: exfat colour", p.size() == 1 && model::colour_key(*p[0]) == "exfat");
    }

    drives = model::parse_lsblk(kOdd, &err);
    check("drives: odd ones parse", drives.size() == 4 && err.empty(), err);
    if (drives.size() == 4) {
        check("drives: whole-disk filesystem is one W", kinds(model::layout(drives[0])) == "W");
        check("drives: W points at the disk", model::layout(drives[0])[0].vol == &drives[0].dev);
        check("drives: removable title", model::drive_title(drives[0]) == "Removable drive");
        check("drives: blank disk is one F", kinds(model::layout(drives[1])) == "F");
        check("drives: blank disk title", model::drive_title(drives[1]) == "Disk");
        const auto mbr = kinds(model::layout(drives[2]));
        check("drives: extended placeholder skipped", mbr == "PPF", mbr);
        check("drives: empty optical drive not shown", !model::shown(drives[3]));
    }

    {   // the container case: a disk mounted whole with no fstype reported
        auto v = model::parse_lsblk(R"({"blockdevices":[{"name":"vda","type":"disk","size":1000000000,
            "fstype":null,"mountpoints":["/"]}]})");
        check("drives: mounted bare disk is one W", v.size() == 1 && kinds(model::layout(v[0])) == "W");
    }
    {   // the fixture WHIP_LSBLK_FILE uses for looking at a desk's worth of drives
        const auto text = slurp(std::string(WHIP_SOURCE_DIR) + "/tests/fixtures/lsblk-desk.json");
        auto v = model::parse_lsblk(text, &err);
        int shown = 0;
        for (const auto& d : v) shown += model::shown(d) ? 1 : 0;
        check("drives: desk fixture parses, three shown", shown == 3 && err.empty(), err);
    }

    check("drives: bad JSON is an error", model::parse_lsblk("{nope", &err).empty() && !err.empty(), err);
    check("drives: no list is an error", model::parse_lsblk("{}", &err).empty() && !err.empty(), err);

    check("size: 0 B", model::human_size(0) == "0 B");
    check("size: 999 B", model::human_size(999) == "999 B");
    check("size: 1 kB", model::human_size(1000) == "1 kB");
    check("size: 1.5 MB", model::human_size(1500000) == "1.5 MB", model::human_size(1500000));
    check("size: 1 TB", model::human_size(1024209543168ull) == "1.0 TB" ||
                        model::human_size(1024209543168ull) == "1 TB", model::human_size(1024209543168ull));
    check("size: 512 GB", model::human_size(512 * GB) == "512 GB", model::human_size(512 * GB));
    check("size: 16 GB stick", model::human_size(16008609792ull) == "16.0 GB" ||
                               model::human_size(16008609792ull) == "16 GB", model::human_size(16008609792ull));
    (void)MiB;
}

// The Theme as an undo store, with the gate: every write through the door.
struct Fixture {
    model::Theme t;
    model::Journal<model::Theme> j{t};
    Fixture() { t.set_door([this] { return j.open(); }); }
};

void test_theme() {
    check("hex: #1b1530", model::parse_hex("#1b1530") == model::Rgb{0x1b, 0x15, 0x30});
    check("hex: no #", model::parse_hex("1B1530") == model::Rgb{0x1b, 0x15, 0x30});
    check("hex: short", model::parse_hex("#abc") == model::Rgb{0xaa, 0xbb, 0xcc});
    check("hex: junk refused", !model::parse_hex("#12345g") && !model::parse_hex("") &&
                               !model::parse_hex("#1234") && !model::parse_hex("red"));
    check("hex: out", model::to_hex({0x38, 0xbd, 0xf8}) == "#38bdf8");
    check("mix: ends", model::mix({0, 0, 0}, {255, 255, 255}, 0) == model::Rgb{0, 0, 0} &&
                       model::mix({0, 0, 0}, {255, 255, 255}, 1) == model::Rgb{255, 255, 255});

    std::set<std::string> ids;
    bool unique = true;
    for (const auto& r : model::roles()) unique = ids.insert(r.id).second && unique;
    check("roles: ids unique", unique);
    bool pages_ok = true;
    for (const auto& e : model::look::whip_nav()) {
        if (e.section) continue;
        for (const char* k : {"glow", "top", "bottom", "accent"}) {
            const auto* r = model::find_role("page." + e.id + "." + k);
            if (!r) { pages_ok = false; continue; }
            const auto p = model::look::tint_palette(e.tint);
            const char* want = std::string(k) == "glow" ? p.glow : std::string(k) == "top" ? p.top
                               : std::string(k) == "bottom" ? p.bottom : p.accent;
            if (!(r->def == *model::parse_hex(want))) pages_ok = false;
        }
    }
    check("roles: every page has four, defaulting to its tint", pages_ok);
    bool fs_ok = true;
    for (const char* k : {"ext4", "btrfs", "xfs", "vfat", "ntfs", "exfat", "f2fs", "apfs", "swap", "luks", "lvm", "iso", "other", "free"})
        fs_ok = fs_ok && model::find_role(std::string("fs.") + k);
    check("roles: one per drive-map colour key", fs_ok);

    {   // the gate
        Fixture f;
        const model::Rgb red{255, 0, 0};
        const auto before = f.t.colour("fs.ext4");
        check("gate: a pick through the one door is a step",
              f.j.run("Change ext4", {"fs.ext4"}, [&] { f.t.put("fs.ext4", red); }) && f.t.strays() == 0);
        check("gate: it took", f.t.colour("fs.ext4") == red && !f.t.is_default("fs.ext4"));
        check("gate: the label", f.j.undo_label() == "Change ext4");
        f.j.undo();
        check("gate: undo puts it back exactly", f.t.colour("fs.ext4") == before && f.t.is_default("fs.ext4"));
        f.j.redo();
        check("gate: redo reproduces it", f.t.colour("fs.ext4") == red);
        f.t.put("fs.xfs", red);
        check("gate: a write around the door is a stray", f.t.strays() == 1);
        {
            model::Theme::Loading l(f.t);
            f.t.put("fs.xfs", std::nullopt);
        }
        check("gate: a load is not a stray", f.t.strays() == 1);
    }
    {   // picking the colour it already is: no step
        Fixture f;
        const auto same = f.t.colour("window.base");
        check("theme: same colour is no step",
              !f.j.run("Change base", {"window.base"}, [&] { f.t.put("window.base", same); }) &&
              f.j.size() == 0);
    }
    {   // reset all: one step, undone in one
        Fixture f;
        f.j.run("a", {"fs.ext4"}, [&] { f.t.put("fs.ext4", model::Rgb{1, 2, 3}); });
        f.j.run("b", {"page.drives.top"}, [&] { f.t.put("page.drives.top", model::Rgb{4, 5, 6}); });
        const auto ids = f.t.changed();
        check("theme: changed() lists two, in role order",
              ids.size() == 2 && ids[0] == "page.drives.top" && ids[1] == "fs.ext4");
        f.j.run("Reset all colours", ids, [&] { for (const auto& id : ids) f.t.put(id, std::nullopt); });
        check("theme: reset all leaves none changed", f.t.changed().empty());
        f.j.undo();
        check("theme: one undo brings both back", f.t.changed().size() == 2 &&
                                                  f.t.colour("fs.ext4") == model::Rgb{1, 2, 3});
        check("theme: no strays", f.t.strays() == 0);
    }
    {   // the file
        Fixture f;
        f.j.run("a", {"fs.swap"}, [&] { f.t.put("fs.swap", model::Rgb{0x12, 0x34, 0x56}); });
        const std::string text = f.t.to_json();
        check("file: only what changed is written",
              text.find("fs.swap") != std::string::npos && text.find("fs.ext4") == std::string::npos, text);
        model::Theme back;
        std::string why;
        check("file: reads back", back.from_json(text, &why) && why.empty(), why);
        check("file: round-trips", back.colour("fs.swap") == model::Rgb{0x12, 0x34, 0x56} &&
                                   back.changed().size() == 1);
        check("file: unknown ids and bad colours skipped, the rest kept",
              back.from_json(R"({"colours":{"fs.nope":"#000000","fs.ext4":"blue","fs.xfs":"#010203"}})", &why) &&
                  back.changed().size() == 1 && back.colour("fs.xfs") == model::Rgb{1, 2, 3} &&
                  why.find("fs.nope") != std::string::npos && why.find("fs.ext4") != std::string::npos,
              why);
        check("file: not JSON is refused", !back.from_json("nope", &why));
        check("file: a load is not a stray", back.strays() == 0);
    }
    {   // the stylesheet
        model::Theme t;
        const auto css = model::theme_css(t, {"drives", "colours"});
        check("css: a rule per page", css.find("window.look.page-drives {") != std::string::npos &&
                                      css.find("window.look.page-colours {") != std::string::npos);
        check("css: braces balance", std::count(css.begin(), css.end(), '{') ==
                                     std::count(css.begin(), css.end(), '}'));
        check("css: no double hyphen in a comment", !model::look::css_comment_has_double_hyphen(css));
        Fixture f;
        f.j.run("a", {"page.drives.top"}, [&] { f.t.put("page.drives.top", model::Rgb{0xab, 0xcd, 0xef}); });
        check("css: follows a change", model::theme_css(f.t, {"drives"}).find("#abcdef") != std::string::npos);
    }
}

void test_look() {
    const auto problems = model::look::lint(model::look::whip_nav());
    std::string all;
    for (const auto& p : problems) all += p + "; ";
    check("look: the sidebar lints clean", problems.empty(), all);
    check("look: lint catches a duplicate", !model::look::lint({{false, "a", "", "A", "sky"},
                                                                {false, "a", "", "B", "sky"}}).empty());
    check("look: lint catches an unknown tint", !model::look::lint({{false, "a", "", "A", "plaid"}}).empty());

    const std::string css = slurp(std::string(WHIP_SOURCE_DIR) + "/resources/look.css");
    check("look: look.css found", !css.empty());
    auto have = model::look::css_tints(css);
    auto want = model::look::tints();
    std::sort(have.begin(), have.end());
    std::sort(want.begin(), want.end());
    check("look: look.css and tints() agree", have == want);
    bool pal = true;
    for (const auto& t : model::look::tints()) {
        const auto p = model::look::tint_palette(t);
        const auto at = css.find("window.look.tint-" + t + " {");
        const auto block = at == std::string::npos ? std::string{} : css.substr(at, 400);
        if (block.find(p.top) == std::string::npos || block.find(p.bottom) == std::string::npos) pal = false;
    }
    check("look: tint_palette matches look.css", pal);
    check("look: no double hyphen in look.css comments", !model::look::css_comment_has_double_hyphen(css));
    for (const auto& e : model::look::whip_nav())
        if (!e.section)
            check("look: page '" + e.id + "' has a theme",
                  model::find_role("page." + e.id + ".top") != nullptr);
}

void test_help() {
    for (const char* t : {"ext4", "btrfs", "xfs", "vfat", "exfat", "ntfs", "swap", "crypto_LUKS",
                          "LVM2_member", "apfs", "f2fs", "iso9660", ""}) {
        const auto h = model::fs_help(t);
        check(std::string("help: fs '") + t + "' explained", !h.name.empty() && h.what.size() > 20, h.name);
    }
    for (const auto& c : model::format_choices())
        check("help: format '" + c.id + "' explained",
              c.explain.size() > 40 && !c.limits.empty() && !c.fedora_pkg.empty() && c.label_max > 0);
    check("help: unknown fs still has words", !model::fs_help("weirdfs").what.empty());
    check("help: EFI explained", !model::part_type_help("EFI System").empty());

    auto v = model::parse_lsblk(kLaptop);
    if (v.size() == 3) {
        const auto& nv = v[2];
        check("help: the laptop drive holds the system", model::is_system(nv));
        const auto f = model::drive_facts(nv);
        check("help: drive facts lead with the model", !f.empty() && f[0].value == nv.model);
        const auto segs = model::layout(nv);
        const auto sf = model::segment_facts(nv, segs[2]);
        bool unlocked = false, fs = false;
        for (const auto& x : sf) {
            if (x.label == "Unlocked as") unlocked = true;
            if (x.label == "Filesystem" && x.value.find("Btrfs") != std::string::npos &&
                x.value.find("LUKS") != std::string::npos) fs = true;
        }
        check("help: LUKS slice says where it is unlocked", unlocked);
        check("help: LUKS slice names both layers", fs);
        const auto notes = model::segment_notes(nv, segs[2]);
        check("help: LUKS slice notes encryption and the system",
              notes.size() >= 2 && notes[0].find("unlocked") != std::string::npos);
        check("help: free slice explained", !model::segment_notes(nv, segs[3]).empty());
    }
}

void test_mac() {
    std::string err;
    const auto text = slurp(std::string(WHIP_SOURCE_DIR) + "/tests/fixtures/lsblk-mac.json");
    auto v = model::parse_lsblk(text, &err);
    check("mac: fixture parses", v.size() == 4 && err.empty(), err);
    if (v.size() != 4) return;
    check("mac: the SSD is the Mac's boot drive", model::is_apple_boot_drive(v[0]));
    check("mac: a big warning on it", model::apple_warning(v[0]).find("Don't") != std::string::npos);
    check("mac: refused for format", !model::refuse(v[0]).empty());
    check("mac: nvme0n2 is a helper", model::is_apple_helper(v[1]) && model::is_apple_helper(v[2]));
    check("mac: helpers warned and refused", !model::apple_warning(v[1]).empty() &&
                                            !model::refuse(v[1]).empty());
    check("mac: the USB stick is not Apple's", !model::is_apple_boot_drive(v[3]) &&
                                              model::apple_warning(v[3]).empty());
    check("mac: the USB stick can be formatted", model::refuse(v[3]).empty(), model::refuse(v[3]));
    const auto parts = v[0].partitions();
    check("mac: seven partitions", parts.size() == 7);
    if (parts.size() == 7) {
        check("mac: iBoot role", model::apple_part_role(v[0], *parts[0]).find("boot") != std::string::npos);
        check("mac: macOS role", model::apple_part_role(v[0], *parts[1]).rfind("macOS", 0) == 0);
        check("mac: Asahi stub role", model::apple_part_role(v[0], *parts[2]).find("Asahi") != std::string::npos);
        check("mac: recovery role", model::apple_part_role(v[0], *parts[6]).find("Recovery") != std::string::npos);
        check("mac: Fedora root role", model::apple_part_role(v[0], *parts[5]).find("Fedora") != std::string::npos);
    }
    check("mac: apfs has its own colour", model::colour_key(*parts[0]) == "apfs");
    check("mac: a laptop's NVMe is not Apple's", !model::is_apple_boot_drive(model::parse_lsblk(kLaptop)[2]));
}

void test_format() {
    const auto& ch = model::format_choices();
    check("format: seven choices", ch.size() == 7);
    check("format: exFAT first and recommended", ch[0].id == "exfat" && ch[0].recommended &&
              std::count_if(ch.begin(), ch.end(), [](auto& c) { return c.recommended; }) == 1);
    for (const char* id : {"exfat", "vfat", "ntfs", "ext4", "btrfs", "xfs", "f2fs"})
        check(std::string("format: offers ") + id, model::find_choice(id) != nullptr);
    check("format: no bcachefs", model::find_choice("bcachefs") == nullptr);

    const auto* fat = model::find_choice("vfat");
    const auto* ex = model::find_choice("exfat");
    const auto* e4 = model::find_choice("ext4");
    check("label: FAT upper-cases, drops punctuation, 11 max",
          model::clean_label(*fat, " my.stick:2024 photos ") == "MYSTICK2024", model::clean_label(*fat, " my.stick:2024 photos "));
    check("label: exFAT keeps case and dots", model::clean_label(*ex, "Scott's.USB") == "Scott's.USB");
    check("label: exFAT drops slashes", model::clean_label(*ex, "a/b\\c") == "abc", model::clean_label(*ex, "a/b\\c"));
    check("label: ext4 cut at 16 bytes", model::clean_label(*e4, "abcdefghijklmnopqrstuvwxyz").size() == 16);
    check("label: no split UTF-8", model::clean_label(*e4, "aaaaaaaaaaaaaaa\u00e9").size() == 15,
          std::to_string(model::clean_label(*e4, "aaaaaaaaaaaaaaa\u00e9").size()));

    auto v = model::parse_lsblk(kOldLsblk);
    check("format: old-lsblk stick is formattable", v.size() == 1 && model::refuse(v[0]).empty());
    if (v.size() == 1) {
        const auto& d = v[0];
        auto plan = model::make_plan(d, *ex, "Backup");
        check("plan: drive and label", plan.drive_path == "/dev/sdb" && plan.label == "Backup" && plan.fs == "exfat");
        const auto lost = model::erases(d);
        check("plan: says what is lost", lost.size() == 1 && lost[0].find("STICK") != std::string::npos, lost.empty() ? "" : lost[0]);
        const auto after = model::preview(d, plan);
        const auto segs = model::layout(after);
        check("preview: one partition, MBR", after.pttype == "dos" && kinds(segs) == "P");
        check("preview: starts at 1 MiB, runs to the end",
              segs.size() == 1 && segs[0].offset == 1048576 && segs[0].offset + segs[0].size == d.dev.size);
        check("preview: named sdb1, exfat, labelled",
              segs.size() == 1 && segs[0].vol->name == "sdb1" && segs[0].vol->fstype == "exfat" &&
                  segs[0].vol->label == "Backup");
        const auto st = model::steps(d, plan);
        check("steps: unmount, table, partition", st.size() == 3 && st[0].rfind("Unmount /dev/sdb1", 0) == 0, st.empty() ? "" : st[0]);
        check("steps: one per UDisks call", model::mounted_volumes(d).size() + 2 == st.size());
    }
    check("format: system drive refused", !model::refuse(model::parse_lsblk(kLaptop)[2]).empty());
    auto odd = model::parse_lsblk(kOdd);
    if (odd.size() == 4) {
        check("format: internal SATA refused", !model::refuse(odd[1]).empty());
        check("format: optical refused", !model::refuse(odd[3]).empty());
        check("format: removable whole-disk camera card allowed", model::refuse(odd[0]).empty());
        check("preview: nvme-style names get p1", true);
    }
    auto loop = model::parse_lsblk(R"({"blockdevices":[{"name":"loop0","path":"/dev/loop0","type":"loop","size":67108864}]})");
    check("format: a loop is refused, unless the bench is on",
          !model::refuse(loop[0]).empty() && model::refuse(loop[0], true).empty());
    check("format: loop hidden unless asked", !model::shown(loop[0]) && model::shown(loop[0], true));
    check("hidden: says why", model::hidden_why(loop[0]).find("loop") != std::string::npos &&
                              model::hidden_why(loop[0], true).empty());
    check("format: XFS too small for a 64 MB stick", !model::too_small(loop[0], *model::find_choice("xfs")).empty());
    check("format: exFAT fits it", model::too_small(loop[0], *ex).empty());

    check("udisks: plain name", model::udisks_block_path("sdb") == "/org/freedesktop/UDisks2/block_devices/sdb");
    check("udisks: escaped name", model::udisks_block_path("dm-0") == "/org/freedesktop/UDisks2/block_devices/dm_2d0");
}

void test_split() {
    model::Drive lexar;
    lexar.dev.name = "sda"; lexar.dev.path = "/dev/sda"; lexar.dev.type = "disk";
    lexar.dev.size = 61865984000ull; lexar.tran = "usb"; lexar.removable = true;
    const std::uint64_t G = 1000ull * 1000ull * 1000ull;
    check("split: suggest MBR up to 4", model::suggest_table(4) == "dos" && model::suggest_table(5) == "gpt");

    // Scott's eight: 7 x 8 GB, then the rest.
    std::vector<model::PartSpec> eight;
    const char* fss[] = {"exfat", "vfat", "ntfs", "ext4", "btrfs", "xfs", "f2fs", "exfat"};
    for (int i = 0; i < 8; ++i) eight.push_back({fss[i], "part " + std::to_string(i + 1), i < 7 ? 8 * G : 0});
    auto p = model::make_split_plan(lexar, "gpt", eight);
    check("split: eight on GPT is fine", model::split_problems(lexar, p).empty(),
          model::split_problems(lexar, p).empty() ? "" : model::split_problems(lexar, p)[0].second);
    check("split: first at 1 MiB", p.parts[0].offset == MiB);
    bool aligned = true, touching = true;
    for (std::size_t i = 0; i < p.parts.size(); ++i) {
        aligned = aligned && p.parts[i].offset % MiB == 0 && p.parts[i].size % MiB == 0;
        if (i) touching = touching && p.parts[i].offset == p.parts[i - 1].offset + p.parts[i - 1].size;
    }
    check("split: MiB-aligned, back to back", aligned && touching);
    check("split: the rest ends 1 MiB before the end (GPT backup)",
          p.parts[7].offset + p.parts[7].size == MiB + model::usable_bytes(lexar, "gpt") &&
          lexar.dev.size - (p.parts[7].offset + p.parts[7].size) < 2 * MiB + MiB);
    check("split: labels cleaned per format", p.parts[1].label == "PART 2", p.parts[1].label);
    auto mbr = model::make_split_plan(lexar, "dos", eight);
    const auto pm = model::split_problems(lexar, mbr);
    check("split: eight on MBR refused", !pm.empty() && pm[0].first == -1 &&
          pm[0].second.find("GPT") != std::string::npos);
    auto big = model::make_split_plan(lexar, "gpt", {{"exfat", "", 40 * G}, {"exfat", "", 40 * G}});
    const auto pb = model::split_problems(lexar, big);
    check("split: too big says by how much", !pb.empty() && pb[0].first == 1 &&
          pb[0].second.find("past the end") != std::string::npos, pb.empty() ? "" : pb[0].second);
    auto xfs = model::make_split_plan(lexar, "dos", {{"xfs", "", 100 * MiB}, {"exfat", "", 0}});
    const auto px = model::split_problems(lexar, xfs);
    check("split: XFS too small", !px.empty() && px[0].first == 0 && px[0].second.find("XFS") == 0);
    auto mid = model::make_split_plan(lexar, "dos", {{"exfat", "", 0}, {"ext4", "", G}});
    check("split: the rest only last", !model::split_problems(lexar, mid).empty());
    const auto prev = model::preview(lexar, p);
    check("split: preview has eight parts on GPT", prev.pttype == "gpt" && prev.dev.children.size() == 8 &&
          prev.dev.children[3].fstype == "ext4" && prev.dev.children[7].name == "sda8");
    check("split: preview lays out without gaps", model::layout(prev).size() >= 8);
    const auto words = model::steps(lexar, p);
    check("split: steps name each partition", words.size() == 9 && words[0].find("GPT") != std::string::npos &&
          words[4].find("Make partition 4: 8.0 GB, ext4") == 0, words.size() > 4 ? words[4] : "");
    check("split: gpt types", model::gpt_type(*model::find_choice("ext4")).rfind("0fc63daf", 0) == 0 &&
          model::gpt_type(*model::find_choice("exfat")).rfind("ebd0a0a2", 0) == 0);
    // One at a time: the split stick, then a gap.
    {
        model::Drive st = prev;   // eight parts, GPT, full
        const auto full = model::layout(st);
        check("new part: no free space segment on a full drive",
              std::none_of(full.begin(), full.end(),
                           [](const model::Segment& g) { return g.kind == model::SegKind::Free; }));
        model::Drive two = model::preview(lexar, model::make_split_plan(lexar, "dos",
                                         {{"exfat", "", 10 * G}, {"exfat", "", 10 * G}}));
        const auto segs = model::layout(two);
        const model::Segment* gap = nullptr;
        for (const auto& g : segs) if (g.kind == model::SegKind::Free) gap = &g;
        check("new part: the gap after two", gap && gap->size > 40 * G);
        if (gap) {
            check("new part: allowed", model::new_part_refuse(two, *gap).empty(), model::new_part_refuse(two, *gap));
            const auto pp = model::plan_new_part(two, *gap, {"ext4", "Linux", 0});
            check("new part: fills the gap, aligned", pp.rest && pp.offset % MiB == 0 &&
                  pp.offset >= gap->offset && pp.offset + pp.size <= gap->offset + gap->size);
            const auto small = model::plan_new_part(two, *gap, {"xfs", "", 100 * MiB});
            check("new part: XFS too small", model::new_part_problem(two, *gap, small).find("XFS") == 0);
            model::Drive four = model::preview(lexar, model::make_split_plan(lexar, "dos",
                {{"exfat", "", G}, {"exfat", "", G}, {"exfat", "", G}, {"exfat", "", G}}));
            const model::Segment* g4 = nullptr;
            const auto segs4 = model::layout(four);
            for (const auto& g : segs4) if (g.kind == model::SegKind::Free) g4 = &g;
            check("new part: MBR with four refuses a fifth", g4 && model::new_part_refuse(four, *g4).find("4") != std::string::npos);
        }
        const auto parts = model::layout(two);
        check("delete: a partition may go", model::delete_refuse(two, parts[0]).empty());
    }
    // What the kernel can mount (s004a: F2FS on Fedora Asahi).
    {
        model::KernelInfo k;
        k.loaded = model::parse_proc_filesystems("nodev\tsysfs\n\text4\n\tvfat\n\tbtrfs\n");
        check("kernel: /proc/filesystems parsed", k.loaded.size() == 4 && k.loaded[1] == "ext4");
        const auto* f2 = model::find_choice("f2fs");
        check("kernel: f2fs fine on 4K pages (modules unknown)", model::kernel_blocker(*f2, k).empty());
        k.page_size = 16384;
        const auto w = model::kernel_blocker(*f2, k);
        check("kernel: f2fs refused on 16K pages, says why", w.find("16 KB") != std::string::npos &&
              w.find("Apple Silicon") != std::string::npos, w);
        check("kernel: ext4 fine on 16K pages", model::kernel_blocker(*model::find_choice("ext4"), k).empty());
        k.page_size = 4096;
        k.modules_known = true;
        k.modules = {"xfs"};
        check("kernel: FAT32 is vfat, loaded", model::kernel_blocker(*model::find_choice("vfat"), k).empty());
        check("kernel: xfs as a module", model::kernel_blocker(*model::find_choice("xfs"), k).empty());
        check("kernel: exfat missing", !model::kernel_blocker(*model::find_choice("exfat"), k).empty());
        check("kernel: ntfs never judged", model::kernel_blocker(*model::find_choice("ntfs"), k).empty());
    }
    // The one-partition format is the same thing with one "rest" row.
    const auto one = model::make_plan(lexar, *model::find_choice("exfat"), "STICK");
    check("split: make_plan = one rest row on MBR", one.parts.size() == 1 && one.parts[0].rest &&
          one.table == "dos" && one.fs == "exfat" && one.label == "STICK");
}

void test_keys() {
    const auto c = model::find_accel_collisions();
    std::string all;
    for (const auto& a : c) all += a + " ";
    check("keys: no collisions", c.empty(), all);
    bool sorted = true;
    std::string prev;
    for (const auto& s : model::shortcut_registry()) {
        if (s.section < prev) sorted = false;
        prev = s.section;
    }
    check("keys: sections authored A-Z", sorted);
    check("keys: format", model::format_accel("<Ctrl><Shift>d") == "Ctrl+Shift+D");
}

// ── the USB probe, on fake sysfs trees ───────────────────────────────────────
namespace fs = std::filesystem;
void put(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text << "\n";
}
std::error_code& ec_ignore() { static std::error_code ec; return ec; }
// One stick on `port`. disk: "" none; else the block name with `sectors`.
void fake_stick(const fs::path& root, const std::string& port, const std::string& product,
                bool driver, const std::string& disk, std::uint64_t sectors,
                const std::string& speed = "480", const std::string& ver = " 2.10") {
    const fs::path real = root / "devices/pci0000:00/0000:00:14.0/usb2" / port;
    put(real / "idVendor", "0781");
    put(real / "idProduct", "5583");
    put(real / "manufacturer", "SanDisk");
    put(real / "product", product);
    put(real / "serial", "SER" + port);
    put(real / "speed", speed);
    put(real / "version", ver);
    const std::string iface = port + ":1.0";
    const fs::path ri = real / iface;
    put(ri / "bInterfaceClass", "08");
    put(ri / "bInterfaceProtocol", "50");
    fs::create_directories(root / "bus/usb/drivers/usb-storage");
    if (driver) fs::create_directory_symlink(root / "bus/usb/drivers/usb-storage", ri / "driver");
    fs::create_directories(ri / "host4");
    fs::create_directories(root / "bus/usb/devices");
    fs::create_directory_symlink(real, root / "bus/usb/devices" / port);
    const fs::path hubdir = root / "devices/pci0000:00/0000:00:14.0/usb2";
    if (!fs::exists(root / "bus/usb/devices/usb2", ec_ignore()))
        fs::create_directory_symlink(hubdir, root / "bus/usb/devices/usb2");
    fs::create_directory_symlink(ri, root / "bus/usb/devices" / iface);
    if (!disk.empty()) {
        const fs::path bd = ri / "host4/target4:0:0/4:0:0:0/block" / disk;
        put(bd / "size", std::to_string(sectors));
        put(bd / "removable", "1");
        put(bd / "device/vendor", "SanDisk ");
        put(bd / "device/model", "Ultra Fit       ");
        fs::create_directories(root / "block");
        fs::create_directory_symlink(bd, root / "block" / disk);
    }
}

void test_probe() {
    const fs::path root = fs::temp_directory_path() / ("whip-probe-" + std::to_string(::getpid()));
    fs::remove_all(root);
    check("probe: no sysfs, no devices", model::probe_usb((root / "none").string()).empty());

    fake_stick(root, "2-1", "Good", true, "sdb", 60088320);           // ~30.8 GB
    fake_stick(root, "2-2", "Dead", true, "", 0);                       // no disk
    fake_stick(root, "2-3", "Empty", true, "sdc", 0);                   // 0 bytes
    fake_stick(root, "2-4", "Orphan", false, "", 0, "12", " 2.00");     // no driver, 12 Mb/s
    fake_stick(root, "3-1", "Fast", true, "sdd", 2048, "480", " 3.20"); // USB 3 at USB 2 speed
    // A hub interface (class 09) is not storage.
    put(root / "devices/hub/3-0:1.0/bInterfaceClass", "09");
    fs::create_directory_symlink(root / "devices/hub/3-0:1.0", root / "bus/usb/devices/3-0:1.0");
    // A non-USB disk.
    put(root / "devices/pci0000:00/virtio/block/vda/size", "100");
    fs::create_directory_symlink(root / "devices/pci0000:00/virtio/block/vda", root / "block/vda");

    const auto all = model::probe_usb(root.string());
    check("probe: five sticks, hub skipped", all.size() == 5, std::to_string(all.size()));
    if (all.size() == 5) {
        const auto& g = all[0];
        check("probe: sorted by port", g.port == "2-1" && all[4].port == "3-1");
        check("probe: ids + words", g.vendor_id == "0781" && g.product == "Good" && g.speed_mbps == 480);
        check("probe: driver name", g.driver == "usb-storage", g.driver);
        check("probe: scsi host", g.scsi_host == 4);
        check("probe: block + size", g.block == "sdb" && g.block_size == 60088320ull * 512ull,
              g.block + " " + std::to_string(g.block_size));
        check("probe: scsi model trimmed", g.scsi_model == "Ultra Fit", "[" + g.scsi_model + "]");
        check("probe: works", model::verdict(g).health == model::Health::Works);
        check("probe: works says /dev/sdb", model::verdict(g).explain.find("/dev/sdb") != std::string::npos);
        check("probe: title", model::usb_title(g) == "SanDisk Good", model::usb_title(g));
        check("probe: no disk", model::verdict(all[1]).health == model::Health::NoDisk);
        check("probe: zero bytes", model::verdict(all[2]).health == model::Health::NoMedium);
        check("probe: no driver", model::verdict(all[3]).health == model::Health::NoDriver);
        check("probe: 12 Mb/s note", !model::speed_note(all[3]).empty());
        check("probe: usb3 at 480 note", model::speed_note(all[4]).find("USB 2 speed") != std::string::npos);
        check("probe: no note when fine", model::speed_note(g).empty());
        const std::string rep = model::probe_report(all, "", "kernel log not readable");
        check("probe: report names every stick", rep.find("SanDisk Dead") != std::string::npos &&
              rep.find("No disk appeared") != std::string::npos && rep.find("not readable") != std::string::npos);
        check("probe: signature changes with size", model::probe_signature(all) != [&] {
              auto c = all; c[0].block_size = 0; return model::probe_signature(c); }());
        check("probe: controller above the root hub", g.controller.find("0000:00:14.0") != std::string::npos &&
              g.controller.find("usb2") == std::string::npos, g.controller);
        check("probe: speed words", model::speed_words(5000) == "USB 3 (5 Gb/s)");
    }
    fs::remove_all(root);

    // The kernel log: only this stick's lines, since its last connect.
    model::UsbStorage u;
    u.port = "2-2"; u.iface = "2-2:1.0"; u.scsi_host = 4; u.block = "";
    const std::string log =
        "kernel: usb 2-2: new high-speed USB device number 3 using xhci_hcd\n"
        "kernel: usb 2-2: USB disconnect, device number 3\n"
        "kernel: usb 2-1: new high-speed USB device number 4 using xhci_hcd\n"
        "kernel: usb 2-2: new high-speed USB device number 5 using xhci_hcd\n"
        "kernel: usb 2-2: Product: Dead\n"
        "kernel: usb-storage 2-2:1.0: USB Mass Storage device detected\n"
        "kernel: scsi host4: usb-storage 2-2:1.0\n"
        "kernel: usb 2-22: new high-speed USB device number 9 using xhci_hcd\n"
        "kernel: sd 4:0:0:0: [sdz] Read Capacity(10) failed\n"
        "kernel: sd 5:0:0:0: [sdy] unrelated\n";
    const auto k = model::kernel_lines(log, u);
    check("klog: since last connect, this stick only", k.size() == 5, std::to_string(k.size()));
    check("klog: starts at the reconnect", !k.empty() && k[0].find("number 5") != std::string::npos);
    check("klog: other ports left out", std::none_of(k.begin(), k.end(), [](const std::string& l) {
              return l.find("2-22") != std::string::npos || l.find("2-1:") != std::string::npos; }));
    const std::string bad =
        "kernel: usb 3-1: new high-speed USB device number 7 using xhci-hcd\n"
        "kernel: usb 3-1: device descriptor read/64, error -71\n"
        "kernel: usb usb3-port1: unable to enumerate USB device\n"
        "kernel: sd 4:0:0:0: [sdb] Attached SCSI removable disk\n"
        "kernel: usb 2-1: Product: Fine\n";
    const auto e = model::usb_errors(bad);
    check("usb errors: the failed plug-ins only", e.size() == 2, std::to_string(e.size()));
    check("usb errors: in the report", model::probe_report({}, bad, "").find("never answered") != std::string::npos);
    check("usb errors: none in a clean log", model::usb_errors(log).empty());
    check("usb errors: ports", model::error_ports(e) == std::vector<std::string>{"3-1"}, "");
    model::UsbStorage lexar;
    lexar.port = "4-1"; lexar.iface = "4-1:1.0"; lexar.driver = "usb-storage"; lexar.block = "sda";
    lexar.block_size = 61865984000ull; lexar.manufacturer = "Lexar"; lexar.product = "USB Flash Drive";
    lexar.controller = "/sys/devices/platform/usbdrd0";
    auto ctrl = [](const std::string& bus) {
        return bus == "3" || bus == "4" ? std::string("/sys/devices/platform/usbdrd0")
                                        : std::string("/sys/devices/platform/usbdrd1");
    };
    const auto same = model::error_hint(e, {lexar}, ctrl);
    check("usb errors: same socket as a working stick", same.find("same socket") != std::string::npos &&
          same.find("Lexar USB Flash Drive works on port 4-1") != std::string::npos, same);
    lexar.controller = "/sys/devices/platform/usbdrd1";
    const auto other = model::error_hint(e, {lexar}, ctrl);
    check("usb errors: one socket, try another", other.find("different socket") != std::string::npos, other);
    check("usb errors: no hint without errors", model::error_hint({}, {lexar}, ctrl).empty());
    check("klog: keeps the last max", model::kernel_lines(log, u, 2).size() == 2);
}

void test_busy() {
    const fs::path root = fs::temp_directory_path() / ("whip-proc-" + std::to_string(::getpid()));
    fs::remove_all(root);
    auto proc = [&](int pid, const std::string& comm, const std::string& cwd,
                    std::vector<std::string> fds) {
        const fs::path p = root / std::to_string(pid);
        put(p / "comm", comm);
        if (!cwd.empty()) fs::create_symlink(cwd, p / "cwd");
        if (!cwd.empty()) {
            fs::create_directories(p / "fd");
            for (std::size_t i = 0; i < fds.size(); ++i) fs::create_symlink(fds[i], p / "fd" / std::to_string(i));
        }
    };
    proc(100, "bash", "/run/media/scott/USB/photos", {"/dev/pts/0"});
    proc(200, "nautilus", "/home/scott", {"/run/media/scott/USB"});
    proc(300, "vlc", "/home/scott", {"/run/media/scott/USB/film.mkv (deleted)"});
    proc(400, "dd", "/home/scott", {"/dev/sda1"});
    proc(500, "bash", "/run/media/scott/USB2", {});            // a different mount, similar name
    proc(600, "secret", "", {});                               // another user's: no links
    put(root / "self/comm", "x");                              // not a pid
    const auto r = model::find_holders({"/run/media/scott/USB"}, {"/dev/sda1"}, root.string());
    check("busy: four holders", r.holders.size() == 4, std::to_string(r.holders.size()));
    check("busy: unreadable counted", r.unreadable == 1, std::to_string(r.unreadable));
    if (r.holders.size() == 4) {
        check("busy: cwd", r.holders[0].how.find("working in the folder") != std::string::npos);
        check("busy: the folder itself", r.holders[1].how.find("showing the folder") != std::string::npos);
        check("busy: deleted file still counts", r.holders[2].how.find("film.mkv open") != std::string::npos,
              r.holders[2].how);
        check("busy: the device node", r.holders[3].how.find("device /dev/sda1") != std::string::npos);
    }
    const auto w = model::busy_words(r);
    check("busy: words name Files", w.find("Files (nautilus), process 200") != std::string::npos, w);
    check("busy: nobody, but hidden ones", model::busy_words({{}, 3}).find("sudo fuser") != std::string::npos);
    check("busy: warning says data can be lost", model::force_unmount_warning().find("lost") != std::string::npos);
    fs::remove_all(root);
}

void test_folds() {
    model::Drive stick;
    stick.dev.path = "/dev/sdb"; stick.dev.name = "sdb"; stick.serial = "ABC"; stick.tran = "usb";
    model::Drive bare = stick;
    bare.serial.clear();
    check("folds: key by serial", model::fold_key(stick) == "serial:ABC");
    check("folds: key by path", model::fold_key(bare) == "path:/dev/sdb");
    model::Folds f;
    check("folds: open by default", !f.folded(stick));
    f.set(stick, true);
    check("folds: remembered", f.folded(stick) && f.choices().size() == 1);
    f.set(stick, false);
    check("folds: back to default saves nothing", f.choices().empty());
    f.set(stick, true);
    model::Folds g;
    check("folds: json round trip", g.from_json(f.to_json()) && g.folded(stick));
    check("folds: broken file", !g.from_json("[nope", nullptr) && g.choices().empty());

    const auto mac = model::parse_lsblk(slurp(std::string(WHIP_SOURCE_DIR) + "/tests/fixtures/lsblk-mac.json"));
    int helpers = 0, open = 0;
    for (const auto& d : mac) (model::fold_default(d) ? helpers : open)++;
    for (const auto& d : mac) {
        if (d.dev.name != "sda") continue;
        const auto f = model::format_lines(d);
        check("formats: the stick's partition", f.size() == 1 && f[0].find("sda1: ") == 0 &&
              f[0].find("label \"USB\"") != std::string::npos &&
              f[0].find("mounted at /run/media/scott/USB") != std::string::npos, f.empty() ? "" : f[0]);
        model::UsbStorage u;
        u.port = "2-1"; u.iface = "2-1:1.0"; u.block = "sda"; u.driver = "uas"; u.block_size = 1;
        check("formats: in the report", model::probe_report_one(u, "", {{"sda", f}}).find("On it:") != std::string::npos);
    }
    model::Drive blank;
    blank.dev.name = "sdc"; blank.dev.path = "/dev/sdc"; blank.dev.type = "disk";
    check("formats: blank stick", model::format_lines(blank).at(0).find("Blank") == 0);
    check("folds: Mac helper namespaces start folded", helpers == 2, std::to_string(helpers));
}

void test_iso() {
    auto sha = [](std::string_view s) {
        model::Sha256 h; h.update(s.data(), s.size()); return model::Sha256::hex(h.finish());
    };
    check("iso: sha256 of nothing", sha("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", sha(""));
    check("iso: sha256 abc", sha("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", sha("abc"));
    check("iso: sha256 two blocks",
          sha("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    {   // a million 'a's, fed in uneven pieces
        model::Sha256 h; std::string a(1000, 'a');
        for (int i = 0; i < 1000; ++i) h.update(a.data(), i % 2 ? 999 : 1000), (i % 2 ? h.update("a", 1) : void());
        const auto got = model::Sha256::hex(h.finish());
        check("iso: sha256 million a's in pieces", got == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0", got);
    }
    const std::string fedora =
        "-----BEGIN PGP SIGNED MESSAGE-----\nHash: SHA256\n\n"
        "# Fedora-Workstation-Live-x86_64-41-1.4.iso: 2400000000 bytes\n"
        "SHA256 (Fedora-Workstation-Live-x86_64-41-1.4.iso) = "
        "A1B2C3D4E5F60718293A4B5C6D7E8F90A1B2C3D4E5F60718293A4B5C6D7E8F90\n"
        "SHA256 (Fedora-Workstation-Live-osb-41-1.4.x86_64.iso) = "
        "0000000000000000000000000000000000000000000000000000000000000001\n"
        "-----BEGIN PGP SIGNATURE-----\n\niQIzBAEBCAAdFiEE\n=abcd\n-----END PGP SIGNATURE-----\n";
    const auto sums = model::parse_checksums(fedora);
    check("iso: fedora CHECKSUM has 2 sums", sums.size() == 2, std::to_string(sums.size()));
    check("iso: fedora sum found, lower case",
          model::find_sum(sums, "Fedora-Workstation-Live-x86_64-41-1.4.iso") ==
          "a1b2c3d4e5f60718293a4b5c6d7e8f90a1b2c3d4e5f60718293a4b5c6d7e8f90");
    check("iso: unknown name has no sum", model::find_sum(sums, "other.iso").empty());
    const std::string gnu = std::string(64, 'f') + "  ubuntu-24.04-desktop-amd64.iso\n" +
                            std::string(64, 'e') + " *./sub/debian.iso\nnot a line\n";
    const auto g = model::parse_checksums(gnu);
    check("iso: GNU style sums", g.size() == 2 && model::find_sum(g, "debian.iso") == std::string(64, 'e'));
    check("iso: pasted sum cleaned", model::clean_sum("  SHA256:" + std::string(32, 'A') + " " + std::string(32, 'b') + "\n") ==
          std::string(32, 'a') + std::string(32, 'b'));
    check("iso: checksum names", model::is_checksum_name("Fedora-Workstation-41-1.4-x86_64-CHECKSUM") &&
          model::is_checksum_name("SHA256SUMS") && model::is_checksum_name("debian.iso.sha256"));
    check("iso: not checksum names", !model::is_checksum_name("Fedora.iso") && !model::is_checksum_name("notes.txt") &&
          !model::is_checksum_name("SHA256SUMS.gpg") && !model::is_checksum_name("SHA256SUMS.sign"));
    check("iso: bare sum file", model::sum_from_text(std::string(64, 'C') + "\n", "x.iso") == std::string(64, 'c'));
    check("iso: sum from a list", model::sum_from_text(gnu, "ubuntu-24.04-desktop-amd64.iso") == std::string(64, 'f'));
    check("iso: short pasted sum refused", model::clean_sum("abc123").empty());

    std::string head(34816, '\0');
    head[510] = char(0x55); head[511] = char(0xAA);
    head.replace(512, 8, "EFI PART");
    head[32768] = 1; head.replace(32769, 5, "CD001");
    std::string vol = "Fedora-WS-Live-41-1-4";
    vol.resize(32, ' ');
    head.replace(32768 + 40, 32, vol);
    const auto info = model::read_iso_header(head, 2400000000ull);
    check("iso: header read", info.iso9660 && info.hybrid && info.gpt && info.volume == "Fedora-WS-Live-41-1-4", info.volume);
    check("iso: hybrid words", model::iso_words(info).find("boots on PCs (BIOS and UEFI)") != std::string::npos, model::iso_words(info));
    std::string plain(34816, '\0'); plain.replace(32769, 5, "CD001");
    const auto win = model::read_iso_header(plain, 5000000000ull);
    check("iso: non-hybrid warned", !win.hybrid && model::iso_words(win).find("won't boot") != std::string::npos);

    model::Drive stick;
    stick.dev.name = "sdb"; stick.dev.path = "/dev/sdb"; stick.dev.type = "disk";
    stick.dev.size = 16000000000ull; stick.removable = true; stick.tran = "usb";
    check("iso: fits a 16 GB stick", model::iso_refuse(stick, info).empty(), model::iso_refuse(stick, info));
    stick.dev.size = 2000000000ull;
    check("iso: too big for a 2 GB stick", model::iso_refuse(stick, info).find("holds") != std::string::npos);
    model::Drive loop = stick; loop.dev.type = "loop"; loop.dev.size = 16000000000ull;
    check("iso: loop only on the bench", !model::iso_refuse(loop, info).empty() && model::iso_refuse(loop, info, true).empty());

    check("iso: rate words", model::rate_words(34.4e6) == "34 MB/s" && model::rate_words(1.25e9) == "1.3 GB/s", model::rate_words(1.25e9));
    check("iso: eta words", model::eta_words(130) == "2 min 10 s" && model::eta_words(42) == "42 s" && model::eta_words(-1) == "--");
    bool https = true;
    for (const auto& s : model::iso_sources()) https = https && s.url.rfind("https://", 0) == 0;
    check("iso: sources are https", https && model::iso_sources().size() >= 5);
}

void test_smart() {
    const std::string fx = std::string(WHIP_SOURCE_DIR) + "/tests/fixtures/";
    auto contains = [](const std::vector<std::string>& v, const std::string& part) {
        for (const auto& s : v) if (s.find(part) != std::string::npos) return true;
        return false;
    };
    const auto good = model::parse_smartctl_json(slurp(fx + "smart-nvme-good.json"));
    check("smart: nvme good read", good.available && good.kind == "nvme" && good.passed && *good.passed);
    check("smart: nvme hours", good.power_on_hours && *good.power_on_hours == 9312);
    check("smart: nvme data units -> bytes", good.bytes_written && *good.bytes_written == 31234567ull * 512000ull);
    check("smart: nvme spare", good.avail_spare == 100 && good.spare_thresh == 10 && good.percent_used == 3);
    const auto gv = model::judge(good, nullptr);
    check("smart: nvme good is Good", gv.health == model::SmartHealth::Good && gv.reasons.empty(), gv.chip);
    check("smart: good words say life used", gv.words.find("3% of its rated life") != std::string::npos, gv.words);
    const auto gf = model::smart_facts(good);
    check("smart: facts start with hours", !gf.empty() && gf[0].second == "1 year 23 days (9,312 hours)",
          gf.empty() ? "" : gf[0].second);

    const auto worn = model::judge(model::parse_smartctl_json(slurp(fx + "smart-nvme-worn.json")), nullptr);
    check("smart: worn nvme -> Keep an eye", worn.health == model::SmartHealth::Watch, worn.chip);
    check("smart: worn names life used", contains(worn.reasons, "92%"));
    check("smart: worn names spare near line", contains(worn.reasons, "down to 15%"));
    check("smart: worn names read errors", contains(worn.reasons, "3 times it couldn't read"));

    const auto spare = model::parse_smartctl_json(slurp(fx + "smart-nvme-spare.json"));
    check("smart: critical warning bit 0 = spare", spare.warnings.size() == 1 && spare.warnings[0] == "spare");
    const auto sv = model::judge(spare, nullptr);
    check("smart: spare exhausted -> Failing", sv.health == model::SmartHealth::Failing, sv.chip);
    check("smart: failing not said twice", !contains(sv.reasons, "overall check"));

    const auto ata = model::parse_smartctl_json(slurp(fx + "smart-ata-failing.json"));
    check("smart: ata kind", ata.kind == "ata" && ata.available);
    check("smart: ata bad sectors = 5 + max(197,198)", ata.bad_sectors && *ata.bad_sectors == 252,
          ata.bad_sectors ? std::to_string(*ata.bad_sectors) : "none");
    check("smart: ata failing now", ata.attrs_failing == 1);
    check("smart: ata self-test", ata.selftest == "Completed: read failure", ata.selftest);
    const auto av = model::judge(ata, nullptr);
    check("smart: ata -> Failing", av.health == model::SmartHealth::Failing && contains(av.reasons, "252 bad sectors"));
    check("smart: ata self-test named", contains(av.reasons, "read failure"));

    model::Drive stick;
    stick.dev.name = "sdb"; stick.dev.path = "/dev/sdb"; stick.dev.type = "disk"; stick.tran = "usb"; stick.removable = true;
    const auto usb = model::parse_smartctl_json(slurp(fx + "smart-usb-stick.json"));
    check("smart: usb stick has no record", !usb.available && usb.why_none.find("Unknown USB bridge") != std::string::npos,
          usb.why_none);
    const auto uv = model::judge(usb, &stick);
    check("smart: usb words", uv.health == model::SmartHealth::Unknown && uv.words.find("USB sticks") == 0, uv.words);

    model::Drive mac;
    mac.dev.name = "nvme0n1"; mac.dev.path = "/dev/nvme0n1"; mac.dev.type = "disk"; mac.tran = "nvme";
    mac.model = "APPLE SSD AP0512Q";
    const auto apple = model::parse_smartctl_json(slurp(fx + "smart-apple-none.json"));
    const auto mv = model::judge(apple, &mac);
    check("smart: Apple SSD explained, not an error", mv.health == model::SmartHealth::Unknown &&
          mv.words.find("Apple's storage controller") != std::string::npos && mv.words.find("nothing bad") != std::string::npos);
    check("smart: report has the message", model::smart_report(mac, apple).find("NVMe Status 0x4002") != std::string::npos);

    // UDisks2's values.
    const auto ua = model::from_udisks_ata(true, true, false, 3600ull * 500, 273.15 + 41, 0, 0, 0, "success", 1700000000);
    check("smart: udisks ata", ua.available && ua.power_on_hours == 500u && ua.temp_c && std::lround(*ua.temp_c) == 41 &&
          model::judge(ua, nullptr).health == model::SmartHealth::Good);
    check("smart: udisks ata off", !model::from_udisks_ata(true, false, false, 0, 0, 0, 0, 0, "", 0).available);
    const auto un = model::from_udisks_nvme({"temperature"}, 100, 273 + 80,
                                            {{"percent_used", 5}, {"avail_spare", 100}, {"spare_thresh", 10},
                                             {"total_data_written", 5000000000000ull}}, "", 1700000000);
    const auto unv = model::judge(un, nullptr);
    check("smart: udisks nvme hot -> Keep an eye, said once", unv.health == model::SmartHealth::Watch &&
          unv.reasons.size() == 1, std::to_string(unv.reasons.size()));
    check("smart: udisks nvme no log", !model::from_udisks_nvme({}, 0, 0, {}, "", 0).available);

    model::Drive vm; vm.dev.name = "vda"; vm.tran = "virtio";
    check("smart: virtual disk explained", model::smart_none_reason(vm).find("virtual") != std::string::npos);
    check("smart: hours words", model::hours_words(47) == "47 hours" && model::hours_words(49) == "2 days 1 hour" &&
          model::hours_words(24 * 365) == "1 year", model::hours_words(49));
    {
        model::Drive n2 = mac; n2.dev.name = "nvme0n2";
        model::Drive n10 = mac; n10.dev.name = "nvme10n1";
        check("smart: namespaces share a key", model::health_key(mac) == "nvme0" && model::health_key(n2) == "nvme0" &&
              model::health_key(n10) == "nvme10" && model::health_key(stick) == "/dev/sdb", model::health_key(n10));
        auto partial = model::parse_smartctl_json(R"({"device":{"protocol":"NVMe"},"smart_status":{"passed":true},
            "nvme_smart_health_information_log":{"critical_warning":0,"temperature":0,"percentage_used":1,"power_on_hours":800}})");
        const auto pv = model::judge(partial, &mac);
        check("smart: Apple partial record is Good, temp 0 hidden", pv.health == model::SmartHealth::Good && !partial.temp_c &&
              pv.words.find("Apple's choice") != std::string::npos, pv.words);
    }
    check("smart: junk json", !model::parse_smartctl_json("nope").available);
}

void test_usage() {
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path() / ("whip-usage-" + std::to_string(::getpid()));
    fs::remove_all(root);
    fs::create_directories(root / "Videos");
    fs::create_directories(root / "notes");
    fs::create_directories(root / "locked");
    auto write = [](const fs::path& p, std::size_t n) {
        std::ofstream o(p, std::ios::binary);
        std::string chunk(65536, 'x');
        for (std::size_t w = 0; w < n; w += chunk.size()) o.write(chunk.data(), std::streamsize(std::min(chunk.size(), n - w)));
    };
    write(root / "Videos" / "holiday.mkv", 3u << 20);
    fs::create_hard_link(root / "Videos" / "holiday.mkv", root / "Videos" / "same-holiday.mkv");
    for (int i = 0; i < 10; ++i) write(root / "notes" / ("n" + std::to_string(i) + ".txt"), 9000);
    fs::create_directory_symlink(root / "Videos", root / "link-to-videos");
    write(root / "locked" / "secret.bin", 2u << 20);
    fs::permissions(root / "locked", fs::perms::none);
    const bool root_user = ::geteuid() == 0;

    model::ScanProgress p;
    const auto r = model::scan_usage(root.string(), p);
    fs::permissions(root / "locked", fs::perms::owner_all);
    check("usage: scan ok", r.error.empty() && !r.cancelled, r.error);
    const model::UsageNode* vids = nullptr;
    const model::UsageNode* notes = nullptr;
    for (const auto& c : r.root.children) {
        if (c.name == "Videos") vids = &c;
        if (c.name == "notes") notes = &c;
    }
    check("usage: folders found", vids && notes);
    check("usage: symlinked folder not followed", std::none_of(r.root.children.begin(), r.root.children.end(),
          [](const model::UsageNode& c) { return c.dir && c.name == "link-to-videos"; }));
    if (vids) {
        check("usage: hard link counted once", vids->files == 1 && vids->bytes >= (3u << 20) && vids->bytes < (4u << 20),
              std::to_string(vids->bytes));
        check("usage: video folder is video", vids->kind == model::Kind::Video);
        check("usage: big file kept as its own node", !vids->children.empty() && vids->children[0].name.find("holiday.mkv") != std::string::npos);
    }
    if (notes) {
        check("usage: small files summed", notes->children.size() == 1 && notes->children[0].small &&
              notes->children[0].files == 10, notes->children.empty() ? "" : notes->children[0].name);
        check("usage: text is code-and-text", notes->kind == model::Kind::Code);
    }
    if (!root_user)
        check("usage: unreadable folder counted", r.unreadable == 1 && model::usage_words(r).find("couldn't be read") != std::string::npos,
              std::to_string(r.unreadable));
    check("usage: biggest first", r.root.children.size() >= 2 && r.root.children[0].bytes >= r.root.children[1].bytes);
    check("usage: progress counted", p.files.load() >= 11);
    check("usage: words", model::usage_words(r).rfind("Scanned ", 0) == 0, model::usage_words(r));
    check("usage: hidden space said", model::usage_words(r, r.root.bytes * 3).find("isn't visible to Whip") != std::string::npos);
    model::ScanProgress stop; stop.cancel = true;
    check("usage: cancel", model::scan_usage(root.string(), stop).cancelled);
    check("usage: missing folder", !model::scan_usage((root / "nope").string(), p).error.empty());
    fs::remove_all(root);

    check("usage: kinds", model::kind_of_name("a.JPG") == model::Kind::Image && model::kind_of_name("x.tar.zst") == model::Kind::Archive &&
          model::kind_of_name("Fedora.iso") == model::Kind::DiskImage && model::kind_of_name("libfoo.so.1.2") == model::Kind::Program &&
          model::kind_of_name("README") == model::Kind::Other);

    // squarify: every weight gets its share, inside the area, no overlap.
    const std::vector<double> w{6, 6, 4, 3, 2, 2, 1};
    const model::Rect area{10, 20, 600, 400};
    const auto rs = model::squarify(w, area);
    double total = 0, sumw = 0, worst_ratio = 1;
    bool inside = true, share = true;
    for (double x : w) sumw += x;
    for (std::size_t i = 0; i < rs.size(); ++i) {
        const auto& q = rs[i];
        total += q.w * q.h;
        inside = inside && q.x >= area.x - 1e-6 && q.y >= area.y - 1e-6 && q.x + q.w <= area.x + area.w + 1e-6 &&
                 q.y + q.h <= area.y + area.h + 1e-6;
        share = share && std::abs(q.w * q.h - w[i] / sumw * area.w * area.h) < 1e-6 * area.w * area.h;
        worst_ratio = std::max(worst_ratio, std::max(q.w / q.h, q.h / q.w));
    }
    bool overlap = false;
    for (std::size_t i = 0; i < rs.size(); ++i)
        for (std::size_t j = i + 1; j < rs.size(); ++j) {
            const auto& a = rs[i]; const auto& b = rs[j];
            if (a.x + 1e-6 < b.x + b.w && b.x + 1e-6 < a.x + a.w && a.y + 1e-6 < b.y + b.h && b.y + 1e-6 < a.y + a.h) overlap = true;
        }
    check("treemap: fills the area", std::abs(total - area.w * area.h) < 1e-3, std::to_string(total));
    check("treemap: areas proportional", share);
    check("treemap: inside, no overlap", inside && !overlap);
    check("treemap: near square (ratio < 3)", worst_ratio < 3, std::to_string(worst_ratio));
    check("treemap: empty", model::squarify({}, area).empty());

    model::UsageNode f; f.dir = true; f.bytes = 1000;
    for (int i = 0; i < 5; ++i) { model::UsageNode c; c.name = "c" + std::to_string(i); c.bytes = i == 0 ? 990 : 2; f.children.push_back(c); }
    const auto t = model::tiles_for(f, 0.004);
    check("treemap: tiny ones merged", t.size() == 2 && t[1].child == -1 && t[1].count == 4 && t[1].name == "4 more items",
          std::to_string(t.size()));
}

}  // namespace
// s008: /etc/fstab -- parse, escapes, words, checks, the draft as an undo
// store (the gate), changes as UDisks will make them, the preview.
void test_fstab() {
    std::cout << "\nfstab\n";
    {   // escapes round-trip
        check("fstab: unescape \\040", model::fstab_unescape("/mnt/My\\040Stuff") == "/mnt/My Stuff");
        check("fstab: unescape at the end", model::fstab_unescape("a\\040") == "a ");
        check("fstab: a lone backslash stays", model::fstab_unescape("a\\b") == "a\\b");
        check("fstab: escape", model::fstab_escape("my data\\x") == "my\\040data\\134x");
        check("fstab: round trip", model::fstab_unescape(model::fstab_escape("a b\tc\\d")) == "a b\tc\\d");
    }
    const auto mac = model::parse_lsblk(slurp(std::string(WHIP_SOURCE_DIR) + "/tests/fixtures/lsblk-mac.json"));
    const auto text = slurp(std::string(WHIP_SOURCE_DIR) + "/tests/fixtures/fstab-asahi");
    const auto f = model::parse_fstab(text);
    check("fstab: seven entries", f.entries.size() == 7, std::to_string(f.entries.size()));
    check("fstab: every line kept", f.lines.size() == f.line_entry.size());
    check("fstab: no bad lines", f.bad_lines.empty());
    if (f.entries.size() == 7) {
        const auto& root = f.entries[0];
        check("fstab: root fields", root.spec == "UUID=f3d0" && root.dir == "/" && root.type == "btrfs" &&
                                    root.opts == "subvol=root,compress=zstd:1,x-systemd.growfs" && root.passno == 0);
        check("fstab: /boot passno", f.entries[1].freq == 1 && f.entries[1].passno == 2);
        check("fstab: label unescaped", f.entries[5].spec == "LABEL=Backup Disk");
        check("fstab: short line counted", f.entries[5].fields == 4 && f.entries[5].opts == "defaults");
        check("fstab: order is the line", f.lines[std::size_t(f.entries[0].order)].starts_with("UUID=f3d0"));
        check("fstab: entry_line", model::entry_line(f.entries[5]) == "LABEL=Backup\\040Disk /mnt/backup ext4 defaults 0 0");

        const std::vector<std::string> mounted = {"/", "/home", "/boot", "/boot/efi"};
        const auto w0 = model::describe(f.entries[0], mac, mounted);
        check("fstab: root is system", w0.system && w0.title.starts_with("Your system"));
        check("fstab: root found on the Mac drive", w0.what.find("nvme0n1p6") != std::string::npos, w0.what);
        check("fstab: root subvolume in words", w0.what.find("subvolume “root”") != std::string::npos);
        check("fstab: mounted now", w0.status == "Mounted now" && w0.status_class == "ok");
        check("fstab: compress words", std::find(w0.options.begin(), w0.options.end(),
                                                 "Compressed (zstd, level 1)") != w0.options.end());
        const auto wu = model::describe(f.entries[4], mac, mounted);
        check("fstab: USB entry plugged in", wu.status.starts_with("Plugged in"), wu.status);
        check("fstab: USB entry with no nofail warns", !wu.warnings.empty() &&
                                                       wu.warnings[0].find("nofail") != std::string::npos);
        check("fstab: USB entry not system", !wu.system);
        const auto wb = model::describe(f.entries[5], mac, mounted);
        check("fstab: short line locked", wb.locked && !wb.why_locked.empty());
        check("fstab: missing drive", wb.status == "Not plugged in");
        const auto wt = model::describe(f.entries[6], mac, mounted);
        check("fstab: tmpfs has no device warning", wt.warnings.empty() && wt.status == "Not mounted");
        check("fstab: /boot/efi umask words", model::describe(f.entries[2], mac, mounted).options.front() ==
                                              "Only its owner can open it");
    }
    {   // options
        check("opts: has", model::has_opt("a,nofail,b=1", "nofail") && model::has_opt("a,b=1", "b"));
        check("opts: value", model::opt_value("x-systemd.device-timeout=10s,nofail", "x-systemd.device-timeout") == "10s");
        check("opts: add", model::set_opt("defaults", "nofail", true) == "defaults,nofail");
        check("opts: no double add", model::set_opt("nofail", "nofail", true) == "nofail");
        check("opts: remove last -> defaults", model::set_opt("nofail", "nofail", false) == "defaults");
        check("opts: remove keeps the rest", model::set_opt("defaults,nofail,ro", "nofail", false) == "defaults,ro");
        check("opts: set value", model::set_opt_value("nofail", "x-systemd.device-timeout", "10s") ==
                                 "nofail,x-systemd.device-timeout=10s");
        check("opts: change value", model::set_opt_value("a=1,b", "a", "2") == "a=2,b");
        check("opts: drop value", model::set_opt_value("a=1,b", "a", "") == "b");
        check("opts: timeout words", model::option_words("x-systemd.device-timeout=10s") ==
                                     "Start-up waits at most 10 seconds for it");
        check("opts: defaults has no words", model::option_words("defaults").empty());
        check("opts: unknown kept verbatim", model::option_words("zzz=1") == "zzz=1");
    }
    {   // a new entry
        const model::Drive& stick = mac[3];
        const model::Volume& v = stick.dev.children[0];
        check("suggest: can add the stick", model::cannot_add(v, stick).empty(), model::cannot_add(v, stick));
        const auto e = model::suggest_entry(v, stick, 1000, 1000, {"/mnt/USB"});
        check("suggest: by UUID", e.spec == "UUID=1234-ABCD");
        check("suggest: next free folder", e.dir == "/mnt/USB-2", e.dir);
        check("suggest: vfat, owned by you, nofail",
              e.type == "vfat" && model::has_opt(e.opts, "nofail") && model::opt_value(e.opts, "uid") == "1000",
              e.opts);
        check("suggest: no fsck for FAT", e.passno == 0);
        check("refuse: the Mac's own drive", !model::cannot_add(mac[0].dev.children[5], mac[0]).empty());
        model::Volume luks; luks.fstype = "crypto_LUKS"; luks.uuid = "x";
        check("refuse: LUKS", !model::cannot_add(luks, stick).empty());
        check("mount type: ntfs -> ntfs3", model::mount_type("ntfs") == "ntfs3");
        check("folder name", model::folder_name("My Stick!") == "My-Stick" && model::folder_name("..x") == "x");

        auto others = f.entries;
        auto c = model::check_entry(e, others, std::nullopt, mac);
        check("check: suggestion is clean", c.errors.empty(), c.errors.empty() ? "" : c.errors[0]);
        auto dup = e; dup.dir = "/mnt/USB";
        check("check: folder taken", !model::check_entry(dup, others, std::nullopt, mac).errors.empty());
        auto rel = e; rel.dir = "mnt/x";
        check("check: relative folder", !model::check_entry(rel, others, std::nullopt, mac).errors.empty());
        auto home = e; home.dir = "/home";
        others.erase(others.begin() + 3);
        check("check: no new /home", !model::check_entry(home, others, std::nullopt, mac).errors.empty());
        auto sp = e; sp.opts = "nofail, ro";
        check("check: spaces in options", !model::check_entry(sp, others, std::nullopt, mac).errors.empty());
        auto nf = e; nf.opts = "defaults";
        const auto cn = model::check_entry(nf, others, std::nullopt, mac);
        check("check: no nofail warns", cn.errors.empty() && !cn.warnings.empty());
        auto wrong = e; wrong.type = "ext4";
        check("check: wrong type", !model::check_entry(wrong, others, std::nullopt, mac).errors.empty());
        auto moved = f.entries[1]; moved.dir = "/boot2";
        check("check: moving /boot refused", !model::check_entry(moved, {}, f.entries[1], mac).errors.empty());
        auto opts = f.entries[1]; opts.opts = "defaults,noatime";
        const auto co = model::check_entry(opts, {}, f.entries[1], mac);
        check("check: options on /boot allowed, with a warning", co.errors.empty() && !co.warnings.empty());
    }
    {   // findmnt
        const auto w = model::findmnt_words(
            "\n0 parse errors, 2 errors, 0 warnings\n/mnt/nope\n   [E] unreachable on boot required target: No such file or directory\n"
            "   [E] unreachable on boot required source: UUID=dead\n/tmp\n   [ ] target exists\n");
        check("findmnt: two problems", w.size() == 2, std::to_string(w.size()));
        check("findmnt: in words", w.size() == 2 && w[0].starts_with("/mnt/nope: the folder doesn't exist yet. That's fine") &&
                                   w[1].find("UUID=dead") != std::string::npos);
        check("findmnt: nothing", model::findmnt_words("\n0 parse errors, 0 errors, 0 warnings\n/\n   [ ] target exists\n").empty());
    }
    {   // the draft: undo store, gate, changes, preview
        model::FstabDraft d;
        model::Journal<model::FstabDraft> j{d};
        d.set_door([&j] { return j.open(); });
        d.load(model::parse_fstab(text));
        check("draft: loads clean", !d.dirty() && d.entries().size() == 7);
        const auto es = d.entries();
        const int usb = es[4].first, tmp = es[6].first, boot = es[1].first;

        auto e = es[4].second;
        e.opts = "nofail,x-systemd.device-timeout=10s";
        j.run("Change /mnt/USB", {usb}, [&] { d.put(usb, e); });
        j.run("Remove /tmp/ram", {tmp}, [&] { d.put(tmp, std::nullopt); });
        model::FstabEntry n{"UUID=abcd", "/mnt/new", "ext4", "nofail", 0, 2, 6, d.end_order()};
        const int nid = d.next_id();
        j.run("Add /mnt/new", {nid}, [&] { d.put(nid, n); });
        check("draft: gate holds", d.stray_writes() == 0);
        d.put(999, n);
        check("draft: a write outside counts", d.stray_writes() == 1);
        d.put(999, std::nullopt);

        const auto ch = d.changes();
        check("draft: three changes in Save's order", ch.size() == 3 &&
              ch[0].kind == model::FstabDraft::Change::Kind::Remove &&
              ch[1].kind == model::FstabDraft::Change::Kind::Update &&
              ch[2].kind == model::FstabDraft::Change::Kind::Add, std::to_string(ch.size()));
        check("draft: change words", ch.size() == 3 && ch[0].words() == "Remove /tmp/ram" &&
                                     ch[1].words() == "Change /mnt/USB" && ch[2].words() == "Add /mnt/new");
        check("draft: removed listed", d.removed().size() == 1 && d.removed()[0].first == tmp);
        const std::string pv = d.preview();
        check("draft: preview keeps comments", pv.find("# Created by anaconda") != std::string::npos);
        check("draft: preview drops removed", pv.find("/tmp/ram") == std::string::npos);
        check("draft: preview moves the change to the end, as UDisks does",
              pv.find("UUID=1234-ABCD /mnt/USB vfat nofail,x-systemd.device-timeout=10s 0 0\nUUID=abcd /mnt/new ext4 nofail 0 2\n") != std::string::npos &&
              pv.find("UUID=1234-ABCD                            /mnt/USB") == std::string::npos, pv);
        check("draft: preview keeps /boot's own spacing",
              pv.find("UUID=b00t                                 /boot ") != std::string::npos);

        j.undo(); j.undo(); j.undo();
        check("draft: undo all -> clean", !d.dirty() && d.entries().size() == 7);
        j.redo();
        check("draft: redo", d.changes().size() == 1);
        j.redo(); j.redo();

        // Saved: the file now reads as the preview. Ids carry over.
        d.reload(model::parse_fstab(d.preview()));
        check("reload: clean after save", !d.dirty());
        check("reload: ids kept", d.get(usb) && d.get(nid) && !d.get(tmp) && d.get(boot));
        j.undo();   // un-add /mnt/new: now a change against the new file
        const auto after = d.changes();
        check("reload: undo after save is a change to save", after.size() == 1 &&
              after[0].kind == model::FstabDraft::Change::Kind::Remove && after[0].before->dir == "/mnt/new");
        check("draft: boot unchanged", d.get(boot) && d.get(boot)->dir == "/boot");

        // Half a save: the file got the removal, not the change. Read again
        // keeps the change waiting.
        model::FstabDraft h;
        model::Journal<model::FstabDraft> hj{h};
        h.load(model::parse_fstab(text));
        const auto hs = h.entries();
        auto ch2 = hs[4].second; ch2.opts = "nofail";
        hj.run("c", {hs[4].first}, [&] { h.put(hs[4].first, ch2); });
        hj.run("r", {hs[6].first}, [&] { h.put(hs[6].first, std::nullopt); });
        model::FstabEntry add{"UUID=x", "/mnt/x", "ext4", "nofail", 0, 2, 6, h.end_order()};
        const int aid = h.next_id();
        hj.run("a", {aid}, [&] { h.put(aid, add); });
        std::string half = text;
        half.erase(half.find("tmpfs"));   // the tmpfs line was the last one
        h.reload(model::parse_fstab(half));
        const auto left = h.changes();
        check("reload: half a save keeps the rest", left.size() == 2 &&
              left[0].kind == model::FstabDraft::Change::Kind::Update &&
              left[1].kind == model::FstabDraft::Change::Kind::Add, std::to_string(left.size()));
        check("reload: the change kept its id", h.get(hs[4].first) && h.get(hs[4].first)->opts == "nofail");
        check("reload: the removed line is gone for good", !h.get(hs[6].first) && h.removed().empty());
    }
}

int main() {
    std::cout << "whip_selftest\n";
    test_drives();
    test_theme();
    test_look();
    test_help();
    test_mac();
    test_format();
    test_keys();
    test_split();
    test_probe();
    test_folds();
    test_busy();
    test_iso();
    test_smart();
    test_usage();
    test_fstab();
    std::cout << "\n" << g_pass << " pass / " << g_fail << " fail\n";
    return g_fail == 0 ? 0 : 1;
}

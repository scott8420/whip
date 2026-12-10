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
//
//   cmake --build build --target whip_selftest && ./build/whip_selftest

#include "model/Drives.hpp"
#include "model/Look.hpp"
#include "model/Shortcuts.hpp"
#include "model/Theme.hpp"
#include "model/Undo.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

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
    for (const char* k : {"ext4", "btrfs", "xfs", "vfat", "ntfs", "exfat", "swap", "luks", "lvm", "other", "free"})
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

}  // namespace

int main() {
    std::cout << "whip_selftest\n";
    test_drives();
    test_theme();
    test_look();
    test_keys();
    std::cout << "\n" << g_pass << " pass / " << g_fail << " fail\n";
    return g_fail == 0 ? 0 : 1;
}

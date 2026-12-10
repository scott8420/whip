#include "model/Usage.hpp"
#include "model/Drives.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <utility>

#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace whip::model {

namespace {

std::string lower(std::string_view s) {
    std::string o(s);
    for (auto& c : o) c = char(std::tolower(static_cast<unsigned char>(c)));
    return o;
}

std::string thousands(std::uint64_t v) {
    std::string s = std::to_string(v);
    for (int i = int(s.size()) - 3; i > 0; i -= 3) s.insert(std::size_t(i), ",");
    return s;
}

struct Walker {
    ScanProgress&  p;
    std::uint64_t  keep;
    dev_t          dev = 0;
    std::set<std::pair<dev_t, ino_t>> links;
    std::uint64_t  unreadable = 0, other_fs = 0;
    bool           cancelled = false;

    // Fill `node` (a folder) from the open directory fd `dfd` (taken).
    void walk(int dfd, UsageNode& node) {
        DIR* d = ::fdopendir(dfd);
        if (!d) { ::close(dfd); node.unreadable = true; ++unreadable; return; }
        UsageNode small;
        small.small = true;
        while (dirent* e = ::readdir(d)) {
            if (p.cancel) { cancelled = true; break; }
            const char* n = e->d_name;
            if (n[0] == '.' && (n[1] == 0 || (n[1] == '.' && n[2] == 0))) continue;
            struct stat st{};
            if (::fstatat(dfd, n, &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
            const std::uint64_t alloc = std::uint64_t(st.st_blocks) * 512u;
            if (S_ISDIR(st.st_mode)) {
                if (st.st_dev != dev) {
                    ++other_fs;
                    continue;   // its own mount or subvolume: left out, not listed
                }
                UsageNode child;
                child.name = n;
                child.dir = true;
                const int cfd = ::openat(dfd, n, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
                if (cfd < 0) {
                    child.unreadable = true;
                    ++unreadable;
                } else {
                    walk(cfd, child);
                }
                child.bytes += alloc;    // the folder's own blocks
                child.by_kind[int(Kind::System)] += alloc;
                p.bytes += alloc;
                node.bytes += child.bytes;
                node.files += child.files;
                for (int k = 0; k < kKinds; ++k) node.by_kind[std::size_t(k)] += child.by_kind[std::size_t(k)];
                node.children.push_back(std::move(child));
                if (cancelled) break;
                continue;
            }
            if (st.st_nlink > 1 && !links.insert({st.st_dev, st.st_ino}).second) continue;   // seen
            Kind k = S_ISREG(st.st_mode) ? kind_of_name(n) : Kind::System;
            if (k == Kind::Other && (st.st_mode & 0111)) k = Kind::Program;   // /usr/bin/foo: no extension, runnable
            node.bytes += alloc;
            node.files += 1;
            node.by_kind[std::size_t(k)] += alloc;
            p.files += 1;
            p.bytes += alloc;
            if (alloc >= keep) {
                UsageNode f;
                f.name = n;
                f.bytes = alloc;
                f.files = 1;
                f.kind = k;
                f.by_kind[std::size_t(k)] = alloc;
                node.children.push_back(std::move(f));
            } else {
                small.bytes += alloc;
                small.files += 1;
                small.by_kind[std::size_t(k)] += alloc;
            }
        }
        ::closedir(d);
        if (small.files > 0) {
            small.name = std::to_string(small.files) + (small.files == 1 ? " small file" : " small files");
            node.children.push_back(std::move(small));
        }
    }
};

// Biggest first everywhere; a folder's kind = its biggest kind.
void finish(UsageNode& n) {
    for (auto& c : n.children) finish(c);
    std::stable_sort(n.children.begin(), n.children.end(),
                     [](const UsageNode& a, const UsageNode& b) { return a.bytes > b.bytes; });
    if (n.dir || n.small) {
        int best = int(Kind::Other);
        std::uint64_t most = 0;
        for (int k = 0; k < kKinds; ++k)
            if (k != int(Kind::System) && n.by_kind[std::size_t(k)] > most) { most = n.by_kind[std::size_t(k)]; best = k; }
        n.kind = most > 0 ? Kind(best) : Kind::System;
    }
}

double worst(const std::vector<double>& row, double side) {
    double s = 0, mx = 0, mn = 1e300;
    for (double r : row) { s += r; mx = std::max(mx, r); mn = std::min(mn, r); }
    if (s <= 0 || mn <= 0) return 1e300;
    const double s2 = s * s, w2 = side * side;
    return std::max(w2 * mx / s2, s2 / (w2 * mn));
}

}  // namespace

std::string_view kind_id(Kind k) {
    switch (k) {
        case Kind::Video: return "video";
        case Kind::Image: return "image";
        case Kind::Audio: return "audio";
        case Kind::Archive: return "archive";
        case Kind::DiskImage: return "diskimage";
        case Kind::Document: return "document";
        case Kind::Code: return "code";
        case Kind::Program: return "program";
        case Kind::System: return "system";
        default: return "other";
    }
}

std::string_view kind_title(Kind k) {
    switch (k) {
        case Kind::Video: return "Videos";
        case Kind::Image: return "Pictures";
        case Kind::Audio: return "Music and sound";
        case Kind::Archive: return "Archives (zip, tar...)";
        case Kind::DiskImage: return "Disk images (ISO, VM disks)";
        case Kind::Document: return "Documents";
        case Kind::Code: return "Code and text";
        case Kind::Program: return "Programs and libraries";
        case Kind::System: return "Folders, links and system files";
        default: return "Everything else";
    }
}

Kind kind_of_name(std::string_view file_name) {
    if (file_name.find(".so.") != std::string_view::npos) return Kind::Program;   // libfoo.so.1.2
    const auto dot = file_name.rfind('.');
    if (dot == std::string_view::npos || dot == 0) {
        return Kind::Other;
    }
    const std::string e = lower(file_name.substr(dot + 1));
    auto in = [&](std::initializer_list<const char*> l) {
        for (const char* x : l) if (e == x) return true;
        return false;
    };
    if (in({"mp4", "mkv", "mov", "avi", "webm", "m4v", "wmv", "flv", "mpg", "mpeg", "ts", "m2ts", "3gp"})) return Kind::Video;
    if (in({"jpg", "jpeg", "png", "gif", "webp", "heic", "heif", "tif", "tiff", "bmp", "raw", "cr2", "cr3", "nef",
            "arw", "dng", "orf", "rw2", "svg", "psd", "xcf", "kra", "avif", "jxl", "ico"})) return Kind::Image;
    if (in({"mp3", "flac", "ogg", "opus", "wav", "m4a", "aac", "wma", "aiff", "aif", "alac", "mid", "midi"})) return Kind::Audio;
    if (in({"zip", "tar", "gz", "tgz", "xz", "txz", "bz2", "tbz", "zst", "7z", "rar", "lz", "lzma", "cab", "rpm",
            "deb", "apk", "flatpak", "snap", "whl", "jar"})) return Kind::Archive;
    if (in({"iso", "img", "qcow2", "vdi", "vmdk", "vhd", "vhdx", "raw-img", "dmg", "squashfs", "sfs"})) return Kind::DiskImage;
    if (in({"pdf", "doc", "docx", "odt", "rtf", "xls", "xlsx", "ods", "ppt", "pptx", "odp", "epub", "mobi", "pages",
            "numbers", "key", "djvu"})) return Kind::Document;
    if (in({"c", "cc", "cpp", "cxx", "h", "hpp", "py", "rs", "go", "js", "ts", "java", "kt", "rb", "php", "sh",
            "txt", "md", "json", "xml", "yaml", "yml", "toml", "html", "css", "csv", "log", "sql", "o", "a",
            "pyc", "class"})) return Kind::Code;
    if (in({"so", "exe", "dll", "bin", "appimage", "msi", "pak", "wasm", "dylib", "efi"})) return Kind::Program;
    return Kind::Other;
}

ScanResult scan_usage(const std::string& path, ScanProgress& progress, std::uint64_t keep_file) {
    ScanResult r;
    r.root.name = path;
    r.root.dir = true;
    struct stat st{};
    const int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (fd < 0 || ::fstat(fd, &st) != 0) {
        if (fd >= 0) ::close(fd);
        r.error = "Couldn't open " + path + ".";
        return r;
    }
    Walker w{progress, keep_file};
    w.dev = st.st_dev;
    w.walk(fd, r.root);
    r.root.bytes += std::uint64_t(st.st_blocks) * 512u;
    finish(r.root);
    r.unreadable = w.unreadable;
    r.other_fs = w.other_fs;
    r.cancelled = w.cancelled;
    return r;
}

std::vector<Rect> squarify(const std::vector<double>& weights, Rect area) {
    std::vector<Rect> out(weights.size());
    double total = 0;
    for (double v : weights) total += std::max(0.0, v);
    if (weights.empty() || total <= 0 || area.w <= 0 || area.h <= 0) return out;
    // Scale weights to areas.
    const double scale = area.w * area.h / total;
    std::vector<double> a;
    a.reserve(weights.size());
    for (double v : weights) a.push_back(std::max(0.0, v) * scale);

    Rect free = area;
    std::size_t i = 0;
    while (i < a.size()) {
        const double side = std::min(free.w, free.h);
        std::vector<double> row{a[i]};
        std::size_t j = i + 1;
        while (j < a.size()) {
            auto next = row;
            next.push_back(a[j]);
            if (worst(next, side) > worst(row, side)) break;
            row = std::move(next);
            ++j;
        }
        double sum = 0;
        for (double v : row) sum += v;
        if (free.w >= free.h) {          // a column on the left
            const double cw = free.h > 0 ? sum / free.h : 0;
            double y = free.y;
            for (std::size_t k = 0; k < row.size(); ++k) {
                const double hh = cw > 0 ? row[k] / cw : 0;
                out[i + k] = {free.x, y, cw, hh};
                y += hh;
            }
            free.x += cw;
            free.w = std::max(0.0, free.w - cw);
        } else {                          // a row on top
            const double rh = free.w > 0 ? sum / free.w : 0;
            double x = free.x;
            for (std::size_t k = 0; k < row.size(); ++k) {
                const double ww = rh > 0 ? row[k] / rh : 0;
                out[i + k] = {x, free.y, ww, rh};
                x += ww;
            }
            free.y += rh;
            free.h = std::max(0.0, free.h - rh);
        }
        i = j;
    }
    return out;
}

std::vector<Tile> tiles_for(const UsageNode& folder, double min_share) {
    std::vector<Tile> out;
    const double line = double(folder.bytes) * min_share;
    Tile rest;
    rest.child = -1;
    rest.count = 0;
    std::array<std::uint64_t, kKinds> rest_kinds{};
    for (std::size_t i = 0; i < folder.children.size(); ++i) {
        const auto& c = folder.children[i];
        if (c.bytes == 0) continue;
        if (double(c.bytes) >= line || i < 1) {
            Tile t;
            t.child = int(i);
            t.name = c.name;
            t.bytes = c.bytes;
            t.kind = c.kind;
            t.dir = c.dir;
            t.count = c.small ? c.files : 1;
            out.push_back(std::move(t));
        } else {
            rest.bytes += c.bytes;
            rest.count += c.small ? c.files : 1;
            for (int k = 0; k < kKinds; ++k) rest_kinds[std::size_t(k)] += c.by_kind[std::size_t(k)];
        }
    }
    if (rest.bytes > 0) {
        int best = int(Kind::Other);
        std::uint64_t most = 0;
        for (int k = 0; k < kKinds; ++k)
            if (rest_kinds[std::size_t(k)] > most) { most = rest_kinds[std::size_t(k)]; best = k; }
        rest.kind = Kind(best);
        rest.name = thousands(rest.count) + (rest.count == 1 ? " more item" : " more items");
        out.push_back(std::move(rest));
    }
    return out;
}

std::string tile_words(const Tile& t) {
    std::string s = human_size(t.bytes);
    if (t.child < 0) return s + " in " + thousands(t.count) + " smaller items";
    if (t.dir) return s + ", mostly " + lower(kind_title(t.kind));
    return s + ", " + lower(kind_title(t.kind));
}

std::string usage_words(const ScanResult& r, std::uint64_t fs_used) {
    if (!r.error.empty()) return r.error;
    std::string s = (r.cancelled ? "Stopped after " : "Scanned ") + thousands(r.root.files) +
                    (r.root.files == 1 ? " file, " : " files, ") + human_size(r.root.bytes) + ".";
    if (r.unreadable)
        s += " " + thousands(r.unreadable) + (r.unreadable == 1 ? " folder" : " folders") +
             " couldn't be read (another user's or the system's).";
    if (r.other_fs)
        s += " " + thousands(r.other_fs) + (r.other_fs == 1 ? " folder is" : " folders are") +
             " another filesystem (a separate mount or subvolume) and left out; each has its own entry.";
    if (fs_used > r.root.bytes && !r.cancelled) {
        const std::uint64_t hidden = fs_used - r.root.bytes;
        if (hidden > fs_used / 20)
            s += " The filesystem says " + human_size(fs_used) + " is used, so " + human_size(hidden) +
                 " isn't visible to Whip: folders it can't read, other subvolumes or snapshots, and the "
                 "filesystem's own bookkeeping.";
    }
    return s;
}

}  // namespace whip::model

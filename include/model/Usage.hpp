#pragma once
// model/Usage.hpp -- what fills a filesystem: a scan, and a treemap layout.
// GTK-free.
//
// s007. Pick a mounted filesystem, Whip walks it and shows every folder as a
// rectangle sized by the space it takes, coloured by what kind of files fill
// it; click a folder to go in. The walk:
//
//   * stays on ONE filesystem (a folder on another device -- another mount,
//     another btrfs subvolume like /home under / -- is left out and counted;
//     it has its own entry in the list);
//   * never follows symlinks; counts a hard-linked file once;
//   * counts ALLOCATED space (st_blocks x 512: what the file really takes,
//     so sparse files and compression show as they are);
//   * keeps a node for every folder but only for files of at least
//     `keep_file` bytes; smaller files are summed into one "small files"
//     node per folder, so a million-file home folder stays small in memory;
//   * can be cancelled, and reports progress (files, bytes) as it goes.
//
// Folders it may not read (another user's, root's) are counted and named in
// the words; their space shows as "not visible to Whip".

#include <array>
#include <atomic>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace whip::model {

enum class Kind : int { Video, Image, Audio, Archive, DiskImage, Document, Code, Program, System, Other, Count };
constexpr int kKinds = int(Kind::Count);

// "video", "image", ... -- the colour role is "usage.<id>".
std::string_view kind_id(Kind k);
std::string_view kind_title(Kind k);          // "Videos", "Pictures", ...
Kind kind_of_name(std::string_view file_name); // by extension (the scan also calls a runnable file with
                                               // no known extension a program)

struct UsageNode {
    std::string   name;
    std::uint64_t bytes = 0;        // allocated, everything inside
    std::uint64_t files = 0;        // files inside (a file: 1)
    bool          dir = false;
    bool          small = false;    // the summed small files of one folder
    bool          unreadable = false;
    Kind          kind = Kind::Other;                // file: its kind; folder: the biggest kind inside
    std::array<std::uint64_t, kKinds> by_kind{};     // bytes per kind, everything inside
    std::vector<UsageNode> children;                 // biggest first
};

struct ScanProgress {
    std::atomic<std::uint64_t> files{0};
    std::atomic<std::uint64_t> bytes{0};
    std::atomic<bool>          cancel{false};
};

struct ScanResult {
    UsageNode     root;
    std::uint64_t unreadable = 0;   // folders it couldn't open
    std::uint64_t other_fs = 0;     // folders on another filesystem, left out
    bool          cancelled = false;
    std::string   error;            // the starting folder itself failed
};

constexpr std::uint64_t kKeepFile = 1u << 20;   // files below 1 MiB are summed per folder

ScanResult scan_usage(const std::string& path, ScanProgress& progress, std::uint64_t keep_file = kKeepFile);

// ── the treemap ────────────────────────────────────────────────────────────
struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
};
// Squarified treemap (Bruls, Huizing, van Wijk): `weights` biggest first,
// all > 0; one rectangle each, in the same order, filling `area`, as close
// to square as the algorithm gets.
std::vector<Rect> squarify(const std::vector<double>& weights, Rect area);

// What one folder shows: its children biggest first, with everything under
// `min_share` of the folder merged into one "N more items" tile (index -1).
struct Tile {
    int           child = -1;      // index into the folder's children; -1 = the merged rest
    std::string   name;
    std::uint64_t bytes = 0;
    Kind          kind = Kind::Other;
    bool          dir = false;
    std::uint64_t count = 1;       // the merged tile: how many items
};
std::vector<Tile> tiles_for(const UsageNode& folder, double min_share = 0.004);

// "Scanned 312,004 files, 48.2 GB. 3 folders couldn't be read ..." -- and
// when the filesystem's own "used" is known, how much Whip couldn't see.
std::string usage_words(const ScanResult& r, std::uint64_t fs_used = 0);

// "12 photos, 3.1 GB" style line for a tile.
std::string tile_words(const Tile& t);

}  // namespace whip::model

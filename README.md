# Whip

A Linux disk utility for GNOME: see your drives and partitions at a glance,
and (coming) check their health, edit mounts, change partitions safely through
UDisks2 with a preview first, and write bootable USB sticks from an ISO.

gtkmm-4, C++23, spdlog, CMake. Seeded from Cairn.

## Build and run

```bash
# Fedora
sudo dnf install gtkmm4.0-devel spdlog-devel cmake gcc-c++
./build.sh
./build/whip_selftest     # the headless model checks
./build/whip
./install.sh              # into ~/.local, with a desktop entry (--uninstall to remove)
```

## What it does today (s003)

- **Drives**: one card per drive -- model, bus, size, partition table -- and a
  glassy map of its partitions, sized by size, coloured by filesystem, the
  used part of each mounted one solid. A row per partition or free gap under
  it. Right-click a drive or a partition: copy its path / UUID / label /
  model / serial, open it in Files. F5 reads the drives again. Read-only.
- **Colours**: every colour Whip uses is yours: the window, each page's
  gradient and buttons, each filesystem on the map. Right-click a row to
  reset, copy or paste a colour. Ctrl+Z undoes any change. Saved in
  `~/.config/whip/colours.json`.
- **Details**: click any drive or partition and the right-hand panel explains
  it in plain words: what it is, its filesystem, what you can do. The Mac's
  own drive on Apple Silicon gets a red warning, and Whip won't change it.
- **Format a USB drive**: exFAT, FAT32, NTFS, ext4, Btrfs, XFS or F2FS, each
  explained, with the drive before and after, through UDisks2.
- **USB probe** (Alt+2): every USB stick Linux has seen, even one that never
  became a drive, with a verdict in plain words, what to try, its speed, and
  the kernel's own lines about it. Sticks that fail at the plug show under
  "Plugged in but never answered". Copy report gives text to paste.
- **Write ISO** (Alt+3): make a bootable USB stick from a downloaded image.
  Choose the image; a CHECKSUM / SHA256SUMS file next to it is found and
  checked by itself (or paste the sum from the download page); choose the
  stick; Write copies it with progress, speed and time left, then reads it
  back and compares. "Get an ISO" lists the official download pages.
  Right-click a stick -> Write an ISO to this drive. Colours is now Alt+4.
- **Health** (Alt+4; Colours is now Alt+5): every drive's own record of
  wear and trouble (SMART), in plain words: Good, Keep an eye on it,
  Failing, or No health record, with the reasons and the numbers (hours on,
  life used, written, temperature, bad sectors). Read through UDisks2 with
  no password; "Read with smartctl…" asks smartmontools (password) for a
  deeper look. The details panel shows each drive's verdict too.
- **Usage** (Alt+5; Colours is now Alt+6): what fills a filesystem. Pick a
  mount point and Scan; every folder is a rectangle as big as the space it
  takes, coloured by what fills it (videos, pictures, programs...). Click a
  folder to go in, Backspace to come out; the list beside names the biggest
  items. Right-click: Open in Files, Copy path. Right-click a mounted
  partition on the Drives page -> Show what fills it. Read-only.
- **Start-up** (Alt+6; Colours is now Alt+7): /etc/fstab in plain words, one
  card per line, with what could go wrong. Add a drive (or right-click a
  partition -> Mount at start-up…), change or remove a line; every edit is a
  Ctrl+Z step in a draft, and Save shows the changes and findmnt's check,
  keeps a copy of the old file in `~/.config/whip/fstab-backups/`, and has
  UDisks2 write the file (asks for your password).
- **Fold** a drive card to one line with its arrow (or right-click -> Fold
  all drives); Whip remembers, per drive, in `~/.config/whip/view.json`.

## Handy switches

| | |
|---|---|
| `WHIP_LOOK=0 ./build/whip` | the plain GTK shell instead of the look |
| `WHIP_LSBLK_FILE=tests/fixtures/lsblk-desk.json ./build/whip` | show a saved `lsblk -J -b -o ...` instead of this machine's drives |
| `WHIP_SHOW_LOOP=1 ./build/whip` | show loop devices and allow formatting them (a file posing as a USB stick) |
| `WHIP_SYS_ROOT=/some/fake/sys ./build/whip` | the USB probe reads a fake sysfs tree instead of `/sys` |
| `WHIP_KLOG_FILE=log.txt ./build/whip` | the USB probe reads this file as the kernel log |
| `WHIP_FSTAB_FILE=tests/fixtures/fstab-asahi ./build/whip` | the Start-up page reads this file instead of `/etc/fstab` (Save is off) |
| `WHIP_SMART_DIR=folder ./build/whip` | Health reads `folder/<name>.json` (saved `smartctl -j -x`) instead of asking the drives |
| Ctrl+Shift+D | dump the widget registry to the log |

## Layout

`include/` and `src/` mirror each other; `model/` is GTK-free and is what the
selftest exercises. The window (`Shell`) is split by category -- the header
is the index.

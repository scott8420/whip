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

## What it does today (s001)

- **Drives**: one card per drive -- model, bus, size, partition table -- and a
  glassy map of its partitions, sized by size, coloured by filesystem, the
  used part of each mounted one solid. A row per partition or free gap under
  it. Right-click a drive or a partition: copy its path / UUID / label /
  model / serial, open it in Files. F5 reads the drives again. Read-only.
- **Colours**: every colour Whip uses is yours: the window, each page's
  gradient and buttons, each filesystem on the map. Right-click a row to
  reset, copy or paste a colour. Ctrl+Z undoes any change. Saved in
  `~/.config/whip/colours.json`.

## Handy switches

| | |
|---|---|
| `WHIP_LOOK=0 ./build/whip` | the plain GTK shell instead of the look |
| `WHIP_LSBLK_FILE=tests/fixtures/lsblk-desk.json ./build/whip` | show a saved `lsblk -J -b -o ...` instead of this machine's drives |
| Ctrl+Shift+D | dump the widget registry to the log |

## Layout

`include/` and `src/` mirror each other; `model/` is GTK-free and is what the
selftest exercises. The window (`Shell`) is split by category -- the header
is the index.

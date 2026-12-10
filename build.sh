#!/usr/bin/env bash
# Whip build.
#   Fedora:        sudo dnf install gtkmm4.0-devel spdlog-devel cmake gcc-c++
#   To format with every choice: exfatprogs dosfstools ntfsprogs e2fsprogs
#                  btrfs-progs xfsprogs f2fs-tools (and udisks2, which GNOME has)
#   Ubuntu/Debian: sudo apt install libgtkmm-4.0-dev libspdlog-dev cmake g++
set -e
cd "$(dirname "${BASH_SOURCE[0]}")"
cmake -B build
cmake --build build -- -j"$(nproc)"
echo ""
echo "Built: ./build/whip  and  ./build/whip_selftest"
echo "Smoke: ./build/whip_selftest"

#!/usr/bin/env bash
# The store / GitHub release of the PS5 title: the console version (PS5_GAMECODE=console ps5/tools/build-odyssey.sh),
# which carries no game code and no game data - the console builds the game code from the player's own files on the
# first start. Zips ps5/dist/odyssey-console/PPSA90310/ with INSTALL.txt into build/ps5/releases/, after checking that
# nothing of the game is in it.
#   ps5/tools/package-odyssey-release.sh <version>    e.g. 1.0.0
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
cd "$root"
[[ $# == 1 && $1 =~ ^[0-9A-Za-z][0-9A-Za-z._-]*$ ]] || { echo "usage: $0 <version>" >&2; exit 2; }
version=$1
app=ps5/dist/odyssey-console/PPSA90310
elf=build/ps5/odyssey-console/llvm-pie.elf
[[ -f $app/eboot.bin && -f $elf ]] || { echo "build it first: PS5_GAMECODE=console ps5/tools/build-odyssey.sh" >&2; exit 1; }
sdk=$(bash ps5/tools/setup-deps.sh)

# 1. No generated game code in the eboot: its functions (f_70...), its tables, its library entry
if "$sdk/bin/llvm-nm" --defined-only "$elf" |
    grep -qE ' (f_70[0-9a-f]{8,}|(main|sdk|subsdk[0-9])_fn_(addrs|ptrs|count)|odyssey_game_tables)$'; then
    echo "REFUSED: the eboot contains generated game code (build the console version)" >&2; exit 1
fi
# 2. No game files, keys or caches in the folder
bad=$(find "$app" \( -iname '*.nsp' -o -iname '*.xci' -o -iname '*.nca' -o -iname '*.keys' -o -iname 'romfs.bin' \
    -o -iname '*.nso' -o -path "$app/exefs/*" -o -path "$app/extracted/*" -o -path "$app/cache/*" \
    -o -iname 'libgamecode.a' \) -print)
[[ -z $bad ]] || { echo "REFUSED: game or key files in the title folder:" >&2; echo "$bad" >&2; exit 1; }
# 3. The licences that must travel with it
for f in notices/LLVM-LICENSE.txt notices/Capstone-LICENSE.txt gamecode-include/hle_symbols.txt; do
    [[ -f $app/$f ]] || { echo "missing $app/$f" >&2; exit 1; }
done

stage=$(mktemp -d)
trap 'rm -rf -- "$stage"' EXIT
cp -a "$app" "$stage/PPSA90310"
cp ps5/LICENSE-GPL-3.0.txt "$stage/PPSA90310/LICENSE-GPL-3.0.txt"
cp -a ps5/release/notices/. "$stage/PPSA90310/notices/"
cp README-PS5.md "$stage/README-PS5.md"
cat > "$stage/INSTALL.txt" <<'EOF'
Super Odyssey for PS5 (homebrew) - installing

This package contains no game code and no game data. You need your own Super Mario Odyssey: a dump of your own
cartridge or download (NSP or XCI, version 1.0.0, and the 1.4.1 update's NSP) and the prod.keys of your own Switch.

1. Install the PPSA90310 folder as a homebrew title (your store app, or copy it to /data/homebrew/PPSA90310 and
   register it).
2. On the PS5, create the folder /data/odyssey/import/ and copy into it:
     - your Super Mario Odyssey NSP or XCI
     - the 1.4.1 update NSP (recommended)
     - your prod.keys
3. Start Super Odyssey. The first start imports your game files and then builds the game code on the console:
   about half an hour or more, with progress in the system notifications. Keep the PS5 on until it finishes.
   Later starts take seconds.

Your keys and game files stay on your PS5 and are never copied into the title. After the first start you can delete
the files in /data/odyssey/import/ (the imported data is in /data/odyssey/extracted/).

Not affiliated with or endorsed by Nintendo. Source code and credits: README-PS5.md.
EOF
mkdir -p build/ps5/releases
out=$root/build/ps5/releases/SuperOdyssey-PS5-$version.zip
rm -f -- "$out"
(cd "$stage" && python3 -c 'import shutil, sys; shutil.make_archive(sys.argv[1][:-4], "zip", ".")' "$out")
echo "$out ($(du -h "$out" | cut -f1)), sha256 $(sha256sum "$out" | cut -d' ' -f1)"

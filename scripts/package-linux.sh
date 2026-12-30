#!/usr/bin/env bash
set -euo pipefail

if (( $# < 2 || $# > 4 )); then
    echo "Usage: $0 <build-directory> <output-directory> [native-packer] [dependency-source-directory]" >&2
    exit 2
fi

build_dir=$(realpath "$1")
mkdir -p "$2"
output_dir=$(realpath "$2")
packer=$(realpath "${3:-$build_dir/starship-assets}")
deps_dir=$(realpath -m "${4:-$build_dir/_deps}")
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."

machine() {
    LC_ALL=C readelf -h "$1" | awk -F: '/Machine:/ { sub(/^[[:space:]]+/, "", $2); print $2 }'
}
if [[ ! -x "$build_dir/Starship" || ! -x "$build_dir/starship-assets" || ! -x "$packer" ]]; then
    echo "Build Starship and starship-assets and provide a runnable native packer first." >&2
    exit 2
fi
game_machine=$(machine "$build_dir/Starship")
if [[ "$game_machine" != "$(machine "$build_dir/starship-assets")" ]]; then
    echo "The game and asset utility must have matching architectures." >&2
    exit 2
fi
case "$game_machine" in
    AArch64) arch=aarch64 ;;
    *X86-64*) arch=x86_64 ;;
    *) echo "Unsupported Linux architecture: $game_machine" >&2; exit 2 ;;
esac

revision=$(git rev-parse HEAD)
short_revision=${revision:0:8}
renderer=$(git ls-tree HEAD libultraship | awk '{print $3}')
torch=$(git ls-tree HEAD tools/Torch | awk '{print $3}')
name="Starship-Dual-linux-$arch"
archive="$name-$short_revision.tar.gz"
if [[ -e "$output_dir/$name" || -e "$output_dir/$archive" ]]; then
    echo "Choose an empty release output directory for this architecture." >&2
    exit 2
fi

staging=$(mktemp -d "$output_dir/.starship-package.XXXXXX")
trap 'rm -rf -- "$staging"' EXIT
package="$staging/$name"
mkdir -p "$package/licenses"

# Stage only committed source inputs and the two built executables.
# Pack starship.o2r from the tracked port directory using a host-native
# asset utility. No player ROM or extracted game archive is required.
git archive HEAD config.yml assets port LICENSE.md | tar -x -C "$package"
cp "$build_dir/Starship" "$build_dir/starship-assets" "$package/"

# A build linked against the Fedora 44 logging ABI needs its matching
# libraries on Armada 45. Only stage the two named libraries and notices.
runtime="$build_dir/armada-libs"
if [[ -d "$runtime" ]] || readelf -d "$build_dir/Starship" | grep -F 'armada-libs' >/dev/null; then
    for binary in Starship starship-assets; do
        if ! readelf -d "$build_dir/$binary" | grep -F '[$ORIGIN/armada-libs]' >/dev/null; then
            echo "$binary needs a build RPATH of \$ORIGIN/armada-libs." >&2
            exit 2
        fi
    done
    mkdir "$package/armada-libs"
    for library in libfmt.so.11 libspdlog.so.1.15; do
        if [[ "$(machine "$runtime/$library")" != "$game_machine" ]]; then
            echo "Missing or incompatible $runtime/$library" >&2
            exit 2
        fi
        cp -L "$runtime/$library" "$package/armada-libs/"
    done
    cp "$runtime/fmt-LICENSE.txt" "$runtime/spdlog-LICENSE.txt" "$package/licenses/"
fi
git show HEAD:scripts/launch-thor.sh > "$package/launch-thor.sh"
chmod +x "$package/launch-thor.sh"
git show HEAD:third_party/SDL_GameControllerDB/gamecontrollerdb.txt > "$package/gamecontrollerdb.txt"
git show HEAD:third_party/SDL_GameControllerDB/LICENSE > "$package/licenses/SDL_GameControllerDB.txt"
(cd "$package" && "$packer" --port-only)
test -s "$package/starship.o2r"

git -C libultraship show "$renderer:LICENSE" > "$package/licenses/libultraship.txt"
git -C libultraship show "$renderer:src/graphic/Fast3D/LICENSE.txt" > "$package/licenses/Fast3D.txt"
git -C tools/Torch show "$torch:LICENSE" > "$package/licenses/Torch.txt"
git -C tools/Torch show "$torch:lib/StormLib/LICENSE" > "$package/licenses/Torch-StormLib.txt"
git show HEAD:tools/mio0-decompressor/LICENSE > "$package/licenses/mio0-decompressor.txt"
for dep in dr_libs imgui prism stormlib threadpool tinyxml2 yaml-cpp; do
    if [[ -d "$deps_dir/$dep-src" ]]; then
        license=$(find "$deps_dir/$dep-src" -maxdepth 1 -type f -iname 'license*' -print -quit)
        if [[ -n "$license" ]]; then
            cp "$license" "$package/licenses/$dep.txt"
        fi
    fi
done
if [[ -f "$deps_dir/stb/stb_image.h" ]]; then
    sed -n '/This software is available under 2 licenses/,$p' "$deps_dir/stb/stb_image.h" > "$package/licenses/stb_image.txt"
fi

cat > "$package/README.txt" <<EOF
Starship Dual-Screen Edition for native Linux ($arch)

Starship revision: $revision
libultraship revision: $renderer
Torch revision: $torch

Unpack the whole archive into a writable directory. The included port
archive (starship.o2r) and SDL gamecontrollerdb.txt belong beside Starship.
Supply your own supported US 1.0 or US 1.1 Star Fox 64 ROM and, from the
unpacked directory, generate the local game archive once:

  ./starship-assets '/absolute/path/to/your/Star Fox 64.z64'

You can also use an existing compatible sf64.o2r. Launch with ./Starship
from the unpacked directory. In Steam Gaming Mode, add Starship as a
native non-Steam game, set Start In to this directory and leave forced
compatibility tools disabled.

F1 > Graphics > Dual Screen Enabled opens the secondary display.
For displays with a different aspect ratio, turn on Dynamic Bottom
Screen Layout in the same menu to use the available screen area.
The fixed Thor layout is the default. Clock and Battery controls the
device readout. Desktop Linux users can move the instruments window to
their chosen monitor and toggle its fullscreen mode with F11.

F1 > Settings > Campaign Checkpoints Enabled controls campaign resume.
F1 > Enhancements > Fixes > Rename Fortuna to Fichina is a display-only
name correction.

The executables use native Linux shared libraries and host graphics and
audio drivers. See runtime-libraries.txt for the required library
SONAMEs and symbol versions. Keep ROMs, sf64.o2r, saves and configuration
files private.
EOF

if [[ -d "$package/armada-libs" ]]; then
    cat >> "$package/README.txt" <<'EOF'

Keep armada-libs/ next to both executables. It supplies the matching
versions of fmt and spdlog on systems such as Armada 45. The existing
Steam shortcut works when upgrading in place. Preserve your sf64.o2r,
settings, campaign checkpoint and save files.
EOF
fi

for binary in Starship starship-assets; do
    printf '%s:\n' "$binary"
    readelf -d "$package/$binary" | sed -n 's/.*Shared library: \[\(.*\)\]/  \1/p'
    for library in GLIBC GLIBCXX; do
        printf 'Highest required %s symbol version:\n' "$library"
        readelf -V "$package/$binary" | sed -nE "s/.*Name: (${library}_[0-9.]+).*/\1/p" | sort -Vu | tail -1
    done
    printf '\n'
done > "$package/runtime-libraries.txt"

tar --sort=name --owner=0 --group=0 --numeric-owner -C "$staging" -czf "$staging/$archive" "$name"
mv -- "$package" "$staging/$archive" "$output_dir/"
(cd "$output_dir" && sha256sum Starship-Dual-linux-*-"$short_revision".tar.gz > SHA256SUMS)
printf 'Created %s\n' "$output_dir/$archive"

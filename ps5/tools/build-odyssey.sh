#!/usr/bin/env bash
# Super Mario Odyssey PS5 title (PPSA90310): the runtime compiled in parallel into one archive, linked with the
# game code (build/ps5/gamecode/libgamecode.a, generated and compiled on the PC: ps5/tools/build-gamecode-odyssey.sh),
# shaderc, zstd and RADV, then signed and staged by build-title.sh.
#   ps5/tools/build-odyssey.sh            -> ps5/dist/odyssey/PPSA90310/
#   PS5_GAMECODE=console ps5/tools/build-odyssey.sh -> ps5/dist/odyssey-console/PPSA90310/: the store version, no game
#   code in it - the console generates, compiles and links it from the player's own exefs on the first start
#   (runtime/platform/gamecode_ps5.c, tools/gen_cpp, an embedded LLVM: ps5/tools/build-llvm-ps5.sh)
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
cd "$root"
sdk=$(bash ps5/tools/setup-deps.sh)
export PS5_PAYLOAD_SDK="$sdk"
deps=$root/.deps/ps5
variant=${PS5_GAMECODE:-linked}
[[ $variant == linked || $variant == console ]] || { echo "invalid PS5_GAMECODE: $variant" >&2; exit 1; }
gamecode=$root/build/ps5/gamecode/libgamecode.a
[[ $variant == linked ]] || gamecode=
# FFmpeg (the game's videos: runtime/hle/movie.c), built from pinned source with the SDK (LGPL)
ffmpeg=$(bash ps5/tools/setup-ffmpeg.sh | head -1)
for f in ${gamecode:+"$gamecode"} "$deps/radv/libvulkan_radeon.ps5.a" "$deps/shaderc/lib/libshaderc_combined.a" "$deps/zstd/lib/libzstd.a"; do
    [[ -f $f ]] || { echo "missing: $f" >&2; exit 1; }
done
out=$root/build/ps5/odyssey-rt
title=odyssey
console_sources=()
console_libs=
if [[ $variant == console ]]; then
    out=$root/build/ps5/odyssey-rt-console
    title=odyssey-console
    llvm=$root/build/ps5/llvm
    llvm_src=$llvm/llvm-project-18.1.8.src
    llvm_target=$llvm/target
    [[ -f $llvm_target/lib/libclangCodeGen.a ]] || bash ps5/tools/build-llvm-ps5.sh
    [[ -f $root/build/ps5/capstone/libcapstone.a ]] || bash ps5/tools/build-capstone-ps5.sh
    # The cache's identity: a change to the generator, the compile or the compiler rebuilds the player's game code
    generator_id=$(cat tools/gen_cpp/*.cpp tools/gen_cpp/*.h runtime/hle/hle_symbols.txt \
        "$root/build/ps5/capstone/libcapstone.a" | sha256sum | cut -d' ' -f1)
    llvm_id=$(cd "$llvm_target/lib" && sha256sum libclang*.a libLLVM*.a | sha256sum | cut -d' ' -f1)
    compile_id=$(
        {
            cat runtime/gamecode_compile.cpp runtime/gamecode_vfs.h runtime/cpu.h runtime/gamelib.h runtime/simd*.h \
                tools/gamelib_entry.c
            printf '%s\n' "$llvm_id"
            (cd "$sdk/target/include" && find -L . -type f -print0 | sort -z | xargs -0 sha256sum)
            (cd "$(clang-18 -print-resource-dir)/include" && find -L . -type f -print0 | sort -z | xargs -0 sha256sum)
        } | sha256sum | cut -d' ' -f1
    )
    console_flags="-DGAMECODE_CONSOLE -DGAMECODE_GENERATOR_SHA256=\"$generator_id\" \
-DGAMECODE_COMPILE_SHA256=\"$compile_id\" -DGAMECODE_LLVM_SHA256=\"$llvm_id\" \
-I$llvm_src/clang/include -I$llvm_target/tools/clang/include -I$llvm_src/llvm/include -I$llvm_target/include \
-I$root/build/s9-cpp/deps/capstone-5.0.9/src/include"
    console_sources=(runtime/platform/gamecode_ps5.c runtime/gamecode_compile.cpp ps5/probe/s8_compat.c)  # (s8_compat: libc calls LLVM makes)
    console_libs="$root/build/ps5/capstone/libcapstone.a $llvm_target/lib/*.a"
fi
mkdir -p "$out/obj" build/ps5/inc
LC_ALL=C tr -d '\r' < third_party/smaa/SMAA.hlsl | LC_ALL=C tr '\200-\377' '?' |
    sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$/\\n"/' > build/ps5/inc/smaa_hlsl.inc
# The shader preparation's id, as the Makefile computes it (PREP_ID: the caches survive a rebuild of anything else)
prep_id=$(cat runtime/nvn/maxwell/translate.c runtime/nvn/maxwell/shader.h runtime/nvn/vulkan/shaders.c \
    runtime/nvn/vulkan/known_programs.txt | tr -d '\015' | sha256sum | cut -c1-12)
cflags="-O2 -g1 -Wall -Wno-unused-function -fno-strict-aliasing -fno-omit-frame-pointer -ffunction-sections \
-fdata-sections -fexceptions -Iruntime -Iruntime/nvn -Iruntime/ps5/include -Ithird_party -I$deps/radv/include \
-I$deps/shaderc/include -I$deps/zstd/include -I$ffmpeg/include -Ithird_party/vma -Ithird_party/smaa/Textures -Ibuild/ps5/inc -Iruntime/ui -Ithird_party/imgui -Ithird_party/imgui/backends \
-isystem third_party/stb -march=x86-64-v3 -Wno-format -DPREP_ID=\"$prep_id\" -DTRANSLATOR_ID=\"$prep_id\""
[[ $variant == linked ]] || cflags="$cflags $console_flags"
# The desktop runtime minus what has no PS5 counterpart: Discord, the updater, Streamline,
# XInput, Switch 2 controllers. main_ps5.c is build-title.sh's source.
python3 ps5/tools/gen-vk-globals.py "$deps/radv/include/vulkan/vulkan_core.h" build/ps5/inc/vk_globals.c
# The overlay menu: runtime/ui's in-game pages (not the desktop's setup / preparation windows) and Dear ImGui with its
# Vulkan backend (runtime/nvn/vulkan/imgui_glue.cpp on the renderer's device)
sources=$(ls build/ps5/inc/vk_globals.c runtime/ui/game_page.mm runtime/ui/i18n.mm runtime/ui/menu.mm \
    runtime/ui/option_rows.mm runtime/ui/controls_ui.mm runtime/ui/osk.mm runtime/ui/backdrop.mm runtime/ui/steam_shortcut.mm \
    third_party/imgui/imgui.cpp third_party/imgui/imgui_draw.cpp third_party/imgui/imgui_tables.cpp \
    third_party/imgui/imgui_widgets.cpp third_party/imgui/backends/imgui_impl_vulkan.cpp runtime/*.c runtime/hle/*.c runtime/services/*.c runtime/nvn/*.c runtime/nvn/maxwell/*.c \
    runtime/nvn/vulkan/*.c runtime/nvn/vulkan/*.cpp $(find third_party/FidelityFX/sdk/src -name '*.cpp') runtime/ps5/*.c runtime/ps5/*.S runtime/platform/ps5.c \
    tools/gamelib_entry.c 2>/dev/null |
    grep -vE 'discord\.c|switch2_win\.c|switch2\.c|xinput_fallback\.c|updater\.c|sl_glue\.cpp')
# (the store version's in-memory linker and cache: only in it; its entry is compiled on the console instead)
if [[ $variant == linked ]]; then sources=$(printf '%s\n' $sources | grep -vE 'runtime/gamecode_')
else sources=$(printf '%s\n' $sources | grep -vE 'tools/gamelib_entry\.c'); fi
export cflags out root
one() {
    f=$1; o="$out/obj/${f//\//_}.o"
    case $f in *.c) std=-std=gnu11 ;; *.S) std= ;; *.mm) std="-x c++ -std=c++20" ;; *) std=-std=c++20 ;; esac
    case $f in tools/gamelib_entry.c) std="$std -DGAMELIB_MODULES=X(main)X(subsdk0)X(sdk)" ;; esac
    ffx=third_party/FidelityFX
    case $f in $ffx/*|runtime/nvn/vulkan/fsr3_ps5.cpp)  # (FSR 3.1: AMD's SDK)
        std="$std -w -include $ffx/ffx_compat.h -I$ffx/sdk/include -I$ffx/sdk/include/FidelityFX/gpu -I$ffx/sdk/src/components \
-I$ffx/sdk/src/shared -I$ffx/sdk/src/backends/shared -I$ffx/spirv" ;; esac
    [[ -f $o && $o -nt $f ]] && exit 0  # shortcut: no header dependencies; delete build/ps5/odyssey-rt after header edits
    # shellcheck disable=SC2086
    sh "$root/ps5/tooling/prospero-clang18" $std $cflags -c "$f" -o "$o" || { echo "FAIL $f" >&2; exit 1; }
}
export -f one
printf '%s\n' $sources | xargs -P "$(nproc)" -I{} bash -c 'one {}'
rm -f "$out/libodyssey-rt.a"
"$sdk/bin/llvm-ar" rcs "$out/libodyssey-rt.a" "$out"/obj/*.o
export PS5_RADV_ARCHIVE="$deps/radv/libvulkan_radeon.ps5.a"
export PS5_CFLAGS="$cflags"
# (--whole-archive: the runtime's RT_ON_RESET hooks and HLE tables are reached only through their sections)
export PS5_LINK_INPUTS="--gc-sections -z nostart-stop-gc --wrap=ps5_heap_malloc --wrap=ps5_heap_calloc \
--wrap=ps5_heap_memalign --wrap=ps5_heap_free \
--wrap=chdir --wrap=fopen --wrap=open --wrap=stat --wrap=lstat --wrap=mkdir --wrap=rename --wrap=remove --wrap=unlink \
--wrap=rmdir --wrap=realpath --wrap=ps5_getcwd --wrap=ps5_opendir --wrap=ps5_access --whole-archive $out/libodyssey-rt.a --no-whole-archive \
--start-group $gamecode $console_libs $deps/shaderc/lib/libshaderc_combined.a $deps/zstd/lib/libzstd.a \
$ffmpeg/lib/libavformat.a $ffmpeg/lib/libavcodec.a $ffmpeg/lib/libswscale.a $ffmpeg/lib/libavutil.a --end-group"
if [[ $variant == console ]]; then
    # the runtime symbols the game code is linked against on the console (build-title.sh, gen-gamecode-exports.py)
    export PS5_GAMECODE_EXPORTS=1 PS5_GAMECODE_EXPORT_MANIFEST=$root/runtime/gamecode_export_symbols.txt
    export PS5_GAMECODE_EXPORT_LIBS=$out/libodyssey-rt.a
fi
bash ps5/tools/build-title.sh $title "${console_sources[@]}" runtime/platform/main_ps5.c
# Beside the eboot, as the desktop release beside its exe (rt_resource): the system font substitute (runtime/hle/pl.c,
# nvn/kbprompts.c, the menu; Apache-2.0) and the renderer's shader data - which shaders the game draws, their variants
# and fills, the preparation's index and pipeline seed (nvn/vulkan/exec.c, device.c)
cp third_party/imgui/misc/fonts/Roboto-Medium.ttf runtime/nvn/vulkan/known_programs.txt data/pipeline-seed.bin.zst \
    data/shader-variants.bin data/shader-fills.bin data/prep-index.bin ps5/dist/$title/PPSA90310/
# FSR 2's shaders, compiled when it is first used (nvn/vulkan/fsr2.c)
rm -rf -- "ps5/dist/$title/PPSA90310/fsr2"
cp -r third_party/fsr2/shaders "ps5/dist/$title/PPSA90310/fsr2"
if [[ $variant == console ]]; then
    # What the console compiles the game code against (runtime/platform/gamecode_ps5.c INCLUDE_ROOT), with the
    # licences of the compiler and the disassembler in the title
    app=ps5/dist/$title/PPSA90310
    includes=$app/gamecode-include
    rm -rf -- "$includes"
    mkdir -p "$includes/runtime"
    cp runtime/cpu.h runtime/gamelib.h runtime/simd*.h tools/gamelib_entry.c "$includes/runtime/"
    cp runtime/hle/hle_symbols.txt "$includes/"
    cp -aL "$sdk/target/include" "$includes/include"
    cp -aL "$(clang-18 -print-resource-dir)/include" "$includes/clang-include"
    mkdir -p "$app/notices"
    cp "$llvm_src/llvm/LICENSE.TXT" "$app/notices/LLVM-LICENSE.txt"
    cp "$root/build/s9-cpp/deps/capstone-5.0.9/src/LICENSE.TXT" "$app/notices/Capstone-LICENSE.txt"
    cp "$root/build/s9-cpp/deps/capstone-5.0.9/src/LICENSE_LLVM.TXT" "$app/notices/Capstone-LLVM-LICENSE.txt"
fi

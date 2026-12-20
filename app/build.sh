#!/usr/bin/env bash
# Builds the PS5 program into output/PPSA98510, ready to copy to /data/homebrew.
#   PS5_PAYLOAD_SDK  the PS5 payload SDK
#   PS5_PACK_TOOLS   a folder with ps5-native-tool and libc.prx, built from app/native
#                    (both come from Mihawk's PS5_RetroArch, GPL-3.0)
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd); root=$(dirname -- "$here"); sdk=$PS5_PAYLOAD_SDK; tools=$PS5_PACK_TOOLS
payload=$root/output/lanparty-ps5.elf; [[ -f $payload ]] || { echo "Build PS5.MK first" >&2; exit 2; }
id=$(sed -n 's/.*LP_APP_ID *"\([A-Z0-9]*\)".*/\1/p' "$root/include/launch.h"); out=$root/output/$id; obj=$(mktemp -d); trap 'rm -rf -- "$obj"' EXIT
cc() { clang-18 -target x86_64-sie-ps5 -fvisibility-nodllstorageclass=default -isysroot "$sdk" "$@" -fno-stack-protector -fno-plt -femulated-tls -O2 -ffunction-sections -fdata-sections; }
objs=()
for f in main net draw plat_ps5; do
    cc -isystem "$sdk/target/include" -march=znver2 -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -Wno-format-zero-length -c "$here/src/$f.c" -o "$obj/$f.o"; objs+=("$obj/$f.o")
done
for f in app_crt app_cpp_runtime; do
    cc -isystem "$sdk/target/include/c++/v1" -isystem "$sdk/target/include" -std=c++20 -fno-exceptions -fno-rtti -Wall -Wextra -c "$here/native/$f.cpp" -o "$obj/$f.o"
done
"$sdk/bin/prospero-lld" -T "$here/native/ps5-pie.ld" -L "$here/native" --eh-frame-hdr --error-limit=0 --version-script "$here/native/app-symbols.map" \
    --exclude-libs=ALL -e _start -o "$obj/app.elf" "$obj/app_crt.o" "$obj/app_cpp_runtime.o" "${objs[@]}" --as-needed "$sdk"/target/lib/*.so
# Some names only link: on the console they would be empty.
nm -D --undefined-only "$obj/app.elf" | awk '$1=="U"{sub(/@.*/,"",$2);print $2}' | sort -u > "$obj/want"
for s in "$sdk"/target/lib/*.so; do case ${s##*/} in libkernel_sys.so|libScePosixForWebKit.so) ;; *) nm -D --defined-only "$s" 2>/dev/null | awk '{print $NF}' | sed 's/@.*//';; esac; done | sort -u > "$obj/have"
missing=$(comm -23 "$obj/want" "$obj/have"); [[ -z $missing ]] || { echo "Not on the console: $missing" >&2; exit 1; }
"$tools/ps5-native-tool" link --in "$obj/app.elf" --out "$obj/eboot.elf" --stub-dir "$sdk/target/lib" --module-sdk 0x02000009 --companion-sdk 0x08050001 --file-name eboot.elf
rm -rf -- "$out"; mkdir -p "$out/assets" "$out/sce_sys" "$out/sce_module"
"$tools/ps5-native-tool" self --sign --in "$obj/eboot.elf" --out "$out/eboot.bin" --magic 0x1D3D154F
"$tools/ps5-native-tool" self --inspect --file "$out/eboot.bin" | tail -5
cp "$tools/libc.prx" "$out/sce_module/"; cp "$here/sce_sys/icon0.png" "$out/sce_sys/"; python3 "$here/make_param.py" "$root/include/launch.h" "$out/sce_sys/param.json"
# home-screen background (BC7 DDS) that the PS5 shell shows while the tile is selected; ShadowMountPlus copies these to /user/appmeta/<id> at first registration
for p in pic0.dds pic1.dds; do [ -f "$here/sce_sys/$p" ] && cp "$here/sce_sys/$p" "$out/sce_sys/"; done
cp "$here/assets/art.bin" "$payload" "$root/output/lanparty-menu.elf" "$out/assets/"; cp "$root/LICENSE" "$root/NOTICE.txt" "$out/"
[ -f "$here/assets/background.bin" ] && cp "$here/assets/background.bin" "$out/assets/"
# CoD-x.sprx and DeadOps.sprx as their maker released them, with their licences. Left out when PLUGINS isn't set.
[[ -z ${PLUGINS:-} ]] || cp -r "$PLUGINS" "$out/assets/plugins"
echo "Imports: $(wc -l < "$obj/want"). Program: $(stat -c %s "$out/eboot.bin") bytes, in $out"

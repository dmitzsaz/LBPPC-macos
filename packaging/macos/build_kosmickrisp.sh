#!/bin/bash
# Builds KosmicKrisp (Mesa's Vulkan driver on Metal) for x86-64, as LBPPC-Game runs under Rosetta 2:
# Mesa at a fixed commit with packaging/macos/kosmickrisp/lbppc.patch, into $KOSMICKRISP_DIR
# (libvulkan_kosmickrisp.dylib and kosmickrisp_mesa_icd.json; build.sh copies them next to LBPPC-Game).
#
# Needs: brew install meson ninja pkgconf llvm spirv-llvm-translator; pip3 install mako packaging pyyaml.
# The patch: compute a draw needs inside a render pass (tessellation, geometry shader and unroll
# emulation) goes in a command buffer committed before that pass instead of ending its render encoder;
# fixes for host memory import, triangle fans with restart and the command pool; and macOS 27 betas
# lacking -[MTLTextureViewDescriptor setMinLOD:].
set -euo pipefail
cd "$(dirname "$0")"
here=$PWD
mesa_commit=da813a4ffeeb2a1f3cbb9a08e97bd09d87e24c5f
work=${KOSMICKRISP_WORK:-$HOME/LBPPC-deps/kosmickrisp}
out=${KOSMICKRISP_DIR:-$work/out}
src=$work/mesa
mkdir -p "$work" "$out"

for tool in git meson ninja pkg-config; do
    command -v "$tool" >/dev/null || { echo "Need $tool (brew install meson ninja pkgconf)." >&2; exit 1; }
done
brew=$(brew --prefix 2>/dev/null || echo /opt/homebrew)
# LLVM must be the version spirv-llvm-translator was built for (Homebrew may have moved llvm past it).
translator=$(pkg-config --modversion LLVMSPIRVLib 2>/dev/null || true)
[[ -n $translator ]] || { echo "Need spirv-llvm-translator (brew install spirv-llvm-translator)." >&2; exit 1; }
llvm_config=${LLVM_CONFIG:-}
for candidate in "$brew/opt/llvm@${translator%%.*}/bin/llvm-config" "$brew/opt/llvm/bin/llvm-config"; do
    if [[ -z $llvm_config && -x $candidate && $("$candidate" --version) == "${translator%%.*}".* ]]; then
        llvm_config=$candidate
    fi
done
[[ -n $llvm_config ]] || { echo "Need LLVM ${translator%%.*} for spirv-llvm-translator $translator (brew install llvm@${translator%%.*})." >&2; exit 1; }

if [[ ! -d $src/.git ]]; then
    git clone --filter=blob:none --no-checkout https://gitlab.freedesktop.org/mesa/mesa.git "$src"
fi
if [[ $(git -C "$src" rev-parse HEAD 2>/dev/null) != "$mesa_commit" ]]; then
    git -C "$src" fetch --filter=blob:none origin "$mesa_commit" 2>/dev/null || git -C "$src" fetch --filter=blob:none origin
    git -C "$src" checkout -f --detach "$mesa_commit"
fi
if ! git -C "$src" apply --reverse --check "$here/kosmickrisp/lbppc.patch" 2>/dev/null; then
    git -C "$src" checkout -f --detach "$mesa_commit"
    git -C "$src" apply "$here/kosmickrisp/lbppc.patch"
fi

common=(-Dplatforms=macos -Dvulkan-drivers=kosmickrisp -Dgallium-drivers= -Dopengl=false -Dzstd=disabled)
tools=$work/build-tools
target=$work/build-x86_64
# Host tools (mesa_clc and friends) first: they compile the driver's OpenCL shaders.
[[ -f $tools/build.ninja ]] || LLVM_CONFIG=$llvm_config meson setup "$tools" "$src" --buildtype=release \
    -Dinstall-mesa-clc=true -Dinstall-precomp-compiler=true "${common[@]}" > "$work/setup-tools.log"
LLVM_CONFIG=$llvm_config meson compile -C "$tools" mesa_clc vtn_bindgen2 kk_clc > "$work/build-tools.log"
# Homebrew's spirv-llvm-translator links to $brew/opt/llvm, which may be a newer LLVM than the one it
# was built for: mesa_clc then gets a private copy linked to the right one.
clc=$tools/src/compiler/clc/mesa_clc
llvm_lib=$("$llvm_config" --libdir)/libLLVM.dylib
spirv=$(otool -L "$clc" | awk '/libLLVMSPIRVLib/ {print $1}')
if [[ -n $spirv ]] && otool -L "$spirv" | grep -q "$brew/opt/llvm/lib/libLLVM.dylib" &&
   [[ $("$brew/opt/llvm/bin/llvm-config" --version 2>/dev/null) != $("$llvm_config" --version) ]]; then
    cp -f "$spirv" "$work/libLLVMSPIRVLib.dylib"
    chmod u+w "$work/libLLVMSPIRVLib.dylib"
    install_name_tool -id "$work/libLLVMSPIRVLib.dylib" \
        -change "$brew/opt/llvm/lib/libLLVM.dylib" "$llvm_lib" "$work/libLLVMSPIRVLib.dylib" 2>/dev/null
    codesign -f -s - "$work/libLLVMSPIRVLib.dylib" 2>/dev/null
    install_name_tool -change "$spirv" "$work/libLLVMSPIRVLib.dylib" "$clc" 2>/dev/null
    codesign -f -s - "$clc" 2>/dev/null
fi

export PATH=$tools/src/compiler/clc:$tools/src/compiler/spirv:$tools/src/kosmickrisp/clc:$PATH
export MACOSX_DEPLOYMENT_TARGET=26.0
[[ -f $target/build.ninja ]] || meson setup "$target" "$src" --buildtype=release \
    --cross-file="$here/kosmickrisp/mesa-x86_64.ini" --prefer-static -Dmesa-clc=system \
    -Dprecomp-compiler=system -Dspirv-tools=disabled "${common[@]}" > "$work/setup-x86_64.log"
meson compile -C "$target" vulkan_kosmickrisp kosmickrisp_mesa_icd > "$work/build-x86_64.log"

cp -f "$target/src/kosmickrisp/vulkan/libvulkan_kosmickrisp.dylib" "$out/"
sed 's|"library_path": ".*libvulkan_kosmickrisp.dylib"|"library_path": "./libvulkan_kosmickrisp.dylib"|' \
    "$target/src/kosmickrisp/vulkan/kosmickrisp_mesa_icd.x86_64.json" > "$out/kosmickrisp_mesa_icd.json"
echo "KosmicKrisp: $out"

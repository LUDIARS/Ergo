#!/usr/bin/env bash
# Debian 13 amd64. Supply the four source checkouts and an extracted sysroot.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
src=$(realpath "$here/../../..")
deps=$(realpath "${1:?expected dependency directory}")
out=$(realpath -m "${2:?expected build directory}")
while read -r name sha; do
    [[ $(git -C "$deps/$name" rev-parse HEAD) == "$sha" ]] || { echo "Wrong $name revision" >&2; exit 1; }
    git -C "$deps/$name" diff --quiet HEAD --
done < "$here/sources.lock"
usr="$deps/sysroot/usr"
lib="$usr/lib/x86_64-linux-gnu"
export PATH="$usr/bin:$PATH"
export LD_LIBRARY_PATH="$lib"
cmake -S "$src" -B "$out" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_FLAGS_RELEASE="-O0 -DNDEBUG" -DCMAKE_PROJECT_INCLUDE="$here/linux.cmake" \
    -DCMAKE_PREFIX_PATH="$usr" -Dglfw3_DIR="$lib/cmake/glfw3" \
    -DVulkan_LIBRARY=/usr/lib/x86_64-linux-gnu/libvulkan.so.1 -DVulkan_INCLUDE_DIR="$usr/include" \
    -DERGO_PACKAGES=pictor -DERGO_PACKAGE_SOURCE_DIR_PICTOR="$deps/Pictor" \
    -DERGO_RENDER_REQUIRE_REAL=ON -DERGO_BUILD_TESTS=ON -DERGO_BUILD_EXAMPLES=OFF \
    -DERGO_AUDIO_BACKEND=sonus -DERGO_SONUS_DIR="$deps/Sonus" -DSND_CODEC_OPUS=OFF \
    -DERGO_PORTUS_SOURCE_DIR="$deps/Portus/cpp" -DERGO_STUDIO_REQUIRE_WEB=ON \
    -DFETCHCONTENT_SOURCE_DIR_LORICA="$deps/Lorica" -DERGO_LORICA_INCLUDE_DIR="$deps/Lorica/include"
cmake --build "$out" -j4 --target ergo_studio test_studio_settings test_frame_composer test_studio_shell_text
ctest --test-dir "$out" --output-on-failure --no-tests=error -R '^test_(studio_settings|frame_composer|studio_shell_text)$'
# Ship app-relative resources. The signed Mesa ICD, Xvfb and font stay in the external sysroot.
pkg="$out/studio-capture"
mkdir -p "$pkg/lib"
cp -r "$out/studio"/{ergo_studio,domains,shaders,sdk} "$pkg/"
cp -L "$lib/libglfw.so.3" "$pkg/lib/"
cp "$usr/share/doc/libglfw3/copyright" "$pkg/lib/GLFW-copyright"
cp "$src/spec/capture/ergo-studio-vulkan.json" "$here"/{capture.py,sources.lock,debian.lock} "$pkg/"
readelf -d "$pkg/ergo_studio" | grep 'RUNPATH.*\[\$ORIGIN/lib\]$'
(
    cd "$pkg"
    export LC_ALL=C
    find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS
    sha256sum -c SHA256SUMS --quiet
    sha256sum ergo_studio SHA256SUMS
)
tar -C "$out" --sort=name --mtime=@0 --owner=0 --group=0 --numeric-owner \
    --mode='u+rwX,go+rX,go-w' -cf - studio-capture | gzip -n > "$out/studio-capture.tar.gz"
sha256sum "$out/studio-capture.tar.gz"
wc -c "$pkg/ergo_studio" "$out/studio-capture.tar.gz"

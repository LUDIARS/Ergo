#!/usr/bin/env bash
# Only unpack the pinned Debian packages already obtained by the operator.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
deps=$(realpath "${1:?expected dependency directory}")
mkdir -m700 "$deps/sysroot"
while read -r package version sha; do
    files=("$deps/deb/$package"_*.deb)
    [[ ${#files[@]} == 1 && -f ${files[0]} ]] || { echo "Expected one $package ($version)" >&2; exit 1; }
    printf '%s  %s\n' "$sha" "${files[0]}" | sha256sum --check -
    dpkg-deb -x "${files[0]}" "$deps/sysroot"
done < "$here/debian.lock"

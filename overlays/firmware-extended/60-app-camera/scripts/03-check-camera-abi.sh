#!/usr/bin/env bash
set -euo pipefail
rootfs=${1:?rootfs directory required}
prefix=${CROSS_COMPILE:-aarch64-linux-gnu-}
stock="$rootfs/usr/bin/unisrv"
shim="$rootfs/usr/local/lib/libv4l2-imposter.so"
needed=$("${prefix}readelf" -d "$stock")
if grep -Eq '\[librockit\.so[^]]*\]' <<< "$needed"; then
    echo 'Camera ABI: stock unisrv uses Rockit; the V4L2 camera adapter cannot own its capture device.' >&2
    exit 1
fi
imports=$("${prefix}nm" -D --undefined-only "$stock")
exports=$("${prefix}nm" -D --defined-only "$shim")
for symbol in v4l2_open v4l2_close v4l2_ioctl v4l2_mmap v4l2_munmap; do
    for table in "$imports" "$exports"; do
        if ! grep -Eq "[[:space:]]${symbol}(@[^[:space:]]+)?$" <<< "$table"; then
            echo "Camera ABI: missing stock import or adapter export: $symbol" >&2
            exit 1
        fi
    done
done
echo 'Camera ABI: stock V4L2 imports and all five capture hooks verified.'

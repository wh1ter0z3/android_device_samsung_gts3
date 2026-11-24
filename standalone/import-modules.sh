#!/bin/sh
# Puts the kernel's modules into out/modules/<version>/ for the vendor image
# (/vendor/lib/modules/<version>/, standalone.mk), from our kernel package
# (linux-postmarketos-qcom-msm8996-*.apk). Uncompressed (busybox's modprobe,
# which gsi-init uses, reads no zstd), with depmod's index.
# usage: standalone/import-modules.sh <kernel .apk>
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
APK=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
tar -xzf "$APK" -C "$W" 2>/dev/null || :
M=$(ls -d "$W"/lib/modules/*/ 2>/dev/null | head -n 1)
[ -n "$M" ] || { echo "no lib/modules in $1" >&2; exit 1; }
V=$(basename "$M")
find "$M" -name '*.ko.zst' -exec zstd -dq --rm {} \;
find "$M" -name '*.ko.xz' -exec xz -d {} \;
find "$M" -name '*.ko.gz' -exec gzip -d {} \;
rm -f "$M/build" "$M/source"
depmod -b "$W" "$V"
rm -rf "$HERE/out/modules"
mkdir -p "$HERE/out/modules"
cp -a "$M" "$HERE/out/modules/$V"
# The index ueventd reads (modalias_handling: modules for devices that appear
# while Android runs): flat, in /vendor/lib/modules itself, with paths into
# the version's tree
mkdir -p "$HERE/out/modules-index"
sed -e "s#^kernel/#$V/kernel/#" -e "s# kernel/# $V/kernel/#g" "$M/modules.dep" > "$HERE/out/modules-index/modules.dep"
cp "$M/modules.alias" "$M/modules.softdep" "$HERE/out/modules-index/"
echo "modules $V: $(find "$HERE/out/modules/$V" -name '*.ko' | wc -l)"

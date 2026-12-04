#!/bin/sh
# Copyright (C) 2026 The gts3lwifi-mainline project
# SPDX-License-Identifier: Apache-2.0
#
# Adds the tablet's own TrustZone HALs to our vendor image, taken from the
# user's stock firmware, with the rc files and VINTF fragments that turn them
# on:
#  - fingerprint: Samsung's legacy HAL (libbauthserver and its sensor
#    libraries) under LineageOS's AIDL HAL, and the fingerprint feature;
#  - keystore and gatekeeper: Samsung's keystore.mdfpp.so and
#    gatekeeper.mdfpp.so (the skeymast app) under AOSP's keymaster 3.0 and
#    gatekeeper 1.0 HIDL HALs. They replace the software KeyMint and
#    Gatekeeper, whose rc, VINTF fragments and APEX are removed. Keys made
#    by one can't be used by the other: Android's data must be new (wiped)
#    when this is added to, or removed from, an installed system.
# Nothing of Samsung's is in this repository or in the vendor image we
# publish; the open parts (the HALs above, our libQSEEComAPI, the policy) are
# always in the image and stay idle without these files.
#
# usage: gts3-tzkit.sh <vendor.img> <stock system>
#   vendor.img    our vendor image (raw ext4, not sparse), changed in place
#   stock system  the stock system partition: a directory (mounted, or
#                 unpacked) or a raw ext4 image (simg2img system.img.lz4's
#                 output). The Tab S3's stock Android 9 keeps its vendor
#                 files in system/vendor.
# Needs debugfs (e2fsprogs).
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
IMG=$1
SRC=$2
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

# Samsung's legacy fingerprint HAL: what libbauthserver needs, all 64-bit
FP_LIBS="libbauthserver.so libbauthtzcommon.so libegis_fp_normal_sensor_test.so
libgf_in_system_lib.so libqfp_sensortest.so libsynaFpSensorTestNwd.so"

# stock file <path under the stock vendor dir> -> $W/<basename>
get() {
	if [ -d "$SRC" ]; then
		for d in "$SRC/vendor" "$SRC/system/vendor"; do
			[ -f "$d/$1" ] && { cp "$d/$1" "$W/"; return 0; }
		done
	else
		for d in /vendor /system/vendor; do
			debugfs -R "dump -p $d/$1 $W/$(basename "$1")" "$SRC" 2>/dev/null
			[ -s "$W/$(basename "$1")" ] && return 0
			rm -f "$W/$(basename "$1")"
		done
	fi
	echo "not in the stock system: vendor/$1" >&2
	return 1
}

# Samsung's keymaster and gatekeeper modules (ro.hardware.keystore and
# ro.hardware.gatekeeper = mdfpp)
KM_LIBS="libkeymaster_mdfpp.so libkeymaster_helper.so"
KM_HW="keystore.mdfpp.so gatekeeper.mdfpp.so"

for f in $FP_LIBS $KM_LIBS; do get "lib64/$f"; done
for f in $KM_HW; do get "lib64/hw/$f"; done

# debugfs script: each file root-owned, 0644, with its SELinux label
printf 'u:object_r:vendor_file:s0\0' > "$W/l-vendor"
printf 'u:object_r:vendor_configs_file:s0\0' > "$W/l-configs"
put() { # <source> <dir in the image> <label>
	n=$(basename "$1")
	cat >> "$W/cmds" <<-EOF
	cd $2
	rm $n
	write $1 $n
	sif $n uid 0
	sif $n gid 0
	sif $n mode 0100644
	ea_set -f $W/l-$3 $n security.selinux
	EOF
}
: > "$W/cmds"
for f in $FP_LIBS $KM_LIBS; do put "$W/$f" /lib64 vendor; done
for f in $KM_HW; do put "$W/$f" /lib64/hw vendor; done
put "$HERE/android.hardware.biometrics.fingerprint-service.samsung.rc" /etc/init configs
put "$HERE/android.hardware.biometrics.fingerprint-service.samsung.xml" /etc/vintf/manifest configs
put "$HERE/android.hardware.fingerprint.xml" /etc/permissions configs
put "$HERE/android.hardware.keymaster@3.0-service.gts3.rc" /etc/init configs
put "$HERE/android.hardware.gatekeeper@1.0-service.gts3.rc" /etc/init configs
put "$HERE/gts3-tz-hidl.xml" /etc/vintf/manifest configs
# the software KeyMint (with its secure clock and shared secret) and
# Gatekeeper go: two providers of one HAL make servicemanager reject the
# whole manifest
for f in /etc/init/android.hardware.security.keymint-service.nonsecure.rc \
	/etc/vintf/manifest/android.hardware.security.keymint-service.xml \
	/etc/vintf/manifest/android.hardware.security.secureclock-service.xml \
	/etc/vintf/manifest/android.hardware.security.sharedsecret-service.xml \
	/apex/com.android.hardware.gatekeeper.nonsecure.apex; do
	echo "rm $f" >> "$W/cmds"
done
debugfs -w -f "$W/cmds" "$IMG" >/dev/null 2>"$W/err" || { cat "$W/err" >&2; exit 1; }
# debugfs reports a missing file on rm, nothing else is expected
if grep -v -e 'File not found by ext2_lookup' -e '^debugfs ' "$W/err" | grep -q .; then
	grep -v -e 'File not found by ext2_lookup' -e '^debugfs ' "$W/err" >&2
	exit 1
fi
echo "fingerprint, keystore and gatekeeper HALs added to $IMG"

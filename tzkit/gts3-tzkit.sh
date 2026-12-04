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
#    when this is added to, or removed from, an installed system;
#  - Widevine L1: the stock Android 9 HIDL service (32-bit) with its own
#    libraries in /vendor/lib/widevine, and qseecomd with its listeners
#    (64-bit, /vendor/lib64/qseecomd). Our libQSEEComAPI, libcpion and
#    libgts3efs (EFS for the keybox) are always in the image.
# Nothing of Samsung's or Qualcomm's is in this repository or in the vendor
# image we publish; the open parts (the HALs above, our libraries, the
# policy) are always in the image and stay idle without these files.
#
# usage: gts3-tzkit.sh <vendor.img> <stock system>
#   vendor.img    our vendor image (raw ext4, not sparse), changed in place
#   stock system  the stock system partition: a directory (mounted, or
#                 unpacked) or a raw ext4 image (simg2img system.img.lz4's
#                 output). The Tab S3's stock Android 9 keeps its vendor
#                 files in system/vendor.
# Needs debugfs (e2fsprogs) and patchelf (or $PATCHELF).
set -eu
PATCHELF=${PATCHELF:-patchelf}
command -v "$PATCHELF" >/dev/null || { echo "needs patchelf" >&2; exit 1; }
HERE=$(cd "$(dirname "$0")" && pwd)
IMG=$1
SRC=$2
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT

# stock file <path from the system partition's root> -> $W/<set>/<basename>
get() { # <set> <path>
	mkdir -p "$W/$1"
	out=$W/$1/$(basename "$2")
	if [ -d "$SRC" ]; then
		for d in "$SRC" "$SRC/system"; do
			[ -f "$d/$2" ] && { cp "$d/$2" "$out"; return 0; }
		done
	else
		for d in "" /system; do
			debugfs -R "dump -p $d/$2 $out" "$SRC" 2>/dev/null
			[ -s "$out" ] && return 0
			rm -f "$out"
		done
	fi
	echo "not in the stock system: $2" >&2
	return 1
}

# Samsung's legacy fingerprint HAL: what libbauthserver needs, all 64-bit
FP_LIBS="libbauthserver.so libbauthtzcommon.so libegis_fp_normal_sensor_test.so
libgf_in_system_lib.so libqfp_sensortest.so libsynaFpSensorTestNwd.so"
# Samsung's keymaster and gatekeeper modules (ro.hardware.keystore and
# ro.hardware.gatekeeper = mdfpp)
KM_LIBS="libkeymaster_mdfpp.so libkeymaster_helper.so"
KM_HW="keystore.mdfpp.so gatekeeper.mdfpp.so"
# Widevine: the 32-bit service's libraries, Android 9's own (only the
# platform's libc, libm and libdl come from the system)
WV_SYS="android.hardware.drm@1.0.so android.hardware.drm@1.1.so
android.hidl.memory.token@1.0.so android.hidl.memory@1.0.so libbase.so
libbinder.so libc++.so libcutils.so libhidlbase.so libhidlmemory.so
libhidltransport.so libhwbinder.so libicuuc.so liblog.so
libprotobuf-cpp-lite.so libutils.so libvndksupport.so libxml2.so
vendor.display.config@1.0.so"
WV_VENDOR="libdiag.so libdrmfs.so libhdcpsrm.so liboemcrypto.so libwvhidl.so"
# qseecomd's listeners (no secure UI), 64-bit
QSD_VENDOR="libdrmfs.so libdrmtime.so libGPreqcancel.so libGPreqcancel_svc.so
libqisl.so librpmb.so libssd.so libStDrvInt.so libtime_genoff.so libdiag.so"
QSD_SYS="libxml2.so libicuuc.so"

for f in $FP_LIBS $KM_LIBS; do get lib64 "vendor/lib64/$f"; done
for f in $KM_HW; do get hw64 "vendor/lib64/hw/$f"; done
for f in $WV_SYS; do get wv "lib/$f"; done
for f in $WV_VENDOR; do get wv "vendor/lib/$f"; done
get wvbin vendor/bin/hw/android.hardware.drm@1.1-service.widevine
# Android 9's HIDL memory mapper (passthrough), for the shared buffers the
# framework hands the plugin to decrypt
get wvhw lib/hw/android.hidl.memory@1.0-impl.so
for f in $QSD_VENDOR; do get qsd "vendor/lib64/$f"; done
for f in $QSD_SYS; do get qsd "lib64/$f"; done
get qsdbin vendor/bin/qseecomd

# Fixups (as LineageOS does for blobs): init's domain transition makes the
# linker ignore LD_LIBRARY_PATH and LD_PRELOAD, so Widevine's and qseecomd's
# own library directories go into their DT_RUNPATH, and qseecomd gets our
# libgts3efs (/efs for its file listener) as its first DT_NEEDED.
for f in "$W"/wv/* "$W"/wvbin/* "$W"/wvhw/*; do "$PATCHELF" --set-rpath /vendor/lib/widevine "$f"; done
# The service's Android 9 libhidltransport looks for passthrough HALs (the
# memory mapper) in /vendor/lib/hw, where our vendor's own Android 15 mapper
# is; its copy looks in /vendor/lib/wv instead (same length), where Android
# 9's goes.
perl -0777 -pi -e '$n = s|/vendor/lib/hw/|/vendor/lib/wv/|g; die "libhidltransport: no /vendor/lib/hw/\n" unless $n' "$W/wv/libhidltransport.so"
for f in "$W"/qsd/* "$W"/qsdbin/*; do "$PATCHELF" --set-rpath /vendor/lib64/qseecomd "$f"; done
"$PATCHELF" --add-needed libgts3efs.so "$W/qsdbin/qseecomd"

# debugfs script: each file root-owned, with its mode and SELinux label
label() { printf 'u:object_r:%s:s0\0' "$1" > "$W/l-$1"; }
for l in vendor_file vendor_configs_file hal_drm_default_exec tee_exec; do label $l; done
: > "$W/cmds"
put() { # <source> <dir in the image> <label> [mode]
	n=$(basename "$1")
	cat >> "$W/cmds" <<-EOF
	cd $2
	rm $n
	write $1 $n
	sif $n uid 0
	sif $n gid ${5:-0}
	sif $n mode ${4:-0100644}
	ea_set -f $W/l-$3 $n security.selinux
	EOF
}
mkd() { # <dir in the image> (parent exists)
	cat >> "$W/cmds" <<-EOF
	mkdir $1
	sif $1 uid 0
	sif $1 gid 2000
	sif $1 mode 040755
	ea_set -f $W/l-vendor_file $1 security.selinux
	EOF
}
for f in "$W"/lib64/*; do put "$f" /lib64 vendor_file; done
for f in "$W"/hw64/*; do put "$f" /lib64/hw vendor_file; done
mkd /lib/widevine
for f in "$W"/wv/*; do put "$f" /lib/widevine vendor_file; done
put "$W/wvbin/android.hardware.drm@1.1-service.widevine" /bin/hw hal_drm_default_exec 0100755 2000
mkd /lib/wv
for f in "$W"/wvhw/*; do put "$f" /lib/wv vendor_file; done
mkd /lib64/qseecomd
for f in "$W"/qsd/*; do put "$f" /lib64/qseecomd vendor_file; done
put "$W/qsdbin/qseecomd" /bin tee_exec 0100755 2000
for f in android.hardware.biometrics.fingerprint-service.samsung.rc \
	android.hardware.keymaster@3.0-service.gts3.rc \
	android.hardware.gatekeeper@1.0-service.gts3.rc \
	android.hardware.drm@1.1-service.widevine.rc; do
	put "$HERE/$f" /etc/init vendor_configs_file
done
for f in android.hardware.biometrics.fingerprint-service.samsung.xml \
	gts3-tz-hidl.xml gts3-widevine.xml; do
	put "$HERE/$f" /etc/vintf/manifest vendor_configs_file
done
put "$HERE/android.hardware.fingerprint.xml" /etc/permissions vendor_configs_file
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
# debugfs reports a missing file on rm and an existing directory on mkdir
if grep -v -e 'File not found by ext2_lookup' -e 'Ext2 directory already exists' -e '^debugfs ' "$W/err" | grep -q .; then
	grep -v -e 'File not found by ext2_lookup' -e 'Ext2 directory already exists' -e '^debugfs ' "$W/err" >&2
	exit 1
fi
echo "fingerprint, keystore, gatekeeper and Widevine HALs added to $IMG"

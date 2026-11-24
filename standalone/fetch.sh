#!/bin/sh
# Downloads what lock.txt pins into out/ and checks each file's sha256: the
# open firmware and the static busybox of the vendor image's standalone parts
# (standalone.mk). Run once before the build; again after lock.txt changes.
# usage: standalone/fetch.sh
set -eu
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=$HERE/out
mkdir -p "$OUT"
grep -v '^#' "$HERE/lock.txt" | grep . | while read -r sum file url; do
	f=$OUT/$file
	if [ -f "$f" ] && echo "$sum  $f" | sha256sum -c --status; then
		continue
	fi
	mkdir -p "$(dirname "$f")"
	curl -sfL --retry 3 -o "$f.part" "$url" || { echo "download failed: $url" >&2; exit 1; }
	echo "$sum  $f.part" | sha256sum -c --status ||
		{ echo "wrong sha256: $file (from $url); lock.txt out of date?" >&2; rm -f "$f.part"; exit 1; }
	mv "$f.part" "$f"
	echo "got $file"
done
# linux-firmware's generic QCA6174 board data, compressed: the plain name is
# the link to Samsung's (firmware-links.sh), and the kernel tries the .zst
# name only when that link leads nowhere (no Samsung board data on the tablet)
G=$OUT/firmware/ath10k/QCA6174/hw3.0
zstd -q -19 -f "$G/board-generic.bin" -o "$G/board.bin.zst"
# Alpine's package is a tar.gz stream: the binary only
tar -xzf "$OUT/busybox-static.apk" -C "$OUT" bin/busybox.static 2>/dev/null
mv "$OUT/bin/busybox.static" "$OUT/busybox" && rmdir "$OUT/bin"
echo "standalone/out ready"

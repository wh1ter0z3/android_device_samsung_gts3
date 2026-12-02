#!/vendor/bin/sh
# Copyright (C) 2026 The gts3lwifi-mainline project
# SPDX-License-Identifier: Apache-2.0
#
# The clock across reboots. The PMIC's RTC keeps counting while the tablet is
# off, but Linux can't set it (rtc-pm8xxx without allow-set-time), so it reads
# seconds since its last reset. Once Android's time is set (network or by
# hand: the offset from the RTC moves by more than 2 s), store the offset
# here; gsi-init adds it to the RTC at the next boot (and shares it with
# postmarketOS through the boot partition's /gts3/clock).

R=/sys/class/rtc/rtc0/since_epoch
F=/data/vendor/gts3/clock
MIN=1790000000	# 2026-09: no time before this is right

base=$(( $(date -u +%s) - $(cat $R) ))
while :; do
	sleep 60
	rtc=$(cat $R) || continue
	now=$(date -u +%s)
	off=$((now - rtc))
	d=$((off - base))
	[ $d -gt 2 ] || [ $d -lt -2 ] || continue
	[ $now -ge $MIN ] || continue
	echo "offset=$off" > $F.new && mv $F.new $F && base=$off
done

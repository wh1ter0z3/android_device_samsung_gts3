# LiveDisplay (LineageOS) for the Tab S3's mDNIe

`interfaces/`: the `vendor.lineage.livedisplay` AIDL interface, from
LineageOS/android_hardware_lineage_interfaces (lineage-24.0, 35a8a23,
Apache-2.0), unchanged but for the build file. `samsung/`: LineageOS's
sysfs HAL for Samsung panels on Qualcomm (android_hardware_samsung
lineage-24.0, d602e62, aidl/livedisplay, the qcom variant, Apache-2.0);
the sources are unchanged, the build file, rc and VINTF fragment are
written for this device. It drives /sys/class/mdnie/mdnie and
/sys/class/lcd/panel/power_reduce, which the mainline panel driver
(kernel patch 0249) exposes with the downstream names: display modes (Samsung's screen
modes, Adaptive = stock's default), sunlight mode, colour calibration,
adaptive backlight (ACL). Under LineageOS Settings > Display > LiveDisplay.

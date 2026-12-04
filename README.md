# Galaxy Tab S3 vendor (mainline kernel, Android 15)

An open vendor image for the Galaxy Tab S3 (SM-T820 `gts3lwifi`, SM-T825
`gts3llte`, MSM8996) on the mainline Linux kernel 7.3, for unmodified Android
system images (GSIs): AOSP/TrebleDroid, LineageOS, OneUI ports.

- **Vendor only.** No boot, recovery or system image is built here: lk2nd and
  our boot ramdisk (gsi-init, in `gsi/` of wh1ter0z3/gts3lwifi-mainline) start
  Android with the system image the user downloads, this vendor image, and
  `/data`, all files on the userdata partition.
- **Open source only.** Nothing from Samsung or Qualcomm is in this tree or
  in the image it builds. The tablet's own firmware (GPU zap shader, Venus,
  ADSP, SLPI, Wi-Fi board data, ...) stays on its partitions; gsi-init mounts
  them read only. The tablet's own TrustZone HALs (fingerprint, keystore,
  gatekeeper, Widevine) are added to the image at install time from the
  user's stock firmware by `tzkit/gts3-tzkit.sh`; without them the image
  uses the software KeyMint, Gatekeeper and ClearKey.
- **SELinux enforcing**, with a vendor policy that names only public types.
- **No system-side changes.** A GSI is used as it is, so everything the vendor
  needs is on the vendor side. `patches/` holds the few changes to AOSP sources,
  all vendor side.
- **Android 15 vendor (target-level 202404)**, presented to GSIs as VNDK 34 so
  that Android 15, 16 and 17 system images boot on it.

Built on the shoulders of SamuraiArtem's Galaxy J5 2016 tree (mainline
MSM8916, LineageOS 22), the first to run GSIs on a mainline-kernel vendor of
this kind; see NOTICE for what comes from it.

## What is in it

| Part | Implementation |
|---|---|
| GPU | upstream Mesa 26.3 freedreno (EGL, GLES 3.1) |
| Display | drm_hwcomposer (AIDL composer3) on MDP5 |
| Buffers | minigbm, msm backend (allocator AIDL, mapper 5) |
| Video | Venus through AOSP's v4l2_codec2, our AIDL service: H.264, HEVC, VP9, VP8 decode (up to 4K), H.264 encode |
| Audio | AIDL default HAL on the q6 card: speakers (Samsung's speaker tuning re-created as an open filter, `audio/speaker`), built-in mics, headphone jack and headset mic routes |
| Wi-Fi | wpa_supplicant/hostapd on nl80211 (ath10k), no vendor Wi-Fi HAL |
| Bluetooth | AIDL HAL on the HCI user channel (QCA6174) |
| Battery | our health HAL (`hal/health`), with Samsung's ISehHealth for OneUI |
| Lights | our lights HAL (`hal/lights`): backlight, touch key LED |
| Sensors | AOSP's AIDL multihal with our IIO sub-HAL (`hal/sensors`): accelerometer, gyroscope, magnetometer, light, from the SLPI |
| Camera | libcamera 0.8.0 (Nura's patch series plus `camera/libcamera-patches/01xx`) with its Android HAL3 module under STMicroelectronics' AIDL provider: IMX258 rear (autofocus), S5K5E3 front; preview and JPEG together from one software-ISP stream (rear ~8 fps preview with a 13 MP JPEG stream, front ~14 fps) |
| GNSS | our AIDL HAL (`hal/gnss`) on the modem DSP's QMI LOC service; Linaro's rmtfs and tqftpserv run the modem. NMEA and engine tested indoors; a fix at a window still to test |
| USB | AOSP port HAL and our gadget HAL (`usb/gadget`) on a configfs gadget: adb, file transfer (MTP), PTP, MIDI, tethering (NCM); needs kernel r19+ (the android_usb class); stays awake while a computer is connected, as stock |
| Power, thermal | Pixel's libperfmgr power HAL (`power/powerhint.json`: touch, launch and rendering boosts) and Pixel's thermal HAL (`thermal/`: CPU, GPU, PMIC and battery zones, a skin estimate) |
| Clock | `gts3-clockd`: the RTC can't be set, so the offset to the real time is kept and shared with Nura through gsi-init |
| TrustZone | the tablet's own apps on the mainline qseecom driver through our open `libQSEEComAPI` and `libcpion` (`qseecom/`) |
| Security | with tzkit: hardware keystore (AOSP keymaster 3.0 over Samsung's `keystore.mdfpp.so`, keystore2 through km_compat) and gatekeeper (gatekeeper 1.0 over `gatekeeper.mdfpp.so`); without: software KeyMint and Gatekeeper |
| Fingerprint | with tzkit: LineageOS's AIDL HAL (`hal/fingerprint`) over Samsung's legacy one, Egis ET510 in the Home key |
| DRM | with tzkit: Widevine L1 (Samsung's Android 9 drm@1.1 HIDL service and qseecomd, our drm@1.2 factory in front of it, `hal/drmshim`, for Android 10+'s security level queries); always ClearKey |
| OneUI | stand-ins for Samsung HALs its system_server waits for (`hal/samsung`) |

## Status: LineageOS 23.2 GSI (Android 16), SELinux enforcing

Tested 2026-12-02..04 on an SM-T820 board without its panel (the display is
a virtual one), Android on the microSD card, kernel linux r29, MisterZtr's
LineageOS 23.2 GSI (TrebleDroid based):

| | State |
|---|---|
| Boot, stability | about a minute to adb; 25,000-event monkey soak and 33 h uptime without a crash or ANR |
| Deep sleep | 0.8 % awake over 25 h on battery |
| GPU, hardware video | Mesa freedreno; H.264, HEVC, VP8, VP9 decode, H.264 encode |
| Audio | speakers with the stock-like tuning, built-in mics |
| Wi-Fi, Bluetooth | 5 GHz with the country from the tablet's sales code; Bluetooth on |
| Sensors, GNSS, cameras | 4 sensors; GNSS HAL running; both cameras take photos |
| Battery, power, thermal, clock | level and charging; boosts; 9 thermal sensors; right time from boot |
| Fingerprint | enrolled in Settings, unlocks the lock screen |
| Keystore, gatekeeper | keys in TrustZone (kept across reboots); PIN checked in TrustZone |
| Widevine | L1 (systemId 7176, HDCP 2.2), provisioned and licensed by Google's servers; Google's Widevine test streams play in ExoPlayer, SD and HD, on the hardware decoder with no dropped frames, and in Firefox (which asks for L3). Licences that demand hardware-secure decoding (GTS_HW_SECURE_ALL/_DECODE) fail after the clear intro: the secure video path (decrypt to protected memory, Venus secure mode) doesn't exist on mainline for MSM8996 |

Not tested yet: the panel, touch and S-Pen (on a tablet with a screen),
headphones, Bluetooth pairing, MTP, a GNSS fix, auto-brightness, LTE on the
SM-T825. Not done: the hall sensor (cover), Bluetooth audio offload, Vulkan
(turnip on a5xx), camera speed (a GPU software ISP).

Lessons from testing over adb: on new `/data` Android 16 puts adb in trade-in
mode until setup is completed, and switching between the software and the
hardware keystore needs new `/data` (keys made by one don't open in the
other).

## Building

On a Linux PC with 64 GB of RAM or more and 300 GB free (or a cloud machine),
Ubuntu 22.04, the AOSP build packages, plus `meson`, `mako` and `ply` for Mesa:

```bash
repo init -u https://android.googlesource.com/platform/manifest -b android-15.0.0_r36 --depth=1
mkdir -p .repo/local_manifests && cp <this tree>/manifests/gts3.xml .repo/local_manifests/
repo sync -c -j8 --no-tags
mkdir -p device/samsung && cp -a <this tree> device/samsung/gts3
device/samsung/gts3/patches/apply.sh
device/samsung/gts3/standalone/fetch.sh
device/samsung/gts3/standalone/import-modules.sh linux-postmarketos-qcom-msm8996-<version>.apk
source build/envsetup.sh
lunch aosp_gts3-bp1a-userdebug
m vendorimage
```

`out/target/product/gts3/vendor.img` (sparse; `simg2img` gives the raw image
the installer takes). The tablet's own TrustZone HALs go in at install time,
from the user's stock system partition (a directory or a raw ext4 image),
with debugfs and patchelf:

```bash
device/samsung/gts3/tzkit/gts3-tzkit.sh vendor.img stock-system.img
``` It holds what gsi-init needs on a tablet without pmOS
(`standalone/`): the kernel's modules of the package given to
`import-modules.sh` (the same kernel as the boot image), the open firmware and
a static busybox pinned in `standalone/lock.txt`, gts3-bdaddr and the links to
the tablet's own firmware on its partitions.

First-build checks (unknowns until the tree has been built once):
- upstream Mesa beside AOSP's `external/mesa3d` (gfxstream subset, no name
  clashes): settled on the first build;
- the J5 patches were made on LineageOS 22.0 and may need rebasing;
- health HAL v1 at target-level 202404 (else v3);
- the release config: `bp1a` on android-15.0.0_r36.

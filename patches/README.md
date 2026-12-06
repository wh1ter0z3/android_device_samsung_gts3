# Vendor-side patches

Changes to AOSP sources that only end up in the vendor image (or, for
`build/make`, only in how the vendor image is built): a GSI's system image is
never modified, so nothing here may be needed on the system side.

Most of them come from SamuraiArtem's
[android_patches_j5xnlte](https://github.com/SamuraiArtem/android_patches_j5xnlte)
(Galaxy J5 2016 on mainline MSM8916, LineageOS 22.0, Apache-2.0), taken as they
are; they were written against LineageOS 22.0 and may need rebasing on AOSP 15.

| Patch | Project | What for |
|---|---|---|
| pending-02 | external/drm_hwcomposer | MDP5: plane flattening, VSync worker fixes, solid fill (the same display controller as ours). Made for LineageOS 22's copy; doesn't apply to AOSP 15's yet: rebased for the real-screen phase |
| 03 (audio part) | hardware/interfaces | AIDL default audio HAL: service registration retries, the effects configuration in its APEX. (AOSP 15 already picks the PCM from the device port's address and labels the software Gatekeeper, so those hunks are gone). Ours on top: the built-in speakers' sound (StreamPrimary runs `audio/speaker`, the stock firmware's speaker processing re-created from measurements, the same code as postmarketOS's LADSPA plugin) on speaker output only; and no emulator pacing on real hardware (it slept after each blocking ALSA write and dropped the next buffer whenever it fell behind: audible gaps) |
| 04 (ours) | hardware/interfaces | AIDL Bluetooth HAL: unblock rfkill before binding the HCI user channel. AOSP blocks it there, and mainline Linux refuses to open an rfkilled controller (ERFKILL), so Bluetooth never came up (found on the T820, 2026-11-16) |
| 05 | external/minigbm | the msm backend's AIDL allocator service and mapper; on top: protected buffers (secure video) from the content-protection dma-buf heaps, BLOB from qcom,cp-bitstream (a secure decoder's input) and NV12 from qcom,cp-pixel (its frames), imported for a GEM handle, linear |
| 09 | system/media | ALSA device proxy (libalsautils, used by the audio HAL); ours on top: silence on underrun; the stream keeps the period size the driver chose (tinyalsa 2.x); and when the driver refuses the period, one more try with the largest whole multiple of its smallest period (the q6 capture front ends take 480 or 960 frames, not 1024: no microphone otherwise) |
| 14 | external/libdrm | root headers for vendor modules |
| 16 | external/tinyalsa | tinymix and friends on the vendor partition |
| 17 (ours) | external/v4l2_codec2 | Decoder: AOSP 15 asks for the CAPTURE format before any bitstream (for an ARCVM workaround) and gave up when Venus answered EINVAL, so no hardware decoding; now it carries on without that. Decoding into byte buffers: AIDL bufferpool blocks accepted (the plugin knew only HIDL ones) and no crash on a basic-pool block. Decoding into a surface: IGBA blocks accepted (Android 15+ hands an AIDL HAL's surface buffers through IGraphicBufferAllocator, which the plugin didn't know). Encoder: input buffers also CPU-readable, else the RGB-to-NV12 converter can't map an input surface's frames (screen recording failed). Levels: the V4L2-to-Codec2 level table guarded H.264 5.1-6.2 and all VP9 levels with `#ifdef` on enum values (always false), so the decoders reported H.264 up to 5.0 and players sent 4K and other level 5.1 H.264 to the software decoder; and the HEVC decoder asked the driver for VP9's levels. Secure decoders: the driver's secure session control, their parameter sets not queued (the DRM HAL puts them in front of the next picture, see hal/drmshim), and the store maps protected dma-buf usage to the heap ro.vendor.v4l2_codec2.secure_heap names |
| 18 (ours) | external/tinyalsa_new | `pcm_set_config()` asks for a minimum period size, but computed the buffer size and the default start/stop thresholds from the requested one. The q6 DSP rounds 1024 frames up to 1440, so the stop threshold (4096) sat below the real buffer (5760): the stream stopped on every write, and the speakers only crackled (found on the T820 with LineageOS 23.2, 2026-12-02) |
| 19 | external/drm_hwcomposer | protected buffers (secure video) never on a display plane: the display reads them only through a secure pipe, which it doesn't drive yet (a read through a normal one resets the SoC); SurfaceFlinger composes them (black) |

Not taken from that series: his Mesa (we use upstream Mesa 26), and every
system-side change (system/core, frameworks/*, linkerconfig, recovery,
Connectivity, build/soong).

`./apply.sh [--check] [<aosp top>]`

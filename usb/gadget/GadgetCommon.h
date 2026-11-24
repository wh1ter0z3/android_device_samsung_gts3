/*
 * Copyright (C) 2020 The Android Open Source Project
 * Copyright (C) 2026 The gts3lwifi-mainline project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// The configfs helpers of hardware/google/pixel/usb (CommonUtils), without
// Pixel's statistics: what MonitorFfs and our gadget HAL need.

#ifndef GTS3_USB_GADGET_COMMON_H_
#define GTS3_USB_GADGET_COMMON_H_

#include <android-base/file.h>
#include <android-base/unique_fd.h>

#include <string>

namespace android {
namespace hardware {
namespace gts3 {
namespace usb {

using ::android::base::WriteStringToFile;

constexpr int kBufferSize = 512;
constexpr int kMaxFilePathLength = 256;
constexpr int kEpollEvents = 10;
constexpr bool kDebug = false;
constexpr int kDisconnectWaitUs = 100000;
constexpr int kPullUpDelay = 500000;
constexpr int kShutdownMonitor = 100;

// The UDC of MSM8996's USB controller (dwc3), as /sys/class/udc names it
constexpr char kGadgetName[] = "6a00000.usb";

#define GADGET_PATH "/config/usb_gadget/g1/"
#define PULLUP_PATH GADGET_PATH "UDC"
#define VENDOR_ID_PATH GADGET_PATH "idVendor"
#define PRODUCT_ID_PATH GADGET_PATH "idProduct"
#define DEVICE_CLASS_PATH GADGET_PATH "bDeviceClass"
#define DEVICE_SUB_CLASS_PATH GADGET_PATH "bDeviceSubClass"
#define DEVICE_PROTOCOL_PATH GADGET_PATH "bDeviceProtocol"
#define DESC_USE_PATH GADGET_PATH "os_desc/use"
#define OS_DESC_PATH GADGET_PATH "os_desc/b.1"
#define CONFIG_PATH GADGET_PATH "configs/b.1/"
#define FUNCTIONS_PATH GADGET_PATH "functions/"
#define FUNCTION_NAME "function"
#define FUNCTION_PATH CONFIG_PATH FUNCTION_NAME
// Unbinding: a mainline kernel only takes an empty name (Android kernels also
// take "none", which mainline looks up as a UDC called "none" and fails,
// leaving the gadget bound)
#define UNBIND "\n"
#define UDC_PATH "/sys/class/udc/6a00000.usb/"
#define SPEED_PATH UDC_PATH "current_speed"

// Adds the given fd to the epollfd(epfd).
int addEpollFd(const ::android::base::unique_fd &epfd, const ::android::base::unique_fd &fd);
// Removes all the function links of a configuration.
int unlinkFunctions(const char *path);
// Creates a configfs link for the function.
int linkFunction(const char *function, int index);
// Sets the USB VID and PID. Returns true on success.
bool setVidPid(const char *vid, const char *pid);
// Pulls down the USB gadget and empties its configuration. Returns true on success.
bool resetGadget();
// Binds the gadget to the UDC, retrying for up to 10 s: right after boot the
// controller can still be busy (role switch), and one failed write used to
// leave USB down for good. Returns true on success.
bool pullUp(const char *udc);
// Also to the kernel log (gsi-init keeps it on the data partition; logcat
// isn't kept): the gadget's state changes and failures.
void kmsg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

}  // namespace usb
}  // namespace gts3
}  // namespace hardware
}  // namespace android

#endif  // GTS3_USB_GADGET_COMMON_H_

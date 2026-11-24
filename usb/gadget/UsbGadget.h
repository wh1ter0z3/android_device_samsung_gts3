/*
 * Copyright (C) 2021 The Android Open Source Project
 * Copyright (C) 2026 The gts3lwifi-mainline project
 * SPDX-License-Identifier: Apache-2.0
 */

// The USB gadget HAL of the Galaxy Tab S3 on the mainline kernel: the
// framework's USB modes (adb, file transfer (MTP), photo transfer (PTP),
// MIDI, USB tethering (NCM)) on the configfs gadget init.gts3.usb.rc makes.
// Modelled on Pixel's (device/google/gs101/usb/gadget), without its
// Pixel-only parts (charger current limits, IRQ placement, statistics).

#pragma once

#include <aidl/android/hardware/usb/gadget/BnUsbGadget.h>
#include <aidl/android/hardware/usb/gadget/GadgetFunction.h>
#include <aidl/android/hardware/usb/gadget/IUsbGadgetCallback.h>

#include <mutex>

#include "MonitorFfs.h"

namespace aidl {
namespace android {
namespace hardware {
namespace usb {
namespace gadget {

using ::ndk::ScopedAStatus;
using ::std::shared_ptr;

struct UsbGadget : public BnUsbGadget {
    UsbGadget();

    // Makes sure that only one request is processed at a time.
    std::mutex mLockSetCurrentFunction;
    int64_t mCurrentUsbFunctions;
    bool mCurrentUsbFunctionsApplied;
    UsbSpeed mUsbSpeed;
    // USB is Android's (androidboot.gsi.usb=android); otherwise gsi-init's
    // debug link has it and the HAL only answers (system_server waits for a
    // declared HAL)
    bool mActive;

    ScopedAStatus setCurrentUsbFunctions(int64_t functions,
                                         const shared_ptr<IUsbGadgetCallback> &callback,
                                         int64_t timeoutMs, int64_t transactionId) override;
    ScopedAStatus getCurrentUsbFunctions(const shared_ptr<IUsbGadgetCallback> &callback,
                                         int64_t transactionId) override;
    ScopedAStatus reset(const shared_ptr<IUsbGadgetCallback> &callback,
                        int64_t transactionId) override;
    ScopedAStatus getUsbSpeed(const shared_ptr<IUsbGadgetCallback> &callback,
                              int64_t transactionId) override;

  private:
    Status tearDownGadget();
    Status setupFunctions(int64_t functions, const shared_ptr<IUsbGadgetCallback> &callback,
                          uint64_t timeoutMs, int64_t transactionId);
};

}  // namespace gadget
}  // namespace usb
}  // namespace hardware
}  // namespace android
}  // namespace aidl

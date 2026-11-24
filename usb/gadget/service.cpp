/*
 * Copyright (C) 2021 The Android Open Source Project
 * Copyright (C) 2026 The gts3lwifi-mainline project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "gts3-usb-gadget"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include "UsbGadget.h"

using aidl::android::hardware::usb::gadget::UsbGadget;

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    std::shared_ptr<UsbGadget> usbGadget = ndk::SharedRefBase::make<UsbGadget>();

    const std::string instance = std::string() + UsbGadget::descriptor + "/default";
    binder_status_t status =
            AServiceManager_addService(usbGadget->asBinder().get(), instance.c_str());
    CHECK_EQ(status, STATUS_OK);

    ABinderProcess_joinThreadPool();
    return -1;  // Should never be reached
}

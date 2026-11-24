/*
 * Copyright (C) 2021 The Android Open Source Project
 * Copyright (C) 2026 The gts3lwifi-mainline project
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "gts3-usb-gadget"

#include "UsbGadget.h"

#include <android-base/file.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <utils/Log.h>

namespace aidl {
namespace android {
namespace hardware {
namespace usb {
namespace gadget {

using ::android::base::GetProperty;
using ::android::base::ReadFileToString;
using ::android::base::Trim;
using ::android::base::WriteStringToFile;
namespace gts3usb = ::android::hardware::gts3::usb;

static gts3usb::MonitorFfs monitorFfs(gts3usb::kGadgetName);

UsbGadget::UsbGadget()
    : mCurrentUsbFunctions(GadgetFunction::NONE),
      mCurrentUsbFunctionsApplied(false),
      mUsbSpeed(UsbSpeed::UNKNOWN),
      mActive(GetProperty("ro.boot.gsi.usb", "") == "android") {
    if (!mActive)
        ALOGI("USB is gsi-init's debug link: functions are not changed");
    else if (access(OS_DESC_PATH, R_OK) != 0)
        ALOGE("configfs setup not done yet (init.gts3.usb.rc)");
}

static void currentFunctionsAppliedCallback(bool functionsApplied, void *payload) {
    UsbGadget *gadget = (UsbGadget *)payload;
    gadget->mCurrentUsbFunctionsApplied = functionsApplied;
}

ScopedAStatus UsbGadget::getCurrentUsbFunctions(const shared_ptr<IUsbGadgetCallback> &callback,
                                                int64_t transactionId) {
    if (!callback)
        return ScopedAStatus::ok();
    ScopedAStatus ret = callback->getCurrentUsbFunctionsCb(
            mCurrentUsbFunctions,
            mCurrentUsbFunctionsApplied ? Status::FUNCTIONS_APPLIED : Status::FUNCTIONS_NOT_APPLIED,
            transactionId);
    if (!ret.isOk())
        ALOGE("Call to getCurrentUsbFunctionsCb failed %s", ret.getDescription().c_str());
    return ScopedAStatus::ok();
}

ScopedAStatus UsbGadget::getUsbSpeed(const shared_ptr<IUsbGadgetCallback> &callback,
                                     int64_t transactionId) {
    std::string speed;

    mUsbSpeed = UsbSpeed::UNKNOWN;
    if (ReadFileToString(SPEED_PATH, &speed)) {
        speed = Trim(speed);
        if (speed == "low-speed")
            mUsbSpeed = UsbSpeed::LOWSPEED;
        else if (speed == "full-speed")
            mUsbSpeed = UsbSpeed::FULLSPEED;
        else if (speed == "high-speed")
            mUsbSpeed = UsbSpeed::HIGHSPEED;
        else if (speed == "super-speed")
            mUsbSpeed = UsbSpeed::SUPERSPEED;
        else if (speed == "super-speed-plus")
            mUsbSpeed = UsbSpeed::SUPERSPEED_10Gb;
    } else {
        ALOGE("Fail to read current speed");
    }
    if (callback) {
        ScopedAStatus ret = callback->getUsbSpeedCb(mUsbSpeed, transactionId);
        if (!ret.isOk())
            ALOGE("Call to getUsbSpeedCb failed %s", ret.getDescription().c_str());
    }
    return ScopedAStatus::ok();
}

Status UsbGadget::tearDownGadget() {
    if (!gts3usb::resetGadget())
        return Status::ERROR;
    if (monitorFfs.isMonitorRunning())
        monitorFfs.reset();
    return Status::SUCCESS;
}

// Google's IDs for these combinations, as on Pixels and in AOSP's init rules
static Status validateAndSetVidPid(int64_t functions) {
    const char *pid = nullptr;

    switch (functions) {
        case GadgetFunction::MTP: pid = "0x4ee1"; break;
        case GadgetFunction::ADB | GadgetFunction::MTP: pid = "0x4ee2"; break;
        case GadgetFunction::PTP: pid = "0x4ee5"; break;
        case GadgetFunction::ADB | GadgetFunction::PTP: pid = "0x4ee6"; break;
        case GadgetFunction::ADB: pid = "0x4ee7"; break;
        case GadgetFunction::MIDI: pid = "0x4ee8"; break;
        case GadgetFunction::ADB | GadgetFunction::MIDI: pid = "0x4ee9"; break;
        case GadgetFunction::NCM: pid = "0x4eeb"; break;
        case GadgetFunction::ADB | GadgetFunction::NCM: pid = "0x4eec"; break;
        default:
            gts3usb::kmsg("functions 0x%llx: combination not supported", (unsigned long long)functions);
            return Status::CONFIGURATION_NOT_SUPPORTED;
    }
    return gts3usb::setVidPid("0x18d1", pid) ? Status::SUCCESS : Status::ERROR;
}

// An FunctionFS function: its endpoint files appear when the daemon behind it
// (adbd, MtpServer) has written its descriptors; MonitorFfs pulls the gadget
// up then, and again whenever that daemon restarts.
static bool addFfs(const char *name, int endpoints, int *count) {
    std::string dir = std::string("/dev/usb-ffs/") + name + "/";
    std::string function = std::string("ffs.") + name;

    if (!WriteStringToFile("1", DESC_USE_PATH) || !monitorFfs.addInotifyFd(dir) ||
        gts3usb::linkFunction(function.c_str(), (*count)++)) {
        gts3usb::kmsg("%s: cannot add it: %s", function.c_str(), strerror(errno));
        return false;
    }
    for (int i = 1; i <= endpoints; i++)
        monitorFfs.addEndPoint(dir + "ep" + std::to_string(i));
    return true;
}

Status UsbGadget::setupFunctions(int64_t functions,
                                 const shared_ptr<IUsbGadgetCallback> &callback,
                                 uint64_t timeoutMs, int64_t transactionId) {
    bool ffsEnabled = false;
    int i = 0;

    if (functions & GadgetFunction::MTP) {
        ALOGI("setCurrentUsbFunctions mtp");
        ffsEnabled = true;
        if (!addFfs("mtp", 3, &i))
            return Status::ERROR;
    } else if (functions & GadgetFunction::PTP) {
        ALOGI("setCurrentUsbFunctions ptp");
        ffsEnabled = true;
        if (!addFfs("ptp", 3, &i))
            return Status::ERROR;
    }
    if (functions & GadgetFunction::MIDI) {
        ALOGI("setCurrentUsbFunctions midi");
        if (gts3usb::linkFunction("midi.gs5", i++))
            return Status::ERROR;
    }
    if (functions & GadgetFunction::ADB) {
        ALOGI("setCurrentUsbFunctions adb");
        ffsEnabled = true;
        if (!addFfs("adb", 2, &i))
            return Status::ERROR;
    }
    if (functions & GadgetFunction::NCM) {
        ALOGI("setCurrentUsbFunctions ncm");
        if (gts3usb::linkFunction("ncm.gs9", i++))
            return Status::ERROR;
    }

    // Pull up the gadget right away when there are no FunctionFS functions.
    if (!ffsEnabled) {
        if (!gts3usb::pullUp(gts3usb::kGadgetName))
            return Status::ERROR;
        mCurrentUsbFunctionsApplied = true;
        if (callback)
            callback->setCurrentUsbFunctionsCb(functions, Status::SUCCESS, transactionId);
        return Status::SUCCESS;
    }

    monitorFfs.registerFunctionsAppliedCallback(&currentFunctionsAppliedCallback, this);
    monitorFfs.startMonitor();
    if (callback) {
        bool pullup = monitorFfs.waitForPullUp(timeoutMs);
        ScopedAStatus ret = callback->setCurrentUsbFunctionsCb(
                functions, pullup ? Status::SUCCESS : Status::ERROR, transactionId);
        if (!ret.isOk()) {
            ALOGE("setCurrentUsbFunctionsCb error %s", ret.getDescription().c_str());
            return Status::ERROR;
        }
    }
    return Status::SUCCESS;
}

ScopedAStatus UsbGadget::reset(const shared_ptr<IUsbGadgetCallback> &callback,
                               int64_t transactionId) {
    ALOGI("USB Gadget reset");
    if (!mActive) {
        if (callback)
            callback->resetCb(Status::SUCCESS, transactionId);
        return ScopedAStatus::ok();
    }
    if (!WriteStringToFile(UNBIND, PULLUP_PATH)) {
        if (callback)
            callback->resetCb(Status::ERROR, transactionId);
        return ScopedAStatus::fromServiceSpecificErrorWithMessage(-1, "Gadget cannot be pulled down");
    }
    usleep(gts3usb::kDisconnectWaitUs);
    if (!gts3usb::pullUp(gts3usb::kGadgetName)) {
        if (callback)
            callback->resetCb(Status::ERROR, transactionId);
        return ScopedAStatus::fromServiceSpecificErrorWithMessage(-1, "Gadget cannot be pulled up");
    }
    if (callback)
        callback->resetCb(Status::SUCCESS, transactionId);
    return ScopedAStatus::ok();
}

ScopedAStatus UsbGadget::setCurrentUsbFunctions(int64_t functions,
                                                const shared_ptr<IUsbGadgetCallback> &callback,
                                                int64_t timeoutMs, int64_t transactionId) {
    std::unique_lock<std::mutex> lk(mLockSetCurrentFunction);
    Status status;

    mCurrentUsbFunctions = functions;
    mCurrentUsbFunctionsApplied = false;
    gts3usb::kmsg("set functions 0x%llx (%s)", (unsigned long long)functions,
                  callback ? "framework" : "no callback");

    if (!mActive) {
        mCurrentUsbFunctionsApplied = true;
        if (callback)
            callback->setCurrentUsbFunctionsCb(functions, Status::SUCCESS, transactionId);
        return ScopedAStatus::ok();
    }

    // Unlink the functions and stop the monitor if running.
    status = tearDownGadget();
    if (status != Status::SUCCESS)
        goto error;

    // Leave the gadget pulled down to give time for the host to sense disconnect.
    usleep(gts3usb::kDisconnectWaitUs);

    if (functions == GadgetFunction::NONE) {
        if (callback)
            callback->setCurrentUsbFunctionsCb(functions, Status::SUCCESS, transactionId);
        return ScopedAStatus::ok();
    }

    status = validateAndSetVidPid(functions);
    if (status != Status::SUCCESS)
        goto error;

    status = setupFunctions(functions, callback, timeoutMs, transactionId);
    if (status != Status::SUCCESS)
        goto error;

    gts3usb::kmsg("functions 0x%llx set", (unsigned long long)functions);
    return ScopedAStatus::ok();

error:
    gts3usb::kmsg("functions 0x%llx failed (status %d)", (unsigned long long)functions, (int)status);
    if (callback) {
        ScopedAStatus ret = callback->setCurrentUsbFunctionsCb(functions, status, transactionId);
        if (!ret.isOk())
            ALOGE("Error while calling setCurrentUsbFunctionsCb %s", ret.getDescription().c_str());
    }
    return ScopedAStatus::fromServiceSpecificErrorWithMessage(-1, "setCurrentUsbFunctions failed");
}

}  // namespace gadget
}  // namespace usb
}  // namespace hardware
}  // namespace android
}  // namespace aidl

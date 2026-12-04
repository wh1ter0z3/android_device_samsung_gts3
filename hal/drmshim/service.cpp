/*
 * Copyright (C) 2026 The gts3lwifi-mainline project
 * SPDX-License-Identifier: Apache-2.0
 *
 * drm@1.2 factory in front of the tablet's own Widevine service (Samsung's
 * Android 9 drm@1.1 HAL, which tzkit installs). Android 10+ answers
 * MediaDrm.isCryptoSchemeSupported(uuid, mimeType, securityLevel) only
 * through drm@1.2's isCryptoSchemeSupported_1_2; with a 1.1 factory the call
 * throws in the app. This service takes the 1.1 factory, then registers
 * itself as the "widevine" instance (1.0 to 1.2): plugins still come from,
 * and are used directly in, Samsung's service. If that service dies this
 * one exits; init restarts both (see the rc).
 */
#define LOG_TAG "drm-widevine-shim"

#include <android-base/logging.h>
#include <android/hardware/drm/1.1/IDrmFactory.h>
#include <android/hardware/drm/1.2/IDrmFactory.h>
#include <hidl/HidlTransportSupport.h>

using ::android::sp;
using ::android::wp;
using ::android::hardware::hidl_array;
using ::android::hardware::hidl_death_recipient;
using ::android::hardware::hidl_string;
using ::android::hardware::Return;
using ::android::hidl::base::V1_0::IBase;
namespace V1_1 = ::android::hardware::drm::V1_1;
namespace V1_2 = ::android::hardware::drm::V1_2;

namespace {

/*
 * The highest level the tablet really has: keys and crypto in the TrustZone
 * app, but no secure decoder path on the mainline kernel (no protected
 * buffers for Venus), so no HW_SECURE_DECODE or HW_SECURE_ALL.
 */
constexpr V1_1::SecurityLevel kMaxLevel = V1_1::SecurityLevel::HW_SECURE_CRYPTO;

struct Factory : public V1_2::IDrmFactory {
    explicit Factory(sp<V1_1::IDrmFactory> real) : mReal(std::move(real)) {}

    Return<bool> isCryptoSchemeSupported(const hidl_array<uint8_t, 16>& uuid) override {
        return mReal->isCryptoSchemeSupported(uuid);
    }

    Return<bool> isContentTypeSupported(const hidl_string& mimeType) override {
        return mReal->isContentTypeSupported(mimeType);
    }

    Return<void> createPlugin(const hidl_array<uint8_t, 16>& uuid, const hidl_string& appPackageName,
                              createPlugin_cb cb) override {
        return mReal->createPlugin(uuid, appPackageName, cb);
    }

    Return<bool> isCryptoSchemeSupported_1_2(const hidl_array<uint8_t, 16>& uuid,
                                             const hidl_string& mimeType,
                                             V1_1::SecurityLevel level) override {
        Return<bool> scheme = mReal->isCryptoSchemeSupported(uuid);
        if (!scheme.isOk() || !scheme) return false;
        if (!mimeType.empty()) {
            Return<bool> type = mReal->isContentTypeSupported(mimeType);
            if (!type.isOk() || !type) return false;
        }
        return level <= kMaxLevel;
    }

  private:
    sp<V1_1::IDrmFactory> mReal;
};

struct Death : public hidl_death_recipient {
    void serviceDied(uint64_t, const wp<IBase>&) override {
        LOG(ERROR) << "the Widevine service died; exiting so init restarts both";
        _exit(1);
    }
};

}  // namespace

int main() {
    // Samsung's service registers first; getService waits for it
    sp<V1_1::IDrmFactory> real = V1_1::IDrmFactory::getService("widevine");
    if (real == nullptr) {
        LOG(ERROR) << "no drm@1.1 widevine factory";
        return 1;
    }
    sp<V1_2::IDrmFactory> already = V1_2::IDrmFactory::castFrom(real);
    if (already != nullptr) {
        LOG(ERROR) << "the widevine factory is already 1.2 (this service again?)";
        return 1;
    }
    sp<Death> death = new Death();
    real->linkToDeath(death, 0);

    ::android::hardware::configureRpcThreadpool(4, true /* callerWillJoin */);
    sp<V1_2::IDrmFactory> factory = new Factory(real);
    if (factory->registerAsService("widevine") != ::android::OK) {
        LOG(ERROR) << "registering the 1.2 factory failed";
        return 1;
    }
    LOG(INFO) << "drm@1.2 widevine factory in front of Samsung's 1.1 service";
    ::android::hardware::joinRpcThreadpool();
    return 1;
}

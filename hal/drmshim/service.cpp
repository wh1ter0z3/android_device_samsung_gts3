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
 *
 * The crypto factory goes the same way, for secure video: a secure decoder's
 * input buffer reaches decrypt() as the codec's own handle (a gralloc BLOB
 * from minigbm: its dma-buf, its metadata fd and layout ints), but Samsung's
 * TrustZone path for msm8996 reads a secure destination as one dma-buf fd
 * followed by its offset and size (stock's OMX handle). Each decrypt into
 * a native handle gets such a handle for the first fd.
 *
 * And the parameter sets: Android queues a stream's H.264/HEVC parameter
 * sets as buffers of their own, which Venus only takes inside the next
 * picture's buffer; the kernel merges them for normal sessions, but a
 * secure session's buffers can't be read. Here they are still clear: a small
 * all-clear sample that starts with a parameter set is kept, and the next
 * sample is decrypted from this service's own memory with them in front
 * (one more clear subsample: clear bytes don't move the CENC counter). The
 * decoder drops the parameter set buffers themselves (v4l2_codec2).
 */
#define LOG_TAG "drm-widevine-shim"

#include <sys/mman.h>
#include <unistd.h>

#include <map>
#include <vector>

#include <android-base/logging.h>
#include <android/hardware/drm/1.1/ICryptoFactory.h>
#include <android/hardware/drm/1.1/IDrmFactory.h>
#include <android/hardware/drm/1.2/ICryptoFactory.h>
#include <android/hardware/drm/1.2/ICryptoPlugin.h>
#include <android/hardware/drm/1.2/IDrmFactory.h>
#include <cutils/native_handle.h>
#include <hidl/HidlTransportSupport.h>

using ::android::sp;
using ::android::wp;
using ::android::hardware::hidl_array;
using ::android::hardware::hidl_death_recipient;
using ::android::hardware::hidl_handle;
using ::android::hardware::hidl_memory;
using ::android::hardware::hidl_string;
using ::android::hardware::hidl_vec;
using ::android::hardware::Void;
using ::android::hardware::Return;
using ::android::hidl::base::V1_0::IBase;
namespace V1_0 = ::android::hardware::drm::V1_0;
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

/*
 * A secure destination as Samsung's TrustZone path reads it: the dma-buf,
 * then offset 0 and its size. Null when it already has that form or isn't a
 * dma-buf handle.
 */
native_handle_t* secureDestination(const V1_0::DestinationBuffer& dst) {
    const native_handle_t* h = dst.secureMemory.getNativeHandle();
    if (dst.type != V1_0::BufferType::NATIVE_HANDLE || h == nullptr || h->numFds < 1) return nullptr;
    if (h->numFds == 1 && h->numInts == 2 && h->data[1] == 0) return nullptr;
    static bool logged;
    if (!logged) {
        logged = true;
        LOG(INFO) << "secure destinations: " << h->numFds << " fd(s), " << h->numInts
                  << " int(s); passed on as fd, offset 0, size";
    }
    off_t size = lseek(h->data[0], 0, SEEK_END);
    if (size <= 0) return nullptr;
    native_handle_t* nh = native_handle_create(1, 2);
    if (nh == nullptr) return nullptr;
    nh->data[0] = h->data[0];
    nh->data[1] = 0;
    nh->data[2] = static_cast<int>(size);
    return nh;
}

// Only H.264 SPS/PPS or HEVC VPS/SPS/PPS NAL units in an Annex B sample:
// what Android queues as codec config (a picture has a slice NAL unit)
bool onlyParameterSets(const uint8_t* p, size_t len) {
    size_t i = 0, nals = 0;
    while (i + 3 < len) {
        if (p[i] || p[i + 1] || (p[i + 2] != 1 && !(p[i + 2] == 0 && p[i + 3] == 1))) {
            i++;
            continue;
        }
        i += p[i + 2] == 1 ? 3 : 4;
        if (i >= len) return false;
        uint8_t h = p[i], h2 = i + 1 < len ? p[i + 1] : 0;
        // H.264: type 7/8, nal_ref_idc set; HEVC: type 32-34, layer 0, temporal id 0
        // (a slice of either never looks like these: 0x41, an H.264 P slice, is no VPS)
        bool avc = !(h & 0x80) && (h & 0x60) && ((h & 0x1f) == 7 || (h & 0x1f) == 8);
        int type = (h >> 1) & 0x3f;
        bool hevc = !(h & 0x81) && h2 == 0x01 && type >= 32 && type <= 34;
        if (!avc && !hevc) return false;
        nals++;
    }
    return nals > 0 && p[0] == 0 && p[1] == 0;
}

// The client's shared memory, read-only: the clear samples' bytes
struct Mapping {
    const uint8_t* base = nullptr;
    size_t size = 0;
};

constexpr uint32_t kOwnBufferId = 0x7fff0001;
constexpr size_t kMaxParameterSets = 4096;

struct CryptoPlugin : public V1_2::ICryptoPlugin {
    explicit CryptoPlugin(sp<V1_0::ICryptoPlugin> real) : mReal(std::move(real)) {}

    ~CryptoPlugin() {
        for (auto& m : mMappings) munmap(const_cast<uint8_t*>(m.second.base), m.second.size);
        if (mOwnFd >= 0) close(mOwnFd);
    }

    Return<bool> requiresSecureDecoderComponent(const hidl_string& mime) override {
        return mReal->requiresSecureDecoderComponent(mime);
    }

    Return<void> notifyResolution(uint32_t width, uint32_t height) override {
        return mReal->notifyResolution(width, height);
    }

    Return<V1_0::Status> setMediaDrmSession(const hidl_vec<uint8_t>& sessionId) override {
        return mReal->setMediaDrmSession(sessionId);
    }

    Return<void> setSharedBufferBase(const hidl_memory& base, uint32_t bufferId) override {
        const native_handle_t* h = base.handle();
        auto old = mMappings.find(bufferId);
        if (old != mMappings.end()) {
            munmap(const_cast<uint8_t*>(old->second.base), old->second.size);
            mMappings.erase(old);
        }
        if (h != nullptr && h->numFds >= 1 && base.size() > 0) {
            void* p = mmap(nullptr, base.size(), PROT_READ, MAP_SHARED, h->data[0], 0);
            if (p != MAP_FAILED) mMappings[bufferId] = {static_cast<const uint8_t*>(p), base.size()};
        }
        return mReal->setSharedBufferBase(base, bufferId);
    }

    // the sample's bytes in the client's memory, or null
    const uint8_t* sample(const V1_0::SharedBuffer& source, uint64_t offset, size_t len) {
        auto m = mMappings.find(source.bufferId);
        if (m == mMappings.end()) return nullptr;
        uint64_t start = source.offset + offset;
        if (start > m->second.size || len > m->second.size - start) return nullptr;
        return m->second.base + start;
    }

    // a hidl_memory of this service's own with these bytes
    bool ownMemory(const std::vector<uint8_t>& bytes, hidl_memory* out) {
        if (mOwnFd < 0) mOwnFd = memfd_create("drm-shim-sample", MFD_CLOEXEC);
        if (mOwnFd < 0 || ftruncate(mOwnFd, bytes.size()) != 0 ||
            pwrite(mOwnFd, bytes.data(), bytes.size(), 0) != static_cast<ssize_t>(bytes.size()))
            return false;
        native_handle_t* h = native_handle_create(1, 0);
        if (h == nullptr) return false;
        h->data[0] = mOwnFd;
        *out = hidl_memory("ashmem", hidl_handle(h), bytes.size());
        native_handle_delete(h);
        return true;
    }

    Return<void> decrypt(bool secure, const hidl_array<uint8_t, 16>& keyId,
                         const hidl_array<uint8_t, 16>& iv, V1_0::Mode mode,
                         const V1_0::Pattern& pattern, const hidl_vec<V1_0::SubSample>& subSamples,
                         const V1_0::SharedBuffer& source, uint64_t offset,
                         const V1_0::DestinationBuffer& destination, decrypt_cb cb) override {
        native_handle_t* nh = secureDestination(destination);
        Return<void> r;
        size_t len = 0;
        bool clear = true;
        for (const auto& ss : subSamples) {
            len += ss.numBytesOfClearData + ss.numBytesOfEncryptedData;
            if (ss.numBytesOfEncryptedData) clear = false;
        }
        const uint8_t* bytes = nh == nullptr ? nullptr : sample(source, offset, len);
        if (bytes != nullptr && clear && len <= 1024 && onlyParameterSets(bytes, len)) {
            // parameter sets: kept for the next sample (and decrypted as they are)
            if (mParameterSets.size() + len <= kMaxParameterSets)
                mParameterSets.insert(mParameterSets.end(), bytes, bytes + len);
        } else if (bytes != nullptr && !mParameterSets.empty()) {
            std::vector<uint8_t> merged(mParameterSets);
            merged.insert(merged.end(), bytes, bytes + len);
            hidl_memory mem;
            if (ownMemory(merged, &mem)) {
                mReal->setSharedBufferBase(mem, kOwnBufferId);
                hidl_vec<V1_0::SubSample> subs;
                subs.resize(subSamples.size() + 1);
                subs[0] = {static_cast<uint32_t>(mParameterSets.size()), 0};
                for (size_t i = 0; i < subSamples.size(); i++) subs[i + 1] = subSamples[i];
                V1_0::SharedBuffer src{kOwnBufferId, 0, merged.size()};
                V1_0::DestinationBuffer d = destination;
                d.secureMemory = hidl_handle(nh);
                LOG(INFO) << "secure decrypt: " << mParameterSets.size()
                          << " bytes of parameter sets in front of a " << len << "-byte sample";
                mParameterSets.clear();
                r = mReal->decrypt(secure, keyId, iv, mode, pattern, subs, src, 0, d, cb);
                native_handle_delete(nh);
                return r;
            }
        }
        if (nh == nullptr) {
            r = mReal->decrypt(secure, keyId, iv, mode, pattern, subSamples, source, offset,
                               destination, cb);
        } else {
            V1_0::DestinationBuffer d = destination;
            d.secureMemory = hidl_handle(nh);
            r = mReal->decrypt(secure, keyId, iv, mode, pattern, subSamples, source, offset, d,
                               [&](V1_0::Status st, uint32_t bytes, const hidl_string& detail) {
                                   static int logged;
                                   if (st != V1_0::Status::OK || logged < 3) {
                                       logged++;
                                       LOG(INFO) << "secure decrypt: status " << static_cast<int>(st)
                                                 << ", " << bytes << " bytes, size "
                                                 << nh->data[2] << " " << detail;
                                   }
                                   cb(st, bytes, detail);
                               });
            native_handle_delete(nh);
        }
        return r;
    }

    Return<void> decrypt_1_2(bool secure, const hidl_array<uint8_t, 16>& keyId,
                             const hidl_array<uint8_t, 16>& iv, V1_0::Mode mode,
                             const V1_0::Pattern& pattern,
                             const hidl_vec<V1_0::SubSample>& subSamples,
                             const V1_0::SharedBuffer& source, uint64_t offset,
                             const V1_0::DestinationBuffer& destination,
                             decrypt_1_2_cb cb) override {
        return decrypt(secure, keyId, iv, mode, pattern, subSamples, source, offset, destination,
                       [&](V1_0::Status s, uint32_t bytes, const hidl_string& detail) {
                           cb(static_cast<V1_2::Status>(s), bytes, detail);
                       });
    }

  private:
    sp<V1_0::ICryptoPlugin> mReal;
    std::map<uint32_t, Mapping> mMappings;
    std::vector<uint8_t> mParameterSets;
    int mOwnFd = -1;
};

struct CryptoFactory : public V1_2::ICryptoFactory {
    explicit CryptoFactory(sp<V1_1::ICryptoFactory> real) : mReal(std::move(real)) {}

    Return<bool> isCryptoSchemeSupported(const hidl_array<uint8_t, 16>& uuid) override {
        return mReal->isCryptoSchemeSupported(uuid);
    }

    Return<void> createPlugin(const hidl_array<uint8_t, 16>& uuid, const hidl_vec<uint8_t>& initData,
                              createPlugin_cb cb) override {
        return mReal->createPlugin(uuid, initData,
                                   [&](V1_0::Status s, const sp<V1_0::ICryptoPlugin>& plugin) {
                                       sp<V1_0::ICryptoPlugin> wrapped;
                                       if (plugin != nullptr) wrapped = new CryptoPlugin(plugin);
                                       cb(s, wrapped);
                                   });
    }

  private:
    sp<V1_1::ICryptoFactory> mReal;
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
    sp<V1_1::ICryptoFactory> realCrypto = V1_1::ICryptoFactory::getService("widevine");
    sp<V1_2::ICryptoFactory> alreadyCrypto = V1_2::ICryptoFactory::castFrom(realCrypto);
    if (realCrypto == nullptr || alreadyCrypto != nullptr) {
        LOG(ERROR) << "no drm@1.1 widevine crypto factory of Samsung's";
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
    sp<V1_2::ICryptoFactory> crypto = new CryptoFactory(realCrypto);
    if (crypto->registerAsService("widevine") != ::android::OK) {
        LOG(ERROR) << "registering the 1.2 crypto factory failed";
        return 1;
    }
    LOG(INFO) << "drm@1.2 widevine drm and crypto factories in front of Samsung's 1.1 service";
    ::android::hardware::joinRpcThreadpool();
    return 1;
}

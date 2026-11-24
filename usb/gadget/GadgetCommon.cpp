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

#define LOG_TAG "gts3-usb-gadget"

#include "GadgetCommon.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <stdio.h>
#include <sys/epoll.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cutils/android_get_control_file.h>
#include <utils/Log.h>

namespace android {
namespace hardware {
namespace gts3 {
namespace usb {

int addEpollFd(const base::unique_fd &epfd, const base::unique_fd &fd) {
    struct epoll_event event;
    int ret;

    event.data.fd = fd;
    event.events = EPOLLIN;

    ret = epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &event);
    if (ret)
        ALOGE("epoll_ctl error %d", errno);

    return ret;
}

// Every function link of the configuration, ours (functionN) and the ones
// init's legacy rules make (fN): configfs reports no d_type, so lstat.
int unlinkFunctions(const char *path) {
    DIR *config = opendir(path);
    struct dirent *function;
    char filepath[kMaxFilePathLength];
    struct stat st;
    int ret = 0;

    if (config == NULL)
        return -1;

    while ((function = readdir(config)) != NULL) {
        snprintf(filepath, kMaxFilePathLength, "%s/%s", path, function->d_name);
        if (lstat(filepath, &st) || !S_ISLNK(st.st_mode))
            continue;
        ret = remove(filepath);
        if (ret) {
            ALOGE("Unable to remove file %s errno:%d", filepath, errno);
            break;
        }
    }

    closedir(config);
    return ret;
}

int linkFunction(const char *function, int index) {
    char functionPath[kMaxFilePathLength];
    char link[kMaxFilePathLength];

    snprintf(functionPath, kMaxFilePathLength, "%s%s", FUNCTIONS_PATH, function);
    snprintf(link, kMaxFilePathLength, "%s%d", FUNCTION_PATH, index);
    if (symlink(functionPath, link)) {
        ALOGE("Cannot create symlink %s -> %s errno:%d", link, functionPath, errno);
        return -1;
    }
    return 0;
}

bool setVidPid(const char *vid, const char *pid) {
    return WriteStringToFile(vid, VENDOR_ID_PATH) && WriteStringToFile(pid, PRODUCT_ID_PATH);
}

bool resetGadget() {
    ALOGI("setCurrentUsbFunctions None");

    if (!WriteStringToFile(UNBIND, PULLUP_PATH))
        kmsg("cannot pull down the gadget: %s", strerror(errno));

    if (!WriteStringToFile("0", DEVICE_CLASS_PATH) ||
        !WriteStringToFile("0", DEVICE_SUB_CLASS_PATH) ||
        !WriteStringToFile("0", DEVICE_PROTOCOL_PATH) || !WriteStringToFile("0", DESC_USE_PATH)) {
        kmsg("reset: cannot write the gadget's attributes: %s", strerror(errno));
        return false;
    }
    if (unlinkFunctions(CONFIG_PATH)) {
        kmsg("reset: cannot unlink the functions: %s", strerror(errno));
        return false;
    }
    return true;
}

void kmsg(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    int fd, n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    if (n < 0)
        return;
    if (n > (int)sizeof(buf) - 2)
        n = sizeof(buf) - 2;
    ALOGI("%s", buf);
    buf[n++] = '\n';
    // init's descriptor (file /dev/kmsg w in the service's .rc): the
    // service's user may not open /dev/kmsg itself
    fd = android_get_control_file("/dev/kmsg");
    if (fd < 0)
        return;
    std::string line = std::string("<6>gts3-usb-gadget: ") + std::string(buf, n);
    if (write(fd, line.c_str(), line.size()) < 0) {
    }
}

bool pullUp(const char *udc) {
    for (int i = 0; i < 20; i++) {
        if (WriteStringToFile(udc, PULLUP_PATH)) {
            kmsg("pulled up%s", i ? " (after a retry)" : "");
            return true;
        }
        if (!i)
            kmsg("UDC %s: %s, retrying", udc, strerror(errno));
        usleep(500000);
    }
    kmsg("UDC %s: could not bind the gadget", udc);
    return false;
}

}  // namespace usb
}  // namespace gts3
}  // namespace hardware
}  // namespace android

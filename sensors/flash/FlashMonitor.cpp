/*
 * SPDX-License-Identifier: Apache-2.0
 */

#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>
#include <android-base/unique_fd.h>

#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <limits>
#include <string>

namespace {
constexpr char kFlashStatePath[] = "/sys/class/leds/yellow:flash-0/als_flash_state";
constexpr char kTorchProp[] = "vendor.sensors.torch";
}

int main(int, char** argv) {
    ::android::base::InitLogging(argv, ::android::base::LogdLogger());
    ::android::base::unique_fd fd(TEMP_FAILURE_RETRY(open(kFlashStatePath, O_RDONLY | O_CLOEXEC)));
    if (fd.get() < 0) {
        PLOG(ERROR) << "Cannot open " << kFlashStatePath;
        return EXIT_FAILURE;
    }

    int64_t last_state = std::numeric_limits<int64_t>::min();
    while (true) {
        char contents[32];
        const ssize_t size = TEMP_FAILURE_RETRY(pread(fd.get(), contents, sizeof(contents), 0));
        if (size < 0) {
            PLOG(ERROR) << "Cannot read " << kFlashStatePath;
            return EXIT_FAILURE;
        }

        int64_t state;
        if (!::android::base::ParseInt(
                    ::android::base::Trim(std::string(contents, size)), &state, int64_t{-1})) {
            LOG(ERROR) << "Invalid flash state from " << kFlashStatePath;
            return EXIT_FAILURE;
        }
        if (state != last_state) {
            std::string value = state < 0 ? "1" : "0";
            if (state > 0) {
                value += ":" + std::to_string(state);
            }
            if (!::android::base::SetProperty(kTorchProp, value)) {
                LOG(ERROR) << "Cannot publish " << kTorchProp;
                return EXIT_FAILURE;
            }
            last_state = state;
        }

        pollfd watch{fd.get(), POLLPRI, 0};
        if (TEMP_FAILURE_RETRY(poll(&watch, 1, -1)) < 0) {
            PLOG(ERROR) << "Cannot watch " << kFlashStatePath;
            return EXIT_FAILURE;
        }
        if (watch.revents & (POLLHUP | POLLNVAL)) {
            LOG(ERROR) << "Flash state node disappeared: " << kFlashStatePath;
            return EXIT_FAILURE;
        }
    }
}

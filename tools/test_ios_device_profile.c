/* clang -std=c11 -Wall -Wextra -Werror -Iruntime tools/test_ios_device_profile.c -o /tmp/wzm-profile */
#include "ios_device_profile.h"
#include <assert.h>
#include <stdio.h>

int main(void) {
    const uint64_t mib = 1ull << 20;
    assert(iosDeviceProfile("iPhone11,8", 0, 0, 0) == IOS_PROFILE_LOW_MEMORY);
    assert(iosDeviceProfile("iPhone11,8", 2900*mib, 0, 0) == IOS_PROFILE_LOW_MEMORY);
    assert(iosDeviceProfile("iPad", 3072*mib, 0, 0) == IOS_PROFILE_LOW_MEMORY);
    assert(iosDeviceProfile("iPad", 4096*mib, 0, 0) == IOS_PROFILE_STANDARD);
    assert(iosDeviceProfile("iPhone17,1", 7644*mib, 0, 0) == IOS_PROFILE_STARTUP_COMPAT);
    assert(iosDeviceProfile("iPhone17,10", 7644*mib, 0, 0) == IOS_PROFILE_STANDARD);
    assert(iosDeviceProfile("iPhone17,2", 7644*mib, 0, 0) == IOS_PROFILE_STANDARD);
    assert(iosDeviceProfile("iPhone19,2", 11543*mib, 0, 0) == IOS_PROFILE_STANDARD);
    assert(iosDeviceProfile(NULL, 0, 0, 0) == IOS_PROFILE_STANDARD);
    assert(iosDeviceProfile("iPhone17,1", 7644*mib, 1, 0) == IOS_PROFILE_LOW_MEMORY);
    assert(iosDeviceProfile("iPhone11,8", 2900*mib, 0, 1) == IOS_PROFILE_STARTUP_COMPAT);
    puts("PASS: automatic iOS profiles, fallback and targeted test overrides");
}

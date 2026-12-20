#ifndef WZM_IOS_DEVICE_PROFILE_H
#define WZM_IOS_DEVICE_PROFILE_H
#include <stdint.h>
#include <string.h>

/* Resolve once before the Metal view or guest workers start. Keep the
 * existing explicit test modes available for reproducing individual paths. */
typedef enum {
    IOS_PROFILE_STANDARD,
    IOS_PROFILE_LOW_MEMORY,
    IOS_PROFILE_STARTUP_COMPAT
} IOSDeviceProfile;

static inline IOSDeviceProfile iosDeviceProfile(const char *machine, uint64_t ramBytes,
                                              int forceLow, int forceStartup) {
    if (forceLow) return IOS_PROFILE_LOW_MEMORY;
    if (forceStartup) return IOS_PROFILE_STARTUP_COMPAT;
    if (machine && !strcmp(machine, "iPhone17,1")) return IOS_PROFILE_STARTUP_COMPAT;
    if ((machine && !strcmp(machine, "iPhone11,8")) ||
        (ramBytes > 0 && ramBytes <= (3ull << 30))) return IOS_PROFILE_LOW_MEMORY;
    return IOS_PROFILE_STANDARD;
}
#endif

// Logging for the WARRR OpenXR layer -> logcat tag WARRR (adb logcat -s WARRR).
#include "warrr_layer.h"

#include <android/log.h>
#include <cstdarg>
#include <cstdio>

bool warrr_log_enabled() { return true; }

void warrr_log(const char* fmt, ...) {
    char buf[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    __android_log_print(ANDROID_LOG_INFO, "WARRR", "%s", buf);
}

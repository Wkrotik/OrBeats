// The time functions that mbedTLS asks the program to provide.
#include <chrono>

#include "mbedtls/platform_time.h"
#include "mbedtls/platform_util.h"

extern "C" mbedtls_ms_time_t mbedtls_ms_time() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
extern "C" tm* mbedtls_platform_gmtime_r(const mbedtls_time_t* seconds, tm* out) {
    // Days to a civil date, after Howard Hinnant's public-domain algorithm.
    long long days = *seconds / 86400, rest = *seconds % 86400;
    if (rest < 0) rest += 86400, --days;
    out->tm_hour = int(rest / 3600), out->tm_min = int(rest / 60 % 60), out->tm_sec = int(rest % 60);
    days += 719468;
    long long era = (days >= 0 ? days : days - 146096) / 146097, doe = days - era * 146097;
    long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    out->tm_mday = int(doy - (153 * mp + 2) / 5 + 1);
    out->tm_mon = int(mp < 10 ? mp + 2 : mp - 10);
    out->tm_year = int(yoe + era * 400 + (out->tm_mon < 2) - 1900);
    out->tm_wday = int((days + 3) % 7), out->tm_yday = 0, out->tm_isdst = 0;
    return out;
}

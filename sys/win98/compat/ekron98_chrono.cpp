// std::chrono clocks for the Windows 9x build.
//
// GCC 9's libstdc++, cross-built for MinGW.org, has no monotonic clock, so
// steady_clock::now() falls back to the system time (10 to 55 ms steps on 9x,
// 15.6 ms under Wine) or even to std::time() (one-second steps). That breaks
// frame timing, timedemo and the network timeouts. These definitions replace
// steady_clock::now() and system_clock::now(); libstdc++ is linked
// statically and this object always is (an OBJECT library), so the linker
// never takes the library's chrono.o. With a libstdc++ that has a monotonic
// clock this file compiles to nothing.

#include <chrono> // first: it defines __GLIBCXX__ and the _GLIBCXX_USE_* macros

#if defined(_WIN32) && defined(__GLIBCXX__)

#if !defined(_GLIBCXX_USE_CLOCK_MONOTONIC)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>

namespace {

// QueryPerformanceCounter exists on Windows 95; a few old machines have no
// counter, so fall back to GetTickCount (milliseconds).
int64_t monotonicNanoseconds() {
    static int64_t freq = -1; // racy first call is harmless: same value
    if (freq < 0) {
        LARGE_INTEGER f;
        freq = (QueryPerformanceFrequency(&f) && f.QuadPart > 0) ? f.QuadPart : 0;
    }
    if (freq > 0) {
        LARGE_INTEGER c;
        if (QueryPerformanceCounter(&c)) {
            const int64_t n = c.QuadPart;
            return (n / freq) * 1000000000LL + (n % freq) * 1000000000LL / freq;
        }
    }
    // GetTickCount wraps after 49.7 days; extend it to 64 bits.
    static DWORD last = 0;
    static int64_t high = 0;
    const DWORD now = GetTickCount();
    if (now < last) high += int64_t(1) << 32;
    last = now;
    return (high + int64_t(now)) * 1000000LL;
}

int64_t realtimeNanoseconds() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft); // 100 ns units since 1601
    const int64_t t = (int64_t(ft.dwHighDateTime) << 32) | int64_t(ft.dwLowDateTime);
    return (t - 116444736000000000LL) * 100;
}

} // namespace

namespace std {
namespace chrono {
inline namespace _V2 {

system_clock::time_point system_clock::now() noexcept {
    return time_point(duration_cast<duration>(nanoseconds(realtimeNanoseconds())));
}

steady_clock::time_point steady_clock::now() noexcept {
    return time_point(duration_cast<duration>(nanoseconds(monotonicNanoseconds())));
}

} // namespace _V2
} // namespace chrono
} // namespace std

#endif
#endif

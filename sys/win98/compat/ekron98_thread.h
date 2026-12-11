// std::mutex, std::recursive_mutex, std::thread and std::this_thread for the
// Windows 95/98/ME build (docs/WINDOWS98.md).
//
// GCC 9's libstdc++ with the win32 thread model leaves them out
// (_GLIBCXX_HAS_GTHREADS isn't defined), and MinGW-w64's winpthreads needs
// Windows XP. This header fills the gap with what Windows 98 has: the
// mutexes are libgcc's own (gthr-win32.c: a counter and a semaphore, made
// for 9x, which has no TryEnterCriticalSection), threads come from
// msvcrt's _beginthreadex. Only what the game uses is here; lock_guard,
// unique_lock and scoped_lock are libstdc++'s.
//
// Included by the <mutex> and <thread> wrappers next to this file, which
// CMake puts in front of the compiler's headers for EKRON_WINDOWS_98.
#ifndef EKRON98_THREAD_H
#define EKRON98_THREAD_H

#if defined(_WIN32) && defined(__GLIBCXX__) && !defined(_GLIBCXX_HAS_GTHREADS)

#include <bits/gthr.h>
#include <chrono>
#include <cstddef>
#include <exception>
#include <functional>
#include <memory>
#include <ostream>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>

#include <process.h> // _beginthreadex

extern "C" {
// The same declarations as <windows.h>, without the rest of it.
__declspec(dllimport) unsigned long __stdcall WaitForSingleObject(void *, unsigned long);
__declspec(dllimport) int __stdcall CloseHandle(void *);
__declspec(dllimport) void __stdcall Sleep(unsigned long);
__declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
// libgcc (gthr-win32.c); the __gthread_* wrappers skip locking unless the
// program was linked with -mthreads, these always lock.
void __gthr_win32_mutex_init_function(__gthread_mutex_t *);
int __gthr_win32_mutex_lock(__gthread_mutex_t *);
int __gthr_win32_mutex_trylock(__gthread_mutex_t *);
int __gthr_win32_mutex_unlock(__gthread_mutex_t *);
void __gthr_win32_mutex_destroy(__gthread_mutex_t *);
void __gthr_win32_recursive_mutex_init_function(__gthread_recursive_mutex_t *);
int __gthr_win32_recursive_mutex_lock(__gthread_recursive_mutex_t *);
int __gthr_win32_recursive_mutex_trylock(__gthread_recursive_mutex_t *);
int __gthr_win32_recursive_mutex_unlock(__gthread_recursive_mutex_t *);
int __gthr_win32_recursive_mutex_destroy(__gthread_recursive_mutex_t *);
}

namespace std {

class mutex {
public:
    typedef __gthread_mutex_t *native_handle_type;

    mutex() noexcept { __gthr_win32_mutex_init_function(&m_); }
    ~mutex() { __gthr_win32_mutex_destroy(&m_); }
    mutex(const mutex &) = delete;
    mutex &operator=(const mutex &) = delete;

    void lock() {
        if (__gthr_win32_mutex_lock(&m_) != 0)
            __throw_system_error(int(errc::resource_deadlock_would_occur));
    }
    bool try_lock() noexcept { return __gthr_win32_mutex_trylock(&m_) == 0; }
    void unlock() { __gthr_win32_mutex_unlock(&m_); }
    native_handle_type native_handle() noexcept { return &m_; }

private:
    __gthread_mutex_t m_;
};

class recursive_mutex {
public:
    typedef __gthread_recursive_mutex_t *native_handle_type;

    recursive_mutex() noexcept { __gthr_win32_recursive_mutex_init_function(&m_); }
    ~recursive_mutex() { __gthr_win32_recursive_mutex_destroy(&m_); }
    recursive_mutex(const recursive_mutex &) = delete;
    recursive_mutex &operator=(const recursive_mutex &) = delete;

    void lock() {
        if (__gthr_win32_recursive_mutex_lock(&m_) != 0)
            __throw_system_error(int(errc::resource_deadlock_would_occur));
    }
    bool try_lock() noexcept { return __gthr_win32_recursive_mutex_trylock(&m_) == 0; }
    void unlock() { __gthr_win32_recursive_mutex_unlock(&m_); }
    native_handle_type native_handle() noexcept { return &m_; }

private:
    __gthread_recursive_mutex_t m_;
};

class thread {
public:
    typedef void *native_handle_type;

    class id {
    public:
        id() noexcept = default;
        explicit id(unsigned long v) noexcept : v_(v) {}

    private:
        friend class thread;
        friend struct hash<id>;
        friend bool operator==(id a, id b) noexcept { return a.v_ == b.v_; }
        friend bool operator!=(id a, id b) noexcept { return a.v_ != b.v_; }
        friend bool operator<(id a, id b) noexcept { return a.v_ < b.v_; }
        friend bool operator<=(id a, id b) noexcept { return a.v_ <= b.v_; }
        friend bool operator>(id a, id b) noexcept { return a.v_ > b.v_; }
        friend bool operator>=(id a, id b) noexcept { return a.v_ >= b.v_; }
        template <class C, class T> friend basic_ostream<C, T> &operator<<(basic_ostream<C, T> &o, id i) {
            if (i.v_ == 0) return o << "thread::id of a non-executing thread";
            return o << i.v_;
        }
        unsigned long v_ = 0;
    };

    thread() noexcept = default;

    template <class F, class... Args,
              class = typename enable_if<!is_same<typename decay<F>::type, thread>::value>::type>
    explicit thread(F &&f, Args &&...args) {
        typedef tuple<typename decay<F>::type, typename decay<Args>::type...> Call;
        unique_ptr<Call> call(new Call(std::forward<F>(f), std::forward<Args>(args)...));
        unsigned tid = 0;
        const auto h = _beginthreadex(nullptr, 0, &thread::run<Call>, call.get(), 0, &tid);
        if (h == 0) __throw_system_error(int(errc::resource_unavailable_try_again));
        call.release();
        handle_ = reinterpret_cast<void *>(h);
        id_ = id(tid);
    }

    ~thread() {
        if (joinable()) std::terminate();
    }
    thread(const thread &) = delete;
    thread &operator=(const thread &) = delete;
    thread(thread &&o) noexcept { swap(o); }
    thread &operator=(thread &&o) noexcept {
        if (joinable()) std::terminate();
        swap(o);
        return *this;
    }

    void swap(thread &o) noexcept {
        std::swap(handle_, o.handle_);
        std::swap(id_, o.id_);
    }
    bool joinable() const noexcept { return handle_ != nullptr; }
    void join() {
        if (!joinable()) __throw_system_error(int(errc::invalid_argument));
        if (id_.v_ == GetCurrentThreadId()) __throw_system_error(int(errc::resource_deadlock_would_occur));
        WaitForSingleObject(handle_, 0xFFFFFFFFul /* INFINITE */);
        CloseHandle(handle_);
        handle_ = nullptr;
        id_ = id();
    }
    void detach() {
        if (!joinable()) __throw_system_error(int(errc::invalid_argument));
        CloseHandle(handle_);
        handle_ = nullptr;
        id_ = id();
    }
    id get_id() const noexcept { return id_; }
    native_handle_type native_handle() noexcept { return handle_; }
    // 0: "not known" (Windows 98 computers have one processor anyway).
    static unsigned hardware_concurrency() noexcept { return 0; }

private:
    template <class Call, size_t... I> static void call(Call &c, index_sequence<I...>) {
        std::invoke(std::move(std::get<I>(c))...);
    }
    template <class Call> static unsigned __stdcall run(void *p) {
        unique_ptr<Call> c(static_cast<Call *>(p));
        try {
            call(*c, make_index_sequence<tuple_size<Call>::value>());
        } catch (...) {
            std::terminate();
        }
        return 0;
    }

    void *handle_ = nullptr;
    id id_;
};

inline void swap(thread &a, thread &b) noexcept { a.swap(b); }

template <> struct hash<thread::id> {
    size_t operator()(const thread::id &i) const noexcept { return hash<unsigned long>()(i.v_); }
};

namespace this_thread {

inline thread::id get_id() noexcept { return thread::id(GetCurrentThreadId()); }
// SwitchToThread is NT only.
inline void yield() noexcept { Sleep(0); }

template <class Rep, class Period> void sleep_for(const chrono::duration<Rep, Period> &d) {
    if (d <= d.zero()) return;
    auto ms = chrono::duration_cast<chrono::milliseconds>(d);
    if (ms < d) ++ms;
    const long long n = ms.count();
    Sleep(n >= 0xFFFFFFFELL ? 0xFFFFFFFEul : static_cast<unsigned long>(n));
}

template <class Clock, class Duration> void sleep_until(const chrono::time_point<Clock, Duration> &t) {
    auto now = Clock::now();
    while (now < t) {
        sleep_for(t - now);
        now = Clock::now();
    }
}

} // namespace this_thread

} // namespace std

#endif // _WIN32 && __GLIBCXX__ && !_GLIBCXX_HAS_GTHREADS
#endif // EKRON98_THREAD_H

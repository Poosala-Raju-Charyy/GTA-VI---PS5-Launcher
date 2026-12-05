#include "os_shim/win32/sce_kernel.h"

#include <new>

namespace ps5::shim::win32 {

namespace {

struct ThreadLaunchContext {
    SceThreadEntry entry = nullptr;
    void* arg = nullptr;
    std::string name;
};

int map_priority_to_win32(int ps5_prio) {
    if (ps5_prio < -10) return THREAD_PRIORITY_HIGHEST;
    if (ps5_prio < 0) return THREAD_PRIORITY_ABOVE_NORMAL;
    if (ps5_prio > 10) return THREAD_PRIORITY_LOWEST;
    if (ps5_prio > 0) return THREAD_PRIORITY_BELOW_NORMAL;
    return THREAD_PRIORITY_NORMAL;
}

void set_thread_name_win32(HANDLE thread, const std::string& utf8_name) {
    if (!thread || utf8_name.empty()) {
        return;
    }
    int wide_len = MultiByteToWideChar(CP_UTF8, 0, utf8_name.c_str(), -1, nullptr, 0);
    if (wide_len <= 1) {
        return;
    }
    std::wstring wide_name(static_cast<size_t>(wide_len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8_name.c_str(), -1, wide_name.data(), wide_len);
    SetThreadDescription(thread, wide_name.c_str());
}

DWORD WINAPI win32_thread_trampoline(LPVOID raw_ctx) {
    auto* ctx = static_cast<ThreadLaunchContext*>(raw_ctx);
    SceThreadEntry entry = ctx->entry;
    void* arg = ctx->arg;
    delete ctx;

    if (entry) {
        entry(arg);
    }
    return 0;
}

} // namespace

int scePthreadCreate(ScePthread* out_thread, const ScePthreadAttr* attr, SceThreadEntry entry, void* arg) {
    if (!out_thread || !entry) {
        return -1;
    }

    auto* ctx = new (std::nothrow) ThreadLaunchContext{};
    if (!ctx) {
        return -2;
    }
    ctx->entry = entry;
    ctx->arg = arg;
    if (attr) {
        ctx->name = attr->name;
    }

    const SIZE_T stack_size = attr ? static_cast<SIZE_T>(attr->stack_size) : 0;
    const DWORD creation_flags = attr ? CREATE_SUSPENDED : 0;

    HANDLE handle = CreateThread(nullptr, stack_size, win32_thread_trampoline, ctx, creation_flags, nullptr);
    if (!handle) {
        delete ctx;
        return -3;
    }

    if (attr) {
        set_thread_name_win32(handle, attr->name);
        SetThreadPriority(handle, map_priority_to_win32(attr->priority));
        if (attr->detached) {
            ResumeThread(handle);
            CloseHandle(handle);
            *out_thread = nullptr;
            return 0;
        }
        ResumeThread(handle);
    }

    *out_thread = handle;
    return 0;
}

int scePthreadJoin(ScePthread thread, void** /*retval*/) {
    if (!thread) {
        return -1;
    }
    DWORD wait_res = WaitForSingleObject(thread, INFINITE);
    if (wait_res != WAIT_OBJECT_0) {
        return -2;
    }
    CloseHandle(thread);
    return 0;
}

int scePthreadDetach(ScePthread thread) {
    if (!thread) {
        return -1;
    }
    return CloseHandle(thread) ? 0 : -2;
}

void scePthreadExit(void* /*retval*/) {
    ExitThread(0);
}

void sceKernelUsleep(uint32_t microseconds) {
    DWORD ms = microseconds / 1000u;
    if (ms == 0 && microseconds > 0) {
        ms = 1;
    }
    Sleep(ms);
}

int scePthreadMutexInit(SceKernelMutex* mutex) {
    if (!mutex) return -1;
    InitializeSRWLock(mutex);
    return 0;
}

int scePthreadMutexDestroy(SceKernelMutex* mutex) {
    if (!mutex) return -1;
    // SRWLOCK requires no explicit destruction on Windows
    *mutex = SRWLOCK_INIT;
    return 0;
}

int scePthreadMutexLock(SceKernelMutex* mutex) {
    if (!mutex) return -1;
    AcquireSRWLockExclusive(mutex);
    return 0;
}

int scePthreadMutexTryLock(SceKernelMutex* mutex) {
    if (!mutex) return -1;
    return TryAcquireSRWLockExclusive(mutex) ? 0 : 1;
}

int scePthreadMutexUnlock(SceKernelMutex* mutex) {
    if (!mutex) return -1;
    ReleaseSRWLockExclusive(mutex);
    return 0;
}

int scePthreadCondInit(SceKernelCond* cond) {
    if (!cond) return -1;
    InitializeConditionVariable(cond);
    return 0;
}

int scePthreadCondDestroy(SceKernelCond* cond) {
    if (!cond) return -1;
    // CONDITION_VARIABLE requires no explicit destruction on Windows
    *cond = CONDITION_VARIABLE_INIT;
    return 0;
}

int scePthreadCondSignal(SceKernelCond* cond) {
    if (!cond) return -1;
    WakeConditionVariable(cond);
    return 0;
}

int scePthreadCondBroadcast(SceKernelCond* cond) {
    if (!cond) return -1;
    WakeAllConditionVariable(cond);
    return 0;
}

int scePthreadCondWait(SceKernelCond* cond, SceKernelMutex* mutex, uint32_t timeout_ms) {
    if (!cond || !mutex) return -1;
    BOOL ok = SleepConditionVariableSRW(cond, mutex, timeout_ms, 0);
    if (!ok) {
        return (GetLastError() == ERROR_TIMEOUT) ? 1 : -2;
    }
    return 0;
}

int sceKernelCreateEventFlag(SceKernelEventFlag* out_ef, const char* name, bool manual_reset, bool initial_state) {
    if (!out_ef) return -1;

    std::wstring wide_name;
    LPCWSTR name_ptr = nullptr;
    if (name && name[0] != '\0') {
        int len = MultiByteToWideChar(CP_UTF8, 0, name, -1, nullptr, 0);
        if (len > 1) {
            wide_name.resize(static_cast<size_t>(len), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, name, -1, wide_name.data(), len);
            name_ptr = wide_name.c_str();
        }
    }

    HANDLE ev = CreateEventW(nullptr, manual_reset ? TRUE : FALSE, initial_state ? TRUE : FALSE, name_ptr);
    if (!ev) {
        return -2;
    }
    *out_ef = ev;
    return 0;
}

int sceKernelSetEventFlag(SceKernelEventFlag ef) {
    if (!ef) return -1;
    return SetEvent(ef) ? 0 : -2;
}

int sceKernelClearEventFlag(SceKernelEventFlag ef) {
    if (!ef) return -1;
    return ResetEvent(ef) ? 0 : -2;
}

int sceKernelWaitEventFlag(SceKernelEventFlag ef, uint32_t timeout_ms) {
    if (!ef) return -1;
    DWORD res = WaitForSingleObject(ef, timeout_ms);
    if (res == WAIT_OBJECT_0) return 0;
    if (res == WAIT_TIMEOUT) return 1;
    return -2;
}

int sceKernelDeleteEventFlag(SceKernelEventFlag ef) {
    if (!ef) return -1;
    return CloseHandle(ef) ? 0 : -2;
}

} // namespace ps5::shim::win32

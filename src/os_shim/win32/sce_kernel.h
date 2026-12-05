#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <string>

namespace ps5::shim::win32 {

using ScePthread = HANDLE;
using SceKernelMutex = SRWLOCK;
using SceKernelCond = CONDITION_VARIABLE;
using SceKernelEventFlag = HANDLE;
using SceThreadEntry = void* (*)(void*);

struct ScePthreadAttr {
    size_t stack_size = 0;       // 0 uses Win32 default stack size
    int priority = 0;            // Mapped to Win32 thread priority
    bool detached = false;
    std::string name;
};

int scePthreadCreate(ScePthread* out_thread, const ScePthreadAttr* attr, SceThreadEntry entry, void* arg);
int scePthreadJoin(ScePthread thread, void** retval);
int scePthreadDetach(ScePthread thread);
void scePthreadExit(void* retval);
void sceKernelUsleep(uint32_t microseconds);

// Mutex shim backed by Win32 SRWLOCK (exclusive mode)
int scePthreadMutexInit(SceKernelMutex* mutex);
int scePthreadMutexDestroy(SceKernelMutex* mutex);
int scePthreadMutexLock(SceKernelMutex* mutex);
int scePthreadMutexTryLock(SceKernelMutex* mutex);
int scePthreadMutexUnlock(SceKernelMutex* mutex);

// Condition variable shim backed by Win32 CONDITION_VARIABLE
int scePthreadCondInit(SceKernelCond* cond);
int scePthreadCondDestroy(SceKernelCond* cond);
int scePthreadCondSignal(SceKernelCond* cond);
int scePthreadCondBroadcast(SceKernelCond* cond);
int scePthreadCondWait(SceKernelCond* cond, SceKernelMutex* mutex, uint32_t timeout_ms = INFINITE);

// Event flag shim backed by manual/auto-reset Win32 event handle
int sceKernelCreateEventFlag(SceKernelEventFlag* out_ef, const char* name, bool manual_reset, bool initial_state);
int sceKernelSetEventFlag(SceKernelEventFlag ef);
int sceKernelClearEventFlag(SceKernelEventFlag ef);
int sceKernelWaitEventFlag(SceKernelEventFlag ef, uint32_t timeout_ms = INFINITE);
int sceKernelDeleteEventFlag(SceKernelEventFlag ef);

} // namespace ps5::shim::win32

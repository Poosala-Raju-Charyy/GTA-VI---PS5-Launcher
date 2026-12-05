#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>
#include <string>

namespace ps5::shim::win32 {

using SceFileHandle = HANDLE;

enum SceOpenFlags : uint32_t {
    SCE_O_RDONLY = 1u << 0,
    SCE_O_WRONLY = 1u << 1,
    SCE_O_RDWR   = 1u << 2,
    SCE_O_CREAT  = 1u << 3,
    SCE_O_TRUNC  = 1u << 4,
    SCE_O_APPEND = 1u << 5,
    SCE_O_ASYNC  = 1u << 6
};

enum SceSeekWhence : int {
    SCE_SEEK_SET = 0,
    SCE_SEEK_CUR = 1,
    SCE_SEEK_END = 2
};

struct AsyncReadRequest {
    HANDLE event = nullptr;
    OVERLAPPED overlapped{};
    DWORD bytes_transferred = 0;
    bool completed = false;
    LONG error_code = ERROR_SUCCESS;
};

// Translates a virtual PS5/game path (e.g. "/app0/data/pak0.bin") into a host Windows path
std::wstring resolve_host_path(const std::wstring& host_root, const std::string& virtual_path);

int sceKernelOpen(const std::wstring& host_path, uint32_t flags, SceFileHandle* out_handle);
int sceKernelClose(SceFileHandle handle);

int64_t sceKernelRead(SceFileHandle handle, void* dst, uint64_t size);
int64_t sceKernelWrite(SceFileHandle handle, const void* src, uint64_t size);
int64_t sceKernelLseek(SceFileHandle handle, int64_t offset, int whence);

// Overlapped I/O helpers for non-blocking / async file reads on Windows 10
bool sceKernelReadAsyncStart(SceFileHandle handle, void* dst, DWORD size, uint64_t file_offset,
                             AsyncReadRequest& out_req);
bool sceKernelReadAsyncPoll(SceFileHandle handle, AsyncReadRequest& req, bool wait, DWORD timeout_ms = INFINITE);
void sceKernelReadAsyncCleanup(AsyncReadRequest& req);

} // namespace ps5::shim::win32

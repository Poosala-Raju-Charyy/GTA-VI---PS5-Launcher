#include "os_shim/win32/sce_io.h"

namespace ps5::shim::win32 {

namespace {

std::wstring utf8_to_wide(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (len <= 1) {
        return {};
    }
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, out.data(), len);
    out.pop_back(); // remove trailing null
    return out;
}

} // namespace

std::wstring resolve_host_path(const std::wstring& host_root, const std::string& virtual_path) {
    std::wstring rel = utf8_to_wide(virtual_path);
    for (wchar_t& ch : rel) {
        if (ch == L'/') {
            ch = L'\\';
        }
    }
    while (!rel.empty() && rel.front() == L'\\') {
        rel.erase(rel.begin());
    }

    std::wstring base = host_root;
    if (!base.empty() && base.back() != L'\\') {
        base.push_back(L'\\');
    }
    return base + rel;
}

int sceKernelOpen(const std::wstring& host_path, uint32_t flags, SceFileHandle* out_handle) {
    if (host_path.empty() || !out_handle) {
        return -1;
    }

    DWORD access = 0;
    if (flags & SCE_O_RDWR) {
        access = GENERIC_READ | GENERIC_WRITE;
    } else {
        if (flags & SCE_O_RDONLY) access |= GENERIC_READ;
        if (flags & SCE_O_WRONLY) access |= GENERIC_WRITE;
        if (access == 0) access = GENERIC_READ;
    }

    DWORD disposition = OPEN_EXISTING;
    if ((flags & SCE_O_CREAT) && (flags & SCE_O_TRUNC)) {
        disposition = CREATE_ALWAYS;
    } else if (flags & SCE_O_CREAT) {
        disposition = OPEN_ALWAYS;
    } else if (flags & SCE_O_TRUNC) {
        disposition = TRUNCATE_EXISTING;
    }

    DWORD file_flags = FILE_ATTRIBUTE_NORMAL;
    if (flags & SCE_O_ASYNC) {
        file_flags |= FILE_FLAG_OVERLAPPED;
    }

    HANDLE h = CreateFileW(host_path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, disposition, file_flags, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return -2;
    }

    *out_handle = h;
    return 0;
}

int sceKernelClose(SceFileHandle handle) {
    if (!handle || handle == INVALID_HANDLE_VALUE) {
        return -1;
    }
    return CloseHandle(handle) ? 0 : -2;
}

int64_t sceKernelRead(SceFileHandle handle, void* dst, uint64_t size) {
    if (!handle || handle == INVALID_HANDLE_VALUE || !dst) {
        return -1;
    }
    if (size == 0) {
        return 0;
    }

    uint64_t total = 0;
    auto* bytes = static_cast<uint8_t*>(dst);

    while (total < size) {
        const uint64_t remaining = size - total;
        const DWORD chunk = static_cast<DWORD>(remaining > MAXDWORD ? MAXDWORD : remaining);
        DWORD read_bytes = 0;
        if (!ReadFile(handle, bytes + total, chunk, &read_bytes, nullptr)) {
            return (total > 0) ? static_cast<int64_t>(total) : -2;
        }
        if (read_bytes == 0) {
            break; // EOF
        }
        total += read_bytes;
    }

    return static_cast<int64_t>(total);
}

int64_t sceKernelWrite(SceFileHandle handle, const void* src, uint64_t size) {
    if (!handle || handle == INVALID_HANDLE_VALUE || !src) {
        return -1;
    }
    if (size == 0) {
        return 0;
    }

    uint64_t total = 0;
    const auto* bytes = static_cast<const uint8_t*>(src);

    while (total < size) {
        const uint64_t remaining = size - total;
        const DWORD chunk = static_cast<DWORD>(remaining > MAXDWORD ? MAXDWORD : remaining);
        DWORD written = 0;
        if (!WriteFile(handle, bytes + total, chunk, &written, nullptr)) {
            return (total > 0) ? static_cast<int64_t>(total) : -2;
        }
        total += written;
    }

    return static_cast<int64_t>(total);
}

int64_t sceKernelLseek(SceFileHandle handle, int64_t offset, int whence) {
    if (!handle || handle == INVALID_HANDLE_VALUE) {
        return -1;
    }

    DWORD move_method = FILE_BEGIN;
    switch (whence) {
        case SCE_SEEK_SET: move_method = FILE_BEGIN; break;
        case SCE_SEEK_CUR: move_method = FILE_CURRENT; break;
        case SCE_SEEK_END: move_method = FILE_END; break;
        default: return -2;
    }

    LARGE_INTEGER dist{};
    dist.QuadPart = offset;
    LARGE_INTEGER new_pos{};
    if (!SetFilePointerEx(handle, dist, &new_pos, move_method)) {
        return -3;
    }
    return new_pos.QuadPart;
}

bool sceKernelReadAsyncStart(SceFileHandle handle, void* dst, DWORD size, uint64_t file_offset,
                             AsyncReadRequest& out_req) {
    if (!handle || handle == INVALID_HANDLE_VALUE || !dst || size == 0) {
        return false;
    }

    sceKernelReadAsyncCleanup(out_req);
    out_req.event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!out_req.event) {
        return false;
    }

    out_req.overlapped.Offset = static_cast<DWORD>(file_offset & 0xFFFFFFFFULL);
    out_req.overlapped.OffsetHigh = static_cast<DWORD>((file_offset >> 32) & 0xFFFFFFFFULL);
    out_req.overlapped.hEvent = out_req.event;
    out_req.bytes_transferred = 0;
    out_req.completed = false;
    out_req.error_code = ERROR_SUCCESS;

    DWORD bytes_read = 0;
    BOOL ok = ReadFile(handle, dst, size, &bytes_read, &out_req.overlapped);
    if (ok) {
        out_req.bytes_transferred = bytes_read;
        out_req.completed = true;
        SetEvent(out_req.event);
        return true;
    }

    DWORD err = GetLastError();
    if (err == ERROR_IO_PENDING) {
        return true;
    }

    out_req.error_code = static_cast<LONG>(err);
    sceKernelReadAsyncCleanup(out_req);
    return false;
}

bool sceKernelReadAsyncPoll(SceFileHandle handle, AsyncReadRequest& req, bool wait, DWORD timeout_ms) {
    if (!handle || handle == INVALID_HANDLE_VALUE || !req.event) {
        return false;
    }
    if (req.completed) {
        return req.error_code == ERROR_SUCCESS;
    }

    DWORD effective_timeout = wait ? timeout_ms : 0;
    DWORD wait_res = WaitForSingleObject(req.event, effective_timeout);
    if (wait_res == WAIT_TIMEOUT) {
        return !wait; // still pending when non-blocking
    }
    if (wait_res != WAIT_OBJECT_0) {
        req.error_code = static_cast<LONG>(GetLastError());
        return false;
    }

    DWORD transferred = 0;
    if (!GetOverlappedResult(handle, &req.overlapped, &transferred, FALSE)) {
        req.error_code = static_cast<LONG>(GetLastError());
        req.completed = true;
        return false;
    }

    req.bytes_transferred = transferred;
    req.completed = true;
    req.error_code = ERROR_SUCCESS;
    return true;
}

void sceKernelReadAsyncCleanup(AsyncReadRequest& req) {
    if (req.event) {
        CloseHandle(req.event);
        req.event = nullptr;
    }
    req.overlapped = {};
    req.bytes_transferred = 0;
    req.completed = false;
    req.error_code = ERROR_SUCCESS;
}

} // namespace ps5::shim::win32

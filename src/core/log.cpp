#include "log.h"

#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace ps5_launcher::core::log {

namespace {

std::atomic<int> g_level{static_cast<int>(LogLevel::Info)};
std::mutex g_logMutex;

const char* levelLabel(LogLevel lvl) noexcept {
    switch (lvl) {
        case LogLevel::Trace: return "TRACE";
        case LogLevel::Debug: return "DEBUG";
        case LogLevel::Info:  return "INFO ";
        case LogLevel::Warn:  return "WARN ";
        case LogLevel::Error: return "ERROR";
    }
    return "INFO ";
}

} // namespace

void setLevel(LogLevel lvl) noexcept {
    g_level.store(static_cast<int>(lvl), std::memory_order_relaxed);
}

LogLevel level() noexcept {
    return static_cast<LogLevel>(g_level.load(std::memory_order_relaxed));
}

void write(LogLevel lvl, std::string_view tag, std::string_view message) {
    if (static_cast<int>(lvl) < g_level.load(std::memory_order_relaxed)) {
        return;
    }

    std::string formatted;
    formatted.reserve(tag.size() + message.size() + 32);
    formatted.append("[ps5-launcher][");
    formatted.append(levelLabel(lvl));
    formatted.append("][");
    formatted.append(tag);
    formatted.append("] ");
    formatted.append(message);

    std::lock_guard<std::mutex> lock(g_logMutex);
#if defined(_WIN32)
    std::string dbg = formatted + "\n";
    OutputDebugStringA(dbg.c_str());
#endif
    FILE* out = (lvl >= LogLevel::Warn) ? stderr : stdout;
    std::fprintf(out, "%s\n", formatted.c_str());
    std::fflush(out);
}

} // namespace ps5_launcher::core::log

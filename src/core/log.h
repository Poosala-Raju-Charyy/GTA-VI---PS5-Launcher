#pragma once

#include "config.h"

#include <string_view>

namespace ps5_launcher::core::log {

void setLevel(LogLevel level) noexcept;
LogLevel level() noexcept;

void write(LogLevel lvl, std::string_view tag, std::string_view message);

inline void trace(std::string_view tag, std::string_view msg) { write(LogLevel::Trace, tag, msg); }
inline void debug(std::string_view tag, std::string_view msg) { write(LogLevel::Debug, tag, msg); }
inline void info(std::string_view tag, std::string_view msg)  { write(LogLevel::Info, tag, msg); }
inline void warn(std::string_view tag, std::string_view msg)  { write(LogLevel::Warn, tag, msg); }
inline void error(std::string_view tag, std::string_view msg) { write(LogLevel::Error, tag, msg); }

} // namespace ps5_launcher::core::log

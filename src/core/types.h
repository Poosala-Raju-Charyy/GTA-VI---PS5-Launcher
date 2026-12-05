#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <string_view>

namespace ps5_launcher::core {

using u8  = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

using i8  = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;

using usize = std::size_t;

enum class StatusCode : i32 {
    Ok = 0,
    InvalidArgument = -1,
    NotFound = -2,
    NotInitialized = -3,
    IoError = -4,
    ParseError = -5,
    Unsupported = -6
};

struct Result {
    StatusCode code = StatusCode::Ok;
    std::string message;

    bool ok() const noexcept { return code == StatusCode::Ok; }
    explicit operator bool() const noexcept { return ok(); }

    static Result success() { return Result{StatusCode::Ok, {}}; }
    static Result error(StatusCode c, std::string msg) { return Result{c, std::move(msg)}; }
};

constexpr std::string_view statusName(StatusCode code) noexcept {
    switch (code) {
        case StatusCode::Ok:              return "Ok";
        case StatusCode::InvalidArgument: return "InvalidArgument";
        case StatusCode::NotFound:        return "NotFound";
        case StatusCode::NotInitialized:  return "NotInitialized";
        case StatusCode::IoError:         return "IoError";
        case StatusCode::ParseError:      return "ParseError";
        case StatusCode::Unsupported:     return "Unsupported";
    }
    return "Unknown";
}

} // namespace ps5_launcher::core

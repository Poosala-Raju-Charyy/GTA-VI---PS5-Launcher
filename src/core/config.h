#pragma once

#include "types.h"

#include <string>

namespace ps5_launcher::core {

enum class LogLevel {
    Trace = 0,
    Debug,
    Info,
    Warn,
    Error
};

struct LauncherConfig {
    std::string pkgOrGameDir;
    std::string mountRoot = "/app0";
    std::string entryElf = "/app0/eboot.bin";

    LogLevel logLevel = LogLevel::Info;
    bool dumpStubStats = false;
    bool headlessMode = false;

    u32 audioSampleRate = 48000;
    u8 audioChannels = 2;
    u16 audioBufferFrames = 512;
    float masterVolume = 1.0f;

    float stickDeadzone = 0.12f;
};

} // namespace ps5_launcher::core

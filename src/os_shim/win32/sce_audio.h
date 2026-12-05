#pragma once

#include <cstdint>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace ps5_launcher::audio {

enum class Backend {
    Auto,
    Sdl2,
    XAudio2,
    Wasapi
};

enum class SampleFormat {
    Int16,
    Float32
};

struct AudioSpec {
    uint32_t sampleRate = 48000;
    uint8_t channels = 2;
    SampleFormat format = SampleFormat::Float32;
    uint16_t bufferFrames = 512;
    Backend backend = Backend::Auto;
};

// Pull-based audio callback: fill `outBuffer` with `frameCount` frames of interleaved audio.
using AudioCallback = std::function<void(void* outBuffer, size_t frameCount, const AudioSpec& spec)>;

class SceAudioBridge {
public:
    SceAudioBridge();
    ~SceAudioBridge();

    SceAudioBridge(const SceAudioBridge&) = delete;
    SceAudioBridge& operator=(const SceAudioBridge&) = delete;

    bool initialize(const AudioSpec& spec, AudioCallback callback = nullptr);
    void shutdown();

    bool isInitialized() const noexcept { return initialized_; }
    Backend activeBackend() const noexcept { return activeBackend_; }
    const AudioSpec& spec() const noexcept { return spec_; }

    // Push PCM audio frames when no pull callback is registered (or into an internal ring buffer).
    size_t pushFrames(const void* pcmData, size_t frameCount);
    size_t queuedFrames() const;
    void clearQueue();

    // Volume control: 0.0f (mute) to 1.0f (unity), higher values allowed if backend supports gain.
    void setMasterVolume(float volume) noexcept;
    float masterVolume() const noexcept { return masterVolume_; }

    void setMuted(bool muted) noexcept;
    bool isMuted() const noexcept { return muted_; }

    std::string lastError() const { return lastError_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    AudioSpec spec_{};
    Backend activeBackend_ = Backend::Sdl2;
    AudioCallback userCallback_;
    float masterVolume_ = 1.0f;
    bool muted_ = false;
    bool initialized_ = false;
    std::string lastError_;
};

} // namespace ps5_launcher::audio

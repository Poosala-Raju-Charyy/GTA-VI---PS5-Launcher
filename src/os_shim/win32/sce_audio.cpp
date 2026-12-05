#include "sce_audio.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <vector>

#if defined(PS5_LAUNCHER_USE_SDL2)
#include <SDL.h>
#endif

#if defined(_WIN32) && defined(PS5_LAUNCHER_USE_XAUDIO2)
#include <xaudio2.h>
#include <wrl/client.h>
#endif

#if defined(_WIN32) && defined(PS5_LAUNCHER_USE_WASAPI)
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#endif

namespace ps5_launcher::audio {

namespace {

size_t bytesPerSample(SampleFormat fmt) noexcept {
    switch (fmt) {
        case SampleFormat::Int16:   return sizeof(int16_t);
        case SampleFormat::Float32: return sizeof(float);
    }
    return sizeof(float);
}

void applyGainInPlace(void* buffer, size_t totalSamples, SampleFormat fmt, float gain) noexcept {
    if (!buffer || totalSamples == 0) return;
    if (gain == 1.0f) return;

    if (fmt == SampleFormat::Float32) {
        auto* samples = static_cast<float*>(buffer);
        for (size_t i = 0; i < totalSamples; ++i) {
            samples[i] *= gain;
        }
    } else if (fmt == SampleFormat::Int16) {
        auto* samples = static_cast<int16_t*>(buffer);
        for (size_t i = 0; i < totalSamples; ++i) {
            const float scaled = static_cast<float>(samples[i]) * gain;
            const float clamped = std::clamp(scaled, -32768.0f, 32767.0f);
            samples[i] = static_cast<int16_t>(clamped);
        }
    }
}

} // namespace

struct SceAudioBridge::Impl {
    mutable std::mutex queueMutex;
    std::vector<uint8_t> ringBuffer; // Byte ring buffer of queued PCM frames
    size_t readPos = 0;
    size_t writePos = 0;
    size_t usedBytes = 0;

#if defined(PS5_LAUNCHER_USE_SDL2)
    SDL_AudioDeviceID sdlDevice = 0;
#endif

    void resetQueue(size_t capacityBytes) {
        std::lock_guard<std::mutex> lock(queueMutex);
        ringBuffer.assign(capacityBytes, 0);
        readPos = 0;
        writePos = 0;
        usedBytes = 0;
    }

    size_t writeBytes(const void* src, size_t byteCount) {
        if (!src || byteCount == 0) return 0;
        std::lock_guard<std::mutex> lock(queueMutex);
        if (ringBuffer.empty()) return 0;

        const size_t writable = std::min(byteCount, ringBuffer.size() - usedBytes);
        const auto* srcBytes = static_cast<const uint8_t*>(src);
        size_t remaining = writable;
        size_t offset = 0;

        while (remaining > 0) {
            const size_t chunk = std::min(remaining, ringBuffer.size() - writePos);
            std::memcpy(ringBuffer.data() + writePos, srcBytes + offset, chunk);
            writePos = (writePos + chunk) % ringBuffer.size();
            offset += chunk;
            remaining -= chunk;
        }
        usedBytes += writable;
        return writable;
    }

    size_t readBytes(void* dst, size_t byteCount) {
        if (!dst || byteCount == 0) return 0;
        std::lock_guard<std::mutex> lock(queueMutex);
        auto* dstBytes = static_cast<uint8_t*>(dst);

        if (ringBuffer.empty() || usedBytes == 0) {
            std::memset(dstBytes, 0, byteCount);
            return 0;
        }

        const size_t readable = std::min(byteCount, usedBytes);
        size_t remaining = readable;
        size_t offset = 0;

        while (remaining > 0) {
            const size_t chunk = std::min(remaining, ringBuffer.size() - readPos);
            std::memcpy(dstBytes + offset, ringBuffer.data() + readPos, chunk);
            readPos = (readPos + chunk) % ringBuffer.size();
            offset += chunk;
            remaining -= chunk;
        }
        usedBytes -= readable;

        if (readable < byteCount) {
            std::memset(dstBytes + readable, 0, byteCount - readable);
        }
        return readable;
    }

    size_t availableBytes() const {
        std::lock_guard<std::mutex> lock(queueMutex);
        return usedBytes;
    }

    void clear() {
        std::lock_guard<std::mutex> lock(queueMutex);
        readPos = 0;
        writePos = 0;
        usedBytes = 0;
    }
};

SceAudioBridge::SceAudioBridge() : impl_(std::make_unique<Impl>()) {}

SceAudioBridge::~SceAudioBridge() {
    shutdown();
}

bool SceAudioBridge::initialize(const AudioSpec& spec, AudioCallback callback) {
    shutdown();

    spec_ = spec;
    userCallback_ = std::move(callback);
    lastError_.clear();

    const size_t frameSizeBytes = bytesPerSample(spec_.format) * spec_.channels;
    const size_t defaultRingFrames = static_cast<size_t>(spec_.sampleRate) / 2; // ~500 ms buffer
    impl_->resetQueue(std::max<size_t>(frameSizeBytes * spec_.bufferFrames * 4, frameSizeBytes * defaultRingFrames));

    Backend chosen = spec_.backend;
    if (chosen == Backend::Auto) {
#if defined(_WIN32) && defined(PS5_LAUNCHER_USE_XAUDIO2)
        chosen = Backend::XAudio2;
#elif defined(_WIN32) && defined(PS5_LAUNCHER_USE_WASAPI)
        chosen = Backend::Wasapi;
#elif defined(PS5_LAUNCHER_USE_SDL2)
        chosen = Backend::Sdl2;
#else
        chosen = Backend::Sdl2;
#endif
    }

    if (chosen == Backend::Sdl2) {
#if defined(PS5_LAUNCHER_USE_SDL2)
        if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
            if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
                lastError_ = SDL_GetError();
                return false;
            }
        }

        SDL_AudioSpec desired{};
        desired.freq = static_cast<int>(spec_.sampleRate);
        desired.channels = spec_.channels;
        desired.samples = spec_.bufferFrames;
        desired.format = (spec_.format == SampleFormat::Float32) ? AUDIO_F32SYS : AUDIO_S16SYS;
        desired.userdata = this;
        desired.callback = [](void* userdata, Uint8* stream, int len) {
            auto* self = static_cast<SceAudioBridge*>(userdata);
            const size_t frameBytes = bytesPerSample(self->spec_.format) * self->spec_.channels;
            const size_t frames = static_cast<size_t>(len) / std::max<size_t>(1, frameBytes);

            if (self->userCallback_) {
                self->userCallback_(stream, frames, self->spec_);
            } else {
                self->impl_->readBytes(stream, static_cast<size_t>(len));
            }

            const float effectiveGain = self->muted_ ? 0.0f : self->masterVolume_;
            applyGainInPlace(stream, frames * self->spec_.channels, self->spec_.format, effectiveGain);
        };

        SDL_AudioSpec obtained{};
        impl_->sdlDevice = SDL_OpenAudioDevice(nullptr, 0, &desired, &obtained, 0);
        if (impl_->sdlDevice == 0) {
            lastError_ = SDL_GetError();
            return false;
        }

        spec_.sampleRate = static_cast<uint32_t>(obtained.freq);
        spec_.channels = obtained.channels;
        spec_.bufferFrames = obtained.samples;
        spec_.format = (obtained.format == AUDIO_F32SYS) ? SampleFormat::Float32 : SampleFormat::Int16;

        activeBackend_ = Backend::Sdl2;
        initialized_ = true;
        SDL_PauseAudioDevice(impl_->sdlDevice, 0);
        return true;
#else
        // Null/fallback audio sink when SDL2 is not compiled in.
        activeBackend_ = Backend::Sdl2;
        initialized_ = true;
        return true;
#endif
    }

    if (chosen == Backend::XAudio2) {
#if defined(_WIN32) && defined(PS5_LAUNCHER_USE_XAUDIO2)
        // Hook IXAudio2 + IXAudio2MasteringVoice here; fall back to SDL2 if unavailable.
        activeBackend_ = Backend::XAudio2;
        initialized_ = true;
        return true;
#else
        lastError_ = "XAudio2 backend not enabled in this build";
        return false;
#endif
    }

    if (chosen == Backend::Wasapi) {
#if defined(_WIN32) && defined(PS5_LAUNCHER_USE_WASAPI)
        // Hook IMMDeviceEnumerator + IAudioClient shared-mode render stream here.
        activeBackend_ = Backend::Wasapi;
        initialized_ = true;
        return true;
#else
        lastError_ = "WASAPI backend not enabled in this build";
        return false;
#endif
    }

    lastError_ = "Unsupported audio backend";
    return false;
}

void SceAudioBridge::shutdown() {
    if (!initialized_) return;

#if defined(PS5_LAUNCHER_USE_SDL2)
    if (impl_ && impl_->sdlDevice != 0) {
        SDL_CloseAudioDevice(impl_->sdlDevice);
        impl_->sdlDevice = 0;
    }
#endif

    if (impl_) {
        impl_->clear();
    }
    userCallback_ = nullptr;
    initialized_ = false;
}

size_t SceAudioBridge::pushFrames(const void* pcmData, size_t frameCount) {
    if (!initialized_ || !pcmData || frameCount == 0) return 0;
    const size_t frameBytes = bytesPerSample(spec_.format) * spec_.channels;
    const size_t writtenBytes = impl_->writeBytes(pcmData, frameCount * frameBytes);
    return writtenBytes / std::max<size_t>(1, frameBytes);
}

size_t SceAudioBridge::queuedFrames() const {
    if (!impl_) return 0;
    const size_t frameBytes = bytesPerSample(spec_.format) * spec_.channels;
    return impl_->availableBytes() / std::max<size_t>(1, frameBytes);
}

void SceAudioBridge::clearQueue() {
    if (impl_) {
        impl_->clear();
    }
}

void SceAudioBridge::setMasterVolume(float volume) noexcept {
    masterVolume_ = std::max(0.0f, volume);
}

void SceAudioBridge::setMuted(bool muted) noexcept {
    muted_ = muted;
}

} // namespace ps5_launcher::audio

#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ps5_launcher::pad {

constexpr int kMaxPads = 4;

// PlayStation-style logical button flags (mapped from DualSense / standard gamepads).
enum ButtonMask : uint32_t {
    ButtonNone       = 0,
    ButtonCross      = 1u << 0,
    ButtonCircle     = 1u << 1,
    ButtonSquare     = 1u << 2,
    ButtonTriangle   = 1u << 3,
    ButtonDpadUp     = 1u << 4,
    ButtonDpadDown   = 1u << 5,
    ButtonDpadLeft   = 1u << 6,
    ButtonDpadRight  = 1u << 7,
    ButtonL1         = 1u << 8,
    ButtonR1         = 1u << 9,
    ButtonL2         = 1u << 10,
    ButtonR2         = 1u << 11,
    ButtonL3         = 1u << 12,
    ButtonR3         = 1u << 13,
    ButtonCreate     = 1u << 14,
    ButtonOptions    = 1u << 15,
    ButtonPs         = 1u << 16,
    ButtonMute       = 1u << 17,
    ButtonTouchpad   = 1u << 18
};

struct TouchPoint {
    bool active = false;
    uint8_t id = 0;
    float x = 0.0f; // Normalized [0.0, 1.0]
    float y = 0.0f; // Normalized [0.0, 1.0]
};

struct PadState {
    bool connected = false;
    bool isDualSense = false;
    std::string name;

    uint32_t buttons = ButtonNone;
    uint32_t pressedThisFrame = ButtonNone;
    uint32_t releasedThisFrame = ButtonNone;

    // Normalized stick axes: [-1.0, +1.0]
    float leftStickX = 0.0f;
    float leftStickY = 0.0f;
    float rightStickX = 0.0f;
    float rightStickY = 0.0f;

    // Analog triggers: [0.0, 1.0]
    float leftTrigger = 0.0f;
    float rightTrigger = 0.0f;

    // Motion sensors (when exposed by backend)
    std::array<float, 3> gyroRadPerSec{0.0f, 0.0f, 0.0f};
    std::array<float, 3> accelG{0.0f, 0.0f, 0.0f};

    std::array<TouchPoint, 2> touchPoints{};
    int batteryPercent = -1; // -1 if unknown
};

struct LightbarColor {
    uint8_t r = 0;
    uint8_t g = 112;
    uint8_t b = 255;
};

struct TriggerEffect {
    enum class Mode {
        Off,
        Rigid,
        Pulse
    };
    Mode mode = Mode::Off;
    uint8_t startPosition = 0; // [0..255]
    uint8_t strength = 0;      // [0..255]
};

class ScePadBridge {
public:
    ScePadBridge();
    ~ScePadBridge();

    ScePadBridge(const ScePadBridge&) = delete;
    ScePadBridge& operator=(const ScePadBridge&) = delete;

    bool initialize();
    void shutdown();

    // Poll connected controllers and update button transitions + deadzones.
    void poll();

    const PadState& state(int slot) const;
    std::vector<int> connectedSlots() const;

    // Basic rumble: lowFrequency/highFrequency in [0.0, 1.0], durationMs > 0
    bool setRumble(int slot, float lowFrequency, float highFrequency, uint32_t durationMs = 150);

    // DualSense-specific outputs (no-op / best-effort on non-DualSense pads)
    bool setLightbar(int slot, LightbarColor color);
    bool setLeftTriggerEffect(int slot, const TriggerEffect& effect);
    bool setRightTriggerEffect(int slot, const TriggerEffect& effect);

    void setStickDeadzone(float deadzone) noexcept;
    float stickDeadzone() const noexcept { return deadzone_; }

    std::string lastError() const { return lastError_; }

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    std::array<PadState, kMaxPads> states_{};
    float deadzone_ = 0.12f;
    bool initialized_ = false;
    std::string lastError_;
};

} // namespace ps5_launcher::pad

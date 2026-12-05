#include "sce_pad.h"

#include <algorithm>
#include <cmath>

#if defined(PS5_LAUNCHER_USE_SDL2)
#include <SDL.h>
#endif

namespace ps5_launcher::pad {

namespace {

float normalizeAxis(int16_t raw) noexcept {
    if (raw >= 0) {
        return static_cast<float>(raw) / 32767.0f;
    }
    return static_cast<float>(raw) / 32768.0f;
}

void applyRadialDeadzone(float& x, float& y, float deadzone) noexcept {
    const float mag = std::hypot(x, y);
    if (mag <= deadzone) {
        x = 0.0f;
        y = 0.0f;
        return;
    }
    if (mag > 1e-6f) {
        const float scaled = std::min(1.0f, (mag - deadzone) / std::max(1e-5f, 1.0f - deadzone));
        const float factor = scaled / mag;
        x *= factor;
        y *= factor;
    }
}

bool looksLikeDualSense(const char* name) noexcept {
    if (!name) return false;
    std::string lower(name);
    for (char& c : lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return lower.find("dualsense") != std::string::npos ||
           lower.find("sony interactive entertainment") != std::string::npos ||
           lower.find("ps5") != std::string::npos;
}

} // namespace

struct ScePadBridge::Impl {
#if defined(PS5_LAUNCHER_USE_SDL2)
    std::array<SDL_GameController*, kMaxPads> controllers{nullptr, nullptr, nullptr, nullptr};
#endif
};

ScePadBridge::ScePadBridge() : impl_(std::make_unique<Impl>()) {}

ScePadBridge::~ScePadBridge() {
    shutdown();
}

bool ScePadBridge::initialize() {
    shutdown();
    lastError_.clear();

#if defined(PS5_LAUNCHER_USE_SDL2)
    if ((SDL_WasInit(SDL_INIT_GAMECONTROLLER) & SDL_INIT_GAMECONTROLLER) == 0) {
        if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) < 0) {
            lastError_ = SDL_GetError();
            return false;
        }
    }
    SDL_GameControllerEventState(SDL_ENABLE);
#endif

    initialized_ = true;
    poll();
    return true;
}

void ScePadBridge::shutdown() {
    if (!initialized_) return;

#if defined(PS5_LAUNCHER_USE_SDL2)
    for (auto& ctrl : impl_->controllers) {
        if (ctrl) {
            SDL_GameControllerClose(ctrl);
            ctrl = nullptr;
        }
    }
#endif

    for (auto& s : states_) {
        s = PadState{};
    }
    initialized_ = false;
}

void ScePadBridge::poll() {
    if (!initialized_) return;

#if defined(PS5_LAUNCHER_USE_SDL2)
    SDL_GameControllerUpdate();

    // Open controllers for any unoccupied launcher slots.
    const int numJoysticks = SDL_NumJoysticks();
    for (int slot = 0; slot < kMaxPads; ++slot) {
        if (impl_->controllers[slot] && !SDL_GameControllerGetAttached(impl_->controllers[slot])) {
            SDL_GameControllerClose(impl_->controllers[slot]);
            impl_->controllers[slot] = nullptr;
        }
    }

    for (int j = 0; j < numJoysticks; ++j) {
        if (!SDL_IsGameController(j)) continue;
        const SDL_JoystickID jid = SDL_JoystickGetDeviceInstanceID(j);

        bool alreadyBound = false;
        for (int slot = 0; slot < kMaxPads; ++slot) {
            if (impl_->controllers[slot]) {
                SDL_Joystick* joy = SDL_GameControllerGetJoystick(impl_->controllers[slot]);
                if (joy && SDL_JoystickInstanceID(joy) == jid) {
                    alreadyBound = true;
                    break;
                }
            }
        }
        if (alreadyBound) continue;

        for (int slot = 0; slot < kMaxPads; ++slot) {
            if (!impl_->controllers[slot]) {
                impl_->controllers[slot] = SDL_GameControllerOpen(j);
                break;
            }
        }
    }

    for (int slot = 0; slot < kMaxPads; ++slot) {
        PadState& st = states_[slot];
        const uint32_t prevButtons = st.buttons;
        SDL_GameController* ctrl = impl_->controllers[slot];

        if (!ctrl) {
            st = PadState{};
            continue;
        }

        st.connected = true;
        const char* ctrlName = SDL_GameControllerName(ctrl);
        st.name = ctrlName ? ctrlName : "Controller";
        st.isDualSense = looksLikeDualSense(ctrlName);

        uint32_t nextButtons = ButtonNone;
        // Note: SDL's GameController A/B/X/Y follow Xbox physical layout; swap A/B when mapping PS Cross/Circle.
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_A)) nextButtons |= ButtonCross;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_B)) nextButtons |= ButtonCircle;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_X)) nextButtons |= ButtonSquare;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_Y)) nextButtons |= ButtonTriangle;

        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_DPAD_UP)) nextButtons |= ButtonDpadUp;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_DPAD_DOWN)) nextButtons |= ButtonDpadDown;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_DPAD_LEFT)) nextButtons |= ButtonDpadLeft;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) nextButtons |= ButtonDpadRight;

        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) nextButtons |= ButtonL1;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) nextButtons |= ButtonR1;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_LEFTSTICK)) nextButtons |= ButtonL3;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_RIGHTSTICK)) nextButtons |= ButtonR3;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_BACK)) nextButtons |= ButtonCreate;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_START)) nextButtons |= ButtonOptions;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_GUIDE)) nextButtons |= ButtonPs;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_MISC1)) nextButtons |= ButtonMute;
        if (SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_TOUCHPAD)) nextButtons |= ButtonTouchpad;

        st.leftStickX = normalizeAxis(SDL_GameControllerGetAxis(ctrl, SDL_CONTROLLER_AXIS_LEFTX));
        st.leftStickY = normalizeAxis(SDL_GameControllerGetAxis(ctrl, SDL_CONTROLLER_AXIS_LEFTY));
        st.rightStickX = normalizeAxis(SDL_GameControllerGetAxis(ctrl, SDL_CONTROLLER_AXIS_RIGHTX));
        st.rightStickY = normalizeAxis(SDL_GameControllerGetAxis(ctrl, SDL_CONTROLLER_AXIS_RIGHTY));
        applyRadialDeadzone(st.leftStickX, st.leftStickY, deadzone_);
        applyRadialDeadzone(st.rightStickX, st.rightStickY, deadzone_);

        const float l2Raw = static_cast<float>(SDL_GameControllerGetAxis(ctrl, SDL_CONTROLLER_AXIS_TRIGGERLEFT)) / 32767.0f;
        const float r2Raw = static_cast<float>(SDL_GameControllerGetAxis(ctrl, SDL_CONTROLLER_AXIS_TRIGGERRIGHT)) / 32767.0f;
        st.leftTrigger = std::clamp(l2Raw, 0.0f, 1.0f);
        st.rightTrigger = std::clamp(r2Raw, 0.0f, 1.0f);

        if (st.leftTrigger > 0.15f) nextButtons |= ButtonL2;
        if (st.rightTrigger > 0.15f) nextButtons |= ButtonR2;

        st.buttons = nextButtons;
        st.pressedThisFrame = nextButtons & ~prevButtons;
        st.releasedThisFrame = prevButtons & ~nextButtons;

        const int numFingers = SDL_GameControllerGetNumTouchpadFingers(ctrl, 0);
        for (int f = 0; f < 2; ++f) {
            TouchPoint& tp = st.touchPoints[f];
            tp.active = false;
            tp.id = static_cast<uint8_t>(f);
            if (f < numFingers) {
                Uint8 state = 0;
                float x = 0.0f;
                float y = 0.0f;
                float pressure = 0.0f;
                if (SDL_GameControllerGetTouchpadFinger(ctrl, 0, f, &state, &x, &y, &pressure) == 0 && state != 0) {
                    tp.active = true;
                    tp.x = std::clamp(x, 0.0f, 1.0f);
                    tp.y = std::clamp(y, 0.0f, 1.0f);
                }
            }
        }

        if (SDL_GameControllerHasSensor(ctrl, SDL_SENSOR_GYRO)) {
            SDL_GameControllerGetSensorData(ctrl, SDL_SENSOR_GYRO, st.gyroRadPerSec.data(), 3);
        }
        if (SDL_GameControllerHasSensor(ctrl, SDL_SENSOR_ACCEL)) {
            SDL_GameControllerGetSensorData(ctrl, SDL_SENSOR_ACCEL, st.accelG.data(), 3);
        }

        SDL_Joystick* joy = SDL_GameControllerGetJoystick(ctrl);
        if (joy) {
            const SDL_JoystickPowerLevel pwr = SDL_JoystickCurrentPowerLevel(joy);
            switch (pwr) {
                case SDL_JOYSTICK_POWER_EMPTY:   st.batteryPercent = 0; break;
                case SDL_JOYSTICK_POWER_LOW:     st.batteryPercent = 20; break;
                case SDL_JOYSTICK_POWER_MEDIUM:  st.batteryPercent = 50; break;
                case SDL_JOYSTICK_POWER_FULL:    st.batteryPercent = 100; break;
                case SDL_JOYSTICK_POWER_WIRED:   st.batteryPercent = 100; break;
                default:                         st.batteryPercent = -1; break;
            }
        }
    }
#endif
}

const PadState& ScePadBridge::state(int slot) const {
    static const PadState kEmpty{};
    if (slot < 0 || slot >= kMaxPads) return kEmpty;
    return states_[slot];
}

std::vector<int> ScePadBridge::connectedSlots() const {
    std::vector<int> slots;
    for (int i = 0; i < kMaxPads; ++i) {
        if (states_[i].connected) {
            slots.push_back(i);
        }
    }
    return slots;
}

bool ScePadBridge::setRumble(int slot, float lowFrequency, float highFrequency, uint32_t durationMs) {
    if (!initialized_ || slot < 0 || slot >= kMaxPads) return false;
#if defined(PS5_LAUNCHER_USE_SDL2)
    SDL_GameController* ctrl = impl_->controllers[slot];
    if (!ctrl) return false;
    const uint16_t lo = static_cast<uint16_t>(std::clamp(lowFrequency, 0.0f, 1.0f) * 65535.0f);
    const uint16_t hi = static_cast<uint16_t>(std::clamp(highFrequency, 0.0f, 1.0f) * 65535.0f);
    return SDL_GameControllerRumble(ctrl, lo, hi, durationMs) == 0;
#else
    (void)lowFrequency;
    (void)highFrequency;
    (void)durationMs;
    return false;
#endif
}

bool ScePadBridge::setLightbar(int slot, LightbarColor color) {
    if (!initialized_ || slot < 0 || slot >= kMaxPads || !states_[slot].connected) return false;
#if defined(PS5_LAUNCHER_USE_SDL2)
    SDL_GameController* ctrl = impl_->controllers[slot];
    if (!ctrl || !SDL_GameControllerHasLED(ctrl)) return false;
    return SDL_GameControllerSetLED(ctrl, color.r, color.g, color.b) == 0;
#else
    (void)color;
    return false;
#endif
}

bool ScePadBridge::setLeftTriggerEffect(int slot, const TriggerEffect& effect) {
    if (!initialized_ || slot < 0 || slot >= kMaxPads || !states_[slot].isDualSense) return false;
    // Extend via raw HID output report (0x02) on DualSense when adaptive trigger effects are needed.
    (void)effect;
    return false;
}

bool ScePadBridge::setRightTriggerEffect(int slot, const TriggerEffect& effect) {
    if (!initialized_ || slot < 0 || slot >= kMaxPads || !states_[slot].isDualSense) return false;
    // Extend via raw HID output report (0x02) on DualSense when adaptive trigger effects are needed.
    (void)effect;
    return false;
}

void ScePadBridge::setStickDeadzone(float deadzone) noexcept {
    deadzone_ = std::clamp(deadzone, 0.0f, 0.9f);
}

} // namespace ps5_launcher::pad

#pragma once
#include "Systems/KeyboardMapping.h"
#include "Core/IO/ControllerInput.h"
#include <map>
#include <memory>
#include <set>

namespace R2MEGA::Systems
{
    enum class ControllerMode
    {
        KeyboardAuto,
        Keyboard3,
        Keyboard6,
        Joystick
    };

    // Traduz teclado e gamepads SDL para os dois controles do Mega Drive.
    class Input
    {
    public:
        Input();
        ~Input();
        Input(const Input &) = delete;
        Input &operator=(const Input &) = delete;

        bool initialize();
        void shutdown();
        void handleEvent(const SDL_Event &event, bool enabled);
        Core::ControllerInput::State update(bool enabled);
        void clear();
        void setKeyboardMapping(const KeyboardMapping &mapping);
        void setControllerMode(unsigned player, ControllerMode mode);
        ControllerMode controllerMode(unsigned player) const;
        ControllerMode configuredMode(unsigned player) const { return modes_.at(player); }
        void setGameSupportsSixButtons(bool supported) { gameSupportsSixButtons_ = supported; }
        bool usesSixButtons(unsigned player) const;
        bool fastForwardPressed() const { return tabHeld_ || gamepadFastForwardPressed_; }
        bool rewindPressed() const { return capsLockHeld_ || gamepadRewindPressed_; }
        std::size_t gamepadCount() const { return gamepads_.size(); }

    private:
        struct Binding
        {
            unsigned player, button;
        };
        using Gamepad = std::unique_ptr<SDL_Gamepad, decltype(&SDL_CloseGamepad)>;
        struct Device
        {
            Gamepad handle;
            unsigned slot;
        };
        bool discoverGamepads();
        void openGamepad(SDL_JoystickID id);
        int playerForSlot(unsigned slot) const;

        std::map<SDL_Keycode, Binding> keyMap_;
        std::set<SDL_Keycode> pressedKeys_;
        std::map<SDL_JoystickID, Device> gamepads_;
        std::array<ControllerMode, 2> modes_{ControllerMode::KeyboardAuto, ControllerMode::KeyboardAuto};
        bool gameSupportsSixButtons_ = false;
        bool initialized_ = false;
        bool tabHeld_ = false;
        bool capsLockHeld_ = false;
        bool gamepadFastForwardPressed_ = false;
        bool gamepadRewindPressed_ = false;
    };
}
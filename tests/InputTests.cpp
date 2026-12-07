#include "Systems/Input.h"
#include "Window/KeyboardConfig.h"
#include <SDL3/SDL.h>
#include <filesystem>
#include <fstream>
#include <stdexcept>

using namespace R2MEGA;
using Systems::ControllerMode;

static void require(bool condition)
{
    if (!condition)
        throw std::runtime_error("Falha no teste de entrada");
}

static void key(Systems::Input &input, SDL_Keycode code, bool down, bool enabled = true)
{
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.key = code;
    input.handleEvent(event, enabled);
}

static void pump(Systems::Input &input)
{
    SDL_UpdateJoysticks();
    SDL_Event event;
    while (SDL_PollEvent(&event))
        input.handleEvent(event, true);
}

int main()
{
    SDL_SetHintWithPriority(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT,
                            "0xcafe/0xbabe", SDL_HINT_OVERRIDE);
    require(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK));
    {
        Systems::Input input;
        require(input.controllerMode(0) == ControllerMode::Keyboard3 &&
                input.controllerMode(1) == ControllerMode::Keyboard3);
        key(input, SDLK_J, true);
        key(input, SDLK_K, true);
        key(input, SDLK_L, true);
        key(input, SDLK_Z, true);
        key(input, SDLK_X, true);
        key(input, SDLK_C, true);
        auto state = input.update(true);
        require(state[0] == (Core::ControllerInput::A | Core::ControllerInput::B | Core::ControllerInput::C));
        require(state[1] == (Core::ControllerInput::A | Core::ControllerInput::B | Core::ControllerInput::C));
        require(input.update(false) == Core::ControllerInput::State{});

        for (auto code : {SDLK_U, SDLK_I, SDLK_O, SDLK_V, SDLK_B, SDLK_N})
            key(input, code, true);
        const auto extra = Core::ControllerInput::X | Core::ControllerInput::Y | Core::ControllerInput::Z;
        require(input.update(true) == Core::ControllerInput::State{});
        input.setGameSupportsSixButtons(true);
        state = input.update(true);
        require(state[0] == extra && state[1] == extra);
        input.setControllerMode(0, ControllerMode::Keyboard3);
        key(input, SDLK_U, true);
        state = input.update(true);
        require(state[0] == 0 && state[1] == extra);
        input.setGameSupportsSixButtons(false);
        input.setControllerMode(1, ControllerMode::Keyboard6);
        key(input, SDLK_N, true);
        require(input.update(true)[1] == Core::ControllerInput::Z);

        auto mapping = Systems::defaultKeyboardMapping();
        mapping[0][4] = SDLK_Q;
        input.setKeyboardMapping(mapping);
        key(input, SDLK_J, true);
        require(input.update(true)[0] == 0);
        key(input, SDLK_Q, true);
        require(input.update(true)[0] == Core::ControllerInput::A);
        key(input, SDLK_Q, false);
        SDL_Event lost{};
        lost.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        input.handleEvent(lost, true);
        require(input.update(true)[0] == 0);

        const auto configPath = std::filesystem::current_path() / "input-test-keyboard.ini";
        const auto legacyPath = std::filesystem::current_path() / "input-test-keyboard-legacy.ini";
        {
            auto legacy = mapping;
            legacy[0][4] = SDLK_U;
            std::ofstream file(legacyPath);
            for (const auto &player : legacy)
                for (unsigned button = 0; button < Systems::baseKeyboardButtons; ++button)
                    file << player[button] << '\n';
        }
        Window::KeyboardConfig legacy(legacyPath);
        const auto migrated = legacy.load();
        require(migrated[0][4] == SDLK_U && migrated[1][4] == SDLK_Z &&
                migrated[0][8] == 0 && migrated[0][9] == SDLK_I && migrated[1][10] == SDLK_N);
        mapping[1][10] = SDLK_M;
        Window::KeyboardConfig config(configPath);
        require(config.save(mapping));
        Window::KeyboardConfig reloaded(configPath);
        require(reloaded.load() == mapping);
        mapping = Systems::defaultKeyboardMapping();
        require(reloaded.save(mapping));
        Window::KeyboardConfig replaced(configPath);
        require(replaced.load() == mapping);

        SDL_VirtualJoystickDesc desc{};
        SDL_INIT_INTERFACE(&desc);
        desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
        desc.vendor_id = 0xcafe;
        desc.product_id = 0xbabe;
        desc.name = "R2MEGA virtual gamepad";
        desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
        desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
        desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
        desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
        const auto id = SDL_AttachVirtualJoystick(&desc);
        require(id != 0 && SDL_IsGamepad(id));
        auto *virtualPad = SDL_OpenJoystick(id);
        require(virtualPad != nullptr);
        require(input.initialize());
        pump(input);
        require(input.gamepadCount() == 1);
        input.update(true);
        require(!input.fastForwardPressed() && !input.rewindPressed());
        require(SDL_SetJoystickVirtualAxis(virtualPad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767));
        pump(input);
        input.update(true);
        require(input.fastForwardPressed() && !input.rewindPressed());
        key(input, SDLK_TAB, true);
        require(SDL_SetJoystickVirtualAxis(virtualPad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768));
        pump(input);
        input.update(true);
        require(input.fastForwardPressed() && !input.rewindPressed());
        key(input, SDLK_CAPSLOCK, true);
        require(input.fastForwardPressed() && input.rewindPressed());
        key(input, SDLK_TAB, false);
        require(!input.fastForwardPressed() && input.rewindPressed());
        key(input, SDLK_CAPSLOCK, false);
        require(!input.fastForwardPressed() && !input.rewindPressed());
        key(input, SDLK_CAPSLOCK, true);
        input.handleEvent(lost, true);
        require(!input.fastForwardPressed() && !input.rewindPressed());
        require(SDL_SetJoystickVirtualAxis(virtualPad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 32767));
        pump(input);
        input.update(true);
        require(input.rewindPressed() && !input.fastForwardPressed());
        require(SDL_SetJoystickVirtualAxis(virtualPad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767));
        pump(input);
        input.update(false);
        require(!input.fastForwardPressed() && !input.rewindPressed());
        require(SDL_SetJoystickVirtualAxis(virtualPad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768));
        key(input, SDLK_Q, true);
        input.setControllerMode(1, ControllerMode::Joystick);
        require(input.update(true)[0] == Core::ControllerInput::A);
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_WEST, true));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_SOUTH, true));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_EAST, true));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_START, true));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_NORTH, true));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, true));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, true));
        pump(input);
        state = input.update(true);
        require(state[0] == Core::ControllerInput::A && state[1] == (Core::ControllerInput::A | Core::ControllerInput::B |
                                                                     Core::ControllerInput::C | Core::ControllerInput::Start));
        input.setGameSupportsSixButtons(true);
        require(input.update(true)[1] == (state[1] | extra));
        key(input, SDLK_Q, false);
        input.setControllerMode(1, ControllerMode::Keyboard3);
        input.setControllerMode(0, ControllerMode::Joystick);
        require(input.update(true)[0] == (state[1] | extra));
        input.setGameSupportsSixButtons(false);
        require(input.update(true)[0] == state[1]);
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_WEST, false));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_SOUTH, false));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_EAST, false));
        require(SDL_SetJoystickVirtualButton(virtualPad, SDL_GAMEPAD_BUTTON_START, false));
        require(SDL_SetJoystickVirtualAxis(virtualPad, SDL_GAMEPAD_AXIS_LEFTX, -32768));
        pump(input);
        require(input.update(true)[0] == Core::ControllerInput::Left);
        SDL_CloseJoystick(virtualPad);
        SDL_DetachVirtualJoystick(id);
        pump(input);
        require(input.gamepadCount() == 0 && input.update(true)[0] == 0 && !input.fastForwardPressed());
        input.shutdown();
    }
    SDL_Quit();
}
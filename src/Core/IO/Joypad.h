#pragma once
#include "Core/IO/ControllerInput.h"
#include <cstdint>

namespace R2MEGA::Core
{
    // TH seleciona as linhas ativas em zero. Os pulsos extras identificam o controle de seis botões.
    class Joypad
    {
    public:
        static std::uint8_t read(std::uint16_t buttons, bool thHigh, unsigned pulses)
        {
            std::uint8_t lines = thHigh ? 0x7f : 0x33;
            if (buttons & ControllerInput::Up)
                lines &= ~std::uint8_t(0x01);
            if (buttons & ControllerInput::Down)
                lines &= ~std::uint8_t(0x02);
            if (thHigh)
            {
                if (buttons & ControllerInput::Left)
                    lines &= ~std::uint8_t(0x04);
                if (buttons & ControllerInput::Right)
                    lines &= ~std::uint8_t(0x08);
                if (buttons & ControllerInput::B)
                    lines &= ~std::uint8_t(0x10);
                if (buttons & ControllerInput::C)
                    lines &= ~std::uint8_t(0x20);
            }
            else
            {
                if (buttons & ControllerInput::A)
                    lines &= ~std::uint8_t(0x10);
                if (buttons & ControllerInput::Start)
                    lines &= ~std::uint8_t(0x20);
            }
            if (thHigh && pulses == 3)
            {
                // D3..D0 = Mode, X, Y, Z. Mode permanece solto.
                lines |= 0x0f;
                if (buttons & ControllerInput::X)
                    lines &= ~std::uint8_t(0x04);
                if (buttons & ControllerInput::Y)
                    lines &= ~std::uint8_t(0x02);
                if (buttons & ControllerInput::Z)
                    lines &= ~std::uint8_t(0x01);
            }
            else if (!thHigh && pulses == 2)
                lines &= 0xf0;
            else if (!thHigh && pulses == 3)
                lines |= 0x0f;
            return lines;
        }
    };
}
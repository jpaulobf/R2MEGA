#pragma once

#include <array>
#include <cstdint>
#include "Core/IO/ControllerInput.h"

namespace R2MEGA::Core
{
    class StateArchive;

    enum class ConsoleRegion : std::uint8_t
    {
        Usa,
        Japan
    };

    // Registradores da área A10000-A1001F vistos pelo 68000.
    class ControllerPorts
    {
    public:
        void reset();
        std::uint8_t readByte(unsigned offset, std::uint64_t masterCycles = 0) const;
        void writeByte(unsigned offset, std::uint8_t value, std::uint64_t masterCycles = 0);
        void setSixButton(unsigned player, bool enabled);
        ConsoleRegion consoleRegion() const { return consoleRegion_; }
        void setConsoleRegion(ConsoleRegion region) { consoleRegion_ = region; }

        // Atualiza as linhas de entrada sem alterar os registradores programados pela ROM.
        void setButtons(unsigned player, std::uint16_t buttons) { input_.setButtons(player, buttons); }
        std::uint16_t buttons(unsigned player) const { return input_.buttons(player); }

    private:
        friend class Board;
        void archiveState(StateArchive &ar);

        struct Pad
        {
            bool sixButton = false;
            unsigned pulses = 0;
            std::uint64_t deadline = 0;
            std::uint64_t thReleaseDeadline = 0;
        };
        bool thHigh(unsigned dataIndex) const;

        // Cada registrador ocupa uma palavra, mas usa apenas o byte baixo.
        std::array<std::uint8_t, 16> registers_{};
        std::array<Pad, 2> pads_{};
        ControllerInput input_;
        ConsoleRegion consoleRegion_ = ConsoleRegion::Usa;
    };
}
#include "Core/IO/ControllerPorts.h"
#include "Core/IO/Joypad.h"
#include "Core/Scheduler/Scheduler.h"
#include <stdexcept>

namespace R2MEGA::Core
{
    // O contador interno volta à fase inicial após cerca de 1,6 ms sem pulsos.
    constexpr auto padTimeout = Scheduler::MasterClock * std::uint64_t(16) / 10000;
    // Ao liberar TH baixo, o multiplexador do controle demora a selecionar B/C.
    constexpr std::uint64_t thReleaseDelay = 172; // Ciclos mestres, medidos no controle MK-1650.

    void ControllerPorts::reset()
    {
        registers_.fill(0);
        input_.reset();
        for (auto &pad : pads_)
            pad = Pad{pad.sixButton};
    }

    void ControllerPorts::setSixButton(unsigned player, bool enabled)
    {
        auto &pad = pads_.at(player);
        if (pad.sixButton != enabled)
            pad = Pad{enabled};
    }

    bool ControllerPorts::thHigh(unsigned dataIndex) const
    {
        // TH em entrada permanece alto; em saída, usa o valor escrito pela ROM.
        return !(registers_[dataIndex + 3] & 0x40) || (registers_[dataIndex] & 0x40);
    }

    std::uint8_t ControllerPorts::readByte(unsigned offset, std::uint64_t masterCycles) const
    {
        if (offset >= 0x20)
            throw std::out_of_range("Endereço fora da área de I/O");
        if ((offset & 1) == 0)
            return 0;

        const unsigned index = offset >> 1;
        if (index == 0)
            // Bit 7 distingue exportação do Japão. Ambos usam NTSC e não têm unidade de disco.
            return (consoleRegion_ == ConsoleRegion::Japan ? 0x00 : 0x80) | 0x20;
        if (index >= 1 && index <= 3)
        {
            const std::uint8_t direction = registers_[index + 3];
            std::uint8_t lines = 0x7f;
            if (index <= 2)
            {
                const auto &pad = pads_[index - 1];
                const unsigned pulses = masterCycles < pad.deadline ? pad.pulses : 0;
                const bool pinHigh = thHigh(index);
                const bool selectHigh = pinHigh && masterCycles >= pad.thReleaseDeadline;
                lines = Joypad::read(input_.buttons(index - 1), selectHigh, pulses);
                if (pinHigh)
                    lines |= 0x40;
            }
            return (registers_[index] & direction) | (lines & ~direction & 0x7f);
        }
        return registers_[index];
    }

    void ControllerPorts::writeByte(unsigned offset, std::uint8_t value, std::uint64_t masterCycles)
    {
        if (offset >= 0x20)
            throw std::out_of_range("Endereço fora da área de I/O");
        if ((offset & 1) == 0)
            return;

        const unsigned index = offset >> 1;
        // Versão e dados recebidos pela interface serial são somente leitura.
        if (index == 0 || index == 8 || index == 11 || index == 14)
            return;
        if (index == 1 || index == 2 || index == 4 || index == 5)
        {
            const unsigned dataIndex = index <= 2 ? index : index - 3;
            auto &pad = pads_[dataIndex - 1];
            const bool wasLow = !thHigh(dataIndex);
            registers_[index] = value;
            if (!(registers_[dataIndex + 3] & 0x40))
            {
                if (wasLow)
                    pad.thReleaseDeadline = masterCycles + thReleaseDelay;
                return;
            }
            pad.thReleaseDeadline = 0;
            if (pad.sixButton && wasLow && thHigh(dataIndex))
            {
                const unsigned pulses = masterCycles < pad.deadline ? pad.pulses : 0;
                if (pulses < 4)
                {
                    pad.pulses = pulses + 1;
                    pad.deadline = masterCycles + padTimeout;
                }
            }
            return;
        }
        registers_[index] = value;
    }
}
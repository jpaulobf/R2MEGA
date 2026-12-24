#pragma once

#include <cstdint>

namespace R2MEGA::Core
{
    // Fronteira entre os processadores e os chips de vídeo e áudio.
    // Os acessos do Z80 vêm depois da amostragem de áudio no mesmo ciclo.
    struct PeripheralEvent
    {
        enum class Kind : std::uint8_t
        {
            Dma, Control, DataWrite, WriteWait, DataRead, ReadWait, Status, Acknowledge,
            YmReset, YmWrite, PsgWrite, Z80YmWrite, Z80PsgWrite
        };

        std::uint64_t cycle;
        Kind kind;
        std::uint16_t value;
        std::uint32_t address;
    };
}
#pragma once

#include "Common/AudioSettings.h"
#include <array>
#include <cstdint>

namespace R2MEGA::Core
{
    class StateArchive;

    // PSG integrado ao VDP: três tons, um canal de ruído e quatro atenuadores.
    class SN76489
    {
    public:
        void reset();
        void write(std::uint8_t value);
        // Um tick de entrada a cada 15 ciclos mestres; o chip divide por 16.
        void clock()
        {
            if (++divider_ == 16)
                clockChannels();
        }
        std::int16_t sample() const { return output_; }
        void setAudioControls(const std::array<Common::AudioControl, 4> &controls);
        std::uint16_t registerValue(unsigned index) const { return registers_.at(index); }
        std::uint16_t noiseShiftRegister() const { return noiseShift_; }

    private:
        friend class Board;
        void archiveState(StateArchive &ar);

        unsigned period(unsigned channel) const;
        void clockChannels();
        void updateOutput();
        std::array<std::uint16_t, 8> registers_{};
        std::array<bool, 4> volumeWritten_{};
        std::array<unsigned, 4> counters_{};
        std::array<bool, 4> polarity_{};
        std::array<int, 4> channelVolumes_{100, 100, 100, 100};
        std::uint16_t noiseShift_ = 0x8000;
        unsigned divider_ = 0;
        unsigned latched_ = 3;
        std::int16_t output_ = 0;
    };
}
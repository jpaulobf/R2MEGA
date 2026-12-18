#pragma once

#include "Common/AudioSettings.h"
#include <array>
#include <cstdint>
#include <memory>

namespace R2MEGA::Core
{
    class StateArchive;

    // Portas, temporização e saída estéreo do sintetizador FM e DAC.
    class YM2612
    {
    public:
        YM2612();
        ~YM2612();
        void reset();
        // Um clock de entrada a cada sete clocks mestres do Mega Drive.
        void clock()
        {
            if (++now_ >= nextEvent_)
                processEvents();
        }
        std::uint8_t readPort(unsigned port) const;
        void writePort(unsigned port, std::uint8_t value);
        const std::array<std::int32_t, 2> &sample() const { return output_; }
        void setAudioControls(const std::array<Common::AudioControl, 6> &fm, const Common::AudioControl &dac);
        std::uint8_t registerValue(unsigned bank, unsigned index) const { return registers_.at(bank * 256 + index); }

    private:
        friend class Board;
        void archiveState(StateArchive &ar);

        // O caminho entre eventos não precisa acessar o sintetizador.
        void processEvents();
        std::uint64_t now_ = 0, nextEvent_ = 0;
        std::array<std::int32_t, 2> output_{};
        struct Chip;
        std::unique_ptr<Chip> chip_;
        unsigned address_ = 0;
        std::array<std::uint8_t, 512> registers_{};
        std::array<std::int32_t, 6> fmVolumes_{100, 100, 100, 100, 100, 100};
        std::int32_t dacVolume_ = 100;
    };
}
#pragma once

#include <algorithm>
#include <array>

namespace R2MEGA::Common
{
    struct AudioControl
    {
        bool muted = false;
        int volume = 100;

        int effectiveVolume() const { return muted ? 0 : std::clamp(volume, 0, 100); }
    };

    // Preferências da sessão, independentes dos registradores dos chips.
    struct AudioSettings
    {
        AudioControl master;
        std::array<AudioControl, 4> psg{}; // Tone 1–3, Noise
        std::array<AudioControl, 6> fm{};
        AudioControl dac;
        bool adaptiveSync = true;
    };
}
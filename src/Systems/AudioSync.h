#pragma once

#include <algorithm>
#include <cstddef>

namespace R2MEGA::Systems
{
    // Fila de entrada em quadros estéreo, medida antes de anexar o próximo bloco.
    class AudioSync
    {
    public:
        float update(std::size_t queued, std::size_t frames, unsigned rate)
        {
            // O dispositivo consome blocos inteiros. Suavize por ~1/3 s de PCM
            // para não seguir o serrilhado da fila nem uma entrega atrasada.
            const double seconds = std::min(double(frames) / rate, 0.05);
            const double depth = 1000.0 * queued / rate;
            averageMs_ += (depth - averageMs_) * (seconds / (seconds + 1.0 / 3));

            // Banda neutra de 24 a 40 ms. Fila longa pede consumo mais rápido.
            const double errorMs = averageMs_ - std::clamp(averageMs_, 24.0, 40.0);
            const double target = std::clamp(errorMs * 0.0002, -0.003, 0.003);
            const double step = 0.006 * seconds;
            correction_ += std::clamp(target - correction_, -step, step);
            return static_cast<float>(1.0 + correction_);
        }

    private:
        double averageMs_ = 32.0;
        double correction_ = 0;
    };
}
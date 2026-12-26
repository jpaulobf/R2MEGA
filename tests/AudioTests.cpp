#include "Systems/Audio.h"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace
{
    // Interrompe a validação com uma descrição do contrato esperado da saída SDL.
    void check(bool condition, const char *message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }
    void testSync()
    {
        using R2MEGA::Systems::AudioSync;
        for (unsigned rate : {44100u, 48000u, 96000u})
        {
            AudioSync sync;
            const auto block = rate / 60;
            for (unsigned i = 0; i < 600; ++i)
                check(sync.update((i % 2 ? 18 : 46) * rate / 1000, block, rate) == 1.0f,
                      "Alternating device blocks must not modulate pitch");
            check(sync.update(0, block, rate) == 1.0f, "Isolated empty queue triggered correction");
            for (int direction : {-1, 1})
            {
                float last = 1.0f;
                for (unsigned i = 0; i < 180; ++i)
                {
                    const float ratio = sync.update(direction < 0 ? 0 : rate / 12, block, rate);
                    check(ratio >= 0.997f && ratio <= 1.003f && std::abs(ratio - last) <= 0.000101f,
                          "Correction or slew limit exceeded");
                    last = ratio;
                }
                check(direction < 0 ? last == 0.997f : last == 1.003f, "Wrong correction direction");
                for (unsigned i = 0; i < 180; ++i)
                    last = sync.update(rate * 32 / 1000, block, rate);
                check(last == 1.0f, "Correction did not return to neutral");
            }

            // Dois minutos com relógios divergindo 0,2% em cada direção.
            for (double drift : {0.998, 1.002})
            {
                AudioSync controller;
                double queue = 0.032 * rate;
                for (unsigned i = 0; i < 7200; ++i)
                {
                    const auto ratio = controller.update(static_cast<std::size_t>(queue), block, rate);
                    queue += block * (1.0 - drift * ratio);
                    check(queue > 0.010 * rate && queue < 0.055 * rate, "Clock drift escaped safe queue range");
                }
            }
        }
    }
}

int main()
{
    try
    {
        using R2MEGA::Systems::Audio;
        testSync();
        // Blocos maiores que a preparação de 40 ms tornam visível a diferença entre entrada e saída.
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "4096", SDL_HINT_OVERRIDE);
        Audio audio;
        std::vector<float> samples(10000, 0.1f);
        check(audio.submit(samples.data(), samples.size()) && audio.clear(), "Disabled output must discard PCM safely");
        check(!audio.initialize(0), "Invalid sample rate accepted");
        check(audio.initialize(48000), SDL_GetError());
        check(!audio.playing() && audio.queuedSamples() == 0, "Device must start paused and empty");
        check(!audio.submit(nullptr, 1), "Null PCM data accepted");
        check(audio.submit(samples.data(), 800) && audio.queuedSamples() == 800 && !audio.playing(),
              "One emulated frame must be queued without starting an underfilled device");
        check(audio.submit(samples.data(), 800) && !audio.playing(), "Priming must continue below 40 ms");
        check(audio.submit(samples.data(), 800) && audio.playing(), "Priming threshold must resume playback");
        check(audio.clear(), "Clear must reset the output before testing stereo");
        check(!audio.submit(samples.data(), 3, 2) && !audio.submit(samples.data(), 4, 3),
              "Incomplete frames and unsupported channel counts must be rejected");
        check(audio.submit(samples.data(), 3200, 2) && audio.queuedSamples() == 1600 && !audio.playing(),
              "Stereo queue length and threshold must count frames, not scalar samples");
        check(audio.submit(samples.data(), 800, 2) && audio.playing(), "Stereo output must start after 40 ms");
        check(audio.clear() && !audio.playing() && audio.queuedSamples() == 0, "ROM replacement must pause and drop old PCM");
        check(audio.submit(samples.data(), samples.size()) && audio.playing() && audio.queuedSamples() <= 5760,
              "Oversized batches must be bounded to 120 ms");
        SDL_Delay(250);
        check(audio.queuedSamples() == 0, "Dummy device must consume the queued samples");
        check(audio.submit(samples.data(), 800) && audio.playing(),
              "An empty input queue must not pause playback or insert another priming gap");
        // Com o dispositivo dummy drenado, blocos espaçados mantêm a fila baixa.
        for (unsigned i = 0; i < 9; ++i)
        {
            SDL_Delay(100);
            check(audio.submit(samples.data(), 1600, 2), SDL_GetError());
        }
        check(audio.playbackRatio() < 1.0f, "SDL stream did not slow down");
        check(audio.submit(samples.data(), 800, 1, false) && audio.playbackRatio() == 1.0f,
              "Manual opt-out did not restore normal playback");
        for (unsigned i = 0; i < 9; ++i)
        {
            SDL_Delay(100);
            check(audio.submit(samples.data(), 1600, 2), SDL_GetError());
        }
        check(audio.playbackRatio() < 1.0f, "Re-enabling sync did not restore correction");
        check(audio.clear() && audio.playbackRatio() == 1.0f && !audio.playing(), "Timing reset failed");
        check(audio.submit(samples.data(), 4800, 2) && audio.playing() && audio.playbackRatio() == 1.0f,
              "Resuming should start at normal speed");
        audio.shutdown();
        audio.shutdown();
        check(!(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO), "Shutdown must release the audio subsystem reference");
        check(audio.initialize(48000) && audio.clear(), "Session must support reopening after shutdown");
        audio.shutdown();
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "r2mega-nonexistent-driver", SDL_HINT_OVERRIDE);
        check(!audio.initialize(48000) && !(SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO),
              "Audio initialization failure must not leave a subsystem reference");
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        check(audio.initialize(48000), "Session must recover after initialization failure");
        std::cout << "SDL audio tests passed\n";
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
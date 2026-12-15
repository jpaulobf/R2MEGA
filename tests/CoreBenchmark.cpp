#include "Core/Board.h"
#ifdef BENCHMARK_PRESENTATION
#include "Window/Window.h"
#include <SDL3/SDL.h>
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <vector>

using namespace R2MEGA::Core;

namespace
{
    using Clock = std::chrono::steady_clock;
    constexpr unsigned frames = 60;
    constexpr unsigned warmup = 10;

    Cartridge fixture()
    {
        // Exercita prefetch, ALU, branches e escritas na FIFO durante a exibição.
        std::array<unsigned char, 0x400> rom{};
        rom[1] = rom[2] = 0xff; // SSP = $00ffff00
        rom[6] = 2;             // PC = $200
        unsigned offset = 0x200;
        for (auto word : {
                 0x207c, 0x00c0, 0x0000, // MOVEA.L #$c00000,A0
                 0x7000,                 // MOVEQ #0,D0
                 0x7207,                 // MOVEQ #7,D1
                 0x5240,                 // ADDQ.W #1,D0
                 0x51c9, 0xfffc,         // DBF D1,$20a
                 0x3080,                 // MOVE.W D0,(A0)
                 0x60f4})                // BRA.S $208
        {
            rom[offset++] = static_cast<unsigned char>(word >> 8);
            rom[offset++] = static_cast<unsigned char>(word);
        }
        const auto dir = std::filesystem::temp_directory_path() /
                         ("r2mega-bench-" + std::to_string(Clock::now().time_since_epoch().count()));
        if (!std::filesystem::create_directory(dir))
            throw std::runtime_error("Cannot create benchmark directory");
        const auto path = dir / "benchmark.md";
        std::ofstream file(path, std::ios::binary);
        file.exceptions(std::ios::badbit | std::ios::failbit);
        file.write(reinterpret_cast<const char *>(rom.data()), rom.size());
        file.close();
        auto cartridge = Cartridge::load(path);
        std::filesystem::remove(path);
        std::filesystem::remove(dir);
        return cartridge;
    }

    void measure(const Cartridge &cartridge, bool synthetic, bool video, bool present)
    {
        std::array<double, 5> times{};
        std::vector<std::uint8_t> reference;
        std::uint64_t instructions = 0;
        auto board = std::make_unique<Board>();
#ifdef BENCHMARK_PRESENTATION
        std::unique_ptr<R2MEGA::Window::Window> window;
        if (present)
        {
            using Window = R2MEGA::Window::Window;
            window = std::make_unique<Window>(Window::OpenHandler{}, [&]
                                              { return board->vdp().pixels().data(); }, []
                                              { return true; });
            window->open();
            window->synchronizeVSync(true);
        }
#endif
        for (auto &elapsed : times)
        {
            board = std::make_unique<Board>();
            board->insertCartridge(cartridge);
            board->setSpriteUnlimited(false);
            board->setVideoOutputEnabled(video);
            if (synthetic)
                for (auto word : {0x8144, 0x8c81, 0x8f02, 0x4000, 0x0000})
                    board->writeWord(0xc00004, word);
            std::vector<float> audio;
            Clock::time_point start;
            for (unsigned frame = 0; frame < warmup + frames; ++frame)
            {
                if (frame == warmup)
                    start = Clock::now();
                unsigned remaining = VDP::linesPerFrame * VDP::masterCyclesPerLine;
                while (remaining)
                    board->advanceToM68KEdge(remaining);
                board->takeAudio(audio);
                audio.clear();
#ifdef BENCHMARK_PRESENTATION
                if (window)
                {
                    window->processEvents();
                    window->render();
                }
#endif
            }
            elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start).count() / frames;
            const auto &cpu = board->m68k();
            instructions = cpu.state().instructions;
            if (cpu.halted() || !instructions || (synthetic && (cpu.state().pc < 0x208 || cpu.state().pc > 0x214)))
                throw std::runtime_error("Unexpected CPU state");
            auto state = board->saveState();
            if (!reference.empty() && state != reference)
                throw std::runtime_error("Non-deterministic benchmark");
            reference = std::move(state);
        }
        std::sort(times.begin(), times.end());
        std::cout << (present ? "SDL" : video ? "video"
                                              : "headless")
                  << " ms/frame median=" << times[times.size() / 2] << " min=" << times.front()
                  << " max=" << times.back() << " instructions=" << instructions << std::endl;
    }
}

int main(int argc, char **argv)
{
    try
    {
        if (argc > 2)
            throw std::runtime_error("Usage: core_benchmark [rom]");
        const auto cartridge = argc == 2 ? Cartridge::load(argv[1]) : fixture();
        measure(cartridge, argc == 1, false, false);
        measure(cartridge, argc == 1, true, false);
#ifdef BENCHMARK_PRESENTATION
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE);
        measure(cartridge, argc == 1, true, true);
#endif
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
#include "Core/Board.h"
#include "Common/Hash.h"
#include <string_view>
#ifdef BENCHMARK_PRESENTATION
#include "Window/Window.h"
#include <SDL3/SDL.h>
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <charconv>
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

    enum class Workload
    {
        Rom,
        Base,
        Z80,
        FM
    };

    // Programa os seis canais enquanto a Z80 ainda está em reset.
    void startFM(Board &board)
    {
        const auto write = [&](unsigned reg, std::uint8_t value)
        {
            const unsigned port = 0xa04000 + 2 * (reg >> 8);
            board.writeByte(port, static_cast<std::uint8_t>(reg));
            board.writeByte(port + 1, value);
        };
        for (unsigned channel = 0; channel < 6; ++channel)
        {
            const unsigned offset = (channel / 3) * 256 + channel % 3;
            write(0xb0 + offset, channel); // Algoritmos 0 a 5.
            write(0xb4 + offset, channel & 1 ? 0x40 : 0x80);
            for (unsigned slot = 0; slot < 4; ++slot)
            {
                const auto op = offset + slot * 4;
                write(0x30 + op, 1 + slot);
                write(0x40 + op, 0x18);
                write(0x50 + op, 0x1f);
                write(0x80 + op, 0x0f);
            }
            write(0xa4 + offset, 0x24);
            write(0xa0 + offset, 0x30 + 24 * channel);
            write(0x28, 0xf0 | (channel / 3 * 4 + channel % 3));
        }
    }

    void measure(const Cartridge &cartridge, Workload workload, bool video, bool present, unsigned percent)
    {
        const bool synthetic = workload != Workload::Rom;
        const bool runZ80 = workload == Workload::Z80 || workload == Workload::FM;
        std::uint64_t pcmHash = 0;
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
            board->setM68KClockPercent(percent);
            board->setVideoOutputEnabled(video);
            if (synthetic)
                for (auto word : {0x8144, 0x8c81, 0x8f02, 0x4000, 0x0000})
                    board->writeWord(0xc00004, word);
            if (workload == Workload::FM)
                startFM(*board);
            if (runZ80)
            {
                // LD HL,1000h / INC B / LD A,B / ADD A,C / LD (HL),A / XOR B / JR para INC.
                unsigned address = 0xa00000;
                for (auto byte : {0x21, 0x00, 0x10, 0x04, 0x78, 0x81, 0x77, 0xa8, 0x18, 0xf9})
                    board->writeByte(address++, byte);
                board->writeByte(0xa11200, 1); // Libera RESET após carregar a RAM da Z80.
            }
            std::vector<float> audio, pcm;
            if (workload == Workload::FM)
            {
                constexpr auto clocks = std::uint64_t(frames + warmup) * VDP::linesPerFrame * VDP::masterCyclesPerLine;
                pcm.reserve((clocks * Board::AudioSampleRate / Scheduler::MasterClock + 1) * Board::AudioChannels);
            }
            Clock::time_point start;
            for (unsigned frame = 0; frame < warmup + frames; ++frame)
            {
                if (frame == warmup)
                    start = Clock::now();
                unsigned remaining = VDP::linesPerFrame * VDP::masterCyclesPerLine;
                while (remaining)
                    board->advanceToM68KEdge(remaining);
                board->takeAudio(audio);
                if (workload == Workload::FM)
                    pcm.insert(pcm.end(), audio.begin(), audio.end());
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
            if (runZ80 && (!board->z80().state().cycles || board->z80().state().pc < 3 || board->z80().state().pc > 10))
                throw std::runtime_error("Unexpected Z80 state");
            if (workload == Workload::FM)
            {
                if (std::none_of(pcm.begin(), pcm.end(), [](float value)
                                 { return value != 0; }))
                    throw std::runtime_error("Silent FM benchmark");
                const auto hash = R2MEGA::Common::fnv1a64(reinterpret_cast<const std::uint8_t *>(pcm.data()),
                                                          pcm.size() * sizeof(float));
                if (!reference.empty() && hash != pcmHash)
                    throw std::runtime_error("Non-deterministic PCM");
                pcmHash = hash;
            }
            auto state = board->saveState();
            if (!reference.empty() && state != reference)
                throw std::runtime_error("Non-deterministic benchmark");
            reference = std::move(state);
        }
        std::sort(times.begin(), times.end());
        std::cout << (present ? "SDL" : video ? "video"
                                              : "headless")
                  << " ms/frame median=" << times[times.size() / 2] << " min=" << times.front()
                  << " max=" << times.back() << " instructions=" << instructions
                  << " state=" << std::hex << R2MEGA::Common::fnv1a64(reference);
        if (workload == Workload::FM)
            std::cout << " pcm=" << pcmHash;
        std::cout << std::dec << std::endl;
    }
}

int main(int argc, char **argv)
{
    try
    {
        const std::string_view arg1 = argc >= 2 ? argv[1] : "";
        const auto workload = argc == 1         ? Workload::Base
                              : arg1 == "--z80" ? Workload::Z80
                              : arg1 == "--fm"  ? Workload::FM
                                                : Workload::Rom;
        if (argc > 3 || (argc == 3 && workload == Workload::Rom))
            throw std::runtime_error("Usage: core_benchmark [rom | --z80 [percent] | --fm [percent]]");
        unsigned percent = 100;
        if (argc == 3)
        {
            const std::string_view arg(argv[2]);
            const auto end = arg.data() + arg.size();
            const auto result = std::from_chars(arg.data(), end, percent);
            if (result.ec != std::errc{} || result.ptr != end || percent < 100 || percent > 200)
                throw std::runtime_error("Expected a 68000 clock percentage from 100 to 200");
        }
        const auto cartridge = workload == Workload::Rom ? Cartridge::load(argv[1]) : fixture();
        measure(cartridge, workload, false, false, percent);
        measure(cartridge, workload, true, false, percent);
#ifdef BENCHMARK_PRESENTATION
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_OVERRIDE);
        measure(cartridge, workload, true, true, percent);
#endif
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
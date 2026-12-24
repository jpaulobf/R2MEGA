// Diagnóstico sem SDL. A captura usa o clock mestre; check usa o caminho agrupado.
#include "Common/Hash.h"
#include "Core/Board.h"
#include "Core/State/StateArchive.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace R2MEGA::Core
{
    namespace
    {
        using Bytes = std::vector<std::uint8_t>;
        using Kind = PeripheralEvent::Kind;
        constexpr unsigned frameCycles = VDP::masterCyclesPerLine * VDP::linesPerFrame;
        constexpr unsigned maxFrames = 3600;
        constexpr std::size_t maxBytes = 256 * 1024 * 1024;

        void require(bool ok, const char *message)
        {
            if (!ok)
                throw std::runtime_error(message);
        }

        template <class T>
        std::uint64_t digest(const T &data)
        {
            return Common::fnv1a64(reinterpret_cast<const std::uint8_t *>(data.data()),
                                   data.size() * sizeof(data[0]));
        }

        struct Frame
        {
            std::uint32_t buttons = 0;
            std::uint64_t pixels = 0, pcm = 0, interrupts = 0, state = 0;
            std::vector<PeripheralEvent> events;

            void archive(StateArchive &ar)
            {
                auto count = static_cast<std::uint32_t>(events.size());
                ar(buttons, pixels, pcm, interrupts, state, count);
                require(count <= frameCycles, "Invalid event count");
                events.resize(count);
                for (auto &e : events)
                {
                    auto kind = static_cast<std::uint8_t>(e.kind);
                    ar(e.cycle, kind, e.value, e.address);
                    e.kind = static_cast<Kind>(kind);
                    if (e.kind > Kind::Z80PsgWrite ||
                        ((e.kind == Kind::YmWrite || e.kind == Kind::Z80YmWrite) && e.address > 3))
                        throw std::runtime_error("Invalid peripheral event");
                }
            }
        };

        // Estado inicial versionado pelo próprio núcleo. O arquivo não inclui a ROM.
        void header(StateArchive &ar, Bytes &state, unsigned &frames)
        {
            std::uint32_t magic = 0x52543252, version = 1, size = static_cast<std::uint32_t>(state.size());
            ar(magic, version, frames, size);
            require(magic == 0x52543252 && version == 1 && frames && frames <= maxFrames &&
                        size && size <= 16 * 1024 * 1024,
                    "Invalid R2MEGA trace header");
            state.resize(size);
            ar(state);
        }

        Bytes load(const std::filesystem::path &path)
        {
            const auto size = std::filesystem::file_size(path);
            require(size >= 24 && size <= maxBytes, "Invalid file size");
            Bytes data(size);
            std::ifstream input(path, std::ios::binary);
            require(bool(input.read(reinterpret_cast<char *>(data.data()), data.size())), "Cannot read trace");
            std::uint64_t expected;
            StateArchive ar(data, data.size());
            ar.skip(data.size() - sizeof(expected));
            ar(expected);
            data.resize(data.size() - sizeof(expected));
            require(digest(data) == expected, "Trace checksum mismatch");
            return data;
        }
    }

    class PeripheralTrace
    {
        // A placa é privada desta sessão. Nenhum callback sobrevive à sessão.
        std::unique_ptr<Board> board_ = std::make_unique<Board>();
        std::vector<float> audio_;

        void observe()
        {
            auto &b = *board_;
            b.vdp_.setDmaReader([&b](std::uint32_t address)
                                {
                const auto value = b.readWord(address);
                b.record(Kind::Dma, value, address);
                return value; });
        }

        Frame execute(unsigned buttons, bool reference)
        {
            auto &b = *board_;
            Frame frame;
            frame.buttons = buttons;
            b.events_ = &frame.events;
            b.setControllerButtons(0, buttons);
            unsigned remaining = frameCycles;
            while (remaining)
            {
                bool edge;
                if (reference)
                {
                    --remaining;
                    // A referência amostra os pinos em toda borda, sem usar previsões anteriores.
                    b.nextM68KInterruptCheck_ = b.nextZ80InterruptCheck_ = 0;
                    edge = b.clock();
                }
                else
                    edge = b.advanceToM68KEdge(remaining);
                if (edge)
                {
                    const unsigned lines = b.m68k().interruptLevel() | (b.z80().state().irq ? 8u : 0u);
                    frame.interrupts = (frame.interrupts ^ lines) * 1099511628211ull;
                }
            }
            b.events_ = nullptr;
            require(!b.m68k().halted(), "68000 halted");
            b.takeAudio(audio_);
            frame.pixels = digest(b.vdp().pixels());
            frame.pcm = digest(audio_);
            frame.state = digest(b.saveState());
            return frame;
        }

        void check(const Frame &expected)
        {
            const auto actual = execute(expected.buttons, false);
            require(expected.events.size() == actual.events.size(), "Event count mismatch");
            for (std::size_t i = 0; i < actual.events.size(); ++i)
            {
                const auto &a = actual.events[i], &b = expected.events[i];
                if (a.cycle != b.cycle || a.kind != b.kind || a.value != b.value || a.address != b.address)
                    throw std::runtime_error("Event mismatch at master cycle " + std::to_string(b.cycle));
            }
            require(actual.interrupts == expected.interrupts, "Interrupt line mismatch");
            require(actual.pixels == expected.pixels, "Pixel mismatch");
            require(actual.pcm == expected.pcm, "PCM mismatch");
            require(actual.state == expected.state, "Machine state mismatch");
        }

        void apply(const PeripheralEvent &e, bool video, bool audio)
        {
            auto &vdp = board_->vdp_;
            if ((!video && e.kind < Kind::YmReset) || (!audio && e.kind >= Kind::YmReset))
                return;
            std::uint16_t value = 0;
            switch (e.kind)
            {
            case Kind::Control:
                vdp.writeControl(e.value);
                break;
            case Kind::DataWrite:
            case Kind::WriteWait:
                require(vdp.tryWriteData(e.value) == (e.kind == Kind::DataWrite), "FIFO mismatch");
                break;
            case Kind::DataRead:
            case Kind::ReadWait:
                require(vdp.tryReadData(value) == (e.kind == Kind::DataRead) && value == e.value, "VDP read mismatch");
                break;
            case Kind::Status:
                require(vdp.readStatus() == e.value, "VDP status mismatch");
                break;
            case Kind::Acknowledge:
                require(vdp.interruptLevel() == e.value, "VDP interrupt mismatch");
                vdp.acknowledgeInterrupt(e.value);
                break;
            case Kind::YmReset:
                board_->ym2612_.reset();
                break;
            case Kind::YmWrite:
            case Kind::Z80YmWrite:
                board_->ym2612_.writePort(e.address, static_cast<std::uint8_t>(e.value));
                break;
            case Kind::PsgWrite:
            case Kind::Z80PsgWrite:
                board_->sn76489_.write(static_cast<std::uint8_t>(e.value));
                break;
            case Kind::Dma:
                throw std::runtime_error("VDP did not request DMA word");
            }
        }

        void replay(const Frame &frame, std::uint64_t start, bool video, bool audio)
        {
            auto &b = *board_;
            auto it = frame.events.begin();
            const auto end = frame.events.end();
            auto cycle = start;
            if (video)
                b.vdp_.setDmaReader([&](std::uint32_t address)
                                    {
                    if (it == end || it->kind != Kind::Dma || it->cycle != cycle || it->address != address)
                        throw std::runtime_error("DMA mismatch at master cycle " + std::to_string(cycle));
                    return (it++)->value; });

            // Mesma ordem do Scheduler. O PSG é amostrado antes das escritas do Z80.
            for (++cycle; cycle <= start + frameCycles; ++cycle)
            {
                if (video)
                    b.vdp_.clock();
                if (audio && cycle % Scheduler::M68KDivider == 0)
                    b.ym2612_.clock();
                while (it != end && it->cycle == cycle && it->kind < Kind::Z80YmWrite)
                    apply(*it++, video, audio);
                if (audio && cycle % Scheduler::Z80Divider == 0)
                {
                    b.sampleAudio();
                    b.sn76489_.clock();
                }
                while (it != end && it->cycle == cycle)
                    apply(*it++, video, audio);
            }
            if (video)
            {
                b.vdp_.setDmaReader({});
                require(digest(b.vdp().pixels()) == frame.pixels, "Pixel mismatch");
            }
            if (audio)
            {
                b.takeAudio(audio_);
                require(digest(audio_) == frame.pcm, "PCM mismatch");
            }
            require(it == end, "Unconsumed events");
        }

    public:
        explicit PeripheralTrace(const std::filesystem::path &rom)
        {
            board_->insertCartridge(Cartridge::load(rom));
        }

        void capture(const std::filesystem::path &path, unsigned frames, unsigned warmup, bool idle)
        {
            require(frames && frames <= maxFrames && warmup <= maxFrames, "Invalid frame range");
            require(path.extension() == ".r2trace", "Expected .r2trace output");
            require(!std::filesystem::exists(path), "Output already exists");
            auto buttons = [idle](unsigned f) -> unsigned
            {
                using Pad = ControllerInput;
                if (idle)
                    return 0;
                if (f >= 640 && f < 646)
                    return Pad::Start;
                return f >= 840 ? Pad::Right | (f % 70 < 13 ? Pad::C : 0) : 0;
            };
            for (unsigned f = 0; f < warmup; ++f)
            {
                board_->setControllerButtons(0, buttons(f));
                unsigned remaining = frameCycles;
                while (remaining)
                    board_->advanceToM68KEdge(remaining);
                board_->takeAudio(audio_);
            }
            Bytes data, state = board_->saveState();
            StateArchive ar(data);
            header(ar, state, frames);
            observe();
            std::size_t events = 0;
            for (unsigned f = 0; f < frames; ++f)
            {
                auto frame = execute(buttons(warmup + f), true);
                frame.archive(ar);
                events += frame.events.size();
                require(data.size() + 8 <= maxBytes, "Trace too large");
            }
            auto checksum = digest(data);
            ar(checksum);
            std::ofstream out(path, std::ios::binary);
            out.write(reinterpret_cast<const char *>(data.data()), data.size());
            out.close();
            require(bool(out), "Cannot write trace");
            std::cout << "record: " << frames << " frames, " << events << " events, " << data.size() << " bytes\n";
        }

        void run(const std::filesystem::path &path, const std::string &mode)
        {
            auto data = load(path);
            StateArchive ar(data, data.size());
            Bytes state;
            unsigned frames = 0;
            header(ar, state, frames);
            board_ = board_->restoredState(state);
            const auto start = board_->masterCycles();
            if (mode == "check")
                observe();
            std::chrono::steady_clock::duration elapsed{};
            for (unsigned f = 0; f < frames; ++f)
            {
                try
                {
                    Frame frame;
                    frame.archive(ar);
                    const auto begin = std::chrono::steady_clock::now();
                    if (mode == "check")
                        check(frame);
                    else
                        replay(frame, start + std::uint64_t(f) * frameCycles, mode != "audio", mode != "video");
                    elapsed += std::chrono::steady_clock::now() - begin;
                }
                catch (const std::exception &error)
                {
                    throw std::runtime_error("Frame " + std::to_string(f) + ": " + error.what());
                }
            }
            ar.finish();
            std::cout << mode << ": " << frames << " frames OK, "
                      << std::chrono::duration<double, std::milli>(elapsed).count() / frames
                      << " ms/frame including validation\n";
        }
    };
}

namespace
{
    namespace fs = std::filesystem;
    using R2MEGA::Core::PeripheralTrace;

    void selftest(const fs::path &dir)
    {
        fs::create_directories(dir);
        const auto rom = dir / "peripherals.bin", trace = dir / "test.r2trace";
        // MOVE.W imediato para a porta de controle, DMA, PSG e FM, depois BRA.S.
        std::vector<std::uint8_t> code{0, 0xff, 0x80, 0, 0, 0, 0, 8};
        for (auto value : {0x8154, 0x8c01, 0x8f02, 0x9304, 0x9400, 0x9700, 0xc000, 0x0080})
            code.insert(code.end(), {0x33, 0xfc, std::uint8_t(value >> 8), std::uint8_t(value), 0, 0xc0, 0, 4});
        code.insert(code.end(), {0x33, 0xfc, 0, 0x90, 0, 0xc0, 0, 0x10,
                                 0x13, 0xfc, 0, 0x2a, 0, 0xa0, 0x40, 0,
                                 0x13, 0xfc, 0, 0xc0, 0, 0xa0, 0x40, 1,
                                 0x33, 0xfc, 0, 0, 0, 0xc0, 0, 4, // comando de leitura VRAM
                                 0x33, 0xfc, 0, 0, 0, 0xc0, 0, 4,
                                 0x30, 0x39, 0, 0xc0, 0, 0, // MOVE.W ($C00000).L,D0
                                 0x60, 0xfe, 0x4e, 0x71});
        code.resize(512);
        std::ofstream(rom, std::ios::binary).write(reinterpret_cast<const char *>(code.data()), code.size());
        // O caminho é exclusivo das fixtures do CTest.
        fs::remove(trace);
        PeripheralTrace(rom).capture(trace, 2, 0, true);
        for (const auto mode : {"check", "replay", "video", "audio"})
            PeripheralTrace(rom).run(trace, mode);
        std::ofstream(trace, std::ios::binary | std::ios::app).put('!');
        try
        {
            PeripheralTrace(rom).run(trace, "check");
        }
        catch (const std::runtime_error &error)
        {
            if (std::string(error.what()) != "Trace checksum mismatch")
                throw;
            return;
        }
        throw std::runtime_error("Corrupted trace accepted");
    }
}

int main(int argc, char **argv)
{
    try
    {
        if (argc == 3 && std::string(argv[1]) == "selftest")
        {
            selftest(fs::u8path(argv[2]));
            return 0;
        }
        const std::string mode = argc > 1 ? argv[1] : "";
        if (mode == "record" && argc >= 5 && argc <= 7 && (argc != 7 || std::string(argv[6]) == "--idle"))
        {
            const auto count = [](const std::string &s)
            {
                const auto n = std::stoul(s);
                if (n > R2MEGA::Core::maxFrames || s != std::to_string(n))
                    throw std::runtime_error("Invalid frame count");
                return static_cast<unsigned>(n);
            };
            PeripheralTrace(fs::u8path(argv[2])).capture(fs::u8path(argv[3]), count(argv[4]), argc > 5 ? count(argv[5]) : 0, argc == 7);
        }
        else if (argc == 4 && (mode == "check" || mode == "replay" || mode == "video" || mode == "audio"))
            PeripheralTrace(fs::u8path(argv[2])).run(fs::u8path(argv[3]), mode);
        else
            throw std::runtime_error("peripheral_trace record ROM FILE.r2trace FRAMES [WARMUP [--idle]]\n"
                                     "peripheral_trace check|replay|video|audio ROM FILE.r2trace");
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
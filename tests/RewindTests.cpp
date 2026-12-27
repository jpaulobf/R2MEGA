#include "Core/Board.h"
#include "Systems/RewindBuffer.h"
#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace
{
    using namespace R2MEGA;
    constexpr unsigned ram = 0xff0000;
    constexpr unsigned cyclesPerFrame = Core::VDP::masterCyclesPerLine * Core::VDP::linesPerFrame;

    void require(bool condition, const char *message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void testHistory(Core::Board &board, Common::RewindLevel level, unsigned interval)
    {
        Systems::RewindBuffer history;
        // Emula a cadência de um quadro por segundo para exercitar a expiração do histórico.
        history.configure(1, 1, level);
        constexpr unsigned lastFrame = 24;
        for (unsigned frame = 0; frame <= lastFrame; ++frame)
        {
            board.writeByte(ram, frame);
            history.capture(board, false, false);
        }

        history.beginRewind();
        const auto capacity = (10 + interval - 1) / interval + 1;
        for (unsigned tick = 0; tick < capacity * interval; ++tick)
        {
            const bool restored = history.step(board);
            require(restored == (tick % interval == 0), "Rewind must step at the selected frame interval.");
            require(board.readByte(ram) == lastFrame - (tick / interval) * interval,
                    "Rewind must restore the sampled states in reverse order.");
        }
        require(!history.step(board), "Rewind must stop at the oldest retained state.");

        history.endRewind();
        board.writeByte(ram, 42);
        history.capture(board, false, false);
        board.writeByte(ram, 43);
        history.beginRewind();
        require(history.step(board) && board.readByte(ram) == 42, "Playback must resume from the new branch.");
        history.clear();
        require(!history.step(board), "Clearing history must discard all snapshots.");
    }

    void testBoardReplay(Core::Board &board, unsigned cpuClockPercent, bool planes, bool sprites)
    {
        const auto runFrame = [&board]
        {
            for (unsigned cycle = 0; cycle < cyclesPerFrame; ++cycle)
                board.clock();
        };
        board.setM68KClockPercent(cpuClockPercent);
        board.reset();
        board.beginTransparencyCapture(planes, sprites);
        Systems::RewindBuffer history;
        history.configure(Core::Scheduler::MasterClock, cyclesPerFrame, Common::RewindLevel::Normal);
        runFrame();
        const auto saved = board.saveState();
        const auto rendered = board.vdp().transparencyPixels(true);
        history.capture(board, true, true);

        std::vector<float> audio;
        board.takeAudio(audio);
        runFrame();
        const auto future = board.saveState();
        history.beginRewind();
        require(history.step(board), "Rewind must restore a sampled frame.");
        require(board.saveState() == saved, "In-place restore must match the captured save state.");
        const auto &restored = board.vdp().transparencyPixels(true);
        require(&restored != &board.vdp().pixels() && restored == rendered, "Rewind must restore filtered video.");
        board.takeAudio(audio);
        require(audio.empty(), "Rewind must clear PCM from the discarded future.");
        runFrame();
        require(board.saveState() == future, "Continuing after rewind must replay deterministically.");

        history.clear();
        history.capture(board, true, true);
        runFrame();
        board.endTransparencyCapture();
        history.beginRewind();
        require(history.step(board), "Rewind must restore frames captured before disabling transparency.");
        require(board.saveState() == future, "Skipping filtered pixels must preserve the restored machine state.");
        require(&board.vdp().transparencyPixels() == &board.vdp().pixels(),
                "Restoring a filtered frame must leave transparency disabled.");
    }
}

int main(int argc, char **argv)
{
    require(argc == 2, "A fixture directory is required.");
    const std::filesystem::path fixtures = argv[1];
    std::filesystem::create_directories(fixtures);
    const auto path = fixtures / "rewind.bin";
    {
        std::array<std::uint8_t, 0x100> rom{};
        rom[7] = 0x20;
        rom[0x20] = 0x60; // BRA $20
        rom[0x21] = 0xfe;
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(rom.data()), rom.size());
        require(bool(file), "Unable to write the rewind fixture ROM.");
    }
    auto board = std::make_unique<Core::Board>();
    board->insertCartridge(Core::Cartridge::load(path));
    testHistory(*board, Common::RewindLevel::Light, 6);
    testHistory(*board, Common::RewindLevel::Normal, 3);
    testHistory(*board, Common::RewindLevel::Precise, 2);
    testBoardReplay(*board, 100, true, false);
    testBoardReplay(*board, 100, false, true);
    testBoardReplay(*board, 137, true, true);
}
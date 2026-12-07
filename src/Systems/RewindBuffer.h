#pragma once

#include "Common/RewindSettings.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <vector>

namespace R2MEGA::Core
{
    class Board;
}

namespace R2MEGA::Systems
{
    class RewindBuffer
    {
    public:
        void configure(unsigned frequency, unsigned cyclesPerFrame, Common::RewindLevel level);
        void clear();
        void capture(Core::Board &board, bool transparency, bool dithering);
        void beginRewind() { rewindCounter_ = 0; }
        void endRewind() { captureCounter_ = 0; }
        bool step(Core::Board &board);

    private:
        struct Snapshot
        {
            std::size_t size;
            std::vector<std::uint8_t> compressed;
        };

        std::deque<Snapshot> states_;
        std::vector<std::uint8_t> stateData_, compressionBuffer_;
        std::size_t capacity_ = 0;
        unsigned interval_ = 1, captureCounter_ = 0, rewindCounter_ = 0;
    };
}
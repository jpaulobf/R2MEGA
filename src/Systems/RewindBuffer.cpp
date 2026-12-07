#include "Systems/RewindBuffer.h"
#include "Core/Board.h"
#include <zlib.h>
#include <stdexcept>

namespace R2MEGA::Systems
{
    namespace
    {
        constexpr unsigned lightFrameInterval = 6;
        constexpr unsigned normalFrameInterval = 3;
        constexpr unsigned preciseFrameInterval = 2;
        constexpr unsigned historySeconds = 10;
    }

    void RewindBuffer::configure(unsigned frequency, unsigned cyclesPerFrame, Common::RewindLevel level)
    {
        if (!frequency || !cyclesPerFrame)
            throw std::invalid_argument("Invalid rewind timing.");
        clear();
        using Common::RewindLevel;
        switch (level)
        {
        case RewindLevel::Light:
            interval_ = lightFrameInterval;
            break;
        case RewindLevel::Normal:
            interval_ = normalFrameInterval;
            break;
        case RewindLevel::Precise:
            interval_ = preciseFrameInterval;
            break;
        }
        const auto cyclesPerSnapshot = std::uint64_t(cyclesPerFrame) * interval_;
        capacity_ = (std::uint64_t(frequency) * historySeconds + cyclesPerSnapshot - 1) / cyclesPerSnapshot + 1;
    }

    void RewindBuffer::clear()
    {
        states_.clear();
        captureCounter_ = rewindCounter_ = 0;
    }

    void RewindBuffer::capture(Core::Board &board, bool transparency, bool dithering)
    {
        const bool due = captureCounter_ == 0;
        captureCounter_ = (captureCounter_ + 1) % interval_;
        if (!due)
            return;

        board.captureRewindState(stateData_, transparency, dithering);
        auto compressedSize = compressBound(static_cast<uLong>(stateData_.size()));
        compressionBuffer_.resize(compressedSize);
        if (compress2(compressionBuffer_.data(), &compressedSize, stateData_.data(),
                      static_cast<uLong>(stateData_.size()), Z_BEST_SPEED) != Z_OK)
            throw std::runtime_error("Unable to compress rewind state.");
        states_.push_back({stateData_.size(), {compressionBuffer_.begin(), compressionBuffer_.begin() + compressedSize}});
        if (states_.size() > capacity_)
            states_.pop_front();
    }

    bool RewindBuffer::step(Core::Board &board)
    {
        if (rewindCounter_)
        {
            --rewindCounter_;
            return false;
        }
        if (states_.empty())
            return false;

        const auto &snapshot = states_.back();
        stateData_.resize(snapshot.size);
        auto size = static_cast<uLongf>(stateData_.size());
        if (uncompress(stateData_.data(), &size, snapshot.compressed.data(),
                       static_cast<uLong>(snapshot.compressed.size())) != Z_OK ||
            size != stateData_.size())
            throw std::runtime_error("Unable to decompress rewind state.");
        board.restoreRewindState(stateData_);
        states_.pop_back();
        rewindCounter_ = interval_ - 1;
        return true;
    }
}
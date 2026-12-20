#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>

namespace R2MEGA::Core
{
    class Board;
}

namespace R2MEGA::Systems
{
    class SaveStateStore
    {
    public:
        explicit SaveStateStore(std::filesystem::path directory);
        static std::filesystem::path applicationDirectory();
        static SaveStateStore forApplication();
        unsigned latestSlot(const Core::Board &board) const;
        void save(Core::Board &board, unsigned slot) const;
        std::unique_ptr<Core::Board> load(const Core::Board &board, unsigned slot) const;

    private:
        std::filesystem::path slotPath(std::uint64_t romHash, unsigned slot) const;
        std::filesystem::path directory_;
    };
}
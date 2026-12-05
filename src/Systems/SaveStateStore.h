#pragma once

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
        static SaveStateStore forApplication();
        void save(Core::Board &board, unsigned slot) const;
        std::unique_ptr<Core::Board> load(const Core::Board &board, unsigned slot) const;

    private:
        std::filesystem::path slotPath(const Core::Board &board, unsigned slot) const;
        std::filesystem::path directory_;
    };
}
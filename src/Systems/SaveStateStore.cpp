#include "Systems/SaveStateStore.h"
#include "Common/Hash.h"
#include "Core/Board.h"
#include <SDL3/SDL.h>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace R2MEGA::Systems
{
    namespace
    {
        constexpr std::streamoff maxStateSize = 4 * 1024 * 1024;

        std::uint64_t romHash(const Core::Board &board)
        {
            const auto &rom = board.cartridge().rom();
            if (rom.empty())
                throw std::runtime_error("Save state unavailable without a ROM.");
            return Common::fnv1a64(rom);
        }

        // A pasta exclusiva reserva um caminho temporário no mesmo volume do slot.
        struct StagedState
        {
            explicit StagedState(const std::filesystem::path &directory)
            {
                std::random_device random;
                for (unsigned attempt = 0; attempt < 10; ++attempt)
                {
                    const auto candidate = directory / (".state-" + std::to_string(random()));
                    auto file = candidate / "state.tmp";
                    std::error_code error;
                    if (std::filesystem::create_directory(candidate, error))
                    {
                        path = std::move(file);
                        return;
                    }
                    if (error && error != std::errc::file_exists)
                        throw std::filesystem::filesystem_error("Unable to stage save state", candidate, error);
                }
                throw std::runtime_error("Unable to reserve a temporary save state path.");
            }

            ~StagedState()
            {
                std::error_code ignored;
                std::filesystem::remove(path, ignored);
                std::filesystem::remove(path.parent_path(), ignored);
            }

            std::filesystem::path path;
        };
    }

    SaveStateStore::SaveStateStore(std::filesystem::path directory) : directory_(std::move(directory)) {}

    std::filesystem::path SaveStateStore::applicationDirectory()
    {
        const std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("R2MEGA", "R2MEGA"), SDL_free);
        if (!path)
            throw std::runtime_error(SDL_GetError());
        return std::filesystem::u8path(path.get());
    }

    SaveStateStore SaveStateStore::forApplication()
    {
        return SaveStateStore(applicationDirectory() / "saves");
    }

    unsigned SaveStateStore::latestSlot(const Core::Board &board) const
    {
        const auto hash = romHash(board);
        unsigned latest = 0;
        std::filesystem::file_time_type newest{};
        for (unsigned slot = 1; slot <= 3; ++slot)
        {
            const auto path = slotPath(hash, slot);
            if (!std::filesystem::is_regular_file(path))
                continue;
            const auto modified = std::filesystem::last_write_time(path);
            if (!latest || modified > newest)
            {
                latest = slot;
                newest = modified;
            }
        }
        return latest;
    }

    std::filesystem::path SaveStateStore::slotPath(std::uint64_t hash, unsigned slot) const
    {
        if (slot < 1 || slot > 3)
            throw std::runtime_error("Save state unavailable or invalid slot.");

        std::ostringstream name;
        name << std::hex << std::setw(16) << std::setfill('0') << hash
             << ".slot" << slot << ".state";
        return directory_ / name.str();
    }

    void SaveStateStore::save(Core::Board &board, unsigned slot) const
    {
        const auto destination = slotPath(romHash(board), slot);
        const auto data = board.saveState();
        std::filesystem::create_directories(directory_);
        const StagedState staged(directory_);
        std::ofstream file(staged.path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
        file.close();
        if (!file)
            throw std::runtime_error("Unable to write save state.");
        if (!SDL_RenamePath(staged.path.u8string().c_str(), destination.u8string().c_str()))
            throw std::runtime_error(SDL_GetError());
    }

    std::unique_ptr<Core::Board> SaveStateStore::load(const Core::Board &board, unsigned slot) const
    {
        std::ifstream file(slotPath(romHash(board), slot), std::ios::binary | std::ios::ate);
        if (!file)
            throw std::runtime_error("No readable save state in this slot.");
        const auto length = file.tellg();
        if (length <= 0 || length > maxStateSize)
            throw std::runtime_error("Invalid save state size.");
        std::vector<std::uint8_t> data(static_cast<std::size_t>(length));
        file.seekg(0);
        if (!file.read(reinterpret_cast<char *>(data.data()), length))
            throw std::runtime_error("Unable to read save state.");
        return board.restoredState(data);
    }
}
#pragma once

#include "DisplayMenu.h"
#include "Common/AudioSettings.h"
#include "Common/RewindSettings.h"
#include "Systems/Input.h"
#include "Core/IO/ControllerPorts.h"
#include <array>
#include <filesystem>
#include <optional>

namespace R2MEGA::Window
{
    struct Profile
    {
        Core::ConsoleRegion region = Core::ConsoleRegion::Usa;
        DisplayPreferences display;
        Common::AudioSettings audio;
        Systems::KeyboardMapping keys = Systems::defaultKeyboardMapping();
        std::array<Systems::ControllerMode, 2> controllers{};
        Common::RewindSettings rewind;
        bool fastForward = true;
        bool unlimitedSprites = true;
        bool overclock = false;
        int clockPercent = 100;
        unsigned scale = 3;
        FullscreenMode fullscreen = FullscreenMode::Off;
        SDL_Point resolution{};
        int renderer = -1;
    };

    struct ProfilePreferences
    {
        bool emulator = false;
        bool game = false;
        bool autoLoad = false;
    };

    class ProfileStore
    {
    public:
        explicit ProfileStore(std::filesystem::path directory);
        std::filesystem::path gamePath(std::uint64_t romHash) const;
        std::filesystem::path emulatorPath() const { return directory_ / "emulator.ini"; }
        const ProfilePreferences &preferences() const { return preferences_; }
        void setPreferences(ProfilePreferences preferences);
        void save(const std::filesystem::path &path, Profile profile) const;
        std::optional<Profile> restore(const std::filesystem::path &path) const;
        bool gameAutoLoad(const std::filesystem::path &gamePath) const;
        void setGameAutoLoad(const std::filesystem::path &gamePath, bool enabled) const;
        void erase(const std::filesystem::path &path);

    private:
        std::filesystem::path directory_;
        ProfilePreferences preferences_;
    };
}
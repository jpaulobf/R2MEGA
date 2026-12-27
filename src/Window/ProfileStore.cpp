#include "ProfileStore.h"
#include "Common/Hash.h"
#include "Systems/AtomicFile.h"
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace R2MEGA::Window
{
    namespace
    {
        // Uma única lista define a ordem, os nomes e os limites de leitura e gravação.
        template <class Field>
        void fields(Profile &p, Field field, int version)
        {
            auto &[shader, vsync, integer, dithering, transparency, spriteTransparency, filter, scanlines, level, layers] = p.display;
            field("region", p.region, 0, 1);
            field("vsync", vsync);
            field("integerScaling", integer);
            field("scaleMode", filter, SDL_SCALEMODE_NEAREST, SDL_SCALEMODE_PIXELART);
            field("smoothDithering", dithering);
            field("enableTransparency", transparency);
            field("scanlines", scanlines);
            field("scanlineLevel", level, 5, 25);
            field("fastForward", p.fastForward);
            field("rewind", p.rewind.enabled);
            field("rewindLevel", p.rewind.level, 0, 2);
            field("unlimitedSprites", p.unlimitedSprites);
            field("overclock", p.overclock);
            field("clockPercent", p.clockPercent, 100, 200);
            field("renderSprites", layers.sprites);
            field("planeA", layers.planeA);
            field("planeB", layers.planeB);
            field("window", layers.window);
            field("renderer", p.renderer, -1, gpuRenderer);
            field("scale", p.scale, 1, 5);
            field("shader", shader, 0, static_cast<int>(DisplayShader::ScaleFX));
            field("fullscreen", p.fullscreen, 0, 2);
            field("resolutionWidth", p.resolution.x, 0, 65535);
            field("resolutionHeight", p.resolution.y, 0, 65535);
            if (level % 5 || ((p.resolution.x == 0) != (p.resolution.y == 0)))
                throw std::runtime_error("Invalid display settings");

            auto &[master, psg, fm, dac, adaptiveSync] = p.audio;
            const auto mixer = [&](const std::string &name, Common::AudioControl &control)
            {
                field(name + ".muted", control.muted);
                field(name + ".volume", control.volume, 0, 100);
            };
            mixer("master", master);
            for (unsigned i = 0; i < psg.size(); ++i)
                mixer("psg" + std::to_string(i), psg[i]);
            for (unsigned i = 0; i < fm.size(); ++i)
                mixer("fm" + std::to_string(i), fm[i]);
            mixer("dac", dac);
            for (unsigned i = 0; i < p.keys.size(); ++i)
            {
                const auto prefix = "player" + std::to_string(i) + ".";
                field(prefix + "controller", p.controllers[i], 0, 3);
                for (unsigned j = 0; j < p.keys[i].size(); ++j)
                {
                    auto &key = p.keys[i][j];
                    field(prefix + "key" + std::to_string(j), key, 0, std::numeric_limits<SDL_Keycode>::max());
                    if (key && !Systems::assignableKey(key))
                        throw std::runtime_error("Invalid profile key");
                }
            }
            field("adaptiveAudioSync", adaptiveSync);
            if (version >= 3)
                field("enableSpritesTransparency", spriteTransparency);
        }

        template <class Field>
        void fields(ProfilePreferences &p, Field field)
        {
            field("autoRestoreEmulator", p.emulator);
            field("autoRestoreGame", p.game);
            field("autoLoadLastState", p.autoLoad);
        }

        struct GamePreferences
        {
            bool autoLoad = false;
        };

        template <class Field>
        void fields(GamePreferences &prefs, Field field)
        {
            field("autoLoadLastState", prefs.autoLoad);
        }

        std::string checksum(const std::string &body)
        {
            return "checksum=" + std::to_string(Common::fnv1a64(reinterpret_cast<const std::uint8_t *>(body.data()), body.size())) + "\n";
        }

        template <class T>
        void transfer(const std::filesystem::path &path, T &value, bool reading)
        {
            std::string source;
            std::istringstream input;
            if (reading)
            {
                if (!std::filesystem::is_regular_file(path) || std::filesystem::file_size(path) > 8192)
                    throw std::runtime_error("Invalid profile file");
                std::ifstream file(path, std::ios::binary);
                source.resize(8193);
                file.read(source.data(), source.size());
                if (!file.eof() || file.bad())
                    throw std::runtime_error("Cannot read profile");
                source.resize(file.gcount());
                input.str(source);
            }

            std::ostringstream body;
            body.imbue(std::locale::classic());
            body << std::setprecision(std::numeric_limits<double>::max_digits10);
            const auto field = [&](const std::string &name, auto &target, double low = 0, double high = 1)
            {
                using V = std::decay_t<decltype(target)>;
                double number = static_cast<double>(target);
                std::string line;
                if (reading)
                {
                    if (!std::getline(input, line) || line.compare(0, name.size() + 1, name + "=") != 0)
                        throw std::runtime_error("Missing field " + name);
                    std::istringstream parser(line.substr(name.size() + 1));
                    parser.imbue(std::locale::classic());
                    if (!(parser >> number) || !parser.eof())
                        throw std::runtime_error("Invalid field " + name);
                }
                if (!std::isfinite(number) || number < low || number > high ||
                    (!std::is_floating_point_v<V> && std::trunc(number) != number))
                    throw std::runtime_error("Out of range: " + name);
                target = static_cast<V>(number);
                body << name << '=' << static_cast<double>(target) << '\n';
            };
            // Alterações do perfil não devem invalidar preferências independentes.
            constexpr int profileVersion = 3;
            constexpr int preferencesVersion = 1;
            constexpr int gamePreferencesVersion = 1;
            constexpr int expected = std::is_same_v<T, Profile>              ? profileVersion
                                     : std::is_same_v<T, ProfilePreferences> ? preferencesVersion
                                                                             : gamePreferencesVersion;
            int version = expected;
            field("version", version, std::is_same_v<T, Profile> ? 2 : expected, expected);
            if constexpr (std::is_same_v<T, Profile>)
                fields(value, field, version);
            else
                fields(value, field);
            const auto bytes = body.str() + checksum(body.str());
            if (reading)
            {
                if (source != bytes)
                    throw std::runtime_error("Invalid profile checksum or format");
                return;
            }
            Systems::writeAtomicFile(path, {bytes.begin(), bytes.end()});
        }
    }

    ProfileStore::ProfileStore(std::filesystem::path directory) : directory_(std::move(directory))
    {
        try
        {
            const auto path = directory_ / "preferences.ini";
            ProfilePreferences prefs;
            if (std::filesystem::exists(path))
                transfer(path, prefs, true);
            preferences_ = prefs;
        }
        catch (const std::exception &error)
        {
            std::cerr << "Profile preferences: " << error.what() << '\n';
        }
    }

    std::filesystem::path ProfileStore::gamePath(std::uint64_t romHash) const
    {
        std::ostringstream name;
        name << std::hex << std::setw(16) << std::setfill('0')
             << romHash << ".ini";
        return directory_ / "games" / name.str();
    }

    void ProfileStore::setPreferences(ProfilePreferences prefs)
    {
        transfer(directory_ / "preferences.ini", prefs, false);
        preferences_ = prefs;
    }

    void ProfileStore::save(const std::filesystem::path &path, Profile profile) const
    {
        transfer(path, profile, false);
        std::cout << "Profile saved: " << path.u8string() << '\n';
    }

    std::optional<Profile> ProfileStore::restore(const std::filesystem::path &path) const
    {
        try
        {
            if (!std::filesystem::exists(path))
                return {};
            Profile profile;
            transfer(path, profile, true);
            return profile;
        }
        catch (const std::exception &error)
        {
            std::cerr << "Cannot restore profile " << path.u8string() << ": " << error.what() << '\n';
            return {};
        }
    }

    bool ProfileStore::gameAutoLoad(const std::filesystem::path &gamePath) const
    {
        try
        {
            const auto path = directory_ / "autoload" / gamePath.filename();
            if (!std::filesystem::exists(path))
                return {};
            GamePreferences prefs;
            transfer(path, prefs, true);
            return prefs.autoLoad;
        }
        catch (const std::exception &error)
        {
            std::cerr << "Auto-load Last Save-State: " << error.what() << '\n';
            return {};
        }
    }

    void ProfileStore::setGameAutoLoad(const std::filesystem::path &gamePath, bool enabled) const
    {
        const auto path = directory_ / "autoload" / gamePath.filename();
        GamePreferences prefs{enabled};
        transfer(path, prefs, false);
    }

    void ProfileStore::erase(const std::filesystem::path &path)
    {
        if (!std::filesystem::is_regular_file(path))
            throw std::runtime_error("No profile file to delete");
        if (path == emulatorPath() && (preferences_.emulator || preferences_.autoLoad))
        {
            auto prefs = preferences_;
            prefs.emulator = false;
            prefs.autoLoad = false;
            setPreferences(prefs);
        }
        if (!std::filesystem::remove(path))
            throw std::runtime_error("Unable to delete profile");
        std::cout << "Profile deleted: " << path.u8string() << '\n';
    }
}
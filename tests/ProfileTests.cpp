#include "Window/ProfileStore.h"
#include "Window/Window.h"
#include "Systems/SaveStateStore.h"
#include "Common/Hash.h"
#include "Core/Board.h"
#include <chrono>
#include <fstream>
#include <imgui_internal.h>
#include <iostream>
#include <stdexcept>

namespace
{
    namespace fs = std::filesystem;
    using namespace R2MEGA;
    using App = Window::Window;

    void check(bool result, const char *reason)
    {
        if (!result)
            throw std::runtime_error(reason);
    }

    struct Fixture
    {
        fs::path original = fs::current_path();
        fs::path dir = fs::temp_directory_path() /
                       ("r2mega-profiles-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        Fixture()
        {
            check(fs::create_directory(dir), "Unable to isolate profile tests");
            fs::current_path(dir);
            for (auto file : {"one.bin", "renamed.bin", "other.bin"})
                std::ofstream(file, std::ios::binary) << (std::string(file) == "other.bin" ? "87654321" : "12345678");
        }
        ~Fixture()
        {
            std::error_code ec;
            fs::current_path(original, ec);
            fs::remove_all(dir, ec);
        }
    };

    void storage()
    {
        Window::ProfileStore store("private");
        const auto path = store.emulatorPath();
        Window::Profile p;
        p.audio.adaptiveSync = false;
        p.audio.psg[3] = {true, 23};
        p.audio.fm[5] = {false, 31};
        p.audio.dac = {true, 7};
        p.controllers[1] = Systems::ControllerMode::Keyboard6;
        p.keys[1][10] = SDLK_Q;
        p.region = Core::ConsoleRegion::Japan;
        p.display.shader = Window::DisplayShader::CRT3D;
        p.display.scaleMode = SDL_SCALEMODE_LINEAR;
        p.display.renderLayers.window = false;
        p.display.ditheringFilter = p.display.transparencyFilter = p.display.spriteTransparencyFilter = true;
        p.display.scanlinesEnabled = true;
        p.display.scanlineLevel = 25;
        p.scale = 5;
        p.renderer = 3;
        p.fullscreen = Window::FullscreenMode::Proportional;
        p.resolution = {1280, 720};
        p.rewind = {true, Common::RewindLevel::Precise};
        p.overclock = true;
        p.clockPercent = 153;
        store.save(path, p);
        auto q = store.restore(path);
        check(q && !q->audio.adaptiveSync && q->audio.psg[3].muted && q->audio.fm[5].volume == 31 && q->audio.dac.volume == 7 &&
                  q->keys == p.keys && q->controllers == p.controllers && q->region == p.region &&
                  q->display.shader == p.display.shader && q->display.scaleMode == SDL_SCALEMODE_LINEAR &&
                  !q->display.renderLayers.window && q->display.ditheringFilter && q->display.transparencyFilter && q->display.spriteTransparencyFilter &&
                  q->display.scanlinesEnabled && q->display.scanlineLevel == 25 && q->scale == 5 &&
                  q->renderer == 3 && q->fullscreen == p.fullscreen && q->resolution.x == 1280 && q->resolution.y == 720 &&
                  q->rewind.enabled && q->rewind.level == p.rewind.level && q->overclock && q->clockPercent == 153,
              "Incomplete profile");
        p.clockPercent = 201;
        bool rejected = false;
        try
        {
            store.save(path, p);
        }
        catch (const std::exception &)
        {
            rejected = true;
        }
        q = store.restore(path);
        check(rejected && q && q->clockPercent == 153, "Invalid profile replaced saved data");
        std::ofstream(path, std::ios::app) << "extra";
        check(!store.restore(path), "Corrupt profile accepted");
        store.save(path, {});
        q = store.restore(path);
        check(q && q->audio.adaptiveSync, "New profiles should default to adaptive sync");
        std::ifstream input(path, std::ios::binary);
        std::string legacy((std::istreambuf_iterator<char>(input)), {});
        input.close();
        legacy.resize(legacy.find("enableSpritesTransparency="));
        legacy.replace(0, 9, "version=2");
        const auto v2Hash = Common::fnv1a64(reinterpret_cast<const std::uint8_t *>(legacy.data()), legacy.size());
        std::ofstream(path, std::ios::binary) << legacy << "checksum=" << v2Hash << '\n';
        q = store.restore(path);
        check(q && !q->display.spriteTransparencyFilter, "Version 2 profile must load with sprite transparency off");
        legacy.resize(legacy.find("adaptiveAudioSync="));
        legacy.replace(0, 9, "version=1");
        const auto hash = Common::fnv1a64(reinterpret_cast<const std::uint8_t *>(legacy.data()), legacy.size());
        std::ofstream(path, std::ios::binary) << legacy << "checksum=" << hash << '\n';
        check(!store.restore(path), "Version 1 profile accepted");
    }

    void stateSlots()
    {
        Systems::SaveStateStore states("saves");
        auto board = std::make_unique<Core::Board>();
        board->insertCartridge(Core::Cartridge::load("one.bin"));
        check(!states.latestSlot(*board), "Unexpected initial slot");
        states.save(*board, 3);
        states.save(*board, 1);
        const auto now = fs::file_time_type::clock::now();
        fs::path third;
        for (const auto &entry : fs::directory_iterator("saves"))
        {
            fs::last_write_time(entry.path(), now);
            if (entry.path().string().find(".slot3.") != std::string::npos)
                third = entry.path();
        }
        check(states.latestSlot(*board) == 1, "Tie must prefer the lowest slot");
        fs::last_write_time(third, now + std::chrono::seconds(5));
        check(states.latestSlot(*board) == 3, "Wrong most recent slot");
        board = states.load(*board, 3);
        std::ofstream(third, std::ios::binary) << "broken";
        bool rejected = false;
        try
        {
            board = states.load(*board, 3);
        }
        catch (const std::exception &)
        {
            rejected = true;
        }
        check(rejected && board && !board->cartridge().rom().empty(), "Bad state destroyed the current game");
        states.save(*board, 3);
        fs::last_write_time(third, now + std::chrono::seconds(5));
        board->insertCartridge(Core::Cartridge::load("other.bin"));
        check(!states.latestSlot(*board), "Auto-load crossed ROMs");
    }

    void session(int stage)
    {
        Window::Profile active;
        App::EmulationCallbacks cb;
        App::InputCallbacks input;
        std::unique_ptr<Core::Board> board;
        unsigned loads = 0, selected = 0;
        int volumeAtLoad = -1;
        cb.profileDirectory = fs::absolute("profiles");
        cb.hasRom = [&]
        { return bool(board); };
        cb.romHash = [&]
        { return Common::fnv1a64(board->cartridge().rom()); };
        cb.consoleRegion = [&]
        { return active.region; };
        cb.setConsoleRegion = [&](auto region)
        { active.region = region; };
        cb.audioSettings = [&]
        { return active.audio; };
        cb.setAudioSettings = [&](const auto &settings)
        { active.audio = settings; };
        cb.setM68KClockPercent = [&](unsigned percent)
        { active.clockPercent = percent; };
        cb.setRenderLayers = [&](const auto &layers)
        { active.display.renderLayers = layers; };
        input.setKeyboardMapping = [&](const auto &keys)
        { active.keys = keys; };
        input.controllerMode = [&](unsigned player)
        { return active.controllers[player]; };
        input.setControllerMode = [&](unsigned player, auto mode)
        { active.controllers[player] = mode; };
        cb.autoLoadLastState = [&]
        {
            ++loads;
            volumeAtLoad = active.audio.master.volume;
            Systems::SaveStateStore states("saves");
            const auto slot = states.latestSlot(*board);
            if (slot)
                board = states.load(*board, slot);
            return slot;
        };
        cb.saveState = [&](unsigned slot)
        { selected = slot; };
        App window([&](const auto &path)
                   {
                       board = std::make_unique<Core::Board>();
                       board->insertCartridge(Core::Cartridge::load(path));
                       return path.filename().string(); }, {}, {}, {}, input, cb);
        window.open();
        const auto frame = [&]
        { check(window.processEvents(), "Window closed"); window.render(); };
        frame();
        frame();
        const auto menu = [&](const char *name, const char *sub, const char *item)
        {
            auto *bar = ImGui::FindWindowByName("##MainMenuBar");
            ImGui::ActivateItemByID(ImHashStr(name, 0, ImHashStr("##MenuBar", 0, bar->ID)));
            frame();
            auto *popup = ImGui::FindWindowByName("###Menu_00");
            check(popup && popup->Active, "Missing menu");
            if (sub)
            {
                ImGui::ActivateItemByID(popup->GetID(sub));
                frame();
                popup = ImGui::FindWindowByName("###Menu_01");
                check(popup && popup->Active, "Missing submenu");
            }
            ImGui::ActivateItemByID(popup->GetID(item));
            frame();
            frame();
        };
        const auto open = [&](const char *name)
        {
            window.requestOpen(fs::absolute(name));
            frame();
            frame();
            check(board && board->cartridge().rom() == Core::Cartridge::load(name).rom(), "ROM did not open");
        };
        const auto shortcut = [&](SDL_Keycode key)
        {
            SDL_Event e{};
            e.type = SDL_EVENT_KEY_DOWN;
            e.key.windowID = static_cast<SDL_WindowID>(reinterpret_cast<intptr_t>(ImGui::GetMainViewport()->PlatformHandle));
            e.key.key = key;
            e.key.mod = SDL_KMOD_CTRL | SDL_KMOD_SHIFT;
            SDL_PushEvent(&e);
            frame();
        };
        const char *global = "Auto-load Last Save-State (Global)";
        const char *current = "Auto-load Last Save-State (Current Game)";
        if (stage == 0)
        {
            storage();
            stateSlots();
            menu("File", nullptr, global);
            check(Window::ProfileStore("profiles").preferences().autoLoad, "Global needs no saved profile");
            menu("File", nullptr, global);
            active.audio.master.volume = 61;
            active.controllers[1] = Systems::ControllerMode::Joystick;
            shortcut(SDLK_E);
            menu("Profiles", "Emulator Profile", "Auto-Restore Emulator Profile");
            menu("Profiles", "Emulator Profile", "Restore Factory Defaults");
            check(active.audio.master.volume == 100, "Factory defaults failed");
            menu("Profiles", "Emulator Profile", "Restore Profile");
            check(active.audio.master.volume == 61, "Manual restore failed");
            open("one.bin");
            menu("File", nullptr, current);
            check(!loads, "Toggle loaded state immediately");
            active.audio.master.volume = 42;
            menu("Options", "Hacks", "Enable Rewind");
            shortcut(SDLK_G);
            open("other.bin");
            active.audio.master.volume = 27;
            open("renamed.bin");
            check(active.audio.master.volume == 27 && loads == 1, "Manual game mode or individual auto-load failed");
            menu("Profiles", "Game Profile", "Restore Game Profile");
            check(active.audio.master.volume == 42, "Game profile restore failed");
            Window::ProfileStore store("profiles");
            const auto path = store.gamePath(cb.romHash());
            auto saved = store.restore(path);
            check(saved.has_value(), "Missing game profile");
            saved->region = Core::ConsoleRegion::Japan;
            saved->display.renderLayers.planeB = false;
            saved->overclock = true;
            saved->clockPercent = 140;
            saved->fastForward = false;
            saved->keys[1][10] = SDLK_Q;
            saved->display.shader = Window::DisplayShader::CRT;
            store.save(path, *saved);
            menu("Profiles", "Game Profile", "Auto-Restore Game Profile");
            return;
        }
        if (stage == 1)
        {
            check(active.audio.master.volume == 61 && active.controllers[1] == Systems::ControllerMode::Joystick,
                  "Emulator startup profile lost");
            open("renamed.bin");
            check(volumeAtLoad == 42 && loads == 1 && window.rewindSettings().enabled, "Profile must precede auto-load");
            check(active.region == Core::ConsoleRegion::Japan && !active.display.renderLayers.planeB &&
                      active.clockPercent == 140 && !window.fastForwardEnabled() && active.keys[1][10] == SDLK_Q,
                  "Game-specific settings missing");
            menu("Profiles", "Game Profile", "Save Game Profile");
            Window::ProfileStore saved("profiles");
            const auto roundTrip = saved.restore(saved.gamePath(cb.romHash()));
            check(roundTrip && roundTrip->display.shader == Window::DisplayShader::CRT &&
                      roundTrip->clockPercent == 140,
                  "Shader or CPU settings lost");
            menu("File", nullptr, "Save State");
            check(selected == 3, "Auto-load did not select the loaded slot");
            open("other.bin");
            check(loads == 1 && active.audio.master.volume == 42, "Missing game profile changed session");
            menu("File", nullptr, global);
            open("other.bin");
            check(loads == 2, "Global preference ignored");
            open("one.bin");
            check(loads == 3, "Global and current game loaded twice");
            menu("Profiles", "Game Profile", "Delete Game Profile");
            menu("Profiles", "Emulator Profile", "Delete Profile");
            Window::ProfileStore store("profiles");
            check(!store.preferences().autoLoad && !store.preferences().emulator && store.preferences().game &&
                      active.audio.master.volume == 42 && !fs::exists(store.emulatorPath()) &&
                      !fs::exists(store.gamePath(cb.romHash())),
                  "Deleting profiles changed session or left global enabled");
            return;
        }
        check(active.audio.master.volume == 100, "Deleted profile still applied");
        open("other.bin");
        check(!loads, "Global auto-load survived deletion");
        open("one.bin");
        check(loads == 1 && volumeAtLoad == 100, "Per-game auto-load lost after profile deletion");
    }
}

int main()
{
    try
    {
        Fixture fixture;
        for (int i = 0; i < 3; ++i)
            session(i);
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
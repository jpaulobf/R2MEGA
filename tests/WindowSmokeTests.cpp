#include "Window/Window.h"
#include "Window/DisplayMenu.h"
#include "Systems/FrameCounter.h"
#include "Systems/SaveStateStore.h"
#include "Core/Board.h"
#include "Systems/Input.h"
#include <SDL3/SDL.h>
#include <imgui.h>
#include "OptionsMenu.h"
#include <cmath>
#include <filesystem>
#include <array>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace
{
    void require(bool condition, const char *message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    ImGuiWindow *openMenu(R2MEGA::Window::Window &window, const char *menuName)
    {
        window.render();
        const std::string_view name(menuName);
        if (name == "System" || name == "Display" || name == "Audio" || name == "Input" || name == "Hacks")
            return R2MEGA::Tests::openOption(window, menuName);
        auto *bar = ImGui::FindWindowByName("##MainMenuBar");
        require(bar != nullptr, "Menu bar is missing");
        const auto menuBar = ImHashStr("##MenuBar", 0, bar->ID);
        ImGui::ActivateItemByID(ImHashStr(menuName, 0, menuBar));
        window.render();
        auto *menu = ImGui::FindWindowByName("###Menu_00");
        require(menu && menu->Active, "Menu did not open");
        return menu;
    }

    void activateMenu(R2MEGA::Window::Window &window, const char *item, const char *menuName = "File")
    {
        auto *menu = openMenu(window, menuName);
        ImGui::ActivateItemByID(ImHashStr(item, 0, menu->ID));
        window.render();
    }

    using EmulationCallbacks = R2MEGA::Window::Window::EmulationCallbacks;

    void testDisassemblerWindow()
    {
        using namespace R2MEGA::Window;
        std::vector<bool> states;
        ImGuiContext *debugContext = nullptr;
        bool paused = false;
        unsigned steps = 0;
        std::vector<std::uint32_t> breakpoints;
        DebugCallbacks debug;
        debug.setOpen = [&](bool open)
        { states.push_back(open); };
        debug.view = [&]()
        {
            debugContext = ImGui::GetCurrentContext();
            DebugView view;
            view.available = view.running = true;
            view.paused = paused;
            view.cpu.pc = 0x200;
            view.breakpoints = breakpoints;
            return view;
        };
        debug.read = [](std::uint32_t)
        { return std::optional<std::uint16_t>(0x4e71); };
        debug.pause = [&](bool value)
        { paused = value; };
        debug.step = [&]()
        { ++steps; };
        debug.toggleBreakpoint = [&](std::uint32_t address)
        { breakpoints = {address}; };
        debug.clearBreakpoints = [&]()
        { breakpoints.clear(); };
        Window window({}, {}, {}, {}, {}, {}, std::move(debug));
        window.open();
        auto *mainContext = ImGui::GetCurrentContext();
        activateMenu(window, "Disassembler", "Debug");
        require(states == std::vector<bool>{true} && debugContext && debugContext != mainContext &&
                    ImGui::GetCurrentContext() == mainContext,
                "Disassembler must open with its own ImGui context");
        window.render([]
                      { require(false, "Presentation must keep the emulated state available to the disassembler"); });

        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 2, "Expected two native windows");
        auto *debugNative = std::string(SDL_GetWindowTitle(windows[0])) == "R2MEGA - Disassembler"
                                ? windows[0]
                                : windows[1];
        auto *mainNative = windows[0] == debugNative ? windows[1] : windows[0];
        SDL_free(windows);
        const auto checkSnap = [&]()
        {
            int x = 0, y = 0, width = 0, debugX = 0, debugY = 0;
            require(SDL_GetWindowPosition(mainNative, &x, &y) && SDL_GetWindowSize(mainNative, &width, nullptr) &&
                        SDL_GetWindowPosition(debugNative, &debugX, &debugY),
                    "Could not read the window positions");
            require(debugX == x + width + 1 && debugY == y, "Expected a one-pixel gap between the borderless test windows");
        };
        checkSnap();
        require(SDL_SetWindowPosition(mainNative, 16, 24) && window.processEvents(), "Could not move the main window");
        checkSnap();

        const auto press = [&](const char *id)
        {
            ImGui::SetCurrentContext(debugContext);
            auto *panel = ImGui::FindWindowByName("Disassembler");
            require(panel != nullptr, "Disassembler panel is missing");
            ImGui::ActivateItemByID(panel->GetID(id));
            ImGui::SetCurrentContext(mainContext);
            window.render();
        };
        press("Pause");
        require(paused, "Pause must reach emulation");
        press("Step instruction");
        require(steps == 1, "Step must reach emulation");
        press("Toggle breakpoint");
        require(breakpoints == std::vector<std::uint32_t>{0}, "Breakpoint must use the entered address");
        press("Clear breakpoints");
        require(breakpoints.empty(), "Clear breakpoints must reach emulation");
        press("Continue");
        require(!paused, "Continue must reach emulation");

        SDL_Event close{};
        close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        close.window.windowID = SDL_GetWindowID(debugNative);
        require(SDL_PushEvent(&close) && window.processEvents(), "Closing the disassembler must leave the emulator open");
        require(states == std::vector<bool>{true, false} && ImGui::GetCurrentContext() == mainContext,
                "Closing the disassembler must restore the main context");
    }

    void testCpuOverclockMenu()
    {
        std::vector<unsigned> selected;
        EmulationCallbacks emulation;
        emulation.setM68KClockPercent = [&](unsigned percent)
        { selected.push_back(percent); };
        R2MEGA::Window::Window window({}, {}, {}, {}, {}, std::move(emulation));
        window.open();

        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one emulator window");
        auto *native = windows[0];
        SDL_free(windows);
        const auto title = [&]
        { return std::string(SDL_GetWindowTitle(native)); };
        window.render();
        const auto normalTitle = title();
        const char *warning = " | CPU OVERCLOCK enabled... Games can crash!!";
        require(normalTitle.find(warning) == std::string::npos && selected.empty(), "CPU overclock must default to off");
        activateMenu(window, "Enable CPU Overclock", "Hacks");
        require(title() == normalTitle + warning && selected == std::vector<unsigned>{100},
                "Enabling CPU overclock must show the warning and start at 100%");
        activateMenu(window, "Enable CPU Overclock", "Hacks");
        require(title() == normalTitle && selected == std::vector<unsigned>{100, 100},
                "Disabling CPU overclock must remove the warning and use 100%");
    }

    void testUnlimitedSpritesMenu()
    {
        bool enabled = true;
        EmulationCallbacks emulation;
        emulation.setSpriteUnlimited = [&](bool selected)
        { enabled = selected; };
        R2MEGA::Window::Window window({}, {}, {}, {}, {}, std::move(emulation));
        window.open();

        activateMenu(window, "Enable Unlimited Sprites", "Hacks");
        require(!enabled, "Unlimited sprites must start enabled and turn off on the first toggle");
        activateMenu(window, "Enable Unlimited Sprites", "Hacks");
        require(enabled, "Unlimited sprites must turn back on");
    }

    void testRewindMenu()
    {
        using R2MEGA::Common::RewindLevel;
        R2MEGA::Window::Window window({}, {}, []
                                      { return false; });
        window.open();
        const auto initial = window.rewindSettings();
        require(!initial.enabled && initial.level == RewindLevel::Normal, "Rewind must default to off and Normal");

        auto *menu = openMenu(window, "Hacks");
        ImGui::ActivateItemByID(menu->GetID("Rewind Level"));
        window.render();
        auto *levels = ImGui::FindWindowByName("###Menu_02");
        require(!levels || !levels->Active, "Rewind Level must be disabled until Rewind is enabled");
        ImGui::ActivateItemByID(menu->GetID("Enable Rewind"));
        window.render();
        require(window.rewindSettings().enabled, "Enable Rewind must toggle the setting");
        activateMenu(window, "Rewind Level", "Hacks");
        levels = ImGui::FindWindowByName("###Menu_02");
        require(levels && levels->Active, "Rewind Level must open when Rewind is enabled");
        ImGui::ActivateItemByID(levels->GetID("Precise"));
        window.render();
        require(window.rewindSettings().level == RewindLevel::Precise, "Rewind Level must apply the selected interval");
    }

    void testConsoleRegionMenu()
    {
        using R2MEGA::Core::ConsoleRegion;
        using R2MEGA::Window::Window;
        auto region = ConsoleRegion::Usa;
        EmulationCallbacks emulation;
        emulation.consoleRegion = [&]
        { return region; };
        emulation.setConsoleRegion = [&](ConsoleRegion selected)
        { region = selected; };
        Window window({}, {}, {}, {}, {}, std::move(emulation));
        window.open();
        const auto selectRegion = [&](const char *label, ConsoleRegion expected)
        {
            activateMenu(window, "Console Region", "System");
            auto *submenu = ImGui::FindWindowByName("###Menu_02");
            require(submenu && submenu->Active, "Console Region submenu did not open");
            ImGui::ActivateItemByID(submenu->GetID(label));
            window.render();
            require(region == expected, label);
        };
        selectRegion("Japan (NTSC-J)", ConsoleRegion::Japan);
        selectRegion("USA (NTSC-U)", ConsoleRegion::Usa);
    }

#ifdef _WIN32
    void testShaderMenu(R2MEGA::Window::Window &window, R2MEGA::Window::Window::VideoStatus &status,
                        std::array<std::uint32_t, 320 * 224> &pixels, bool hardware)
    {
        const auto select = [&](const char *menu, const char *label)
        {
            activateMenu(window, menu, "Display");
            auto *sub = ImGui::FindWindowByName("###Menu_02");
            require(sub && sub->Active, "Display submenu missing");
            ImGui::ActivateItemByID(sub->GetID(label));
            window.render();
            require(window.processEvents() && !window.isMenuOpen(), "Display selection failed");
            window.render();
        };
        const auto snapshot = [&]
        {
            int count = 0;
            const std::unique_ptr<SDL_Window *, decltype(&SDL_free)> windows(SDL_GetWindows(&count), SDL_free);
            require(windows && count == 1, "Missing shader test window");
            auto *surface = SDL_GetWindowSurface(windows.get()[0]);
            require(surface && surface->w >= 128 && surface->h >= 128, "Missing software surface");
            std::vector<Uint8> result;
            for (int y = -64; y < 64; ++y)
                for (int x = -64; x < 64; ++x)
                {
                    Uint8 red = 0;
                    require(SDL_ReadSurfacePixel(surface, surface->w / 2 + x, surface->h / 2 + y,
                                                 &red, nullptr, nullptr, nullptr),
                            "Cannot read shader output");
                    result.push_back(red);
                }
            return result;
        };
        for (unsigned y = 0; y < 224; ++y)
            for (unsigned x = 0; x < 320; ++x)
                pixels[y * 320 + x] = ((x + y) / 8) % 2 ? 0xffff2000 : 0xff1020e0;
        const auto original = pixels;
        window.render();
        for (unsigned width : {256u, 320u})
        {
            status.width = width;
            window.render();
            window.processEvents();
            window.render();
            const auto plain = snapshot();
            for (const char *label : {"Gauss Scanlines", "HQ2", "CRT", "CRT 3D", "ScaleFX"})
            {
                std::cout << "Shader " << label << " at " << width << std::endl;
                select("Shaders", label);
                const auto filtered = snapshot();
                require(filtered != plain && pixels == original, "Shader missing or source frame changed");
                if (hardware && width == 320)
                {
                    for (int i : {2, 3, 1, 0})
                    {
                        const auto &target = R2MEGA::Window::renderBackends[i];
                        select("Render", target.label);
                        int count = 0;
                        const std::unique_ptr<SDL_Window *, decltype(&SDL_free)> windows(SDL_GetWindows(&count), SDL_free);
                        require(windows && count == 1 && std::string_view(SDL_GetRendererName(SDL_GetRenderer(windows.get()[0]))) == target.driver,
                                "Renderer switch failed with shader enabled");
                    }
                    require(snapshot() != plain, "Renderer switch dropped shader");
                }
            }
            select("Shaders", "None");
            require(snapshot() == plain && pixels == original, "None did not restore original video");
        }
    }
#endif

    void testRendererMenu(bool hardware = false)
    {
        using namespace R2MEGA::Window;
        const auto previous = std::filesystem::current_path();
        const auto fixtures = previous / "window-test-fixtures" / (hardware ? "renderer-hardware" : "renderer");
        std::filesystem::create_directories(fixtures / "resources");
        std::filesystem::current_path(fixtures);
        try
        {
            std::ofstream("resources/renderer.ini") << "software\n";
            std::array<std::uint32_t, 320 * 224> pixels{};
            Window::VideoStatus status;
            auto raster = std::make_unique<R2MEGA::Core::VideoRaster>();
            bool direct = false;
            EmulationCallbacks callbacks;
            bool smooth = false;
            callbacks.setDitheringFilter = [&](bool enabled)
            { smooth = enabled; };
            callbacks.setTransparencyFilter = [&](bool enabled)
            { raster->transparencyReady = enabled; };
            callbacks.raster = [&](bool enabled)
            {
                direct = enabled;
                return enabled ? raster.get() : nullptr;
            };
            Window window({}, [&]
                          { require(!direct, "GPU requested CPU framebuffer"); return pixels.data(); }, {}, [&]
                          { return status; }, {}, std::move(callbacks));
            window.open();
            const auto openRenderMenu = [&]
            {
                activateMenu(window, "Render", "Display");
                auto *submenu = ImGui::FindWindowByName("###Menu_02");
                require(submenu && submenu->Active, "Render submenu did not open");
                return submenu;
            };
            const auto activateRenderer = [&](ImGuiWindow *menu, const char *label)
            {
                ImGui::ActivateItemByID(menu->GetID(label));
                window.render();
                require(window.processEvents(), "The renderer selection must keep the window open");
            };
            activateRenderer(openRenderMenu(), "Software");
            std::ifstream config("resources/renderer.ini");
            std::string renderer;
            std::getline(config, renderer);
            require(renderer == "software", "The chosen renderer must be saved");
            config.close();

            const auto mainWindow = []
            {
                int count = 0;
                const std::unique_ptr<SDL_Window *, decltype(&SDL_free)> windows(SDL_GetWindows(&count), SDL_free);
                require(windows && count == 1, "Expected exactly one renderer window");
                return windows.get()[0];
            };
#ifdef _WIN32
            testShaderMenu(window, status, pixels, hardware);
            if (hardware)
            {
                for (unsigned y = 0; y < 224; ++y)
                    std::copy_n(pixels.data() + 320 * y, 320, raster->fallback[y].begin());
                activateMenu(window, "Render with GPU", "Display");
                require(window.processEvents(), "Window closed on GPU activation");
                window.render();
                require(direct, "GPU composition did not start");
                activateMenu(window, "Render", "Display");
                const auto *render = ImGui::FindWindowByName("###Menu_02");
                require(!render || !render->Active, "Render must stay disabled during GPU composition");
                ImGui::ClosePopupToLevel(0, true);
                window.render();
                for (auto item : {"Smooth Dithering", "Enable Transparency", "Smooth Dithering", "Smooth Dithering"})
                {
                    activateMenu(window, item, "Display");
                    require(window.processEvents(), "Window closed on filter switch");
                    window.render();
                    require(direct, "Filter disabled GPU composition");
                }
                require(smooth && raster->transparencyReady, "GPU filters did not activate");
                for (int repeat = 0; repeat < 2; ++repeat)
                {
                    require(!window.synchronizeVSync(true), "GPU fast-forward kept VSync");
                    window.render();
                    require(window.synchronizeVSync(false), "GPU did not restore VSync");
                    window.render();
                }
                activateMenu(window, "VSync", "Display");
                require(window.processEvents() && !window.synchronizeVSync(false), "VSync preference stayed on");
                require(!window.synchronizeVSync(true), "Fast-forward with VSync off failed");
                window.render();
                require(!window.synchronizeVSync(false), "GPU changed disabled VSync preference");
                window.render();
                activateMenu(window, "VSync", "Display");
                require(window.processEvents() && window.synchronizeVSync(false), "GPU VSync toggle failed");
                unsigned handoffs = 0;
                window.render([&]
                              { ++handoffs; });
                require(handoffs == 1, "GPU frame must release the board exactly once");
                for (unsigned w : {256u, 320u})
                {
                    status.width = w;
                    for (auto *name : {"Gauss Scanlines", "HQ2", "CRT", "CRT 3D", "ScaleFX"})
                    {
                        activateMenu(window, "Shaders", "Display");
                        auto *menu = ImGui::FindWindowByName("###Menu_02");
                        require(menu && menu->Active, "Shaders submenu missing");
                        ImGui::ActivateItemByID(menu->GetID(name));
                        window.render();
                        require(window.processEvents() && direct, "Shader disabled GPU");
                        handoffs = 0;
                        window.render([&]
                                      { ++handoffs; });
                        require(handoffs == 1, "Shader frame must release the board exactly once");
                    }
                }
                activateMenu(window, "Render with GPU", "Display");
                require(window.processEvents(), "Window closed on GPU deactivation");
                window.render();
                require(!direct && std::string_view(SDL_GetRendererName(SDL_GetRenderer(mainWindow()))) == "software",
                        "Previous renderer was not restored");
                activateMenu(window, "Shaders", "Display");
                auto *menu = ImGui::FindWindowByName("###Menu_02");
                require(menu && menu->Active, "Missing shader menu");
                ImGui::ActivateItemByID(menu->GetID("None"));
                window.render();
                window.processEvents();
            }
#endif
            // Optional desktop test. The default CTest run uses the dummy video driver.
            if (hardware)
            {
                unsigned failures = 0;
                Uint8 color = 0;
                for (int pass = 0; pass < 3; ++pass)
                    for (int index : {2, 3, 0, 1, 0, 2, 0, 3, 0})
                    {
                        const auto &target = renderBackends[index];
                        std::cout << "Selecting " << target.label << std::endl;
                        activateRenderer(openRenderMenu(), target.label);
                        auto *native = mainWindow();
                        const std::string actual = SDL_GetRendererName(SDL_GetRenderer(native));
                        std::cout << "Active " << actual << std::endl;
                        failures += actual != target.driver;
                        require(window.synchronizeVSync(pass == 0) == (pass != 0), "VSync transition failed");
                        for (int i = 0; i < 5; ++i)
                        {
                            require(window.processEvents() && !window.isMenuOpen(), "Frame stalled");
                            pixels.fill(0xff000000u | (++color * 0x010101u));
                            window.render();
                            if (actual == "software")
                            {
                                auto *surface = SDL_GetWindowSurface(native);
                                Uint8 red = 0;
                                require(surface && SDL_ReadSurfacePixel(surface, surface->w / 2, surface->h / 2, &red, nullptr, nullptr, nullptr) && red == color,
                                        "Software frame did not update");
                            }
                        }
                    }
                require(!failures, "Not all requested drivers were active");
            }

            const RenderBackend *unavailable = nullptr;
            for (int i = 0; i < SDL_GetNumRenderDrivers() && !unavailable; ++i)
                for (std::size_t j = 1; j < renderBackends.size(); ++j)
                    if (std::string_view(SDL_GetRenderDriver(i)) == renderBackends[j].driver)
                        unavailable = &renderBackends[j];
            // O driver de vídeo dummy não consegue abrir um renderizador acelerado.
            if (!hardware && unavailable)
            {
                for (int attempt = 0; attempt < 2; ++attempt)
                {
                    const auto previousID = SDL_GetWindowID(mainWindow());
                    activateRenderer(openRenderMenu(), unavailable->label);
                    auto *native = mainWindow();
                    require(SDL_GetWindowID(native) != previousID && !window.isMenuOpen(),
                            "Retry must recreate the renderer window");
                    const auto *selected = SDL_GetRendererName(SDL_GetRenderer(native));
                    require(selected && std::string_view(selected) == "software", "Expected Software fallback");
                    window.render();
                }
            }
        }
        catch (...)
        {
            std::filesystem::current_path(previous);
            throw;
        }
        std::filesystem::current_path(previous);
    }

    void testDisplayFilterMenu(const char *item, std::function<void(bool)> EmulationCallbacks::*callback)
    {
        using R2MEGA::Window::Window;
        bool selected = false, presented = false;
        Window::EmulationCallbacks emulation;
        emulation.*callback = [&](bool enabled)
        { selected = enabled; };
        Window window({}, [&]() -> const std::uint32_t *
                      { presented = selected; return nullptr; }, {}, {}, {}, std::move(emulation));
        window.open();
        window.processEvents();
        window.render();
        require(!presented, "The display filter must start disabled");
        activateMenu(window, item, "Display");
        require(presented, "Enabling the filter must affect the current presentation");
        activateMenu(window, item, "Display");
        require(!presented, "Disabling the filter must restore the original picture immediately");
    }

    void testRenderLayerMenu()
    {
        using R2MEGA::Common::RenderLayers;
        using R2MEGA::Window::Window;
        RenderLayers layers;
        unsigned changes = 0;
        Window::EmulationCallbacks emulation;
        emulation.setRenderLayers = [&](const RenderLayers &selected)
        {
            layers = selected;
            ++changes;
        };
        Window window({}, {}, {}, {}, {}, emulation);
        window.open();

        activateMenu(window, "Render Layer 3", "Display");
        require(changes == 1 && layers.sprites && layers.planeA && layers.planeB && !layers.window,
                "Layer 3 must start enabled and control only the Window Plane");
        activateMenu(window, "Render Sprites", "Display");
        activateMenu(window, "Render Layer 1", "Display");
        activateMenu(window, "Render Layer 2", "Display");
        require(changes == 4 && !layers.sprites && !layers.planeA && !layers.planeB && !layers.window,
                "The display menu must send each layer toggle to the emulator");
    }

    void testAudioMenu()
    {
        R2MEGA::Common::AudioSettings settings;
        R2MEGA::Window::Window::EmulationCallbacks emulation;
        emulation.audioSettings = [&]()
        { return settings; };
        emulation.setAudioSettings = [&](const auto &next)
        { settings = next; };
        R2MEGA::Window::Window window({}, {}, {}, {}, {}, std::move(emulation));
        window.open();
        window.processEvents();

        auto *menu = openMenu(window, "Audio");
        require(settings.adaptiveSync, "Adaptive audio sync should default to on");
        ImGui::ActivateItemByID(menu->GetID("Adaptive Audio Sync"));
        window.render();
        require(!settings.adaptiveSync && !settings.master.muted && menu->Active, "Audio sync toggle failed");
        const auto toggleMute = [&](ImGuiWindow *popup, const char *control)
        {
            ImGui::ActivateItemByID(ImHashStr("Mute", 0, ImHashStr(control, 0, popup->ID)));
            window.render();
        };
        toggleMute(menu, "Master");
        require(settings.master.muted && menu->Active, "Master mute must apply and leave Audio open");

        ImGui::ActivateItemByID(ImHashStr("YM2612", 0, menu->ID));
        window.render();
        auto *subMenu = ImGui::FindWindowByName("###Menu_02");
        require(subMenu && subMenu->Active, "YM2612 submenu must open");
        toggleMute(subMenu, "DAC");
        require(settings.dac.muted && !settings.fm[5].muted && subMenu->Active,
                "DAC mute must be independent of FM 6 and leave the submenu open");
    }

    void testAbout()
    {
        R2MEGA::Window::Window window;
        window.open();
        require(window.processEvents(), "Window should be running");
        activateMenu(window, "About R2MEGA", "About");
        auto *popup = ImGui::FindWindowByName("About R2MEGA");
        require(popup && popup->Active, "About menu must show the dialog");
        ImGui::ActivateItemByID(ImHashStr("Close", 0, popup->ID));
        window.render();
        window.render();
        require(!popup->Active, "Close must dismiss the About dialog");
        activateMenu(window, "About R2MEGA", "About");
        require(popup->Active, "About dialog must reopen");
    }

    void testSaveStates()
    {
        using R2MEGA::Core::Board;
        using R2MEGA::Core::Cartridge;
        using R2MEGA::Systems::SaveStateStore;
        using R2MEGA::Window::Window;
        const auto fixtures = std::filesystem::current_path() / "window-test-fixtures";
        std::filesystem::create_directories(fixtures);
        const auto romPath = fixtures / "save-test.bin";
        {
            std::ofstream rom(romPath, std::ios::binary);
            rom.write("\0\0\0\0\0\0\0\0", 8);
            require(bool(rom), "Could not write save state test ROM");
        }

        std::unique_ptr<Board> board;
        Window::EmulationCallbacks emulation;
        unsigned savedSlot = 0, loadedSlot = 0;
        emulation.hasRom = [&]
        { return static_cast<bool>(board); };
        emulation.unload = [&]
        { board.reset(); };
        emulation.saveState = [&](unsigned slot)
        {
            SaveStateStore(fixtures / "saves").save(*board, slot);
            savedSlot = slot;
        };
        emulation.loadState = [&](unsigned slot)
        {
            board = SaveStateStore(fixtures / "saves").load(*board, slot);
            loadedSlot = slot;
        };
        const auto insert = [&]
        {
            board = std::make_unique<Board>();
            board->insertCartridge(Cartridge::load(romPath));
        };
        Window window({}, {}, {}, {}, {}, std::move(emulation));
        window.open();
        window.processEvents();

        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window");
        const auto windowId = SDL_GetWindowID(windows[0]);
        SDL_free(windows);
        const auto fileMenu = [&]
        {
            window.render();
            auto *menu = ImGui::FindWindowByName("###Menu_00");
            return menu && menu->Active ? menu : openMenu(window, "File");
        };
        const auto activate = [&](const char *name)
        {
            auto *menu = fileMenu();
            ImGui::ActivateItemByID(ImHashStr(name, 0, menu->ID));
            window.render();
        };
        const auto press = [&](SDL_Keycode keycode, bool repeat = false)
        {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.windowID = windowId;
            event.key.key = keycode;
            event.key.repeat = repeat;
            require(SDL_PushEvent(&event) && window.processEvents(), "Could not process state shortcut");
        };
        const auto checkDisabled = [&]
        {
            activate("Save State");
            activate("Load State");
            activate("Save State Slot");
            const auto *submenu = ImGui::FindWindowByName("###Menu_01");
            require(!submenu || !submenu->Active, "Slot menu must be disabled without a ROM");
            press(SDLK_F5);
            press(SDLK_F6);
            require(savedSlot == 0 && loadedSlot == 0, "State actions must be disabled without a ROM");
        };
        const auto selectSlot = [&](unsigned slot)
        {
            auto *menu = fileMenu();
            ImGui::ActivateItemByID(ImHashStr("Save State Slot", 0, menu->ID));
            window.render();
            auto *submenu = ImGui::FindWindowByName("###Menu_01");
            require(submenu && submenu->Active, "Slot menu must open for a loaded ROM");
            const auto label = "Slot " + std::to_string(slot);
            ImGui::ActivateItemByID(ImHashStr(label.c_str(), 0, submenu->ID));
            window.render();
        };

        checkDisabled();
        insert();
        board->writeByte(0xe00010, 0x11);
        press(SDLK_F5);
        require(savedSlot == 1, "F5 must save to slot 1 by default");
        for (unsigned slot = 2; slot <= 3; ++slot)
        {
            selectSlot(slot);
            board->writeByte(0xe00010, static_cast<std::uint8_t>(slot * 0x11));
            activate("Save State");
            require(savedSlot == slot, "The File menu must save to the selected slot");
        }
        board->writeByte(0xe00010, 0x44);
        press(SDLK_F5, true);
        press(SDLK_F6);
        require(loadedSlot == 3 && board->readByte(0xe00010) == 0x33,
                "F6 must load the selected slot and repeated F5 must leave it intact");
        board->writeByte(0xe00010, 0x55);
        press(SDLK_F5);
        board->writeByte(0xe00010, 0x66);
        activate("Load State");
        require(board->readByte(0xe00010) == 0x55, "Saving again must replace the selected slot");

        activate("Unload");
        require(!board, "Unload must remove the current ROM");
        savedSlot = loadedSlot = 0;
        checkDisabled();
        insert();
        for (unsigned slot = 1; slot <= 2; ++slot)
        {
            selectSlot(slot);
            activate("Load State");
            require(loadedSlot == slot && board->readByte(0xe00010) == slot * 0x11,
                    "Each slot must persist independently after reloading the ROM");
        }
    }

    void testRomSelection()
    {
        const auto previous = std::filesystem::current_path();
        const auto fixtures = previous / "window-test-fixtures";
        const auto games = fixtures / std::filesystem::u8path(u8"sele\u00e7\u00e3o");
        const auto recentGames = fixtures / "recent=games";
        const auto game = (games / "game.bin").make_preferred();
        const auto config = fixtures / "resources/config.ini";
        const auto oldGame = [&](int number)
        { return (recentGames / ("old" + std::to_string(number) + ".zip")).make_preferred(); };
        const auto readConfig = [&]
        {
            std::ifstream input(config, std::ios::binary);
            require(static_cast<bool>(input), "Could not read the ROM preferences");
            return std::string(std::istreambuf_iterator<char>(input), {});
        };
        std::filesystem::create_directories(games);
        std::filesystem::create_directories(recentGames);
        std::filesystem::create_directories(config.parent_path());
        std::ofstream(game, std::ios::binary).put('R');
        std::ofstream(oldGame(1), std::ios::binary).put('R');
        {
            std::ofstream output(config, std::ios::binary);
            output << "keep_setting=yes\r\nlast_rom_path=" << games.u8string() << "\r\n";
            for (int i = 1; i <= 10; ++i)
                output << 'f' << i << '=' << oldGame(i).u8string() << "\r\n";
        }
        const auto originalConfig = readConfig();
        std::filesystem::current_path(fixtures);
        try
        {
            int attempts = 0, resets = 0, unloads = 0, videoReads = 0;
            bool loaded = false;
            std::array<std::uint32_t, 320 * 224> pixels{};
            using namespace std::chrono;
            using Counter = R2MEGA::Systems::FrameCounter;
            const auto start = Counter::Clock::time_point{};
            Counter counter(start);
            R2MEGA::Window::Window::EmulationCallbacks emulation;
            emulation.fps = [&counter]()
            { return counter.fps(); };
            emulation.hasRom = [&loaded]()
            { return loaded; };
            emulation.reset = [&]()
            {
                ++resets;
                counter.reset(start);
            };
            emulation.unload = [&]()
            {
                ++unloads;
                loaded = false;
                counter.reset(start);
            };
            R2MEGA::Window::Window window([&](const std::filesystem::path &path)
                                          {
                ++attempts;
                require(path == game || path == oldGame(1), "ROM is unavailable");
                if (attempts == 1) throw std::runtime_error("Test load failure");
                loaded = true;
                counter.reset(start);
                return path.filename().u8string(); },
                                          [&]()
                                          { return loaded ? pixels.data() : nullptr; },
                                          {}, [&]()
                                          {
                ++videoReads;
                return R2MEGA::Window::Window::VideoStatus{}; }, {}, std::move(emulation));
            window.open();
            window.processEvents();
            int count = 0;
            SDL_Window **windows = SDL_GetWindows(&count);
            require(windows && count == 1, "Expected one SDL window");
            auto *native = windows[0];
            SDL_free(windows);
            const auto title = [native]()
            { return std::string(SDL_GetWindowTitle(native)); };
            const auto idleTitle = title();
            require(idleTitle.find(" | FPS: 0.00") != std::string::npos, "Idle title must report zero FPS");
            const auto id = SDL_GetWindowID(native);
            const auto pressReset = [&](SDL_WindowID target, bool repeat = false, SDL_Keymod mod = SDL_KMOD_NONE)
            {
                SDL_Event key{};
                key.type = SDL_EVENT_KEY_DOWN;
                key.key.windowID = target;
                key.key.key = SDLK_F12;
                key.key.scancode = SDL_SCANCODE_F12;
                key.key.repeat = repeat;
                key.key.mod = mod;
                require(SDL_PushEvent(&key) && window.processEvents(), "Could not process F12");
            };
            activateMenu(window, "Open...");
            auto selectRom = [&]
            {
                ImGuiWindow *files = nullptr;
                for (auto *candidate : ImGui::GetCurrentContext()->Windows)
                    if (std::string(candidate->Name).find("Open ROM/Files_") == 0 && candidate->Active)
                        files = candidate;
                require(files != nullptr, "File list is missing");
                const int index = 0;
                const auto entry = ImHashData(&index, sizeof(index), files->ID);
                ImGui::ActivateItemByID(ImHashStr("##entry", 0, entry));
                window.render();
            };
            selectRom();
            require(attempts == 1 && ImGui::FindWindowByName("Open ROM")->Active,
                    "Failed loading must leave the browser open");
            require(title().find("game.bin") == std::string::npos, "Failed loading must leave the title intact");
            require(readConfig() == originalConfig, "Failed loading must leave the ROM preferences intact");
            selectRom();
            require(attempts == 2, "Selecting a ROM must invoke the loading callback");
            window.render();
            require(!ImGui::FindWindowByName("Open ROM")->Active, "Successful loading must close the browser");
            require(title().find(" | FPS: 0.00 | game.bin") != std::string::npos,
                    "Loaded ROM name must appear after the reset FPS counter");
            const auto updatedConfig = readConfig();
            require(updatedConfig.find("f1=" + game.u8string() + '\n') != std::string::npos &&
                        updatedConfig.find("f10=" + oldGame(9).u8string() + '\n') != std::string::npos &&
                        updatedConfig.find(oldGame(10).u8string()) == std::string::npos &&
                        updatedConfig.find("keep_setting=yes\r\n") != std::string::npos,
                    "Config must preserve other settings and retain the ten most recent ROMs");

            for (unsigned frame = 1; frame <= 30; ++frame)
                counter.record(start + nanoseconds(frame * 500000000ull / 30));
            window.render();
            require(title().find(" | FPS: 60.00 | game.bin") != std::string::npos,
                    "Native title must show the measured FPS before the ROM name");
            for (unsigned frame = 1; frame <= 120; ++frame)
                counter.record(start + milliseconds(500) + nanoseconds(frame * 500000000ull / 120));
            window.render();
            require(title().find(" | FPS: 240.00 | game.bin") != std::string::npos,
                    "FPS must count all emulated frames, including frames between presentations");
            counter.excludePause(seconds(5));
            window.render();
            require(title().find(" | FPS: 240.00 | game.bin") != std::string::npos,
                    "The title must preserve the last FPS while paused");
            counter.record(start + seconds(6) + milliseconds(5));
            window.render();
            require(title().find(" | FPS: 200.00 | game.bin") != std::string::npos,
                    "The next sample must exclude time spent paused");

            const auto selectRecent = [&](const char *name, int index)
            {
                auto *menu = openMenu(window, "File");
                ImGui::ActivateItemByID(ImHashStr("Recent Files", 0, menu->ID));
                window.render();
                auto *recent = ImGui::FindWindowByName("###Menu_01");
                require(recent && recent->Active, "Recent Files submenu did not open");
                ImGui::ActivateItemByID(ImHashStr(name, 0, ImHashData(&index, sizeof(index), recent->ID)));
                window.render();
                window.render();
            };
            selectRecent("old1.zip", 1);
            require(attempts == 3 && title().find(" | old1.zip") != std::string::npos &&
                        !ImGui::FindWindowByName("Open ROM")->Active,
                    "Recent Files must reopen a ROM directly and close the browser");
            const auto reorderedConfig = readConfig();
            require(reorderedConfig.find("f1=" + oldGame(1).u8string() + "\nf2=" + game.u8string() +
                                         "\nf3=" + oldGame(2).u8string() + '\n') != std::string::npos &&
                        reorderedConfig.find("last_rom_path=" + oldGame(1).parent_path().u8string() + '\n') != std::string::npos,
                    "Reopening a ROM must move it to the top without duplicates and update the last directory");

            selectRecent("old2.zip", 2);
            require(attempts == 4 && ImGui::FindWindowByName("Open ROM")->Active &&
                        readConfig() == reorderedConfig,
                    "Unavailable recent ROMs must leave the browser open and keep the history intact");
            pressReset(id);
            require(resets == 0, "F12 must be ignored while the ROM browser is open");
            selectRom();
            require(attempts == 5 && title().find(" | old1.zip") != std::string::npos,
                    "The browser must return to the last successful directory");

            activateMenu(window, "Reset");
            require(resets == 1 && loaded && attempts == 5, "File > Reset must restart the loaded ROM");
            pressReset(id + 1000);
            pressReset(id, true);
            pressReset(id, false, SDL_KMOD_CTRL);
            pressReset(id);
            require(resets == 2 && readConfig() == reorderedConfig,
                    "Only plain F12 in this window must reset without changing the ROM history");

            activateMenu(window, "Unload");
            require(unloads == 1 && !loaded && title() == idleTitle, "Unload must restore the idle window");
            const auto previousVideoReads = videoReads;
            pressReset(id);
            auto *fileMenu = openMenu(window, "File");
            ImGui::ActivateItemByID(ImHashStr("Reset", 0, fileMenu->ID));
            window.render();
            ImGui::ActivateItemByID(ImHashStr("Unload", 0, fileMenu->ID));
            window.render();
            require(resets == 2 && unloads == 1 && videoReads == previousVideoReads &&
                        readConfig() == reorderedConfig,
                    "Idle window must disable Reset and Unload, stop drawing video, and keep the ROM history");
            ImGui::ClosePopupsOverWindow(nullptr, false);
            window.render();
            selectRecent("old1.zip", 0);
            require(loaded && attempts == 6, "Recent Files must remain available after unloading a ROM");
        }
        catch (...)
        {
            std::filesystem::current_path(previous);
            throw;
        }
        std::filesystem::current_path(previous);
    }

    void testOpenAndExit()
    {
        R2MEGA::Window::Window window;
        window.open();
        require(window.processEvents(), "Window should be running");
        activateMenu(window, "Open...");
        auto *popup = ImGui::FindWindowByName("Open ROM");
        require(popup && popup->Active, "Open menu must show the ROM browser");
        ImGui::ClosePopupsOverWindow(nullptr, false);
        window.render();
        activateMenu(window, "Exit");
        require(!window.processEvents(), "Exit must stop the window");
    }

    void testVideoOutput()
    {
        std::array<std::uint32_t, 320 * 224> pixels{};
        pixels.fill(0xff123456);
        int reads = 0;
        using Window = R2MEGA::Window::Window;
        Window::EmulationCallbacks emulation;
        emulation.isPaused = []()
        { return true; };
        R2MEGA::Window::Window window({}, [&]()
                                      {
                                          ++reads;
                                          return pixels.data(); }, {}, []()
                                      { return Window::VideoStatus{}; }, {}, std::move(emulation));
        window.open();
        window.processEvents();
        window.render();
        require(reads == 1, "Main window must request the VDP framebuffer");
        auto *video = ImGui::FindWindowByName("Saída da VDP");
        require(!video || !video->Active, "VDP must not open a secondary window");
        const auto debugDrawn = []()
        { return ImGui::GetBackgroundDrawList()->VtxBuffer.Size > 0; };
        require(!debugDrawn(), "Debug overlay must be hidden by default");

        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window for the debug shortcut");
        const auto id = SDL_GetWindowID(windows[0]);
        SDL_free(windows);
        SDL_Event key{};
        key.type = SDL_EVENT_KEY_DOWN;
        key.key.key = SDLK_F1;
        const auto press = [&](SDL_WindowID windowId, bool repeat = false)
        {
            key.key.windowID = windowId;
            key.key.repeat = repeat;
            require(SDL_PushEvent(&key) && window.processEvents(), "Could not process F1");
            window.render();
        };
        press(id);
        require(debugDrawn(), "F1 must show the debug overlay even while paused");
        press(id, true);
        require(debugDrawn(), "Key repeat must not toggle the debug overlay");
        press(id + 1000);
        require(debugDrawn(), "F1 from another window must not toggle the overlay");
        press(id);
        require(!debugDrawn(), "A second F1 press must hide the debug overlay");
    }

    void testIntegerScaling()
    {
        std::array<std::uint32_t, 320 * 224> pixels{};
        pixels.fill(0xff123456);
        using Window = R2MEGA::Window::Window;
        Window window({}, [&]()
                      { return pixels.data(); });
        window.open();
        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window to verify scaling");
        auto *native = windows[0];
        SDL_free(windows);
        window.render();
        require(SDL_SetWindowSize(native, 800, 600), "Could not resize the test window");
        window.processEvents();
        const auto videoAt = [&](int x)
        {
            const SDL_Rect rect{x, 300, 1, 1};
            const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixel(
                SDL_RenderReadPixels(SDL_GetRenderer(native), &rect), SDL_DestroySurface);
            Uint8 red, green, blue, alpha;
            require(pixel && SDL_ReadSurfacePixel(pixel.get(), 0, 0, &red, &green, &blue, &alpha),
                    "Could not read the software renderer's output");
            return red == 0x12 && green == 0x34 && blue == 0x56;
        };
        window.render();
        require(videoAt(143) && videoAt(656), "Fractional scaling must be the default");
        activateMenu(window, "Integer Scaling", "Display");
        window.render();
        require(!videoAt(143) && videoAt(144) && videoAt(655) && !videoAt(656),
                "Integer scaling must center the 256-pixel image at exactly 2x");
        activateMenu(window, "Integer Scaling", "Display");
        window.render();
        require(videoAt(143) && videoAt(656), "Disabling integer scaling must fit more of the window");
    }

    void testWindowSizes()
    {
        using Window = R2MEGA::Window::Window;
        std::array<std::uint32_t, 320 * 224> pixels{};
        Window::VideoStatus status;
        Window window({}, [&]()
                      { return pixels.data(); }, {}, [&]()
                      { return status; });
        window.open();
        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window to verify window sizes");
        auto *native = windows[0];
        SDL_free(windows);
        require(!(SDL_GetWindowFlags(native) & SDL_WINDOW_RESIZABLE),
                "Window borders must not allow resizing");
        const auto display = SDL_GetDisplayForWindow(native);
        window.render();
        const int menuHeight = static_cast<int>(std::ceil(ImGui::GetFrameHeight() * ImGui::GetIO().DisplayFramebufferScale.y));
        const auto checkSizeAndCenter = [&](int expectedWidth, int expectedHeight)
        {
            window.processEvents();
            int width = 0, height = 0, x = 0, y = 0;
            require(SDL_GetWindowSize(native, &width, &height) &&
                        width == expectedWidth && height == expectedHeight,
                    "Unexpected window size for the selected scale");
            SDL_Rect bounds{};
            require(SDL_GetDisplayUsableBounds(display, &bounds), "Could not read display bounds");
            if (width > bounds.w || height > bounds.h)
                require(SDL_GetDisplayBounds(display, &bounds), "Could not read full display bounds");
            require(SDL_GetWindowPosition(native, &x, &y) &&
                        x == bounds.x + (bounds.w - width) / 2 && y == bounds.y + (bounds.h - height) / 2,
                    "The window must be centered after resizing");
        };

        activateMenu(window, "2X", "Display");
        checkSizeAndCenter(512, 448 + menuHeight);
        for (int scale = 1; scale <= 5; ++scale)
        {
            SDL_Event key{};
            key.type = SDL_EVENT_KEY_DOWN;
            key.key.windowID = SDL_GetWindowID(native);
            key.key.key = static_cast<SDL_Keycode>(SDLK_1 + scale - 1);
            key.key.mod = SDL_KMOD_CTRL;
            require(SDL_PushEvent(&key) && window.processEvents(), "Could not process the window scale shortcut");
            window.render();
            checkSizeAndCenter(256 * scale, 224 * scale + menuHeight);
        }

        status.width = 320;
        window.render();
        checkSizeAndCenter(1600, 1120 + menuHeight);
        require(SDL_SetWindowPosition(native, 50, 50) && SDL_SetWindowSize(native, 700, 600),
                "Could not resize the window programmatically");
        window.render();
        checkSizeAndCenter(700, 600);
    }

    void testFullscreen()
    {
        std::array<std::uint32_t, 320 * 224> frame;
        frame.fill(0xff00ff00);
        R2MEGA::Window::Window window({}, [&]
                                      { return frame.data(); });
        window.open();
        window.render();
        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Could not find fullscreen test window");
        auto *native = windows[0];
        SDL_free(windows);
        auto *renderer = SDL_GetRenderer(native);

        const auto press = [&](SDL_Keycode key, SDL_Keymod mod = SDL_KMOD_NONE)
        {
            SDL_Event event{};
            event.type = SDL_EVENT_KEY_DOWN;
            event.key.windowID = SDL_GetWindowID(native);
            event.key.key = key;
            event.key.mod = mod;
            require(SDL_PushEvent(&event) && window.processEvents(), "Could not process fullscreen shortcut");
            window.render();
        };
        const auto checkMode = [&](bool fullscreen)
        {
            require(bool(SDL_GetWindowFlags(native) & SDL_WINDOW_FULLSCREEN) == fullscreen,
                    "Unexpected fullscreen state");
            require(SDL_GetWindowFullscreenMode(native) == nullptr, "Desktop resolution must use borderless mode");
            require(ImGui::FindWindowByName("##MainMenuBar")->Active != fullscreen,
                    "Menu bar must only be active in windowed mode");
        };
        const auto greenAt = [&](int x, int y)
        {
            const SDL_Rect rect{x, y, 1, 1};
            const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixel(
                SDL_RenderReadPixels(renderer, &rect), SDL_DestroySurface);
            Uint8 red = 0, green = 0, blue = 0, alpha = 0;
            require(pixel && SDL_ReadSurfacePixel(pixel.get(), 0, 0, &red, &green, &blue, &alpha),
                    "Could not read fullscreen video pixel");
            return green;
        };

        int windowWidth = 0, windowHeight = 0;
        require(SDL_GetWindowSize(native, &windowWidth, &windowHeight), "Could not read windowed size");
        press(SDLK_F, SDL_KMOD_CTRL);
        checkMode(true);
        int width = 0, height = 0;
        require(SDL_GetRenderOutputSize(renderer, &width, &height), "Could not read fullscreen output size");
        require(greenAt(0, 0) == 0 && greenAt(width / 2, height / 2) == 255,
                "Proportional fullscreen must center the image inside black bars");
        press(SDLK_RETURN, SDL_KMOD_ALT);
        checkMode(false);
        require(SDL_GetWindowSize(native, &width, &height) && width == windowWidth && height == windowHeight,
                "Leaving fullscreen must restore windowed size");

        auto *menu = openMenu(window, "Display");
        ImGui::ActivateItemByID(ImHashStr("Fullscreen Resolution", 0, menu->ID));
        window.render();
        auto *resolution = ImGui::FindWindowByName("###Menu_02");
        require(resolution && resolution->Active, "Fullscreen resolution submenu did not open");
        ImGui::ActivateItemByID(ImHashStr("Desktop Resolution", 0, resolution->ID));
        window.render();

        activateMenu(window, "Fullscreen Stretched", "Display");
        window.render();
        checkMode(true);
        require(SDL_GetRenderOutputSize(renderer, &width, &height), "Could not read stretched output size");
        require(greenAt(0, 0) == 255 && greenAt(width - 1, height - 1) == 255,
                "Stretched fullscreen must fill the output");
        press(SDLK_ESCAPE);
        checkMode(false);

        activateMenu(window, "Fullscreen", "Display");
        window.render();
        checkMode(true);
        press(SDLK_F, SDL_KMOD_CTRL);
        checkMode(false);
        press(SDLK_RETURN, SDL_KMOD_ALT);
        checkMode(true);
    }

    void testDisplayFilters()
    {
        require(R2MEGA::Window::DisplaySettings{}.scaleMode == SDL_SCALEMODE_PIXELART,
                "PixelArt must be selected by default");

        constexpr std::uint32_t leftColor = 0xff786450, rightColor = 0xfff0c8a0, padding = 0xffff00ff;
        std::array<std::uint32_t, 320 * 224> pixels{};
        for (unsigned y = 0; y < 224; ++y)
            for (unsigned x = 0; x < 320; ++x)
                pixels[y * 320 + x] = x < 128 ? leftColor : x < 256 ? rightColor
                                                                    : padding;

        using Window = R2MEGA::Window::Window;
        Window::VideoStatus status;
        Window window({}, [&]()
                      { return pixels.data(); }, {}, [&]()
                      { return status; });
        window.open();
        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window to verify display filters");
        auto *native = windows[0];
        SDL_free(windows);
        auto *renderer = SDL_GetRenderer(native);
        window.render();
        activateMenu(window, "2X", "Display");
        window.render();
        const int menuHeight = static_cast<int>(std::ceil(ImGui::GetFrameHeight() * ImGui::GetIO().DisplayFramebufferScale.y));
        const auto checkWindowSize = [&](int expectedWidth)
        {
            int width = 0, height = 0;
            require(SDL_GetWindowSize(native, &width, &height) &&
                        width == expectedWidth && height == menuHeight + 448,
                    "Video mode must fit the window to the 2x frame and the menu bar");
        };
        checkWindowSize(512);

        const auto videoAt = [&](int x, int y)
        {
            const SDL_Rect rect{x, menuHeight + y, 1, 1};
            const std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> pixel(
                SDL_RenderReadPixels(renderer, &rect), SDL_DestroySurface);
            Uint8 red, green, blue, alpha;
            require(pixel && SDL_ReadSurfacePixel(pixel.get(), 0, 0, &red, &green, &blue, &alpha),
                    "Could not read the filtered output");
            return 0xff000000u | (std::uint32_t{red} << 16) | (std::uint32_t{green} << 8) | blue;
        };

        require(videoAt(0, 0) == leftColor && videoAt(511, 447) == rightColor &&
                    videoAt(255, 64) == leftColor && videoAt(256, 64) == rightColor,
                "H32 video must fill the area below the menu with clear pixel edges");
        window.render([&]
                      { pixels.front() = padding; });
        require(pixels.front() == padding && videoAt(0, 0) == leftColor,
                "The next emulated frame may write pixels after the current frame has been uploaded");
        pixels.front() = leftColor;
        activateMenu(window, "Bilinear Filter", "Display");
        window.render();
        const auto blended = videoAt(255, 64);
        require(blended > leftColor && blended < rightColor && videoAt(511, 64) == rightColor,
                "Bilinear filtering must blend pixels only within the visible frame");
        activateMenu(window, "PixelArt", "Display");
        window.render();
        require(videoAt(255, 64) == leftColor, "PixelArt must replace bilinear filtering");
        activateMenu(window, "Bilinear Filter", "Display");
        window.render();
        require(videoAt(255, 64) == blended, "Bilinear filtering must replace PixelArt");
        status.width = 320;
        window.render();
        checkWindowSize(640);
        require(videoAt(0, 0) == leftColor && videoAt(639, 447) == padding,
                "H40 video must fill the area below the menu with the filter active");
        status.width = 256;
        activateMenu(window, "Bilinear Filter", "Display");
        window.render();
        checkWindowSize(512);
        require(videoAt(255, 64) == leftColor && videoAt(511, 64) == rightColor,
                "Disabling bilinear filtering must restore nearest filtering");

        require(videoAt(240, 360) == leftColor && videoAt(240, 362) == leftColor,
                "Scanlines must start disabled");
        activateMenu(window, "Scanlines", "Display");
        window.render();
        require(videoAt(240, 360) == leftColor && videoAt(240, 362) == 0xff725f4c,
                "The default scanline level must darken only odd source rows by 5 percent");

        auto *menu = openMenu(window, "Display");
        ImGui::ActivateItemByID(ImHashStr("Scanline Levels", 0, menu->ID));
        window.render();
        auto *levels = ImGui::FindWindowByName("###Menu_02");
        require(levels && levels->Active, "Scanline Levels did not open");
        ImGui::ActivateItemByID(ImHashStr("25%", 0, levels->ID));
        window.render();
        window.render();
        require(videoAt(240, 360) == leftColor && videoAt(240, 362) == 0xff5a4b3c &&
                    pixels[181 * 320] == leftColor,
                "Selecting 25 percent must darken the output and preserve the source frame");
        activateMenu(window, "Scanlines", "Display");
        window.render();
        require(videoAt(240, 362) == leftColor, "Disabling scanlines must restore the original output");
    }

    void testInputMenu()
    {
        using R2MEGA::Systems::ControllerMode;
        ControllerMode modes[] = {ControllerMode::Keyboard3, ControllerMode::Keyboard3};
        R2MEGA::Window::Window::InputCallbacks input;
        input.controllerMode = [&](unsigned player)
        { return modes[player]; };
        input.setControllerMode = [&](unsigned player, ControllerMode mode)
        { modes[player] = mode; };
        R2MEGA::Window::Window window({}, {}, {}, {}, std::move(input));
        window.open();
        window.processEvents();
        auto *menu = openMenu(window, "Input");
        ImGui::ActivateItemByID(menu->GetID("Player Controller"));
        window.render();
        auto *controllers = ImGui::FindWindowByName("###Menu_02");
        require(controllers && controllers->Active, "Player Controller submenu must open");
        ImGui::ActivateItemByID(controllers->GetID("Player 2"));
        window.render();
        auto *player = ImGui::FindWindowByName("###Menu_03");
        require(player && player->Active, "Player 2 submenu must open");
        ImGui::ActivateItemByID(player->GetID("Keyboard 6 buttons"));
        window.render();
        require(modes[0] == ControllerMode::Keyboard3 && modes[1] == ControllerMode::Keyboard6,
                "Keyboard 6 buttons must only change the selected player");
        activateMenu(window, "Configure Keyboard...", "Input");
        auto *popup = ImGui::FindWindowByName("Configure Keyboard");
        require(popup && popup->Active, "Input menu must open the keyboard dialog");
        require(!window.acceptsInput(), "Keyboard dialog must block game input");
        ImGui::ActivateItemByID(popup->GetID("Cancel"));
        window.render();
        window.render();
        require(!popup->Active, "Cancel must close the keyboard dialog");
    }

    void testKeyboardToWindow()
    {
        R2MEGA::Systems::Input input;
        R2MEGA::Window::Window::InputCallbacks callbacks;
        callbacks.event = [&](const SDL_Event &event, bool enabled)
        { input.handleEvent(event, enabled); };
        callbacks.setKeyboardMapping = [&](const R2MEGA::Systems::KeyboardMapping &mapping)
        { input.setKeyboardMapping(mapping); };
        R2MEGA::Window::Window window({}, {}, {}, {}, std::move(callbacks));
        window.open();
        window.render();
        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window for input");
        const auto id = SDL_GetWindowID(windows[0]);
        SDL_free(windows);
        SDL_Event focus{};
        focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        focus.window.windowID = id;
        require(SDL_PushEvent(&focus), "Could not queue focus event");
        SDL_Event key{};
        key.type = SDL_EVENT_KEY_DOWN;
        key.key.windowID = id;
        key.key.key = SDLK_J;
        require(SDL_PushEvent(&key), "Could not queue player key");
        window.processEvents();
        require(input.update(window.acceptsInput())[0] == R2MEGA::Core::ControllerInput::A,
                "Window must pass the configured key to player one");
        focus.type = SDL_EVENT_WINDOW_FOCUS_LOST;
        require(SDL_PushEvent(&focus), "Could not queue focus loss");
        window.processEvents();
        require(input.update(window.acceptsInput())[0] == 0,
                "Focus loss must release the game button");
    }

    void testShortcutAndClose()
    {
        R2MEGA::Window::Window window;
        window.open();
        window.processEvents();
        window.render();
        SDL_Window *native = nullptr;
        // Os identificadores de janela não são reutilizados entre sessões SDL; busca a janela ativa.
        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window");
        native = windows[0];
        SDL_free(windows);
        SDL_Event key{};
        key.type = SDL_EVENT_KEY_DOWN;
        key.key.windowID = SDL_GetWindowID(native) + 1000;
        key.key.key = SDLK_O;
        key.key.mod = SDL_KMOD_CTRL;
        require(SDL_PushEvent(&key), "Could not queue shortcut");
        window.processEvents();
        window.render();
        auto *popup = ImGui::FindWindowByName("Open ROM");
        require(!popup || !popup->Active, "Shortcut from another window must be ignored");
        key.key.windowID = SDL_GetWindowID(native);
        require(SDL_PushEvent(&key), "Could not queue shortcut");
        window.processEvents();
        window.render();
        popup = ImGui::FindWindowByName("Open ROM");
        require(popup && popup->Active, "Ctrl+O must show the ROM browser");
        SDL_Event close{};
        close.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        close.window.windowID = SDL_GetWindowID(native);
        require(SDL_PushEvent(&close), "Could not queue close event");
        require(!window.processEvents(), "Window close must stop the application");
    }

    void testPauseShortcut()
    {
        bool running = false;
        bool paused = false;
        R2MEGA::Window::Window::EmulationCallbacks emulation;
        emulation.togglePause = [&]()
        { if (running) paused = !paused; };
        emulation.isPaused = [&]()
        { return paused; };
        R2MEGA::Window::Window window({}, {}, [&]()
                                      { return running; }, {}, {}, std::move(emulation));
        window.open();
        window.render();
        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window for pause");
        const auto id = SDL_GetWindowID(windows[0]);
        SDL_free(windows);

        SDL_Event focus{};
        focus.type = SDL_EVENT_WINDOW_FOCUS_GAINED;
        focus.window.windowID = id;
        require(SDL_PushEvent(&focus), "Could not queue focus event");
        SDL_Event key{};
        key.type = SDL_EVENT_KEY_DOWN;
        key.key.windowID = id;
        key.key.key = SDLK_PAUSE;
        require(SDL_PushEvent(&key), "Could not queue pause key");
        window.processEvents();
        require(!paused, "Pause must be ignored before a ROM starts");

        running = true;
        require(SDL_PushEvent(&key), "Could not queue pause key");
        window.processEvents();
        require(paused, "Pause/Break must pause emulation");
        require(!window.acceptsInput(), "Pause must block game input");

        auto *menu = openMenu(window, "Display");
        require(window.isMenuOpen(), "Open menu must request an emulation pause");
        ImGui::ActivateItemByID(ImHashStr("VSync", 0, menu->ID));
        window.render();
        require(!window.isMenuOpen(), "Closing the menu must release its pause request");
        require(paused && !window.acceptsInput(), "Closing the menu must preserve manual pause");
        window.render();

        key.key.repeat = true;
        require(SDL_PushEvent(&key), "Could not queue repeated pause key");
        window.processEvents();
        require(paused, "Key repeat must not resume emulation");

        key.key.repeat = false;
        key.key.windowID = id + 1000;
        require(SDL_PushEvent(&key), "Could not queue foreign pause key");
        window.processEvents();
        require(paused, "Pause from another window must be ignored");

        key.key.windowID = id;
        require(SDL_PushEvent(&key), "Could not queue resume key");
        window.processEvents();
        require(!paused, "Pause/Break must resume emulation");
        require(window.acceptsInput(), "Resuming must allow game input");
    }

    void testSpeedControls()
    {
        R2MEGA::Systems::Input input;
        R2MEGA::Window::Window::InputCallbacks callbacks;
        callbacks.event = [&](const SDL_Event &event, bool enabled)
        { input.handleEvent(event, enabled); };
        R2MEGA::Window::Window window({}, {}, {}, {}, std::move(callbacks));
        window.open();
        window.processEvents();

        int count = 0;
        SDL_Window **windows = SDL_GetWindows(&count);
        require(windows && count == 1, "Expected one SDL window for speed controls");
        const auto id = SDL_GetWindowID(windows[0]);
        auto *renderer = SDL_GetRenderer(windows[0]);
        SDL_free(windows);
        require(renderer != nullptr, "Speed controls require an SDL renderer");
        require(window.fastForwardEnabled(), "Fast-forward must be enabled by default");
        const auto checkMode = [&](const char *scenario, bool fastExpected, int vsyncExpected)
        {
            input.update(window.acceptsInput());
            const bool fast = window.fastForwardEnabled() && input.fastForwardPressed();
            int vsync = 0;
            if (fast != fastExpected || window.synchronizeVSync(fast) != (vsyncExpected == 1) ||
                !SDL_GetRenderVSync(renderer, &vsync) || vsync != vsyncExpected)
                throw std::runtime_error(std::string("Unexpected speed mode for ") + scenario);
        };
        const auto focus = [&](SDL_EventType type)
        {
            SDL_Event event{};
            event.type = type;
            event.window.windowID = id;
            require(SDL_PushEvent(&event) && window.processEvents(), "Could not process focus event");
        };
        const auto tab = [&](SDL_EventType type, SDL_Keymod mod = SDL_KMOD_NONE)
        {
            SDL_Event event{};
            event.type = type;
            event.key.windowID = id;
            event.key.key = SDLK_TAB;
            event.key.scancode = SDL_SCANCODE_TAB;
            event.key.mod = mod;
            require(SDL_PushEvent(&event) && window.processEvents(), "Could not process Tab event");
        };

        focus(SDL_EVENT_WINDOW_FOCUS_GAINED);
        checkMode("default settings", false, 1);
        tab(SDL_EVENT_KEY_DOWN, SDL_KMOD_ALT);
        checkMode("Alt+Tab", false, 1);
        tab(SDL_EVENT_KEY_UP);
        tab(SDL_EVENT_KEY_DOWN);
        checkMode("Tab held with VSync enabled", true, 0);
        window.render();
        window.processEvents();
        checkMode("Tab still held after presenting a frame", true, 0);
        tab(SDL_EVENT_KEY_UP);
        checkMode("Tab released with VSync enabled", false, 1);

        activateMenu(window, "Enable Fast-Forward", "Hacks");
        require(!window.fastForwardEnabled(), "Hacks must toggle fast-forward");
        window.render();
        tab(SDL_EVENT_KEY_DOWN);
        checkMode("Tab held with fast-forward disabled", false, 1);
        tab(SDL_EVENT_KEY_UP);

        activateMenu(window, "VSync", "Display");
        checkMode("VSync unchecked", false, 0);
        activateMenu(window, "Enable Fast-Forward", "Hacks");
        require(window.fastForwardEnabled(), "Hacks must re-enable fast-forward");
        window.render();
        tab(SDL_EVENT_KEY_DOWN);
        checkMode("Tab held with VSync unchecked", true, 0);
        tab(SDL_EVENT_KEY_UP);
        checkMode("Tab released with VSync unchecked", false, 0);

        activateMenu(window, "VSync", "Display");
        window.render();
        tab(SDL_EVENT_KEY_DOWN);
        checkMode("Tab held after checking VSync again", true, 0);
        focus(SDL_EVENT_WINDOW_FOCUS_LOST);
        checkMode("focus lost while holding Tab", false, 1);
        focus(SDL_EVENT_WINDOW_FOCUS_GAINED);
        checkMode("focus restored", false, 1);
    }
}

int main(int argc, char **argv)
{
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--render-switches")
        {
            testRendererMenu(true);
            return 0;
        }
        testOpenAndExit();
        testShortcutAndClose();
        testPauseShortcut();
        testAbout();
        testAudioMenu();
        testRewindMenu();
        testUnlimitedSpritesMenu();
        testCpuOverclockMenu();
        testConsoleRegionMenu();
        testRendererMenu();
        testDisplayFilterMenu("Smooth Dithering", &EmulationCallbacks::setDitheringFilter);
        testDisplayFilterMenu("Enable Transparency", &EmulationCallbacks::setTransparencyFilter);
        testDisplayFilterMenu("Enable Sprites Transparency", &EmulationCallbacks::setSpriteTransparencyFilter);
        testRenderLayerMenu();
        testRomSelection();
        testSaveStates();
        testVideoOutput();
        testIntegerScaling();
        testWindowSizes();
        testFullscreen();
        testDisplayFilters();
        testInputMenu();
        testKeyboardToWindow();
        testSpeedControls();
        testDisassemblerWindow();
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
#include "Window/Window.h"
#include "Core/IO/ControllerPorts.h"
#include "Systems/Input.h"
#include "Systems/VDPGPU.h"
#include "Window/DisplayMenu.h"
#include "Window/ProfileMenu.h"
#include <iostream>
#ifdef _WIN32
#include "Window/NtscShaderPipeline.h"
#endif
#include "Window/FileManager.h"
#include "Window/KeyboardConfig.h"
#include "Window/KeyboardDialog.h"
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace R2MEGA::Window
{
    namespace
    {
        constexpr char rendererConfigPath[] = "resources/renderer.ini";

        void drawSystemMenu(const Window::EmulationCallbacks &callbacks)
        {
            if (!ImGui::BeginMenu("System"))
                return;
            if (ImGui::BeginMenu("Console Region", callbacks.consoleRegion && callbacks.setConsoleRegion))
            {
                using Core::ConsoleRegion;
                const auto region = callbacks.consoleRegion();
                if (ImGui::MenuItem("USA (NTSC-U)", nullptr, region == ConsoleRegion::Usa))
                    callbacks.setConsoleRegion(ConsoleRegion::Usa);
                if (ImGui::MenuItem("Japan (NTSC-J)", nullptr, region == ConsoleRegion::Japan))
                    callbacks.setConsoleRegion(ConsoleRegion::Japan);
                ImGui::EndMenu();
            }
            ImGui::EndMenu();
        }

        std::optional<std::size_t> rendererIndex(std::string_view driver)
        {
            for (std::size_t i = 0; i < renderBackends.size(); ++i)
                if (driver == renderBackends[i].driver)
                    return i;
            return std::nullopt;
        }

        void saveRenderer(const char *driver)
        {
            const std::string preference = std::string(driver) + '\n';
            const auto temporary = std::string(rendererConfigPath) + ".tmp-" + std::to_string(SDL_GetPerformanceCounter());
            if (SDL_CreateDirectory("resources") &&
                SDL_SaveFile(temporary.c_str(), preference.data(), preference.size()) &&
                SDL_RenamePath(temporary.c_str(), rendererConfigPath))
                return;
            std::fprintf(stderr, "R2MEGA: Não foi possível gravar o renderizador: %s\n", SDL_GetError());
            SDL_RemovePath(temporary.c_str());
        }
    }

    struct Window::Impl
    {
        static constexpr char applicationTitle[] = "R2MEGA v." R2_APP_VERSION;
        static constexpr unsigned frameStride = 320, frameHeight = 224;
        SDL_Window *window = nullptr;
        SDL_Renderer *renderer = nullptr;
        SDL_Texture *videoTexture = nullptr;
        std::unique_ptr<Systems::VDPGPU> gpu;
        unsigned textureWidth = 0, textureHeight = 0;
#ifdef _WIN32
        std::unique_ptr<NtscShaderPipeline> shaderPipeline;
        bool directShader = false;
        std::string_view loadedPreset;
        std::vector<std::uint32_t> shaderPixels;
#endif
        unsigned windowVideoWidth = 0;
        unsigned pendingWindowScale = 0;
        float displayedWindowScale = 3;
        FullscreenController fullscreen;
        DisplaySettings displaySettings;
        std::optional<int> pendingRenderer;
        bool persistRenderer = false;
        std::optional<FullscreenMode> profileFullscreen;
        std::optional<ProfileStore> profiles;
        std::filesystem::path gameProfile;
        bool gameAutoLoad = false;
        std::vector<std::uint32_t> scanlinePixels;
        bool sdlReady = false, contextReady = false, platformReady = false, rendererReady = false;
        bool running = true;
        bool aboutOpen = false;
        bool debugVisible = false;
        unsigned stateSlot = 1;
        std::string romName, title;
        OpenHandler openHandler;
        VideoProvider videoProvider;
        RunningProvider runningProvider;
        VideoStatusProvider videoStatusProvider;
        InputCallbacks inputCallbacks;
        EmulationCallbacks emulationCallbacks;
        DebugCallbacks debugCallbacks;
        std::unique_ptr<DebugWindow> debugger;
        FileManager files;
        KeyboardConfig keyboardConfig;
        KeyboardDialog keyboardDialog;
        bool focused = false, minimized = false;
        bool fastForwardEnabled = true;
        bool unlimitedSpritesEnabled = true;
        bool cpuOverclockEnabled = false;
        int cpuClockPercent = 100;
        Common::RewindSettings rewindSettings;
        bool vsyncActive = false, fastSwapchain = false;
        std::uint64_t refreshPeriod = 0;
        explicit Impl(OpenHandler handler, VideoProvider video,
                      RunningProvider running, VideoStatusProvider status, InputCallbacks input,
                      EmulationCallbacks emulation, DebugCallbacks debug)
            : openHandler(std::move(handler)), videoProvider(std::move(video)),
              runningProvider(std::move(running)), videoStatusProvider(std::move(status)),
              inputCallbacks(std::move(input)), emulationCallbacks(std::move(emulation)),
              debugCallbacks(std::move(debug)),
              files([this](const std::filesystem::path &path)
                    {
                if (!openHandler) throw std::runtime_error("ROM loading is unavailable.");
                romName = openHandler(path);
                onGameOpened(); }) {}

        void onGameOpened()
        {
            gameProfile.clear();
            gameAutoLoad = false;
            if (!profiles || !emulationCallbacks.romHash || !hasRom())
                return;
            gameProfile = profiles->gamePath(emulationCallbacks.romHash());
            if (profiles->preferences().game)
                if (const auto profile = profiles->restore(gameProfile))
                    applyProfile(*profile);
            gameAutoLoad = profiles->gameAutoLoad(gameProfile);
            if ((profiles->preferences().autoLoad || gameAutoLoad) && emulationCallbacks.autoLoadLastState)
                if (const auto slot = emulationCallbacks.autoLoadLastState())
                    stateSlot = slot;
        }

        Profile captureProfile() const
        {
            Profile p;
            p.display = displaySettings;
            p.renderer = gpu ? gpuRenderer : displaySettings.activeRenderer ? static_cast<int>(*displaySettings.activeRenderer)
                                                                            : -1;
            p.scale = pendingWindowScale ? pendingWindowScale : std::clamp(std::lround(displayedWindowScale), 1L, 5L);
            p.fullscreen = fullscreen.mode();
            p.resolution = fullscreen.resolution();
            p.fastForward = fastForwardEnabled;
            p.rewind = rewindSettings;
            p.unlimitedSprites = unlimitedSpritesEnabled;
            p.overclock = cpuOverclockEnabled;
            p.clockPercent = cpuClockPercent;
            p.keys = keyboardDialog.mapping();
            const auto &mode = inputCallbacks.configuredMode ? inputCallbacks.configuredMode : inputCallbacks.controllerMode;
            if (mode)
                for (unsigned i = 0; i < p.controllers.size(); ++i)
                    p.controllers[i] = mode(i);
            if (emulationCallbacks.audioSettings)
                p.audio = emulationCallbacks.audioSettings();
            if (emulationCallbacks.consoleRegion)
                p.region = emulationCallbacks.consoleRegion();
            return p;
        }

        void applyProfile(const Profile &p)
        {
            static_cast<DisplayPreferences &>(displaySettings) = p.display;
            persistRenderer = false;
            pendingRenderer = p.renderer >= 0 ? std::optional<int>(p.renderer) : std::nullopt;
            fullscreen.selectResolution(p.resolution);
            profileFullscreen = p.fullscreen;
            requestWindowScale(p.scale);
            fastForwardEnabled = p.fastForward;
            rewindSettings = p.rewind;
            unlimitedSpritesEnabled = p.unlimitedSprites;
            cpuOverclockEnabled = p.overclock;
            cpuClockPercent = p.clockPercent;
            keyboardDialog.setMapping(p.keys);
            if (inputCallbacks.setKeyboardMapping)
                inputCallbacks.setKeyboardMapping(p.keys);
            if (inputCallbacks.setControllerMode)
                for (unsigned i = 0; i < p.controllers.size(); ++i)
                    inputCallbacks.setControllerMode(i, p.controllers[i]);
            const auto &cb = emulationCallbacks;
            if (cb.setConsoleRegion)
                cb.setConsoleRegion(p.region);
            if (cb.setAudioSettings)
                cb.setAudioSettings(p.audio);
            if (cb.setDitheringFilter)
                cb.setDitheringFilter(p.display.ditheringFilter);
            if (cb.setTransparencyFilter)
                cb.setTransparencyFilter(p.display.transparencyFilter);
            if (cb.setSpriteTransparencyFilter)
                cb.setSpriteTransparencyFilter(p.display.spriteTransparencyFilter);
            if (cb.setRenderLayers)
                cb.setRenderLayers(p.display.renderLayers);
            if (cb.setSpriteUnlimited)
                cb.setSpriteUnlimited(p.unlimitedSprites);
            if (cb.setM68KClockPercent)
                cb.setM68KClockPercent(p.overclock ? p.clockPercent : 100);
            std::cout << "Profile applied\n";
        }

        bool confirmRestart(const Profile &profile) const
        {
            if (!hasRom() || !emulationCallbacks.consoleRegion || emulationCallbacks.consoleRegion() == profile.region)
                return true;
            const SDL_MessageBoxButtonData buttons[] = {
                {SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"}, {0, 1, "Restart"}};
            const SDL_MessageBoxData dialog{SDL_MESSAGEBOX_WARNING, window, "Console Region",
                                            "Changing the region restarts the game. Unsaved progress will be lost.", 2, buttons, nullptr};
            int choice = -1;
            return SDL_ShowMessageBox(&dialog, &choice) && choice == 1;
        }

        void perform(ProfileCommand command)
        {
            if (!profiles || command.action == ProfileAction::None)
                return;
            try
            {
                const auto path = command.game ? gameProfile : profiles->emulatorPath();
                if (command.action == ProfileAction::ToggleAuto)
                {
                    auto prefs = profiles->preferences();
                    auto &flag = command.game ? prefs.game : prefs.emulator;
                    flag = !flag;
                    profiles->setPreferences(prefs);
                    return;
                }
                if (path.empty())
                    return;
                if (command.action == ProfileAction::ToggleState)
                {
                    if (command.game)
                    {
                        profiles->setGameAutoLoad(path, !gameAutoLoad);
                        gameAutoLoad = !gameAutoLoad;
                    }
                    else
                    {
                        auto prefs = profiles->preferences();
                        prefs.autoLoad = !prefs.autoLoad;
                        profiles->setPreferences(prefs);
                    }
                }
                else if (command.action == ProfileAction::Save)
                    profiles->save(path, captureProfile());
                else if (command.action == ProfileAction::Restore)
                {
                    if (const auto profile = profiles->restore(path); profile && confirmRestart(*profile))
                        applyProfile(*profile);
                }
                else if (command.action == ProfileAction::Delete)
                    profiles->erase(path);
                else if (command.action == ProfileAction::Defaults)
                {
                    const Profile defaults;
                    if (confirmRestart(defaults))
                    {
                        applyProfile(defaults);
                        pendingRenderer = -1;
                    }
                }
            }
            catch (const std::exception &error)
            {
                std::cerr << "Profiles: " << error.what() << '\n';
            }
        }

        bool hasRom() const
        {
            return emulationCallbacks.hasRom && emulationCallbacks.hasRom();
        }

        float videoScale(float scale) const
        {
            return displaySettings.integerScaling && scale >= 1 ? std::floor(scale) : scale;
        }

        bool windowed() const
        {
            return !(SDL_GetWindowFlags(window) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED));
        }

        void setFullscreen(FullscreenMode mode)
        {
            if (fullscreen.setMode(window, mode))
                updateRefreshPeriod();
        }

        void centerWindow()
        {
            if (windowed())
            {
                const auto center = SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(window));
                SDL_SetWindowPosition(window, center, center);
            }
        }

        void requestWindowScale(unsigned scale)
        {
            pendingWindowScale = scale;
            if (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED)
                SDL_RestoreWindow(window);
        }

        void fitWindowToVideo(unsigned width, float menuHeight)
        {
            if ((!pendingWindowScale && windowVideoWidth == width) || !windowed())
                return;

            int windowWidth = 0, windowHeight = 0, pixelWidth = 0, pixelHeight = 0;
            if (!SDL_GetWindowSize(window, &windowWidth, &windowHeight) ||
                !SDL_GetWindowSizeInPixels(window, &pixelWidth, &pixelHeight) ||
                pixelWidth <= 0 || pixelHeight <= 0 || (!pendingWindowScale && pixelHeight <= menuHeight))
                return;

            const float scale = pendingWindowScale ? static_cast<float>(pendingWindowScale)
                                                   : videoScale((pixelHeight - menuHeight) / frameHeight);
            const int targetWidth = std::max(1, static_cast<int>(
                                                    std::ceil(double(width) * scale * windowWidth / pixelWidth)));
            const int targetHeight = (pendingWindowScale || (displaySettings.integerScaling && scale >= 1))
                                         ? static_cast<int>(std::ceil((frameHeight * double(scale) + menuHeight) *
                                                                      windowHeight / pixelHeight))
                                         : windowHeight;
            pendingWindowScale = 0;
            windowVideoWidth = width;
            if ((targetWidth != windowWidth || targetHeight != windowHeight) &&
                !SDL_SetWindowSize(window, targetWidth, targetHeight))
                std::fprintf(stderr, "R2MEGA: Não foi possível ajustar o tamanho da janela: %s\n", SDL_GetError());
        }

#ifdef _WIN32
        const char *shaderPreset(unsigned width) const
        {
            switch (displaySettings.shader)
            {
            case DisplayShader::Gauss:
                return width == 256 ? "ntsc/ntsc-256px-gauss-scanline.cgp" : "ntsc/ntsc-320px-gauss-scanline.cgp";
            case DisplayShader::HQ2:
                return "hqx/hq2x-visual.cgp";
            case DisplayShader::CRT:
                return "crt/crt-hyllian-3d-nes.cgp";
            case DisplayShader::CRT3D:
                return "crt/crt-lottes.cgp";
            case DisplayShader::ScaleFX:
                return "scalefx/scalefx-visual.cgp";
            default:
                return nullptr;
            }
        }

        bool drawShader(const char *preset, const std::uint32_t *pixels, unsigned pitch, unsigned width,
                        const SDL_FRect &destination, std::string &error, SDL_Texture **direct = nullptr)
        {
            if (loadedPreset != preset || directShader != (direct != nullptr))
            {
                const auto *base = SDL_GetBasePath();
                auto path = std::filesystem::u8path(base ? base : ".") / "shaders" / preset;
                std::error_code ec;
                if (!std::filesystem::exists(path, ec))
                    path = std::filesystem::path("shaders") / preset;
                auto candidate = std::make_unique<NtscShaderPipeline>();
                if (!candidate->initialize(path, error, direct ? renderer : nullptr))
                    return false;
                shaderPipeline = std::move(candidate);
                directShader = direct != nullptr;
                loadedPreset = preset;
            }
            const ShaderPassSize output{std::max(1, static_cast<int>(std::lround(destination.w))),
                                        std::max(1, static_cast<int>(std::lround(destination.h)))};
            if (direct)
            {
                auto *result = shaderPipeline->renderDirect(*direct, output, error);
                if (!result)
                    return false;
                *direct = result;
                return true;
            }
            // H32 usa 256 pixels visíveis, mas a VDP mantém 320 pixels por linha.
            if (!shaderPipeline->render(pixels, pitch / sizeof(*pixels), {static_cast<int>(width), frameHeight},
                                        output, shaderPixels, error))
                return false;
            for (auto &pixel : shaderPixels)
                pixel |= 0xff000000u;
            if (!uploadTexture(shaderPixels.data(), output.width, output.height, output.width * sizeof(*pixels), SDL_SCALEMODE_NEAREST))
            {
                error = SDL_GetError();
                return false;
            }
            return true;
        }
#endif

        bool uploadTexture(const std::uint32_t *pixels, unsigned width, unsigned height, unsigned pitch, SDL_ScaleMode mode)
        {
            if (textureWidth != width || textureHeight != height)
            {
                auto *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                                  SDL_TEXTUREACCESS_STREAMING, width, height);
                if (!texture)
                    return false;
                if (videoTexture)
                    SDL_DestroyTexture(videoTexture);
                videoTexture = texture;
                textureWidth = width;
                textureHeight = height;
            }
            return SDL_SetTextureScaleMode(videoTexture, mode) && SDL_UpdateTexture(videoTexture, nullptr, pixels, pitch);
        }

        void uploadVideo(const std::uint32_t *pixels, unsigned width, [[maybe_unused]] const SDL_FRect &destination)
        {
            unsigned pitch = frameStride * sizeof(*pixels);
            if (displaySettings.scanlinesEnabled)
            {
                scanlinePixels.resize(width * frameHeight);
                const unsigned brightness = 100 - displaySettings.scanlineLevel;
                for (unsigned y = 0; y < frameHeight; ++y)
                {
                    const auto *row = pixels + y * frameStride;
                    auto *destination = scanlinePixels.data() + y * width;
                    if (y % 2 == 0)
                    {
                        std::copy_n(row, width, destination);
                        continue;
                    }
                    for (unsigned x = 0; x < width; ++x)
                    {
                        const auto pixel = row[x];
                        const auto red = ((pixel >> 16) & 0xff) * brightness / 100;
                        const auto green = ((pixel >> 8) & 0xff) * brightness / 100;
                        const auto blue = (pixel & 0xff) * brightness / 100;
                        destination[x] = (pixel & 0xff000000u) | (red << 16) | (green << 8) | blue;
                    }
                }
                pixels = scanlinePixels.data();
                pitch = width * sizeof(*pixels);
            }
#ifdef _WIN32
            if (const auto *preset = shaderPreset(width))
            {
                std::string error;
                if (drawShader(preset, pixels, pitch, width, destination, error))
                    return;
                displaySettings.shader = DisplayShader::None;
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Shaders", error.c_str(), window);
            }
#endif
            if (!uploadTexture(pixels, width, frameHeight, pitch, displaySettings.scaleMode))
                throw std::runtime_error(SDL_GetError());
        }

        void updateRefreshPeriod()
        {
            const auto *mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
            const double rate = mode ? mode->refresh_rate : 0;
            refreshPeriod = std::isfinite(rate) && rate >= 1 ? static_cast<std::uint64_t>(SDL_NS_PER_SECOND / rate) : 0;
        }

        void updateTitle()
        {
            const double measured = emulationCallbacks.fps ? emulationCallbacks.fps() : 0;
            const double fps = std::isfinite(measured) && measured >= 0 ? measured : 0;
            char prefix[96];
            std::snprintf(prefix, sizeof(prefix), "%s | FPS: %.2f", applicationTitle, fps);
            std::string next = prefix;
            if (!romName.empty())
                next += " | " + romName;
            if (cpuOverclockEnabled)
                next += " | CPU OVERCLOCK enabled... Games can crash!!";
            if (next != title && SDL_SetWindowTitle(window, next.c_str()))
                title = std::move(next);
        }

        void replaceRenderWindow()
        {
            // O formato de pixel do OpenGL e as superfícies do DXGI podem continuar
            // associados à janela nativa mesmo após SDL_DestroyRenderer.
            const auto flags = SDL_GetWindowFlags(window);
            const auto mode = fullscreen.mode();
            if (mode != FullscreenMode::Off)
                setFullscreen(FullscreenMode::Off);
            if (flags & SDL_WINDOW_MAXIMIZED)
            {
                SDL_RestoreWindow(window);
                SDL_SyncWindow(window);
            }

            int width = 960, height = 720, x = 0, y = 0;
            SDL_GetWindowSize(window, &width, &height);
            const bool havePosition = SDL_GetWindowPosition(window, &x, &y);
            auto *replacement = SDL_CreateWindow(title.c_str(), width, height,
                                                 SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
            if (!replacement)
                throw std::runtime_error(SDL_GetError());
            if (havePosition)
                SDL_SetWindowPosition(replacement, x, y);
            if (debugger)
                debugger->setParent(replacement);
            SDL_DestroyWindow(window);
            window = replacement;
            SDL_ShowWindow(window);
            if (flags & SDL_WINDOW_MAXIMIZED)
                SDL_MaximizeWindow(window);
            if (mode != FullscreenMode::Off)
                setFullscreen(mode);
            if (flags & SDL_WINDOW_MINIMIZED)
                SDL_MinimizeWindow(window);
            focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
            minimized = (SDL_GetWindowFlags(window) & SDL_WINDOW_MINIMIZED) != 0;
            updateRefreshPeriod();
        }

        bool createRenderer(const char *driver)
        {
            const bool requestGPU = driver && std::string_view(driver) == SDL_GPU_RENDERER;
            if (requestGPU)
            {
#ifdef _WIN32
                const auto props = SDL_CreateProperties();
                if (!props)
                    return false;
                SDL_SetPointerProperty(props, SDL_PROP_RENDERER_CREATE_WINDOW_POINTER, window);
                SDL_SetStringProperty(props, SDL_PROP_RENDERER_CREATE_NAME_STRING, SDL_GPU_RENDERER);
                SDL_SetStringProperty(props, SDL_PROP_GPU_DEVICE_CREATE_NAME_STRING, "direct3d12");
                renderer = SDL_CreateRendererWithProperties(props);
                SDL_DestroyProperties(props);
                gpu = std::make_unique<Systems::VDPGPU>();
                if (!renderer || !gpu->initialize(renderer))
                    return false;
#else
                return SDL_SetError("Direct3D 12 is required");
#endif
            }
            else
                renderer = SDL_CreateRenderer(window, driver);
            if (!renderer)
                return false;
            const auto *selected = SDL_GetRendererName(renderer);
            const std::string_view name = selected ? selected : "";
            platformReady = ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
            if (!platformReady)
                return SDL_SetError("Unable to initialize the ImGui SDL3 backend.");
            rendererReady = ImGui_ImplSDLRenderer3_Init(renderer);
            if (!rendererReady)
                return SDL_SetError("Unable to initialize the ImGui renderer backend.");
            displaySettings.gpuActive = requestGPU;
            if (!requestGPU)
                displaySettings.activeRenderer = rendererIndex(name);
            return true;
        }

        void destroyRenderer()
        {
#ifdef _WIN32
            shaderPipeline.reset();
            loadedPreset = {};
#endif
            gpu.reset();
            displaySettings.gpuActive = false;
            if (rendererReady)
                ImGui_ImplSDLRenderer3_Shutdown();
            if (platformReady)
                ImGui_ImplSDL3_Shutdown();
            rendererReady = platformReady = false;
            if (videoTexture)
                SDL_DestroyTexture(videoTexture);
            videoTexture = nullptr;
            textureWidth = textureHeight = 0;
            if (renderer)
                SDL_DestroyRenderer(renderer);
            renderer = nullptr;
            vsyncActive = fastSwapchain = false;
        }

        void fallbackToSoftware(std::string_view requested)
        {
            const std::string error = SDL_GetError();
            destroyRenderer();
            if (requested == softwareRenderer.driver)
                throw std::runtime_error(error);
            // Mesmo uma inicialização parcial pode alterar a janela.
            replaceRenderWindow();
            if (!createRenderer(softwareRenderer.driver))
                throw std::runtime_error(SDL_GetError());
            displaySettings.rendererNotice = "Renderer unavailable. Using Software.";
            std::fprintf(stderr, "R2MEGA: renderizador indisponível (%s). Usando Software.\n", error.c_str());
        }

        ~Impl()
        {
            debugger.reset();
            destroyRenderer();
            if (contextReady)
                ImGui::DestroyContext();
            if (window)
                SDL_DestroyWindow(window);
            if (sdlReady)
                SDL_Quit();
        }
    };

    Window::Window(OpenHandler openHandler, VideoProvider videoProvider,
                   RunningProvider runningProvider, VideoStatusProvider videoStatusProvider,
                   InputCallbacks inputCallbacks, EmulationCallbacks emulationCallbacks, DebugCallbacks debugCallbacks)
        : impl_(std::make_unique<Impl>(std::move(openHandler), std::move(videoProvider), std::move(runningProvider),
                                       std::move(videoStatusProvider), std::move(inputCallbacks),
                                       std::move(emulationCallbacks), std::move(debugCallbacks))) {}
    Window::~Window() = default;

    void Window::open()
    {
        auto &s = *impl_;
        if (s.sdlReady)
            throw std::logic_error("Window session has already been initialized.");
        if (!SDL_Init(SDL_INIT_VIDEO))
            throw std::runtime_error(SDL_GetError());
        s.sdlReady = true;
        s.keyboardDialog.setMapping(s.keyboardConfig.load());
        if (s.inputCallbacks.setKeyboardMapping)
            s.inputCallbacks.setKeyboardMapping(s.keyboardDialog.mapping());
        s.window = SDL_CreateWindow(Impl::applicationTitle, 960, 720, SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if (!s.window)
            throw std::runtime_error(SDL_GetError());
        s.updateRefreshPeriod();
        s.updateTitle();
        s.focused = (SDL_GetWindowFlags(s.window) & SDL_WINDOW_INPUT_FOCUS) != 0;
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        s.contextReady = true;
        auto &io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.ConfigNavCaptureKeyboard = false;
        io.IniFilename = nullptr;
        ImGui::StyleColorsDark();
        const float scale = std::max(1.0f, SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay()));
        ImGui::GetStyle().ScaleAllSizes(scale);
        ImGui::GetStyle().FontScaleDpi = scale;
        for (int i = 0; i < SDL_GetNumRenderDrivers(); ++i)
            if (const auto index = rendererIndex(SDL_GetRenderDriver(i)))
                s.displaySettings.availableRenderers[*index] = true;

        std::ifstream config(rendererConfigPath);
        std::string savedRenderer;
        std::getline(config, savedRenderer);
        config.close();
        if (!savedRenderer.empty() && savedRenderer.back() == '\r')
            savedRenderer.pop_back();
        const auto *hint = SDL_GetHint(SDL_HINT_RENDER_DRIVER);
        const std::string overrideRenderer = hint ? hint : "";
        const auto *preferred = overrideRenderer.empty() && rendererIndex(savedRenderer) ? savedRenderer.c_str() : nullptr;
        if (!s.createRenderer(preferred))
        {
            s.fallbackToSoftware(preferred ? savedRenderer : overrideRenderer);
            if (preferred)
                saveRenderer(softwareRenderer.driver);
        }
        if (!s.emulationCallbacks.profileDirectory.empty())
        {
            s.profiles.emplace(s.emulationCallbacks.profileDirectory);
            if (s.profiles->preferences().emulator)
                s.perform({ProfileAction::Restore, false});
            if (!overrideRenderer.empty())
                s.pendingRenderer.reset();
        }
        synchronizeVSync(false);
        s.debugger = std::make_unique<DebugWindow>(s.window, s.debugCallbacks);
    }

    void Window::requestOpen(const std::filesystem::path &path)
    {
        impl_->files.requestOpen(path);
    }

    bool Window::processEvents()
    {
        auto &s = *impl_;
        if (!s.rendererReady)
            throw std::logic_error("Open the window before processing events.");
        bool resized = false;
        bool leftFullscreen = false;
        bool snapDebugger = false;
        const auto windowID = SDL_GetWindowID(s.window);
        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            if (s.debugger->processEvent(event))
                continue;
            if (s.keyboardDialog.processEvent(event, windowID))
                continue;
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == windowID && !event.key.repeat &&
                !isMenuOpen())
            {
                const auto mod = event.key.mod;
                if ((mod & SDL_KMOD_CTRL) && (mod & SDL_KMOD_SHIFT) && !(mod & (SDL_KMOD_ALT | SDL_KMOD_GUI)) &&
                    (event.key.key == SDLK_E || event.key.key == SDLK_G))
                {
                    s.perform({ProfileAction::Save, event.key.key == SDLK_G});
                    continue;
                }
                const bool toggle =
                    (event.key.key == SDLK_F && (mod & SDL_KMOD_CTRL) && !(mod & (SDL_KMOD_ALT | SDL_KMOD_SHIFT | SDL_KMOD_GUI))) ||
                    (event.key.key == SDLK_RETURN && (mod & SDL_KMOD_ALT) && !(mod & (SDL_KMOD_CTRL | SDL_KMOD_SHIFT | SDL_KMOD_GUI)));
                const bool fullscreen = s.fullscreen.mode() != FullscreenMode::Off;
                if (toggle || (fullscreen && event.key.key == SDLK_ESCAPE))
                {
                    s.setFullscreen(fullscreen ? FullscreenMode::Off : FullscreenMode::Proportional);
                    continue;
                }
            }
            ImGui_ImplSDL3_ProcessEvent(&event);
            if ((event.type == SDL_EVENT_WINDOW_MOVED || event.type == SDL_EVENT_WINDOW_RESIZED ||
                 event.type == SDL_EVENT_WINDOW_RESTORED || event.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN ||
                 event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) &&
                event.window.windowID == windowID)
                snapDebugger = true;
            if (event.type == SDL_EVENT_WINDOW_RESIZED && event.window.windowID == windowID)
                resized = true;
            if (event.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN && event.window.windowID == windowID)
                leftFullscreen = true;
            if (event.type == SDL_EVENT_WINDOW_FOCUS_GAINED && event.window.windowID == SDL_GetWindowID(s.window))
                s.focused = true;
            if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST && event.window.windowID == SDL_GetWindowID(s.window))
                s.focused = false;
            if (event.type == SDL_EVENT_WINDOW_MINIMIZED && event.window.windowID == SDL_GetWindowID(s.window))
                s.minimized = true;
            if (event.type == SDL_EVENT_WINDOW_RESTORED && event.window.windowID == SDL_GetWindowID(s.window))
                s.minimized = false;
            if (event.type == SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED ||
                (event.type == SDL_EVENT_WINDOW_DISPLAY_CHANGED && event.window.windowID == SDL_GetWindowID(s.window)))
                s.updateRefreshPeriod();
            if (event.type == SDL_EVENT_QUIT ||
                (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && event.window.windowID == SDL_GetWindowID(s.window)))
                s.running = false;
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == SDL_GetWindowID(s.window) &&
                !event.key.repeat && event.key.key == SDLK_O && (event.key.mod & SDL_KMOD_CTRL) && !s.files.isOpen() &&
                !s.aboutOpen)
                s.files.requestOpen();
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == SDL_GetWindowID(s.window) &&
                !event.key.repeat && event.key.key == SDLK_F12 &&
                !(event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_SHIFT | SDL_KMOD_GUI)) &&
                !s.files.isOpen() && !s.aboutOpen && s.emulationCallbacks.reset && s.hasRom())
                s.emulationCallbacks.reset();
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == windowID && !event.key.repeat &&
                (event.key.key == SDLK_F5 || event.key.key == SDLK_F6) &&
                !(event.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT | SDL_KMOD_SHIFT | SDL_KMOD_GUI)) &&
                !s.files.isOpen() && !s.aboutOpen && s.hasRom())
            {
                const auto &action = event.key.key == SDLK_F5 ? s.emulationCallbacks.saveState
                                                              : s.emulationCallbacks.loadState;
                if (action)
                    action(s.stateSlot);
            }
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == SDL_GetWindowID(s.window) &&
                !event.key.repeat && event.key.key == SDLK_PAUSE && s.emulationCallbacks.togglePause)
                s.emulationCallbacks.togglePause();
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == SDL_GetWindowID(s.window) &&
                !event.key.repeat && event.key.key == SDLK_F1)
                s.debugVisible = !s.debugVisible;
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.windowID == windowID && !event.key.repeat &&
                (event.key.mod & SDL_KMOD_CTRL) && !(event.key.mod & (SDL_KMOD_ALT | SDL_KMOD_SHIFT | SDL_KMOD_GUI)) &&
                event.key.key >= SDLK_1 && event.key.key <= SDLK_5 && !s.files.isOpen() && !s.aboutOpen &&
                s.fullscreen.mode() == FullscreenMode::Off)
                s.requestWindowScale(static_cast<unsigned>(event.key.key - SDLK_1 + 1));
            const bool keyEvent = event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP;
            if (s.inputCallbacks.event && (!keyEvent || event.key.windowID == SDL_GetWindowID(s.window)))
                s.inputCallbacks.event(event, acceptsInput());
        }
        if (resized && !leftFullscreen)
            s.centerWindow();
        if (const auto requested = std::exchange(s.pendingRenderer, std::nullopt); s.running && requested)
        {
            const bool direct = *requested == gpuRenderer;
            const auto *driver = direct ? SDL_GPU_RENDERER : *requested < 0 ? nullptr
                                                                            : renderBackends[*requested].driver;
            s.displaySettings.rendererNotice.clear();
            if (direct ? !s.gpu : (s.gpu || !driver || s.displaySettings.activeRenderer != static_cast<std::size_t>(*requested)))
            {
                s.destroyRenderer();
                s.replaceRenderWindow();
                if (!s.createRenderer(driver))
                    s.fallbackToSoftware(driver ? driver : "");
                synchronizeVSync(false);
                snapDebugger = true;
            }
            if (std::exchange(s.persistRenderer, false) && s.displaySettings.activeRenderer)
                saveRenderer(renderBackends[*s.displaySettings.activeRenderer].driver);
        }
        if (snapDebugger)
            s.debugger->snapToParent();
        return s.running;
    }

    bool Window::isMenuOpen() const
    {
        const auto &s = *impl_;
        return s.files.isOpen() || s.keyboardDialog.active() || s.aboutOpen ||
               (s.contextReady && ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel));
    }

    bool Window::acceptsInput() const
    {
        const auto &s = *impl_;
        if (!s.contextReady || !s.running || !s.focused || s.minimized || isMenuOpen() ||
            (s.emulationCallbacks.isPaused && s.emulationCallbacks.isPaused()))
            return false;
        const auto &io = ImGui::GetIO();
        return !io.WantCaptureKeyboard && !io.WantTextInput;
    }

    bool Window::fastForwardEnabled() const
    {
        return impl_->fastForwardEnabled;
    }

    Common::RewindSettings Window::rewindSettings() const
    {
        return impl_->rewindSettings;
    }

    bool Window::synchronizeVSync(bool fastForward)
    {
        auto &s = *impl_;
        if (!s.renderer)
            throw std::logic_error("Open the window before configuring VSync.");
        const bool enabled = s.displaySettings.vsyncEnabled && !fastForward && !s.minimized;
        if (enabled != s.vsyncActive)
        {
            if (SDL_SetRenderVSync(s.renderer, enabled ? 1 : SDL_RENDERER_VSYNC_DISABLED))
                s.vsyncActive = enabled;
            else if (!enabled)
                throw std::runtime_error(SDL_GetError());
            else
            {
                std::fprintf(stderr, "R2MEGA: VSync indisponível: %s\n", SDL_GetError());
                s.displaySettings.vsyncEnabled = false;
            }
        }
        // The SDL GPU renderer normally picks MAILBOX for VSync off. On DXGI
        // that can still block Present until the desktop refresh. Only fast
        // forward opts into IMMEDIATE (possible tearing). Keep one frame in flight.
        if (s.gpu && s.fastSwapchain != fastForward)
        {
            auto *device = SDL_GetGPURendererDevice(s.renderer);
            const auto mode = fastForward ? SDL_GPU_PRESENTMODE_IMMEDIATE : SDL_GPU_PRESENTMODE_MAILBOX;
            // SDL already restored its own swapchain mode when VSync was enabled.
            if (!s.vsyncActive && SDL_WindowSupportsGPUPresentMode(device, s.window, mode) &&
                !SDL_SetGPUSwapchainParameters(device, s.window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, mode))
                SDL_Log("VDPGPU: %s", SDL_GetError());
            s.fastSwapchain = fastForward;
        }
        return s.vsyncActive;
    }

    std::uint64_t Window::refreshPeriod() const
    {
        return impl_->refreshPeriod;
    }

    void Window::render(const std::function<void()> &afterVideoUpload, std::uint64_t *presentNs)
    {
        auto &s = *impl_;
        if (!s.rendererReady)
            throw std::logic_error("Open the window before rendering.");
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const auto fullscreenMode = s.fullscreen.mode();
        const bool fullscreen = fullscreenMode != FullscreenMode::Off;
        FullscreenMode requestedFullscreen = FullscreenMode::Off;
        bool openAbout = false;
        if (!fullscreen && ImGui::BeginMainMenuBar())
        {
            if (ImGui::BeginMenu("File"))
            {
                if (ImGui::MenuItem("Open...", "Ctrl+O"))
                    s.files.requestOpen();
                const bool loaded = s.hasRom();
                if (ImGui::MenuItem("Reset", "F12", false, loaded && static_cast<bool>(s.emulationCallbacks.reset)))
                    s.emulationCallbacks.reset();
                if (ImGui::MenuItem("Unload", nullptr, false, loaded && static_cast<bool>(s.emulationCallbacks.unload)))
                {
                    s.emulationCallbacks.unload();
                    s.romName.clear();
                    s.gameProfile.clear();
                    s.gameAutoLoad = false;
                }
                ImGui::Separator();
                const bool canState = s.hasRom();
                if (ImGui::MenuItem("Save State", "F5", false, canState && static_cast<bool>(s.emulationCallbacks.saveState)))
                    s.emulationCallbacks.saveState(s.stateSlot);
                if (ImGui::MenuItem("Load State", "F6", false, canState && static_cast<bool>(s.emulationCallbacks.loadState)))
                    s.emulationCallbacks.loadState(s.stateSlot);
                if (ImGui::BeginMenu("Save State Slot", canState))
                {
                    constexpr const char *slots[] = {"Slot 1", "Slot 2", "Slot 3"};
                    for (unsigned i = 0; i < std::size(slots); ++i)
                        if (ImGui::MenuItem(slots[i], nullptr, s.stateSlot == i + 1))
                            s.stateSlot = i + 1;
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                if (s.profiles)
                {
                    const bool global = s.profiles->preferences().autoLoad;
                    if (ImGui::MenuItem("Auto-load Last Save-State (Global)", nullptr, global))
                        s.perform({ProfileAction::ToggleState, false});
                    if (ImGui::MenuItem("Auto-load Last Save-State (Current Game)", nullptr, s.gameAutoLoad,
                                        loaded && !global && !s.gameProfile.empty()))
                        s.perform({ProfileAction::ToggleState, true});
                    ImGui::Separator();
                }
                const auto &recent = s.files.recentFiles();
                if (ImGui::BeginMenu("Recent Files", !recent.empty()))
                {
                    for (std::size_t i = 0; i < recent.size(); ++i)
                    {
                        const auto &path = recent[i];
                        ImGui::PushID(static_cast<int>(i));
                        if (ImGui::MenuItem(path.filename().u8string().c_str()))
                            s.files.requestOpen(path);
                        ImGui::SetItemTooltip("%s", path.u8string().c_str());
                        ImGui::PopID();
                    }
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Exit"))
                    s.running = false;
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Options"))
            {
                drawSystemMenu(s.emulationCallbacks);
                ImGui::Separator();
                const auto displaySelection = drawDisplayMenu(s.window, s.displaySettings, s.fullscreen,
                                                              s.displayedWindowScale,
                                                              s.emulationCallbacks.setDitheringFilter,
                                                              s.emulationCallbacks.setTransparencyFilter,
                                                              s.emulationCallbacks.setSpriteTransparencyFilter,
                                                              s.emulationCallbacks.setRenderLayers);
                if (displaySelection.windowScale)
                    s.requestWindowScale(displaySelection.windowScale);
                if (displaySelection.toggleGPU)
                {
                    s.pendingRenderer = !s.gpu ? gpuRenderer : s.displaySettings.activeRenderer ? static_cast<int>(*s.displaySettings.activeRenderer)
                                                                                                : -1;
                    s.persistRenderer = false;
                }
                if (displaySelection.renderer)
                {
                    s.pendingRenderer = static_cast<int>(*displaySelection.renderer);
                    s.persistRenderer = true;
                }
                requestedFullscreen = displaySelection.fullscreen;
                ImGui::Separator();
                if (ImGui::BeginMenu("Audio", s.emulationCallbacks.audioSettings && s.emulationCallbacks.setAudioSettings))
                {
                    auto settings = s.emulationCallbacks.audioSettings();
                    bool changed = false;
                    const auto drawControl = [&changed](const char *label, Common::AudioControl &control)
                    {
                        ImGui::PushID(label);
                        ImGui::SeparatorText(label);
                        changed |= ImGui::Checkbox("Mute", &control.muted);
                        ImGui::SameLine();
                        ImGui::SetNextItemWidth(160.0f);
                        changed |= ImGui::SliderInt("Volume", &control.volume, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp);
                        ImGui::PopID();
                    };
                    changed |= ImGui::Checkbox("Adaptive Audio Sync", &settings.adaptiveSync);
                    ImGui::SetItemTooltip("Adjust playback speed by up to 0.3%% to stabilize the audio queue.");
                    drawControl("Master", settings.master);
                    if (ImGui::BeginMenu("PSG (SN76489)"))
                    {
                        constexpr const char *labels[] = {"Tone 1", "Tone 2", "Tone 3", "Noise"};
                        for (unsigned channel = 0; channel < settings.psg.size(); ++channel)
                            drawControl(labels[channel], settings.psg[channel]);
                        ImGui::EndMenu();
                    }
                    if (ImGui::BeginMenu("YM2612"))
                    {
                        constexpr const char *labels[] = {"FM 1", "FM 2", "FM 3", "FM 4", "FM 5", "FM 6"};
                        for (unsigned channel = 0; channel < settings.fm.size(); ++channel)
                            drawControl(labels[channel], settings.fm[channel]);
                        drawControl("DAC", settings.dac);
                        ImGui::EndMenu();
                    }
                    if (changed)
                        s.emulationCallbacks.setAudioSettings(settings);
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                if (ImGui::BeginMenu("Input"))
                {
                    if (ImGui::BeginMenu("Player Controller", s.inputCallbacks.controllerMode && s.inputCallbacks.setControllerMode))
                    {
                        for (unsigned player = 0; player < 2; ++player)
                            if (ImGui::BeginMenu(player ? "Player 2" : "Player 1"))
                            {
                                using Systems::ControllerMode;
                                const auto mode = s.inputCallbacks.controllerMode(player);
                                if (ImGui::MenuItem("Keyboard 3 buttons", nullptr, mode == ControllerMode::Keyboard3))
                                    s.inputCallbacks.setControllerMode(player, ControllerMode::Keyboard3);
                                if (ImGui::MenuItem("Keyboard 6 buttons", nullptr, mode == ControllerMode::Keyboard6))
                                    s.inputCallbacks.setControllerMode(player, ControllerMode::Keyboard6);
                                if (ImGui::MenuItem("Joystick", nullptr, mode == ControllerMode::Joystick))
                                    s.inputCallbacks.setControllerMode(player, ControllerMode::Joystick);
                                ImGui::EndMenu();
                            }
                        ImGui::EndMenu();
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Configure Keyboard..."))
                        s.keyboardDialog.open();
                    ImGui::EndMenu();
                }
                ImGui::Separator();
                if (ImGui::BeginMenu("Hacks"))
                {
                    auto &rewind = s.rewindSettings;
                    ImGui::MenuItem("Enable Fast-Forward", "Tab / R2 (hold)", &s.fastForwardEnabled);
                    ImGui::MenuItem("Enable Rewind", "Caps Lock / L2 (hold)", &rewind.enabled);
                    if (ImGui::BeginMenu("Rewind Level", rewind.enabled))
                    {
                        using Common::RewindLevel;
                        constexpr std::pair<const char *, RewindLevel> levels[] = {
                            {"Light", RewindLevel::Light},
                            {"Normal", RewindLevel::Normal},
                            {"Precise", RewindLevel::Precise}};
                        for (const auto &level : levels)
                            if (ImGui::MenuItem(level.first, nullptr, rewind.level == level.second))
                                rewind.level = level.second;
                        ImGui::EndMenu();
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("Enable Unlimited Sprites", nullptr, &s.unlimitedSpritesEnabled) && s.emulationCallbacks.setSpriteUnlimited)
                        s.emulationCallbacks.setSpriteUnlimited(s.unlimitedSpritesEnabled);
                    ImGui::Separator();
                    bool clockChanged = ImGui::MenuItem("Enable CPU Overclock", nullptr, &s.cpuOverclockEnabled);
                    ImGui::BeginDisabled(!s.cpuOverclockEnabled);
                    clockChanged |= ImGui::SliderInt("CPU Clock", &s.cpuClockPercent, 100, 200, "%d%%",
                                                     ImGuiSliderFlags_AlwaysClamp);
                    ImGui::EndDisabled();
                    if (clockChanged && s.emulationCallbacks.setM68KClockPercent)
                        s.emulationCallbacks.setM68KClockPercent(s.cpuOverclockEnabled ? s.cpuClockPercent : 100);
                    ImGui::EndMenu();
                }
                ImGui::EndMenu();
            }
            if (s.profiles)
                s.perform(drawProfileMenu(*s.profiles, s.gameProfile));
            if (ImGui::BeginMenu("Debug"))
            {
                if (ImGui::MenuItem("Disassembler", nullptr, s.debugger->isOpen()))
                {
                    if (s.debugger->isOpen())
                        s.debugger->close();
                    else
                    {
                        try
                        {
                            s.debugger->open();
                        }
                        catch (const std::exception &error)
                        {
                            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Disassembler", error.what(), s.window);
                        }
                    }
                }
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("About"))
            {
                openAbout = ImGui::MenuItem("About R2MEGA");
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }
        s.files.draw();
        const auto &settings = s.displaySettings;
        const bool direct = s.gpu != nullptr;
        const auto *raster = s.emulationCallbacks.raster ? s.emulationCallbacks.raster(direct) : nullptr;
        const auto *pixels = !raster && s.videoProvider ? s.videoProvider() : nullptr;
        const bool hasVideo = raster || pixels;
        const auto *viewport = ImGui::GetMainViewport();
        auto *background = ImGui::GetBackgroundDrawList();
        const auto status = hasVideo && s.videoStatusProvider ? s.videoStatusProvider() : VideoStatus{};
        const unsigned videoWidth = hasVideo ? std::clamp(status.width, 1u, Impl::frameStride)
                                             : (s.windowVideoWidth ? s.windowVideoWidth : Impl::frameStride);
        if (s.debugVisible && hasVideo && s.videoStatusProvider)
        {
            char counter[96];
            std::snprintf(counter, sizeof(counter), "Quadro: %llu  |  PC: $%06X",
                          static_cast<unsigned long long>(status.frame), status.pc);
            std::string message = counter;
            char details[96];
            std::snprintf(details, sizeof(details), "\nOpcode: $%04X  |  SR: $%04X  |  Linha VDP: %u",
                          unsigned(status.opcode), unsigned(status.sr), unsigned(status.line));
            message += details;
            if (status.busAccess.valid)
            {
                char access[128];
                std::snprintf(access, sizeof(access),
                              "\nÚltimo M68000: %s %s $%06X  |  FC: %u",
                              status.busAccess.write ? "escrita" : "leitura",
                              status.busAccess.byte ? "byte" : "word",
                              unsigned(status.busAccess.address), status.busAccess.functionCode);
                message += access;
                if (status.busAccess.dataValid)
                {
                    char data[32];
                    std::snprintf(data, sizeof(data), "  |  dado: $%04X", unsigned(status.busAccess.data));
                    message += data;
                }
            }
            message += videoWidth == 320 ? "\nVDP parcial: planos A/B, janela e sprites em H40."
                                         : "\nVDP parcial: planos A/B, janela e sprites em H32.";
            if (!status.displayEnabled)
                message += "\nExibição da VDP ainda não ativada.";
            if (status.paused)
                message += "\nEMULAÇÃO PAUSADA (Pause/Break para continuar)";
            if (status.exception.valid)
            {
                const char *name = status.exception.vector == 2   ? "erro de barramento"
                                   : status.exception.vector == 3 ? "erro de endereço"
                                                                  : "instrução ilegal";
                char fault[160];
                std::snprintf(fault, sizeof(fault),
                              "\nPRIMEIRA EXCEÇÃO: vetor %u (%s), quadro %llu"
                              "\nOrigem: PC $%06X  |  opcode $%04X",
                              status.exception.vector, name,
                              static_cast<unsigned long long>(status.exception.frame),
                              unsigned(status.exception.pc), unsigned(status.exception.opcode));
                message += fault;
                if (status.exception.addressValid)
                {
                    char address[48];
                    std::snprintf(address, sizeof(address), "  |  endereço $%06X",
                                  unsigned(status.exception.address));
                    message += address;
                }
            }
            const bool stopped = (s.runningProvider && !s.runningProvider()) || !status.error.empty();
            if (stopped)
            {
                message += "\nEMULAÇÃO INTERROMPIDA";
                if (!status.error.empty())
                    message += "\nMotivo: " + status.error;
            }
            const float wrapWidth = std::max(1.0f, viewport->WorkSize.x - 40.0f);
            const auto textSize = ImGui::CalcTextSize(message.c_str(), nullptr, false, wrapWidth);
            const ImVec2 position(viewport->WorkPos.x + 12.0f, viewport->WorkPos.y + 12.0f);
            background->AddRectFilled(position, ImVec2(position.x + std::min(wrapWidth, textSize.x) + 16.0f, position.y + textSize.y + 16.0f), IM_COL32(0, 0, 0, 210), 5.0f);
            if (stopped || status.exception.valid)
                background->AddRect(position, ImVec2(position.x + std::min(wrapWidth, textSize.x) + 16.0f, position.y + textSize.y + 16.0f),
                                    IM_COL32(255, 90, 90, 255), 5.0f, 0, 2.0f);
            background->AddText(ImGui::GetFont(), ImGui::GetFontSize(),
                                ImVec2(position.x + 8.0f, position.y + 8.0f), IM_COL32_WHITE,
                                message.c_str(), nullptr, wrapWidth);
        }
        else if (!hasVideo)
        {
            const char *prompt = fullscreen ? "Use Ctrl+O para carregar uma ROM."
                                            : "Use File > Open... (Ctrl+O) para carregar uma ROM.";
            const auto size = ImGui::CalcTextSize(prompt);
            background->AddText(ImVec2(viewport->WorkPos.x + (viewport->WorkSize.x - size.x) * 0.5f,
                                       viewport->WorkPos.y + (viewport->WorkSize.y - size.y) * 0.5f),
                                IM_COL32_WHITE, prompt);
        }
        if (openAbout)
        {
            s.aboutOpen = true;
            ImGui::OpenPopup("About R2MEGA");
        }
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        bool aboutVisible = true;
        if (ImGui::BeginPopupModal("About R2MEGA", &aboutVisible, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
        {
            ImGui::TextUnformatted("Software livre e aberto para a comunidade.");
            ImGui::TextUnformatted("Licen\xC3\xA7"
                                   "a: GNU GPL v3.0.");
            ImGui::Spacing();
            ImGui::TextUnformatted("Vers\xC3\xA3"
                                   "o: " R2_APP_VERSION);
            if (ImGui::Button("Close"))
            {
                s.aboutOpen = false;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        if (!aboutVisible)
            s.aboutOpen = false;
        s.keyboardDialog.draw([&](const Systems::KeyboardMapping &mapping)
                              {
            if (!s.keyboardConfig.save(mapping)) return false;
            if (s.inputCallbacks.setKeyboardMapping) s.inputCallbacks.setKeyboardMapping(mapping);
            return true; });
        s.updateTitle();
        ImGui::Render();
        const float menuHeight = fullscreen ? 0 : std::ceil(ImGui::GetFrameHeight() * ImGui::GetIO().DisplayFramebufferScale.y);
        if (!fullscreen && (hasVideo || s.pendingWindowScale))
            s.fitWindowToVideo(videoWidth, menuHeight);
        if (!SDL_SetRenderDrawColor(s.renderer, 0, 0, 0, 255) || !SDL_RenderClear(s.renderer))
            throw std::runtime_error(SDL_GetError());
        int outputWidth = 0, outputHeight = 0;
        if (!SDL_GetRenderOutputSize(s.renderer, &outputWidth, &outputHeight))
            throw std::runtime_error(SDL_GetError());
        const float availableHeight = std::max(0.0f, outputHeight - menuHeight);
        const float videoHeight = Impl::frameHeight;
        const float scale = s.videoScale(std::min(outputWidth / float(videoWidth), availableHeight / videoHeight));
        if (!fullscreen)
            s.displayedWindowScale = scale;
        const bool debuggerOpen = s.debugger->isOpen();
        const bool drawVideo = hasVideo && outputWidth > 0 && availableHeight > 0;
        const SDL_FRect destination = fullscreenMode == FullscreenMode::Stretched
                                          ? SDL_FRect{0, 0, static_cast<float>(outputWidth), availableHeight}
                                          : SDL_FRect{std::floor((outputWidth - videoWidth * scale) * 0.5f),
                                                      menuHeight + std::floor((availableHeight - videoHeight * scale) * 0.5f),
                                                      videoWidth * scale, videoHeight * scale};
        bool released = false;
        const auto releaseVideo = [&]
        {
            if (hasVideo && afterVideoUpload && !debuggerOpen && !released)
            {
                released = true;
                afterVideoUpload();
            }
        };
        SDL_Texture *texture = nullptr;
        if (drawVideo && raster && s.gpu)
        {
            texture = s.gpu->present(*raster, {videoWidth, settings.scanlinesEnabled ? settings.scanlineLevel : 0u, settings.ditheringFilter},
                                     releaseVideo);
            if (!texture)
            {
                // After handoff the worker may already be modifying the board.
                // In that case recover on the next frame, never read it concurrently.
                if (!released)
                {
                    s.emulationCallbacks.raster(false);
                    pixels = s.videoProvider();
                }
                s.pendingRenderer = settings.activeRenderer ? static_cast<int>(*settings.activeRenderer) : -1;
            }
            else
            {
                if (!SDL_SetTextureScaleMode(texture, settings.scaleMode))
                    throw std::runtime_error(SDL_GetError());
#ifdef _WIN32
                if (const auto *preset = s.shaderPreset(videoWidth))
                {
                    std::string error;
                    if (!s.drawShader(preset, nullptr, 0, videoWidth, destination, error, &texture))
                    {
                        s.displaySettings.shader = DisplayShader::None;
                        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Shaders", error.c_str(), s.window);
                    }
                }
#endif
            }
        }
        if (drawVideo && !texture && pixels)
        {
            s.uploadVideo(pixels, videoWidth, destination);
            texture = s.videoTexture;
        }
        // CPU composition and frames without a GPU upload release the board here.
        releaseVideo();
        if (texture && !SDL_RenderTexture(s.renderer, texture, nullptr, &destination))
            throw std::runtime_error(SDL_GetError());
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), s.renderer);
        const auto startPresent = presentNs ? SDL_GetTicksNS() : 0;
        if (!SDL_RenderPresent(s.renderer))
            throw std::runtime_error(SDL_GetError());
        if (presentNs)
            *presentNs = SDL_GetTicksNS() - startPresent;
        if (const auto mode = std::exchange(s.profileFullscreen, std::nullopt))
        {
            if (*mode != FullscreenMode::Off || s.fullscreen.mode() != FullscreenMode::Off)
                s.setFullscreen(*mode);
        }
        else if (requestedFullscreen != FullscreenMode::Off)
            s.setFullscreen(requestedFullscreen);
        if (debuggerOpen)
            s.debugger->render();
    }
}
#pragma once

#include "Common/RenderLayers.h"
#include "Window/FullscreenController.h"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace R2MEGA::Core
{
    enum class ConsoleRegion : std::uint8_t;
}

namespace R2MEGA::Window
{
    struct RenderBackend
    {
        const char *label;
        const char *driver;
    };

    inline constexpr RenderBackend softwareRenderer{"Software", "software"};
    inline constexpr std::array renderBackends{
        softwareRenderer, RenderBackend{"DirectX", "direct3d11"},
        RenderBackend{"OpenGL", "opengl"}, RenderBackend{"Vulkan", "vulkan"}};

    inline constexpr int gpuRenderer = static_cast<int>(renderBackends.size());

    enum class DisplayShader
    {
        None,
        Gauss,
        HQ2,
        CRT,
        CRT3D,
        ScaleFX
    };

    struct DisplayPreferences
    {
        DisplayShader shader = DisplayShader::None;
        bool vsyncEnabled = true;
        bool integerScaling = false;
        bool ditheringFilter = false;
        bool transparencyFilter = false;
        bool spriteTransparencyFilter = false;
        SDL_ScaleMode scaleMode = SDL_SCALEMODE_PIXELART;
        bool scanlinesEnabled = false;
        unsigned scanlineLevel = 5;
        Common::RenderLayers renderLayers;
    };

    struct DisplaySettings : DisplayPreferences
    {
        std::optional<std::size_t> activeRenderer;
        std::array<bool, renderBackends.size()> availableRenderers{};
        std::string rendererNotice;
        bool gpuActive = false;
    };

    struct DisplayMenuSelection
    {
        unsigned windowScale = 0;
        FullscreenMode fullscreen = FullscreenMode::Off;
        std::optional<std::size_t> renderer;
        bool toggleGPU = false;
    };

    DisplayMenuSelection drawDisplayMenu(SDL_Window *window, DisplaySettings &settings, FullscreenController &fullscreen,
                                         float windowScale,
                                         const std::function<Core::ConsoleRegion()> &consoleRegion,
                                         const std::function<void(Core::ConsoleRegion)> &setConsoleRegion,
                                         const std::function<void(bool)> &setDitheringFilter,
                                         const std::function<void(bool)> &setTransparencyFilter,
                                         const std::function<void(bool)> &setSpriteTransparencyFilter,
                                         const std::function<void(const Common::RenderLayers &)> &setRenderLayers);
}
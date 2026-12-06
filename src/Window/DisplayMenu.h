#pragma once

#include "Common/RenderLayers.h"
#include "Window/FullscreenController.h"
#include <cstdint>
#include <functional>

namespace R2MEGA::Core
{
    enum class ConsoleRegion : std::uint8_t;
}

namespace R2MEGA::Window
{
    struct DisplaySettings
    {
        bool vsyncEnabled = true;
        bool integerScaling = true;
        bool ditheringFilter = false;
        bool transparencyFilter = false;
        SDL_ScaleMode scaleMode = SDL_SCALEMODE_PIXELART;
        bool scanlinesEnabled = false;
        unsigned scanlineLevel = 5;
        Common::RenderLayers renderLayers;
    };

    struct DisplayMenuSelection
    {
        unsigned windowScale = 0;
        FullscreenMode fullscreen = FullscreenMode::Off;
    };

    DisplayMenuSelection drawDisplayMenu(SDL_Window *window, DisplaySettings &settings, FullscreenController &fullscreen,
                                         float windowScale,
                                         const std::function<Core::ConsoleRegion()> &consoleRegion,
                                         const std::function<void(Core::ConsoleRegion)> &setConsoleRegion,
                                         const std::function<void(bool)> &setDitheringFilter,
                                         const std::function<void(bool)> &setTransparencyFilter,
                                         const std::function<void(const Common::RenderLayers &)> &setRenderLayers);
}
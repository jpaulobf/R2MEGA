#include "Window/DisplayMenu.h"
#include "Core/IO/ControllerPorts.h"
#include <imgui.h>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace R2MEGA::Window
{
    namespace
    {
        void drawFullscreenResolutionMenu(SDL_Window *window, FullscreenController &fullscreen)
        {
            if (!ImGui::BeginMenu("Fullscreen Resolution"))
                return;

            const auto selected = fullscreen.resolution();
            if (ImGui::MenuItem("Desktop Resolution", nullptr, selected.x == 0))
                fullscreen.selectResolution({});

            for (const auto resolution : FullscreenController::availableResolutions(window))
            {
                char label[32];
                std::snprintf(label, sizeof(label), "%d x %d", resolution.x, resolution.y);
                if (ImGui::MenuItem(label, nullptr, selected.x == resolution.x && selected.y == resolution.y))
                    fullscreen.selectResolution(resolution);
            }
            ImGui::EndMenu();
        }
    }

    DisplayMenuSelection drawDisplayMenu(SDL_Window *window, DisplaySettings &settings, FullscreenController &fullscreen,
                                         float windowScale,
                                         const std::function<Core::ConsoleRegion()> &consoleRegion,
                                         const std::function<void(Core::ConsoleRegion)> &setConsoleRegion,
                                         const std::function<void(bool)> &setDitheringFilter,
                                         const std::function<void(bool)> &setTransparencyFilter,
                                         const std::function<void(bool)> &setSpriteTransparencyFilter,
                                         const std::function<void(const Common::RenderLayers &)> &setRenderLayers)
    {
        DisplayMenuSelection selection;
        if (!ImGui::BeginMenu("Display"))
            return selection;

        if (ImGui::BeginMenu("Console Region", consoleRegion && setConsoleRegion))
        {
            using Core::ConsoleRegion;
            const auto region = consoleRegion();
            if (ImGui::MenuItem("USA (NTSC-U)", nullptr, region == ConsoleRegion::Usa))
                setConsoleRegion(ConsoleRegion::Usa);
            if (ImGui::MenuItem("Japan (NTSC-J)", nullptr, region == ConsoleRegion::Japan))
                setConsoleRegion(ConsoleRegion::Japan);
            ImGui::EndMenu();
        }
        ImGui::Separator();
        ImGui::MenuItem("VSync", nullptr, &settings.vsyncEnabled);
        if (ImGui::BeginMenu("Render", !settings.gpuActive))
        {
            for (std::size_t i = 0; i < renderBackends.size(); ++i)
                if (ImGui::MenuItem(renderBackends[i].label, nullptr, !settings.gpuActive && settings.activeRenderer == i,
                                    settings.availableRenderers[i]))
                    selection.renderer = i;
            if (!settings.rendererNotice.empty())
                ImGui::TextDisabled("%s", settings.rendererNotice.c_str());
            ImGui::EndMenu();
        }
#ifdef _WIN32
        selection.toggleGPU = ImGui::MenuItem("Render with GPU", nullptr, settings.gpuActive);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Requires Direct3D 12.");
#endif
        ImGui::Separator();
        ImGui::MenuItem("Integer Scaling", nullptr, &settings.integerScaling);
        ImGui::Separator();
        for (unsigned scale = 1; scale <= 5; ++scale)
        {
            char label[] = "1X", shortcut[] = "Ctrl+1";
            label[0] = shortcut[5] = static_cast<char>('0' + scale);
            if (ImGui::MenuItem(label, shortcut, std::abs(windowScale - scale) < 0.01f))
                selection.windowScale = scale;
        }
        ImGui::Separator();
        drawFullscreenResolutionMenu(window, fullscreen);
        if (ImGui::MenuItem("Fullscreen Stretched"))
            selection.fullscreen = FullscreenMode::Stretched;
        if (ImGui::MenuItem("Fullscreen", "Ctrl+F ou Alt+Enter"))
            selection.fullscreen = FullscreenMode::Proportional;
        ImGui::Separator();
        const bool bilinear = settings.scaleMode == SDL_SCALEMODE_LINEAR;
        if (ImGui::MenuItem("Bilinear Filter", nullptr, bilinear))
            settings.scaleMode = bilinear ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR;
        const bool pixelArt = settings.scaleMode == SDL_SCALEMODE_PIXELART;
        if (ImGui::MenuItem("PixelArt", nullptr, pixelArt))
            settings.scaleMode = pixelArt ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_PIXELART;
        if (ImGui::MenuItem("Smooth Dithering", nullptr, &settings.ditheringFilter, static_cast<bool>(setDitheringFilter)))
            setDitheringFilter(settings.ditheringFilter);
        if (ImGui::MenuItem("Enable Transparency", nullptr, &settings.transparencyFilter, static_cast<bool>(setTransparencyFilter)))
            setTransparencyFilter(settings.transparencyFilter);
        if (ImGui::MenuItem("Enable Sprites Transparency", nullptr, &settings.spriteTransparencyFilter, static_cast<bool>(setSpriteTransparencyFilter)))
            setSpriteTransparencyFilter(settings.spriteTransparencyFilter);
        ImGui::Separator();
        ImGui::MenuItem("Scanlines", nullptr, &settings.scanlinesEnabled);
        if (ImGui::BeginMenu("Scanline Levels", settings.scanlinesEnabled))
        {
            for (unsigned level = 5; level <= 25; level += 5)
            {
                const auto label = std::to_string(level) + "%";
                if (ImGui::MenuItem(label.c_str(), nullptr, settings.scanlineLevel == level))
                    settings.scanlineLevel = level;
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        const bool layersConfigurable = static_cast<bool>(setRenderLayers);
        auto &layers = settings.renderLayers;
        bool layersChanged = ImGui::MenuItem("Render Sprites", nullptr, &layers.sprites, layersConfigurable);
        layersChanged |= ImGui::MenuItem("Render Layer 1", nullptr, &layers.planeA, layersConfigurable);
        ImGui::SetItemTooltip("Plane A");
        layersChanged |= ImGui::MenuItem("Render Layer 2", nullptr, &layers.planeB, layersConfigurable);
        ImGui::SetItemTooltip("Plane B");
        layersChanged |= ImGui::MenuItem("Render Layer 3", nullptr, &layers.window, layersConfigurable);
        ImGui::SetItemTooltip("Window Plane");
        if (layersChanged)
            setRenderLayers(layers);
#ifdef _WIN32
        ImGui::Separator();
        if (ImGui::BeginMenu("Shaders"))
        {
            for (const auto &option : {std::pair<DisplayShader, const char *>{DisplayShader::None, "None"},
                                       {DisplayShader::Gauss, "Gauss Scanlines"},
                                       {DisplayShader::HQ2, "HQ2"},
                                       {DisplayShader::CRT, "CRT"},
                                       {DisplayShader::CRT3D, "CRT 3D"},
                                       {DisplayShader::ScaleFX, "ScaleFX"}})
                if (ImGui::MenuItem(option.second, nullptr, settings.shader == option.first))
                    settings.shader = option.first;
            ImGui::EndMenu();
        }
#endif
        ImGui::EndMenu();
        return selection;
    }
}
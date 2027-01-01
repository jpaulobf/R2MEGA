#pragma once

#include "Window/Window.h"
#include <imgui_internal.h>
#include <stdexcept>
#include <string>

namespace R2MEGA::Tests
{
    inline ImGuiWindow *openOption(Window::Window &window, const char *label)
    {
        auto *bar = ImGui::FindWindowByName("##MainMenuBar");
        if (!bar)
            throw std::runtime_error("Missing menu bar");
        ImGui::ActivateItemByID(ImHashStr("Options", 0, ImHashStr("##MenuBar", 0, bar->ID)));
        window.render();
        auto *options = ImGui::FindWindowByName("###Menu_00");
        if (!options || !options->Active)
            throw std::runtime_error("Options menu did not open");
        ImGui::ActivateItemByID(options->GetID(label));
        window.render();
        auto *menu = ImGui::FindWindowByName("###Menu_01");
        if (!menu || !menu->Active)
            throw std::runtime_error(std::string(label) + " menu did not open");
        return menu;
    }
}
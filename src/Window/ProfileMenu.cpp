#include "ProfileMenu.h"
#include <imgui.h>

namespace R2MEGA::Window
{
    ProfileCommand drawProfileMenu(const ProfileStore &store, const std::filesystem::path &gamePath)
    {
        ProfileCommand command;
        if (!ImGui::BeginMenu("Profiles"))
            return command;
        for (const bool game : {false, true})
        {
            if (!ImGui::BeginMenu(game ? "Game Profile" : "Emulator Profile"))
                continue;
            const auto path = game ? gamePath : store.emulatorPath();
            std::error_code error;
            const bool exists = !path.empty() && std::filesystem::exists(path, error);
            const bool automatic = game ? store.preferences().game : store.preferences().emulator;
            if (ImGui::MenuItem(game ? "Save Game Profile" : "Save Profile",
                                game ? "Ctrl+Shift+G" : "Ctrl+Shift+E", false, !path.empty()))
                command = {ProfileAction::Save, game};
            if (ImGui::MenuItem(game ? "Restore Game Profile" : "Restore Profile", nullptr, false, exists))
                command = {ProfileAction::Restore, game};
            if (ImGui::MenuItem(game ? "Auto-Restore Game Profile" : "Auto-Restore Emulator Profile",
                                nullptr, automatic, game || exists || automatic))
                command = {ProfileAction::ToggleAuto, game};
            if (ImGui::MenuItem(game ? "Delete Game Profile" : "Delete Profile", nullptr, false, exists))
                command = {ProfileAction::Delete, game};
            if (!game)
            {
                ImGui::Separator();
                if (ImGui::MenuItem("Restore Factory Defaults"))
                    command = {ProfileAction::Defaults, false};
            }
            ImGui::EndMenu();
        }
        ImGui::EndMenu();
        return command;
    }
}
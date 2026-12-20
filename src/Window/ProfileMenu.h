#pragma once
#include "ProfileStore.h"

namespace R2MEGA::Window
{
    enum class ProfileAction
    {
        None,
        Save,
        Restore,
        ToggleAuto,
        ToggleState,
        Defaults,
        Delete
    };

    struct ProfileCommand
    {
        ProfileAction action = ProfileAction::None;
        bool game = false;
    };

    ProfileCommand drawProfileMenu(const ProfileStore &store, const std::filesystem::path &gamePath);
}
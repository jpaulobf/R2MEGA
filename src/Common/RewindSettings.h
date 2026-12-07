#pragma once

namespace R2MEGA::Common
{
    enum class RewindLevel
    {
        Light,
        Normal,
        Precise
    };

    struct RewindSettings
    {
        bool enabled = false;
        RewindLevel level = RewindLevel::Normal;
    };
}
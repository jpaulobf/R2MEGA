#pragma once

#include <SDL3/SDL.h>
#include <vector>

namespace R2MEGA::Window
{
    enum class FullscreenMode
    {
        Off,
        Proportional,
        Stretched
    };

    class FullscreenController
    {
    public:
        FullscreenMode mode() const { return mode_; }
        SDL_Point resolution() const { return resolution_; }
        void selectResolution(SDL_Point resolution) { resolution_ = resolution; }

        static std::vector<SDL_Point> availableResolutions(SDL_Window *window);
        bool setMode(SDL_Window *window, FullscreenMode mode);

    private:
        bool enter(SDL_Window *window);

        FullscreenMode mode_ = FullscreenMode::Off;
        SDL_Point resolution_{};
    };
}
#include "Window/FullscreenController.h"
#include <cstdio>
#include <memory>

namespace R2MEGA::Window
{
    std::vector<SDL_Point> FullscreenController::availableResolutions(SDL_Window *window)
    {
        const auto display = SDL_GetDisplayForWindow(window);
        const auto *desktop = SDL_GetDesktopDisplayMode(display);
        int count = 0;
        const std::unique_ptr<SDL_DisplayMode *, decltype(&SDL_free)> modes(
            SDL_GetFullscreenDisplayModes(display, &count), SDL_free);

        std::vector<SDL_Point> resolutions;
        for (int i = 0; i < count; ++i)
        {
            const auto &mode = *modes.get()[i];
            // O SDL ordena os modos por largura e altura antes do formato e da frequência.
            if ((!resolutions.empty() && resolutions.back().x == mode.w && resolutions.back().y == mode.h) ||
                (desktop && desktop->w == mode.w && desktop->h == mode.h))
                continue;

            resolutions.push_back({mode.w, mode.h});
        }
        return resolutions;
    }

    bool FullscreenController::enter(SDL_Window *window)
    {
        if (resolution_.x)
        {
            const auto display = SDL_GetDisplayForWindow(window);
            const auto *desktop = SDL_GetDesktopDisplayMode(display);
            SDL_DisplayMode exclusive{};
            if (!(desktop && desktop->w == resolution_.x && desktop->h == resolution_.y) &&
                SDL_GetClosestFullscreenDisplayMode(display, resolution_.x, resolution_.y, 0, true, &exclusive) &&
                exclusive.w == resolution_.x && exclusive.h == resolution_.y &&
                SDL_SetWindowFullscreenMode(window, &exclusive) && SDL_SetWindowFullscreen(window, true))
                return true;

            resolution_ = {};
        }
        return SDL_SetWindowFullscreenMode(window, nullptr) && SDL_SetWindowFullscreen(window, true);
    }

    bool FullscreenController::setMode(SDL_Window *window, FullscreenMode mode)
    {
        const bool leaving = mode == FullscreenMode::Off;
        if (!(leaving ? SDL_SetWindowFullscreen(window, false) : enter(window)))
        {
            std::fprintf(stderr, "R2MEGA: Não foi possível %s ecrã inteiro: %s\n",
                         leaving ? "sair do" : "entrar em", SDL_GetError());
            return false;
        }
        if (!SDL_SyncWindow(window))
            std::fprintf(stderr, "R2MEGA: Não foi possível sincronizar o ecrã inteiro: %s\n", SDL_GetError());
        if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN))
            mode_ = FullscreenMode::Off;
        else if (!leaving)
            mode_ = mode;
        return true;
    }
}
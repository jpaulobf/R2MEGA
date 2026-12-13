#pragma once

#include "Core/CPU/Moto68000/Disassembler.h"
#include "Core/CPU/Moto68000/Moto68000.h"
#include <memory>
#include <vector>

#include <SDL3/SDL.h>

namespace R2MEGA::Window
{
    struct DebugView
    {
        Core::Moto68000::State cpu;
        std::uint32_t usp = 0, ssp = 0;
        bool available = false, running = false, paused = false, pausePending = false;
        bool halted = false, stopped = false;
        std::string message;
        std::vector<std::uint32_t> breakpoints;
    };

    struct DebugCallbacks
    {
        std::function<void(bool)> setOpen;
        std::function<DebugView()> view;
        Core::InstructionReader read;
        std::function<void(bool)> pause;
        std::function<void()> step;
        std::function<void(std::uint32_t)> toggleBreakpoint;
        std::function<void()> clearBreakpoints;
    };

    class DebugWindow
    {
    public:
        DebugWindow(SDL_Window *parent, const DebugCallbacks &callbacks);
        ~DebugWindow();
        bool isOpen() const;
        void open();
        void close();
        void setParent(SDL_Window *parent);
        void snapToParent();
        bool processEvent(const SDL_Event &event);
        void render();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
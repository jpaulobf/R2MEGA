#include "DebugWindow.h"
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlrenderer3.h>
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <stdexcept>

namespace R2MEGA::Window
{
    struct DebugWindow::Impl
    {
        SDL_Window *parent;
        const DebugCallbacks &callbacks;
        SDL_Window *window = nullptr;
        SDL_Renderer *renderer = nullptr;
        ImGuiContext *context = nullptr;
        bool platformReady = false, rendererReady = false;
        char address[7] = "000000";
        std::optional<std::uint32_t> listingAddress;

        Impl(SDL_Window *parent, const DebugCallbacks &callbacks) : parent(parent), callbacks(callbacks) {}
    };

    DebugWindow::DebugWindow(SDL_Window *parent, const DebugCallbacks &callbacks)
        : impl_(std::make_unique<Impl>(parent, callbacks)) {}

    DebugWindow::~DebugWindow() { close(); }
    bool DebugWindow::isOpen() const { return impl_->window != nullptr; }

    void DebugWindow::open()
    {
        auto &s = *impl_;
        if (isOpen())
            return;
        auto *previous = ImGui::GetCurrentContext();
        s.window = SDL_CreateWindow("R2MEGA - Disassembler", 560, 600,
                                    SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN);
        if (!s.window)
            throw std::runtime_error(SDL_GetError());
        try
        {
            s.renderer = SDL_CreateRenderer(s.window, nullptr);
            if (!s.renderer)
                throw std::runtime_error(SDL_GetError());
            s.context = ImGui::CreateContext();
            ImGui::SetCurrentContext(s.context);
            ImGui::GetIO().IniFilename = nullptr;
            ImGui::StyleColorsDark();
            const auto scale = std::max(1.0f, SDL_GetWindowDisplayScale(s.parent));
            ImGui::GetStyle().ScaleAllSizes(scale);
            ImGui::GetStyle().FontScaleDpi = scale;
            s.platformReady = ImGui_ImplSDL3_InitForSDLRenderer(s.window, s.renderer);
            s.rendererReady = s.platformReady && ImGui_ImplSDLRenderer3_Init(s.renderer);
            if (!s.rendererReady)
                throw std::runtime_error("Unable to initialize the disassembler renderer.");
            ImGui::SetCurrentContext(previous);
            s.listingAddress.reset();
            snapToParent();
            SDL_ShowWindow(s.window);
            snapToParent();
        }
        catch (...)
        {
            ImGui::SetCurrentContext(previous);
            close();
            throw;
        }
        if (s.callbacks.setOpen)
            s.callbacks.setOpen(true);
    }

    void DebugWindow::close()
    {
        auto &s = *impl_;
        if (!s.window)
            return;
        const bool wasReady = s.rendererReady;
        auto *previous = ImGui::GetCurrentContext();
        if (s.context)
        {
            ImGui::SetCurrentContext(s.context);
            if (s.rendererReady)
                ImGui_ImplSDLRenderer3_Shutdown();
            if (s.platformReady)
                ImGui_ImplSDL3_Shutdown();
            ImGui::DestroyContext(s.context);
            ImGui::SetCurrentContext(previous == s.context ? nullptr : previous);
        }
        if (s.renderer)
            SDL_DestroyRenderer(s.renderer);
        SDL_DestroyWindow(s.window);
        s.window = nullptr;
        s.renderer = nullptr;
        s.context = nullptr;
        s.platformReady = s.rendererReady = false;
        if (wasReady && s.callbacks.setOpen)
            s.callbacks.setOpen(false);
    }

    void DebugWindow::setParent(SDL_Window *parent)
    {
        impl_->parent = parent;
    }

    void DebugWindow::snapToParent()
    {
        auto &s = *impl_;
        if (!s.window || (SDL_GetWindowFlags(s.parent) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MINIMIZED)))
            return;
        int x = 0, y = 0, width = 0, mainTop = 0, mainRight = 0, debugTop = 0, debugLeft = 0;
        if (!SDL_GetWindowPosition(s.parent, &x, &y) || !SDL_GetWindowSize(s.parent, &width, nullptr))
            return;
        SDL_GetWindowBordersSize(s.parent, &mainTop, nullptr, nullptr, &mainRight);
        SDL_GetWindowBordersSize(s.window, &debugTop, &debugLeft, nullptr, nullptr);
        const int targetX = x + width + mainRight + 1 + debugLeft;
        const int targetY = y - mainTop + debugTop;
        int currentX = 0, currentY = 0;
        if (!SDL_GetWindowPosition(s.window, &currentX, &currentY) || currentX != targetX || currentY != targetY)
            SDL_SetWindowPosition(s.window, targetX, targetY);
    }

    bool DebugWindow::processEvent(const SDL_Event &event)
    {
        auto &s = *impl_;
        if (!s.window || SDL_GetWindowFromEvent(&event) != s.window)
            return false;
        if (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            close();
        else
        {
            if (event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED)
                snapToParent();
            auto *previous = ImGui::GetCurrentContext();
            ImGui::SetCurrentContext(s.context);
            ImGui_ImplSDL3_ProcessEvent(&event);
            ImGui::SetCurrentContext(previous);
        }
        return true;
    }

    void DebugWindow::render()
    {
        auto &s = *impl_;
        if (!s.window || (SDL_GetWindowFlags(s.window) & SDL_WINDOW_MINIMIZED))
            return;
        auto *previous = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(s.context);
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        const auto *viewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->WorkPos);
        ImGui::SetNextWindowSize(viewport->WorkSize);
        if (ImGui::Begin("Disassembler", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove))
        {
            const auto view = s.callbacks.view ? s.callbacks.view() : DebugView{};
            if (!view.available)
                ImGui::TextUnformatted("Load a ROM to disassemble 68000 instructions.");
            else
            {
                ImGui::BeginDisabled(!view.running || view.pausePending);
                if (ImGui::Button(view.paused ? "Continue" : "Pause") && s.callbacks.pause)
                    s.callbacks.pause(!view.paused);
                ImGui::SameLine();
                ImGui::BeginDisabled(!view.paused || view.halted);
                if (ImGui::Button("Step instruction") && s.callbacks.step)
                    s.callbacks.step();
                ImGui::EndDisabled();
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::TextUnformatted(view.halted ? "CPU halted" : !view.running   ? "Emulation stopped"
                                                                : view.pausePending ? "Pausing..."
                                                                : view.paused       ? "Paused"
                                                                : view.stopped      ? "CPU waiting for interrupt"
                                                                                    : "Running");
                if (!view.message.empty())
                    ImGui::TextWrapped("%s", view.message.c_str());

                const auto &cpu = view.cpu;
                const auto pc = cpu.pc & 0xffffff;
                ImGui::SeparatorText("Motorola 68000");
                ImGui::Text("PC %08X   SR %04X   IPL mask %u   %c%c%c%c%c", cpu.pc, unsigned(cpu.sr), unsigned((cpu.sr >> 8) & 7),
                            cpu.sr & 16 ? 'X' : '-', cpu.sr & 8 ? 'N' : '-', cpu.sr & 4 ? 'Z' : '-',
                            cpu.sr & 2 ? 'V' : '-', cpu.sr & 1 ? 'C' : '-');
                for (unsigned i = 0; i < 8; i += 4)
                    ImGui::Text("D%u %08X   D%u %08X   D%u %08X   D%u %08X",
                                i, cpu.data[i], i + 1, cpu.data[i + 1], i + 2, cpu.data[i + 2], i + 3, cpu.data[i + 3]);
                for (unsigned i = 0; i < 8; i += 4)
                    ImGui::Text("A%u %08X   A%u %08X   A%u %08X   A%u %08X",
                                i, cpu.address[i], i + 1, cpu.address[i + 1], i + 2, cpu.address[i + 2], i + 3, cpu.address[i + 3]);
                ImGui::Text("USP %08X   SSP %08X", view.usp, view.ssp);
                ImGui::Text("Cycles %llu   Instructions %llu", static_cast<unsigned long long>(cpu.cycles),
                            static_cast<unsigned long long>(cpu.instructions));

                ImGui::Separator();
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
                const bool go = ImGui::InputTextWithHint("##address", "Hex address", s.address, sizeof s.address,
                                                         ImGuiInputTextFlags_CharsHexadecimal | ImGuiInputTextFlags_CharsUppercase |
                                                             ImGuiInputTextFlags_EnterReturnsTrue);
                std::uint32_t address = 0;
                const auto *end = s.address + std::strlen(s.address);
                const auto parsed = std::from_chars(s.address, end, address, 16);
                const bool validAddress = parsed.ec == std::errc{} && parsed.ptr == end && !(address & 1);
                ImGui::SameLine();
                ImGui::BeginDisabled(!validAddress);
                if (ImGui::Button("Go") || (go && validAddress))
                    s.listingAddress = address;
                ImGui::SameLine();
                if (ImGui::Button("Toggle breakpoint") && s.callbacks.toggleBreakpoint)
                    s.callbacks.toggleBreakpoint(address);
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Follow PC"))
                    s.listingAddress.reset();
                ImGui::SetNextItemWidth(ImGui::GetFontSize() * 12);
                const auto breakpointLabel = "Breakpoints (" + std::to_string(view.breakpoints.size()) + ")";
                if (ImGui::BeginCombo("##breakpoints", breakpointLabel.c_str()))
                {
                    if (view.breakpoints.empty())
                        ImGui::TextDisabled("Click an instruction to add a breakpoint.");
                    for (const auto breakpoint : view.breakpoints)
                    {
                        char label[7];
                        std::snprintf(label, sizeof label, "%06X", breakpoint);
                        if (ImGui::Selectable(label))
                        {
                            std::memcpy(s.address, label, sizeof label);
                            s.listingAddress = breakpoint;
                        }
                    }
                    ImGui::EndCombo();
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(view.breakpoints.empty());
                if (ImGui::Button("Clear breakpoints") && s.callbacks.clearBreakpoints)
                    s.callbacks.clearBreakpoints();
                ImGui::EndDisabled();

                if (s.callbacks.read && ImGui::BeginTable("instructions", 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY))
                {
                    const auto fontSize = ImGui::GetFontSize();
                    ImGui::TableSetupColumn("Address", ImGuiTableColumnFlags_WidthFixed, fontSize * 6);
                    ImGui::TableSetupColumn("Words", ImGuiTableColumnFlags_WidthFixed, fontSize * 14);
                    ImGui::TableSetupColumn("Instruction", ImGuiTableColumnFlags_WidthFixed, fontSize * 24);
                    ImGui::TableSetupScrollFreeze(0, 1);
                    ImGui::TableHeadersRow();
                    auto cursor = s.listingAddress.value_or(pc);
                    for (int i = 0; i < 96; ++i)
                    {
                        const auto disassembled = Core::disassemble68000(cursor, s.callbacks.read);
                        const bool breakpoint = std::binary_search(view.breakpoints.begin(), view.breakpoints.end(), cursor);
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn();
                        char label[32];
                        std::snprintf(label, sizeof label, "%c%c %06X###row%d", cursor == pc ? '>' : ' ',
                                      breakpoint ? '*' : ' ', cursor, i);
                        if (ImGui::Selectable(label, cursor == pc, ImGuiSelectableFlags_SpanAllColumns) && !(cursor & 1) &&
                            s.callbacks.toggleBreakpoint)
                            s.callbacks.toggleBreakpoint(cursor);
                        ImGui::SetItemTooltip("Click to toggle the breakpoint");
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(disassembled.words.c_str());
                        ImGui::TableNextColumn();
                        ImGui::TextUnformatted(disassembled.text.c_str());
                        cursor = disassembled.next;
                    }
                    ImGui::EndTable();
                }
            }
        }
        ImGui::End();
        ImGui::Render();
        const auto &io = ImGui::GetIO();
        SDL_SetRenderScale(s.renderer, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        SDL_SetRenderDrawColor(s.renderer, 25, 25, 25, 255);
        SDL_RenderClear(s.renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), s.renderer);
        SDL_RenderPresent(s.renderer);
        ImGui::SetCurrentContext(previous);
    }
}
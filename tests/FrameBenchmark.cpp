// Windows x64. Execute em diretório separado dos perfis do emulador.
#define NOMINMAX
#include "Core/Board.h"
#include "Common/Hash.h"
#include "Systems/VDPGPU.h"
#include "Systems/EmulationWorker.h"
#include "Window/Window.h"
#include <imgui_internal.h>
#include <windows.h>
#include <atomic>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

using namespace R2MEGA;

namespace
{
    using State = std::vector<std::uint8_t>;
    using App = Window::Window;
    constexpr int frames = 240;
    int warmup = 960; // Sonic (USA, Europe): Green Hill após Start e a apresentação da fase.
    bool idle = false;
    DWORD_PTR workerMask = 0;

    void require(bool valid, const char *why)
    {
        if (!valid)
            throw std::runtime_error(why);
    }

    void bindThread(DWORD_PTR mask)
    {
        if (mask && !SetThreadAffinityMask(GetCurrentThread(), mask))
            throw std::runtime_error("invalid affinity");
    }

    void advance(Core::Board &board, int frame, std::vector<float> &audio)
    {
        using Pad = Core::ControllerInput;
        unsigned buttons = 0;
        if (!idle)
        {
            if (frame >= 640 && frame < 646)
                buttons = Pad::Start;
            if (frame >= 840)
                buttons = Pad::Right | (frame % 70 < 13 ? Pad::C : 0);
        }
        board.setControllerButtons(0, buttons);
        unsigned remaining = Core::VDP::masterCyclesPerLine * Core::VDP::linesPerFrame;
        while (remaining)
            board.advanceToM68KEdge(remaining);
        require(!board.m68k().halted(), "68000 halted");
        board.takeAudio(audio);
    }

    void verify(const Core::Board &source, const State &state)
    {
        auto cpu = source.restoredState(state);
        auto direct = source.restoredState(state);
        direct->deferComposition(true);
        Systems::VDPGPU gpu;
        if (!gpu.initialize())
            throw std::runtime_error(SDL_GetError());
        std::vector<float> a, b, pcm;
        unsigned changes = 0;
        auto previous = cpu->vdp().pixels();
        for (int f = warmup; f < warmup + frames; ++f)
        {
            advance(*cpu, f, a);
            advance(*direct, f, b);
            require(a == b, "different audio");
            pcm.insert(pcm.end(), a.begin(), a.end());
            const auto &pixels = cpu->vdp().pixels();
            changes += pixels != previous;
            previous = pixels;
            auto *raster = direct->deferComposition(true);
            require(raster && gpu.verify(*raster, pixels.data(), {cpu->vdp().visibleWidth()}) &&
                        !gpu.mismatches(),
                    "GPU pixel mismatch");
        }
        require(changes && !pcm.empty(), "empty workload");
        require(cpu->saveState() == direct->saveState(), "different machine state");
        std::cout << frames << " frames match, " << changes << " changes, PCM floats=" << pcm.size()
                  << " hash=" << std::hex << Common::fnv1a64(reinterpret_cast<const std::uint8_t *>(pcm.data()), pcm.size() * sizeof(float)) << std::dec << std::endl;
    }

    void sample(const Core::Board &source, const State &state, bool gpu, int runs)
    {
        std::vector<std::uintptr_t> addresses;
        std::atomic<bool> stop{false}, active{false};
        HANDLE thread = nullptr;
        require(DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &thread,
                                THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, 0),
                "thread handle");
        const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
        // O analisador usa endereços relativos ao início do executável.
        timeBeginPeriod(1);
        std::thread sampler([&]
                            {
            while (!stop)
            {
                Sleep(1);
                if (!active)
                    continue;
                CONTEXT ctx{};
                ctx.ContextFlags = CONTEXT_CONTROL;
                if (SuspendThread(thread) == DWORD(-1))
                    continue;
                const bool valid = GetThreadContext(thread, &ctx);
                ResumeThread(thread);
                if (valid)
                    addresses.push_back(ctx.Rip - base);
            } });
        std::exception_ptr failure;
        try
        {
            for (int i = 0; i < runs; ++i)
            {
                auto board = source.restoredState(state);
                std::vector<float> audio;
                board->deferComposition(gpu);
                for (int f = warmup; f < warmup + frames; ++f)
                {
                    active = true;
                    advance(*board, f, audio);
                    active = false;
                    board->deferComposition(gpu);
                }
            }
        }
        catch (...)
        {
            failure = std::current_exception();
        }
        stop = true;
        sampler.join();
        timeEndPeriod(1);
        CloseHandle(thread);
        if (failure)
            std::rethrow_exception(failure);
        std::ofstream out(gpu ? "gpu.pc" : "cpu.pc");
        for (auto pc : addresses)
            out << std::hex << pc << '\n';
        require(out.good() && !addresses.empty(), "sampling failed");
        std::cout << (gpu ? "GPU" : "CPU") << " samples=" << addresses.size() << std::endl;
    }

    void benchmark(const Core::Board &source, const State &state, bool gpu, int run,
                   State &reference, std::ostream &first, std::ostream *steady)
    {
        auto board = source.restoredState(state);
        bool direct = false;
        App::EmulationCallbacks callbacks;
        callbacks.raster = [&](bool enabled)
        {
            direct = enabled;
            return board->deferComposition(enabled);
        };
        App window({}, [&]
                   { return board->vdp().pixels().data(); }, []
                   { return true; }, [&]
                   {
            App::VideoStatus status;
            status.width = board->vdp().visibleWidth();
            return status; }, {}, std::move(callbacks));
        window.open();
        const auto pump = [&]
        {
            require(window.processEvents(), "benchmark window closed");
            require(!window.synchronizeVSync(true), "VSync still active");
        };
        pump();
        window.render();
        if (gpu)
        {
            auto *bar = ImGui::FindWindowByName("##MainMenuBar");
            require(bar, "missing menu bar");
            ImGui::ActivateItemByID(ImHashStr("Display", 0, ImHashStr("##MenuBar", 0, bar->ID)));
            window.render();
            auto *menu = ImGui::FindWindowByName("###Menu_00");
            require(menu && menu->Active, "missing Display menu");
            ImGui::ActivateItemByID(menu->GetID("Render with GPU"));
            window.render();
        }
        for (int i = 0; i < 20; ++i)
        {
            pump();
            window.render();
        }
        require(gpu == direct, "renderer unavailable");
        auto *native = SDL_GetWindowFromID(static_cast<SDL_WindowID>(reinterpret_cast<intptr_t>(
            ImGui::GetMainViewport()->PlatformHandle)));
        auto *renderer = SDL_GetRenderer(native);
        require(renderer, "renderer missing");
        const std::string driver = SDL_GetRendererName(renderer);
        require(driver == (gpu ? SDL_GPU_RENDERER : "direct3d11"), "expected GPU or Direct3D 11");
        if (gpu && run == 1)
        {
            auto *device = SDL_GetGPURendererDevice(renderer);
            require(device, "GPU device missing");
            std::cout << SDL_GetGPUDeviceDriver(device) << " "
                      << SDL_GetStringProperty(SDL_GetGPUDeviceProperties(device), SDL_PROP_GPU_DEVICE_NAME_STRING, "unknown")
                      << std::endl;
        }
        Systems::EmulationWorker worker;
        worker.submit(std::packaged_task<void()>([]
                                                 { bindThread(workerMask); }))
            .get();
        const auto measure = [&](std::ostream &out, bool replay)
        {
            std::vector<float> audio;
            struct Row
            {
                Uint64 total, core, prepare, render, present;
            };
            std::vector<Row> rows;
            rows.reserve(frames);
            for (int f = warmup; f < warmup + frames; ++f)
            {
                const auto start = SDL_GetTicksNS();
                pump();
                Uint64 release = 0, elapsed = 0;
                std::uint64_t present = 0;
                std::future<void> job;
                try
                {
                    window.render([&]
                                  {
                        release = SDL_GetTicksNS();
                        job = worker.submit(std::packaged_task<void()>([&]
                        {
                            const auto t = SDL_GetTicksNS();
                            advance(*board, f, audio);
                            elapsed = SDL_GetTicksNS() - t;
                        })); }, &present);
                }
                catch (...)
                {
                    if (job.valid())
                        job.wait();
                    throw;
                }
                const auto rendered = SDL_GetTicksNS();
                require(job.valid(), "worker not started");
                job.get();
                const auto end = SDL_GetTicksNS();
                require(gpu == direct, "renderer changed during benchmark");
                rows.push_back({end - start, elapsed, release - start, rendered - release, present});
            }
            auto result = board->saveState();
            if (reference.empty())
                reference = result;
            require(reference == result, "non-deterministic machine state");
            double total = 0;
            for (auto r : rows)
            {
                total += r.total;
                out << run << ',' << driver << ',' << r.total / 1e6 << ',' << r.core / 1e6 << ','
                    << r.prepare / 1e6 << ',' << r.render / 1e6 << ',' << r.present / 1e6 << '\n';
            }
            out.flush();
            std::cout << run << ' ' << driver << (replay ? " replay" : "") << " ms/frame=" << total / frames / 1e6
                      << " state=" << std::hex << Common::fnv1a64(result) << std::dec << std::endl;
        };
        measure(first, false);
        if (steady)
        {
            // Repete os mesmos comandos na janela existente, sem recriar a thread ou o renderer.
            board = source.restoredState(state);
            measure(*steady, true);
        }
    }
}

int main(int argc, char **argv)
{
    try
    {
        if (argc > 4 && std::string(argv[argc - 1]) == "--idle")
        {
            idle = true;
            warmup = 540;
            --argc;
        }
        require(argc == 4 || argc == 6, "frame_benchmark ROM bench|paired|sample|verify runs [mainCPU workerCPU] [--idle]");
        const std::string mode = argv[2];
        if (argc == 6)
        {
            const unsigned mainCPU = std::stoul(argv[4]), workerCPU = std::stoul(argv[5]);
            require(mainCPU < 64 && workerCPU < 64 && mainCPU != workerCPU, "invalid processor pair");
            workerMask = DWORD_PTR(1) << workerCPU;
            bindThread(mode == "sample" ? workerMask : DWORD_PTR(1) << mainCPU);
        }
        const int runs = std::stoi(argv[3]);
        require(runs > 0, "positive runs required");
        auto board = std::make_unique<Core::Board>();
        board->insertCartridge(Core::Cartridge::load(std::filesystem::u8path(argv[1])));
        board->setSpriteUnlimited(true);
        std::cout << board->cartridge().romName() << " " << std::hex << Common::fnv1a64(board->cartridge().rom())
                  << std::dec << " warmup=" << warmup << std::endl;
        std::vector<float> audio;
        for (int f = 0; f < warmup; ++f)
            advance(*board, f, audio);
        const auto state = board->saveState();
        if (mode == "verify")
        {
            require(SDL_Init(SDL_INIT_VIDEO), "SDL video unavailable");
            verify(*board, state);
            SDL_Quit();
        }
        else if (mode == "sample")
        {
            for (bool gpu : {false, true})
                sample(*board, state, gpu, runs);
        }
        else
        {
            const bool paired = mode == "paired";
            require(mode == "bench" || paired, "invalid command");
            const auto openCsv = [](const char *name)
            {
                std::ofstream stream(name);
                stream.exceptions(std::ios::failbit | std::ios::badbit);
                stream << "run,driver,total,core,prepare,render,present\n";
                return stream;
            };
            auto out = openCsv("frames.csv");
            std::ofstream steady;
            if (paired)
                steady = openCsv("steady.csv");
            State reference;
            for (int i = 1; i <= runs; ++i)
            {
                const bool gpuFirst = i % 2 == 0;
                benchmark(*board, state, gpuFirst, i, reference, out, paired ? &steady : nullptr);
                benchmark(*board, state, !gpuFirst, i, reference, out, paired ? &steady : nullptr);
            }
        }
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
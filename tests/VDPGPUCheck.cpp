#include "Core/Board.h"
#include "VDPFilterScenes.h"
#include "Systems/VDPGPU.h"
#include "Systems/EmulationWorker.h"
#include "Window/Window.h"
#include <imgui_internal.h>
#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <string_view>
#include <stdexcept>

using namespace R2MEGA;

static void run(Core::Board &board, unsigned remaining)
{
    while (remaining)
        board.advanceToM68KEdge(remaining);
    std::vector<float> audio;
    board.takeAudio(audio);
}

static void packedRows(Systems::VDPGPU &gpu)
{
    using Raster = Core::VideoRaster;
    auto raster = std::make_unique<Raster>();
    auto pixels = std::make_unique<Core::VDP::Pixels>();
    for (unsigned w : {256u, 320u})
    {
        pixels->fill(0xff123456);
        for (auto &row : raster->lines)
        {
            row.count = w;
            row.flags = 3 << 8;
            row.palette[3] = 0x123456;
            row.dots.fill(0);
        }
        const auto before = gpu.uploadedBytes();
        if (!gpu.verify(*raster, pixels->data(), {w}) || gpu.mismatches())
            throw std::runtime_error("Repeated row mismatch");
        const auto expected = 24 * Raster::Height + sizeof(Raster::Palette) +
                              2 * (w / 16 + 1) * sizeof(Raster::Pair) + w;
        if (gpu.uploadedBytes() - before != expected)
            throw std::runtime_error("Repeated rows were not shared");

        // Exercise all prefix alignments, fully CPU-composed lines and changes
        // of flags that must not prevent sharing the same packed dot data.
        for (unsigned y = 0; y < Raster::Height; ++y)
        {
            auto &row = raster->lines[y];
            row.count = y % 8 == 0 ? 0 : w - (y % 6);
            row.flags = (3 + (y & 1)) << 8;
            row.palette[4] = 0xfedcba;
            for (unsigned x = 0; x < w; ++x)
            {
                auto &raw = raster->fallback[y][x];
                raw = 0xff000000u | (x << 8) | y;
                (*pixels)[y * Raster::Width + x] = x < row.count ? 0xff000000u | row.palette[row.flags >> 8] : raw;
            }
        }
        if (!gpu.verify(*raster, pixels->data(), {w}) || gpu.mismatches())
            throw std::runtime_error("Unaligned prefix or CPU suffix mismatch");
    }
}

static void filterScenes(Systems::VDPGPU &gpu)
{
    for (auto setup : {setupBackgroundDithering, setupSparseBackgroundDithering, setupPairedBackgroundDithering,
                       setupCheckerboardTransparency, setupPairedTransparency, setupSparseTransparencyGradient})
        for (unsigned effects : {1u, 2u, 3u, 4u, 5u, 6u, 7u})
        {
            auto cpu = std::make_unique<VDP>();
            auto direct = std::make_unique<VDP>();
            const bool smooth = effects & 1;
            for (auto *vdp : {cpu.get(), direct.get()})
            {
                vdp->reset();
                if (effects & 6)
                    vdp->beginTransparencyCapture(effects & 2, effects & 4);
                setup(*vdp);
            }
            direct->deferComposition(true, smooth);
            for (unsigned mode : {0u, 1u, 8u, 9u})
            {
                for (auto *vdp : {cpu.get(), direct.get()})
                {
                    setRegister(*vdp, 12, mode);
                    if (mode == 9)
                    {
                        while (vdp->cycleInLine() < 1100)
                            vdp->clock();
                        writeCram(*vdp, 1, 0x00ee);
                    }
                    clockFrame(*vdp);
                }
                auto *raster = direct->deferComposition(true, smooth);
                const auto &expected = cpu->transparencyPixels(smooth);
                if (!raster || raster->transparencyReady != bool(effects & 2) ||
                    raster->spriteTransparencyReady != bool(effects & 4) ||
                    !gpu.verify(*raster, expected.data(), {cpu->visibleWidth(), 0, smooth}) || gpu.mismatches())
                    throw std::runtime_error("GPU filter mismatch");
                if (direct->transparencyPixels(smooth) != expected)
                    throw std::runtime_error("Filter reconstruction mismatch");
            }
        }
    std::puts("168 filter comparisons match");
}

static void scenes(Systems::VDPGPU &gpu)
{
    using VDP = Core::VDP;
    auto cpu = std::make_unique<VDP>();
    auto direct = std::make_unique<VDP>();
    for (auto *vdp : {cpu.get(), direct.get()})
    {
        vdp->reset();
        vdp->writeControl(0x8144);
        vdp->writeControl(0x8230);
        vdp->writeControl(0x8407);
        vdp->writeControl(0x8f02);
        vdp->writeControl(0x4000);
        vdp->writeControl(0);
        for (unsigned i = 0; i < 16; ++i)
            vdp->writeData(0x1234);
    }
    direct->deferComposition(true);
    for (unsigned mode : {0u, 1u, 8u, 9u})
    {
        for (auto *vdp : {cpu.get(), direct.get()})
        {
            vdp->writeControl(0x8c00 | mode);
            vdp->writeControl(0xc002);
            vdp->writeControl(0);
            vdp->writeData(0x00e0);
            const auto next = vdp->frame() + 1;
            while (vdp->cycleInLine() < 1800)
                vdp->clock();
            vdp->writeControl(0xc002);
            vdp->writeControl(0);
            vdp->writeData(0x000e);
            while (vdp->frame() < next)
                vdp->clock();
        }
        auto *raster = direct->deferComposition(true);
        auto pixels = cpu->pixels();
        if (!raster || !raster->lines[0].count || raster->lines[0].count > 200 ||
            raster->lines[1].count != cpu->visibleWidth() || pixels != direct->pixels())
            throw std::runtime_error("Partial line fallback or reconstruction failed");
        for (unsigned y = 1; y < VDP::height; y += 2)
            for (unsigned x = 0; x < VDP::width; ++x)
            {
                auto &c = pixels[y * VDP::width + x];
                const auto dim = [&](unsigned shift)
                { return (((c >> shift) & 255) * 75 / 100) << shift; };
                c = 0xff000000u | dim(16) | dim(8) | dim(0);
            }
        if (!gpu.verify(*raster, pixels.data(), {cpu->visibleWidth(), 25}) || gpu.mismatches())
            throw std::runtime_error("Scanline comparison failed");
    }
    // Interrupt a 16-dot group at every position, on and between dot edges.
    for (unsigned mode : {0u, 1u})
    {
        const auto period = mode ? VDP::h40MasterCyclesPerDot : VDP::masterCyclesPerDot;
        const auto start = VDP::masterCyclesPerLine - period * (mode ? VDP::width : VDP::h32Width);
        for (auto *vdp : {cpu.get(), direct.get()})
        {
            vdp->writeControl(0x8c00 | mode);
            for (unsigned y = 0; y < 32; ++y)
            {
                const auto stop = start + (48 + y % 16) * period + (y / 16);
                while (vdp->line() < y || vdp->cycleInLine() < stop)
                    vdp->clock();
                vdp->writeControl(0x8104);
                for (unsigned i = 0; i < period * 7; ++i)
                    vdp->clock();
                vdp->writeControl(0x8144);
            }
            while (vdp->line() < 33)
                vdp->clock();
        }
        auto *raster = direct->deferComposition(true);
        for (unsigned y = 0; y < 32; ++y)
            if (raster->lines[y].count != 48 + y % 16 + y / 16)
                throw std::runtime_error("Incorrect capture boundary");
        if (!gpu.verify(*raster, cpu->pixels().data(), {cpu->visibleWidth()}) ||
            gpu.mismatches() || direct->pixels() != cpu->pixels())
            throw std::runtime_error("Display change within capture group failed");
        for (auto *vdp : {cpu.get(), direct.get()})
            while (vdp->line())
                vdp->clock();
    }
    std::puts("H32/H40, shadow, CRAM, scanlines and group boundaries match");
}

static void checkRom(Systems::VDPGPU &gpu, const char *path)
{
    auto cpu = std::make_unique<Core::Board>();
    auto direct = std::make_unique<Core::Board>();
    auto cart = Core::Cartridge::load(path);
    cpu->insertCartridge(cart);
    direct->insertCartridge(std::move(cart));
    direct->deferComposition(true);
    constexpr unsigned ticks = Core::VDP::masterCyclesPerLine * Core::VDP::linesPerFrame;
    unsigned h32 = 0, h40 = 0;
    const auto initialBytes = gpu.uploadedBytes();
    for (unsigned frame = 0; frame < 360; ++frame)
    {
        if (frame == 180)
        {
            run(*cpu, ticks / 2 + 1344);
            run(*direct, ticks / 2 + 1344);
            auto a = cpu->saveState(), b = direct->saveState();
            if (a != b)
            {
                auto i = std::mismatch(a.begin(), a.end(), b.begin()).first - a.begin();
                std::fprintf(stderr, "Partial mismatch at %zu: %u vs %u, pixels equal %d, line %u dot %u\n",
                             size_t(i), a[i], b[i], cpu->vdp().pixels() == direct->vdp().pixels(), cpu->vdp().line(), cpu->vdp().dot());
                throw std::runtime_error("Partial state mismatch");
            }
        }
        run(*cpu, ticks);
        run(*direct, ticks);
        auto *raster = direct->deferComposition(true);
        const auto width = cpu->vdp().visibleWidth();
        width == 320 ? ++h40 : ++h32;
        const auto &pixels = cpu->vdp().pixels();
        if (!raster || !gpu.verify(*raster, pixels.data(), {width}) || gpu.mismatches())
            throw std::runtime_error(SDL_GetError());
        if (frame % 60 == 59 && direct->vdp().pixels() != pixels)
            throw std::runtime_error("CPU reconstruction mismatch");
    }
    const double averageBytes = (gpu.uploadedBytes() - initialBytes) / 360.0;
    cpu->beginTransparencyCapture();
    direct->beginTransparencyCapture();
    for (unsigned n = 0; n < 12; ++n)
    {
        run(*cpu, ticks);
        run(*direct, ticks);
        const bool smooth = n % 2;
        auto *raster = direct->deferComposition(true, smooth);
        const auto &expected = cpu->vdp().transparencyPixels(smooth);
        if (!raster || !gpu.verify(*raster, expected.data(), {cpu->vdp().visibleWidth(), 0, smooth}) || gpu.mismatches())
            throw std::runtime_error("ROM filter mismatch");
    }
    direct->deferComposition(false);
    if (cpu->saveState() != direct->saveState())
        throw std::runtime_error("Final state mismatch");
    std::printf("%s: H32=%u H40=%u, %.0f bytes/frame, pixels and states match\n",
                path, h32, h40, averageBytes);
}

// Same emulated interval in both modes. Keep verification and GPU readback outside timing.
static void benchmark(Systems::VDPGPU &gpu, const char *path, unsigned interval, unsigned effects = 0)
{
    using Clock = std::chrono::steady_clock;
    const auto cart = Core::Cartridge::load(path);
    auto board = std::make_unique<Core::Board>();
    board->insertCartridge(cart);
    constexpr unsigned ticks = Core::VDP::masterCyclesPerLine * Core::VDP::linesPerFrame;
    constexpr int frames = 300;
    for (int i = 0; i < 360; ++i)
        run(*board, ticks);
    const auto start = board->saveState();
    double timings[2][3]{}, submitTimes[3]{};
    const auto initialBytes = gpu.uploadedBytes();
    for (int pass = 0; pass < 3; ++pass)
        for (int mode : {pass % 2, 1 - pass % 2})
        {
            auto machine = board->restoredState(start);
            const bool smooth = effects & 1;
            if (effects & 2)
                machine->beginTransparencyCapture();
            machine->deferComposition(mode != 0, smooth);
            const auto begin = Clock::now();
            for (int i = 0; i < frames; ++i)
            {
                const bool present = (i + 1) % interval == 0;
                machine->setVideoOutputEnabled(present);
                run(*machine, ticks);
                if (!mode && present && effects)
                    machine->vdp().transparencyPixels(smooth);
                if (mode && present)
                {
                    const auto before = Clock::now();
                    if (!gpu.submit(*machine->deferComposition(true, smooth), {machine->vdp().visibleWidth(), 0, smooth}))
                        throw std::runtime_error(SDL_GetError());
                    submitTimes[pass] += std::chrono::duration<double, std::micro>(Clock::now() - before).count();
                }
            }
            if (mode && !gpu.waitIdle())
                throw std::runtime_error(SDL_GetError());
            timings[mode][pass] = std::chrono::duration<double, std::micro>(Clock::now() - begin).count() / frames;
        }
    for (auto &values : timings)
        std::sort(values, values + 3);
    std::sort(submitTimes, submitTimes + 3);
    const double uploads = frames / interval;
    std::printf("%s: 1/%u CPU %.1f GPU %.1f us/emulated frame, %.1f us/submit, %.0f bytes/upload (no window)\n",
                path, interval, timings[0][1], timings[1][1], submitTimes[1] / uploads,
                (gpu.uploadedBytes() - initialBytes) / (3 * uploads));
}

// Match the fast-forward cadence: present while starting the first skipped
// frame, then run two more skipped frames and one visible frame.
static void windowBenchmark(const char *path, bool compareModes)
{
    using App = Window::Window;
    auto board = std::make_unique<Core::Board>();
    board->insertCartridge(Core::Cartridge::load(path));
    constexpr unsigned ticks = Core::VDP::masterCyclesPerLine * Core::VDP::linesPerFrame;
    for (int i = 0; i < 360; ++i)
        run(*board, ticks);
    const auto initial = board->saveState();
    bool direct = false;
    App::EmulationCallbacks callbacks;
    callbacks.raster = [&](bool enabled)
    {
        direct = enabled;
        return board->deferComposition(enabled);
    };
    App window({}, [&]
               { return board->vdp().pixels().data(); }, {}, [&]
               {
        App::VideoStatus status;
        status.width = board->vdp().visibleWidth();
        return status; }, {}, std::move(callbacks));
    window.open();
    Systems::EmulationWorker worker;
    const auto pump = [&]
    {
        if (!window.processEvents())
            throw std::runtime_error("Benchmark window closed");
        window.synchronizeVSync(true);
    };
    const auto toggle = [&]
    {
        auto *bar = ImGui::FindWindowByName("##MainMenuBar");
        if (!bar)
            throw std::runtime_error("Missing menu bar");
        ImGui::ActivateItemByID(ImHashStr("Display", 0, ImHashStr("##MenuBar", 0, bar->ID)));
        window.render();
        auto *menu = ImGui::FindWindowByName("###Menu_00");
        if (!menu || !menu->Active)
            throw std::runtime_error("Missing Display menu");
        ImGui::ActivateItemByID(menu->GetID("Render with GPU"));
        window.render();
        pump();
    };
    for (int config = 0; config <= (compareModes ? 4 : 1); ++config)
    {
        const bool useGPU = config != 0;
        if (config == 1)
            toggle();
        board = board->restoredState(initial);
        pump();
        window.render();
        if (direct != useGPU)
            throw std::runtime_error("Requested renderer unavailable");
        if (useGPU && compareModes)
        {
            auto *native = SDL_GetWindowFromID(static_cast<SDL_WindowID>(reinterpret_cast<intptr_t>(ImGui::GetMainViewport()->PlatformHandle)));
            auto *device = SDL_GetGPURendererDevice(SDL_GetRenderer(native));
            if (!SDL_SetGPUAllowedFramesInFlight(device, config % 2 ? 1 : 2) ||
                !SDL_SetGPUSwapchainParameters(device, native, SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
                                               config > 2 ? SDL_GPU_PRESENTMODE_IMMEDIATE : SDL_GPU_PRESENTMODE_MAILBOX))
                throw std::runtime_error(SDL_GetError());
        }
        constexpr int rounds = 75;
        std::uint64_t total = 0, before = 0, present = 0, after = 0, exposed = 0, emulation = 0;
        for (int i = -10; i < rounds; ++i)
        {
            const auto start = SDL_GetTicksNS();
            pump();
            std::uint64_t release = 0, presentNs = 0, done = 0, elapsed = 0;
            std::future<void> job;
            try
            {
                window.render([&]
                              {
                    release = SDL_GetTicksNS();
                    job = worker.submit(std::packaged_task<void()>([&]
                    {
                        const auto t = SDL_GetTicksNS();
                        board->setVideoOutputEnabled(false);
                        run(*board, ticks);
                        done = SDL_GetTicksNS();
                        elapsed = done - t;
                    })); }, &presentNs);
            }
            catch (...)
            {
                if (job.valid())
                    job.wait();
                throw;
            }
            const auto rendered = SDL_GetTicksNS();
            job.get();
            for (int j = 1; j < 4; ++j)
            {
                pump();
                worker.submit(std::packaged_task<void()>([&]
                                                         {
                    board->setVideoOutputEnabled(j == 3);
                    run(*board, ticks); }))
                    .get();
            }
            if (i >= 0)
            {
                total += SDL_GetTicksNS() - start;
                before += release - start;
                present += presentNs;
                after += rendered - release;
                if (rendered > done)
                    exposed += rendered - done;
                emulation += elapsed;
            }
        }
        constexpr double scale = 1000.0 * rounds;
        std::printf("%s: %.1f us/frame, per present (us): pre-worker %.1f, post-start %.1f (SDL present %.1f), worker %.1f, render overrun %.1f\n",
                    !compareModes && useGPU ? "GPU" : std::array{"CPU", "mailbox1", "mailbox2", "immediate1", "immediate2"}[config], total / (4 * scale), before / scale, after / scale,
                    present / scale, emulation / scale, exposed / scale);
    }
}

int main(int argc, char **argv)
{
    try
    {
        if (argc == 3 && (std::string_view(argv[1]) == "--benchmark-window" || std::string_view(argv[1]) == "--compare-present"))
        {
            windowBenchmark(argv[2], std::string_view(argv[1]) == "--compare-present");
            return 0;
        }
        if (!SDL_Init(SDL_INIT_VIDEO))
            throw std::runtime_error(SDL_GetError());
        {
            Systems::VDPGPU gpu;
            if (!gpu.initialize())
                throw std::runtime_error(SDL_GetError());
            packedRows(gpu);
            scenes(gpu);
            filterScenes(gpu);
            if (argc == 3 && std::string_view(argv[1]) == "--benchmark-filters")
            {
                for (unsigned effects = 0; effects < 4; ++effects)
                {
                    std::printf("Smooth %u, transparency %u. ", effects & 1, effects >> 1);
                    benchmark(gpu, argv[2], 1, effects);
                }
                argc = 1;
            }
            const bool tab = argc > 1 && std::string_view(argv[1]) == "--benchmark-tab";
            const bool measure = tab || (argc > 1 && std::string_view(argv[1]) == "--benchmark");
            for (int i = measure ? 2 : 1; i < argc; ++i)
                if (measure)
                    benchmark(gpu, argv[i], tab ? 4 : 1);
                else
                    checkRom(gpu, argv[i]);
        }
        SDL_Quit();
        return 0;
    }
    catch (const std::exception &error)
    {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
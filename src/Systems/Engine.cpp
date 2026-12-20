#include "Systems/Engine.h"
#include "Common/Hash.h"
#include "Systems/Audio.h"
#include "Systems/FrameCounter.h"
#include "Systems/FramePacer.h"
#include "Systems/Input.h"
#include "Systems/RewindBuffer.h"
#include "Systems/SaveStateStore.h"
#include "Window/Window.h"
#include "Core/Cartridge/Cartridge.h"
#include "Core/Board.h"
#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdio>
#include <exception>
#include <future>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace R2MEGA::Systems
{
    namespace
    {
        class EmulationWorker
        {
        public:
            EmulationWorker() : thread_([this]
                                        { run(); }) {}

            ~EmulationWorker()
            {
                {
                    std::lock_guard lock(mutex_);
                    stopping_ = true;
                }
                ready_.notify_one();
                thread_.join();
            }

            // A thread principal recolhe o resultado antes de despachar outro lote.
            std::future<void> submit(std::packaged_task<void()> job)
            {
                auto result = job.get_future();
                {
                    std::lock_guard lock(mutex_);
                    job_ = std::move(job);
                }
                ready_.notify_one();
                return result;
            }

        private:
            void run()
            {
                for (;;)
                {
                    std::packaged_task<void()> job;
                    {
                        std::unique_lock lock(mutex_);
                        ready_.wait(lock, [this]
                                    { return stopping_ || job_.valid(); });
                        if (!job_.valid())
                            return;
                        job = std::move(job_);
                    }
                    job();
                }
            }

            std::mutex mutex_;
            std::condition_variable ready_;
            std::packaged_task<void()> job_;
            bool stopping_ = false;
            std::thread thread_;
        };

        const char *consoleRegionName(Core::ConsoleRegion region)
        {
            return region == Core::ConsoleRegion::Japan ? "Japan (NTSC-J)" : "USA (NTSC-U)";
        }

        void reportLoadedCartridge(const Core::Cartridge &cartridge, Core::ConsoleRegion region)
        {
            const auto singleLine = [](std::string value)
            {
                std::replace_if(value.begin(), value.end(), [](unsigned char character)
                                { return character < 0x20 || character == 0x7f; }, '?');
                return value;
            };
            std::ostringstream report;
            report << "System: Mega Drive / Genesis - " << consoleRegionName(region) << '\n'
                   << "File: " << singleLine(cartridge.path().u8string()) << '\n';
            if (cartridge.romName() != cartridge.path().filename().u8string())
                report << "ZIP entry: " << singleLine(cartridge.romName()) << '\n';
            report << "ROM: " << cartridge.rom().size() << " bytes"
                   << " | System RAM: " << Core::WorkRAM::size() << " bytes"
                   << " | Z80 RAM: " << Core::AudioRAM::size() << " bytes"
                   << " | VRAM: " << Core::VRAM::size() << " bytes\n";

            if (const auto header = cartridge.header())
            {
                const auto orUnknown = [](std::string_view text)
                { return text.empty() ? std::string_view("unknown") : text; };
                const auto &title = header->overseasTitle.empty() ? header->domesticTitle : header->overseasTitle;
                report << "Sega header: 0x" << std::hex << std::uppercase << std::setfill('0')
                       << std::setw(4) << Core::Cartridge::Header::offset
                       << " | Region: " << orUnknown(header->region)
                       << " | Header checksum: 0x" << std::setw(4) << header->checksum << std::dec << '\n'
                       << "Title: " << orUnknown(title) << " | Product: " << orUnknown(header->productCode)
                       << " | Console ID: " << header->console << '\n';
            }
            else
                report << "Sega header: unavailable\n";

            report << "Video: Mode 5, H32/H40, " << Core::VDP::visibleLines
                   << " lines | Controllers: 3-button\n";
            std::cout << report.str() << std::flush;
        }
    }

    int Engine::run()
    {
        try
        {
            std::unique_ptr<Core::Board> board;
            auto consoleRegion = Core::ConsoleRegion::Usa;
            Common::AudioSettings audioSettings;
            Common::RenderLayers renderLayers;
            bool unlimitedSpritesEnabled = true;
            unsigned m68kClockPercent = 100;
            Input input;
            RewindBuffer rewind;
            bool rewinding = false;
            bool running = false;
            bool manuallyPaused = false;
            bool debugOpen = false;
            bool debugPaused = false;
            bool debugPauseRequested = false;
            bool debugStepRequested = false;
            bool skipBreakpoint = false;
            std::set<std::uint32_t> breakpoints;
            std::string debugMessage;
            bool paused = false;
            bool ditheringFilter = false;
            bool transparencyFilter = false;
            bool resetTiming = true;
            using Clock = FrameCounter::Clock;
            FrameCounter frameCounter;
            Clock::time_point pauseStarted;
            std::string lastError;
            Window::Window::VideoStatus::BusAccess lastBusAccess;
            Window::Window::VideoStatus::CpuException firstCpuException;
            constexpr unsigned cyclesPerFrame = Core::VDP::masterCyclesPerLine * Core::VDP::linesPerFrame;
            const auto resetDebugger = [&]()
            {
                debugPaused = debugPauseRequested = debugStepRequested = skipBreakpoint = false;
                debugMessage.clear();
            };
            const auto resetSession = [&]()
            {
                lastError.clear();
                lastBusAccess = {};
                firstCpuException = {};
                running = static_cast<bool>(board);
                manuallyPaused = false;
                resetDebugger();
                paused = false;
                resetTiming = true;
                rewind.clear();
                rewinding = false;
                input.clear();
                frameCounter.reset(Clock::now());
            };
            const auto rememberCpuException = [&]()
            {
                const auto &event = board->m68k().lastException();
                if (!event.serial || firstCpuException.valid)
                    return;
                firstCpuException.frame = board->vdp().frame();
                firstCpuException.pc = event.pc;
                firstCpuException.opcode = event.opcode;
                firstCpuException.vector = event.vector;
                firstCpuException.address = event.address;
                firstCpuException.addressValid = event.addressValid;
                firstCpuException.valid = true;
            };
            const auto rememberBusAccess = [&]()
            {
                const auto &pins = board->m68k().pins();
                if (!pins.active || !pins.addressStrobe || pins.interruptAcknowledge)
                    return;
                lastBusAccess.address = pins.address;
                lastBusAccess.data = pins.data;
                lastBusAccess.functionCode = pins.functionCode;
                lastBusAccess.valid = true;
                lastBusAccess.write = pins.write;
                lastBusAccess.byte = pins.upperDataStrobe != pins.lowerDataStrobe;
                lastBusAccess.dataValid = pins.dataValid;
            };
            const auto clockBoard = [&](const auto &advance)
            {
                try
                {
                    if (advance())
                    {
                        rememberBusAccess();
                        rememberCpuException();
                    }
                }
                catch (const std::exception &error)
                {
                    rememberBusAccess();
                    rememberCpuException();
                    running = false;
                    lastError = error.what();
                    return false;
                }
                return true;
            };
            const auto clockSingleCycle = [&]
            { return board->clock(); };
            Window::Window::InputCallbacks inputCallbacks;
            inputCallbacks.event = [&input](const SDL_Event &event, bool enabled)
            { input.handleEvent(event, enabled); };
            inputCallbacks.setKeyboardMapping = [&input](const KeyboardMapping &mapping)
            { input.setKeyboardMapping(mapping); };
            inputCallbacks.configuredMode = [&input](unsigned player)
            { return input.configuredMode(player); };
            inputCallbacks.controllerMode = [&input](unsigned player)
            { return input.controllerMode(player); };
            inputCallbacks.setControllerMode = [&input](unsigned player, ControllerMode mode)
            { input.setControllerMode(player, mode); };
            Window::Window::EmulationCallbacks emulationCallbacks;
            try
            {
                emulationCallbacks.profileDirectory = SaveStateStore::applicationDirectory() / "profiles";
            }
            catch (const std::exception &error)
            {
                std::cerr << "Profiles: " << error.what() << '\n';
            }
            emulationCallbacks.romHash = [&board]
            { return Common::fnv1a64(board->cartridge().rom()); };
            emulationCallbacks.togglePause = [&]()
            {
                if (running && !debugPaused)
                {
                    debugPauseRequested = false;
                    manuallyPaused = !manuallyPaused;
                }
            };
            emulationCallbacks.isPaused = [&]()
            { return manuallyPaused || debugPaused; };
            emulationCallbacks.fps = [&frameCounter]()
            { return frameCounter.fps(); };
            emulationCallbacks.hasRom = [&board]()
            { return static_cast<bool>(board); };
            emulationCallbacks.reset = [&]()
            {
                if (!board)
                    return;
                board->reset();
                resetSession();
            };
            emulationCallbacks.unload = [&]()
            {
                board.reset();
                breakpoints.clear();
                input.setGameSupportsSixButtons(false);
                resetSession();
            };
            emulationCallbacks.consoleRegion = [&consoleRegion]()
            { return consoleRegion; };
            emulationCallbacks.setConsoleRegion = [&](Core::ConsoleRegion region)
            {
                if (region == consoleRegion)
                    return;
                consoleRegion = region;
                std::cout << "System: Mega Drive / Genesis - " << consoleRegionName(region) << '\n';
                if (board)
                {
                    board->setConsoleRegion(region);
                    board->reset();
                    resetSession();
                }
            };
            const auto reportStateError = [](const char *action, const std::exception &error)
            {
                std::cerr << "R2MEGA: " << action << ": " << error.what() << '\n';
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, action, error.what(), nullptr);
            };
            emulationCallbacks.saveState = [&](unsigned slot)
            {
                if (!board)
                    return;
                try
                {
                    SaveStateStore::forApplication().save(*board, slot);
                    std::cout << "Saved state to slot " << slot << '\n';
                }
                catch (const std::exception &error)
                {
                    reportStateError("Save State", error);
                }
            };
            const auto restoreState = [&](const SaveStateStore &store, unsigned slot)
            {
                auto next = store.load(*board, slot);
                next->setAudioSettings(audioSettings);
                next->setRenderLayers(renderLayers);
                next->setSpriteUnlimited(unlimitedSpritesEnabled);
                if (transparencyFilter)
                    next->beginTransparencyCapture();
                board = std::move(next);
                consoleRegion = board->consoleRegion();
                const bool wasManuallyPaused = manuallyPaused;
                const bool wasDebugPaused = debugPaused;
                resetSession();
                manuallyPaused = wasManuallyPaused;
                debugPaused = wasDebugPaused;
                std::cout << "Loaded state from slot " << slot << '\n';
            };
            emulationCallbacks.loadState = [&](unsigned slot)
            {
                if (!board)
                    return;
                try
                {
                    restoreState(SaveStateStore::forApplication(), slot);
                }
                catch (const std::exception &error)
                {
                    reportStateError("Load State", error);
                }
            };
            emulationCallbacks.autoLoadLastState = [&]() -> unsigned
            {
                if (!board)
                    return 0;
                try
                {
                    const auto store = SaveStateStore::forApplication();
                    const auto slot = store.latestSlot(*board);
                    if (slot)
                        restoreState(store, slot);
                    return slot;
                }
                catch (const std::exception &error)
                {
                    std::cerr << "Auto-load Last Save-State: " << error.what() << '\n';
                    return 0;
                }
            };
            emulationCallbacks.audioSettings = [&audioSettings]()
            { return audioSettings; };
            emulationCallbacks.setAudioSettings = [&](const Common::AudioSettings &settings)
            {
                audioSettings = settings;
                if (board)
                    board->setAudioSettings(audioSettings);
            };
            emulationCallbacks.setDitheringFilter = [&ditheringFilter](bool enabled)
            { ditheringFilter = enabled; };
            emulationCallbacks.setTransparencyFilter = [&](bool enabled)
            {
                if (board)
                {
                    if (enabled)
                        board->beginTransparencyCapture();
                    else
                        board->endTransparencyCapture();
                }
                transparencyFilter = enabled;
            };
            emulationCallbacks.setRenderLayers = [&](const Common::RenderLayers &layers)
            {
                renderLayers = layers;
                if (board)
                    board->setRenderLayers(renderLayers);
            };
            emulationCallbacks.setSpriteUnlimited = [&](bool enabled)
            {
                unlimitedSpritesEnabled = enabled;
                if (board)
                    board->setSpriteUnlimited(enabled);
            };
            emulationCallbacks.setM68KClockPercent = [&](unsigned percent)
            {
                if (percent == m68kClockPercent)
                    return;
                m68kClockPercent = percent;
                if (board)
                    board->setM68KClockPercent(percent);
                rewind.clear();
            };
            const auto openRom = [&](const std::filesystem::path &path)
            {
                auto cartridge = Core::Cartridge::load(path);
                auto name = cartridge.romName();
                const auto header = cartridge.header();
                const bool supportsSixButtons = header && header->ioSupport.find('6') != std::string::npos;
                auto next = std::make_unique<Core::Board>();
                reportLoadedCartridge(cartridge, consoleRegion);
                next->setConsoleRegion(consoleRegion);
                next->insertCartridge(std::move(cartridge));
                next->setM68KClockPercent(m68kClockPercent);
                next->setAudioSettings(audioSettings);
                next->setRenderLayers(renderLayers);
                next->setSpriteUnlimited(unlimitedSpritesEnabled);
                if (transparencyFilter)
                    next->beginTransparencyCapture();
                board = std::move(next);
                breakpoints.clear();
                input.setGameSupportsSixButtons(supportsSixButtons);
                resetSession();
                return name;
            };
            Window::DebugCallbacks debugCallbacks;
            debugCallbacks.setOpen = [&](bool open)
            {
                debugOpen = open;
                if (!open)
                    resetDebugger();
            };
            debugCallbacks.view = [&]()
            {
                Window::DebugView view;
                if (!board)
                    return view;
                const auto &cpu = board->m68k();
                view.available = true;
                view.running = running;
                view.paused = manuallyPaused || debugPaused;
                view.pausePending = debugPauseRequested;
                view.halted = cpu.halted();
                view.stopped = cpu.stopped();
                view.cpu = cpu.state();
                view.usp = cpu.userStackPointer();
                view.ssp = cpu.supervisorStackPointer();
                view.message = running ? debugMessage : lastError;
                view.breakpoints.assign(breakpoints.begin(), breakpoints.end());
                return view;
            };
            debugCallbacks.read = [&](std::uint32_t address)
            { return board ? board->peekM68KInstructionWord(address) : std::nullopt; };
            debugCallbacks.pause = [&](bool value)
            {
                if (!board || !running)
                    return;
                debugMessage.clear();
                if (value)
                    debugPauseRequested = true;
                else
                {
                    debugPaused = debugPauseRequested = manuallyPaused = false;
                    const auto &cpu = board->m68k();
                    skipBreakpoint = cpu.atInstructionBoundary() && breakpoints.count(cpu.state().pc & 0xffffff);
                }
            };
            debugCallbacks.step = [&]()
            { debugStepRequested = running && (manuallyPaused || debugPaused); };
            debugCallbacks.toggleBreakpoint = [&](std::uint32_t address)
            {
                if (!breakpoints.erase(address))
                    breakpoints.insert(address);
            };
            debugCallbacks.clearBreakpoints = [&]()
            { breakpoints.clear(); };
            Window::Window window(openRom, [&board, &ditheringFilter, &transparencyFilter]() -> const std::uint32_t *
                                  {
                if (!board)
                    return nullptr;
                const auto &vdp = board->vdp();
                if (transparencyFilter)
                    return vdp.transparencyPixels(ditheringFilter).data();
                return (ditheringFilter ? vdp.filteredPixels() : vdp.pixels()).data(); }, [&running]()
                                  { return running; }, [&]()
                                  {
                Window::Window::VideoStatus status;
                status.frame = board->vdp().frame();
                status.pc = board->m68k().state().pc;
                status.opcode = board->m68k().state().prefetch[0];
                status.sr = board->m68k().state().sr;
                status.line = board->vdp().line();
                status.width = board->vdp().visibleWidth();
                status.displayEnabled = (board->vdp().registerValue(1) & 0x40) != 0;
                status.paused = manuallyPaused || debugPaused;
                status.busAccess = lastBusAccess;
                status.exception = firstCpuException;
                status.error = lastError;
                return status; }, std::move(inputCallbacks), std::move(emulationCallbacks), std::move(debugCallbacks));
            window.open();
            Audio audio;
            std::array<std::vector<float>, FramePacer::maxFramesPerPresent> frameAudio;
            const auto disableAudio = [&audio]()
            {
                std::cerr << "R2MEGA: saída de áudio desativada: " << SDL_GetError() << '\n';
                audio.shutdown();
            };
            if (!audio.initialize(Core::Board::AudioSampleRate))
                std::cerr << "R2MEGA: áudio indisponível: " << SDL_GetError() << '\n';
            if (!input.initialize())
                std::cerr << "R2MEGA: gamepads indisponíveis: " << SDL_GetError() << '\n';
            constexpr unsigned fastFramesPerPresent = 4;
            FramePacer pacer(Core::Scheduler::MasterClock, cyclesPerFrame);
            bool wasFastForward = false;
            unsigned fastFrames = 0;
            bool fastPresentationPending = false;
            Common::RewindSettings rewindSettings;
            EmulationWorker worker;
            while (window.processEvents())
            {
                const bool nextPaused = running && (manuallyPaused || debugPaused || window.isMenuOpen());
                if (nextPaused != paused)
                {
                    const auto now = Clock::now();
                    if (nextPaused)
                        pauseStarted = now;
                    else
                        frameCounter.excludePause(now - pauseStarted);
                    paused = nextPaused;
                    resetTiming = true;
                }
                const auto nextRewindSettings = window.rewindSettings();
                if (nextRewindSettings.enabled != rewindSettings.enabled || nextRewindSettings.level != rewindSettings.level)
                {
                    rewindSettings = nextRewindSettings;
                    if (rewindSettings.enabled)
                        rewind.configure(Core::Scheduler::MasterClock, cyclesPerFrame, rewindSettings.level);
                    else
                        rewind.clear();
                }
                const auto buttons = input.update(window.acceptsInput());
                const bool emulating = running && !paused;
                const bool nextRewinding = emulating && !debugPauseRequested && rewindSettings.enabled && input.rewindPressed();
                if (nextRewinding != rewinding)
                {
                    rewinding = nextRewinding;
                    if (rewinding)
                        rewind.beginRewind();
                    else
                        rewind.endRewind();
                    frameCounter.reset(Clock::now());
                    resetTiming = true;
                }
                if (board && !rewinding)
                    for (unsigned player = 0; player < buttons.size(); ++player)
                    {
                        board->setSixButtonController(player, input.usesSixButtons(player));
                        board->setControllerButtons(player, buttons[player]);
                    }
                const bool fastForward = emulating && !rewinding && window.fastForwardEnabled() &&
                                         input.fastForwardPressed();
                const bool vsync = window.synchronizeVSync(fastForward);
                const auto now = SDL_GetTicksNS();
                const bool timingReset = resetTiming || fastForward != wasFastForward;
                if (timingReset)
                {
                    pacer.reset(now);
                    fastFrames = 0;
                    fastPresentationPending = false;
                    if (!audio.clear())
                        disableAudio();
                    resetTiming = false;
                }
                wasFastForward = fastForward;
                if (std::exchange(debugStepRequested, false) && running && (manuallyPaused || debugPaused))
                {
                    const auto &cpu = board->m68k();
                    const auto instructions = cpu.state().instructions;
                    // A entrada de uma exceção também ocupa ciclos sem aposentar uma instrução.
                    bool inProgress = !cpu.atInstructionBoundary() && cpu.resetComplete();
                    bool completed = false;
                    board->setVideoOutputEnabled(true);
                    for (unsigned cycle = 0; cycle < cyclesPerFrame && !cpu.halted(); ++cycle)
                    {
                        if (!clockBoard(clockSingleCycle))
                            break;
                        if (!cpu.atInstructionBoundary())
                            inProgress |= cpu.resetComplete();
                        else if (inProgress || cpu.state().instructions != instructions)
                        {
                            completed = true;
                            break;
                        }
                    }
                    skipBreakpoint = false;
                    debugMessage.clear();
                    if (running && !completed && !cpu.halted())
                        debugMessage = cpu.stopped() ? "No interrupt reached the CPU during this step."
                                                     : "Instruction did not finish within one video frame.";
                    board->takeAudio(frameAudio.front());
                    if (!audio.clear())
                        disableAudio();
                }
                const unsigned framesPerIteration = fastForward ? 1 : FramePacer::maxFramesPerPresent;
                const auto displayLead = vsync ? window.refreshPeriod() / 2 : 0;
                unsigned audioFrames = 0;
                bool clearFrameAudio = false;
                const auto advanceFrames = [&]
                {
                    // Absorve variações do VSync no primeiro quadro. Quadros de recuperação precisam estar vencidos.
                    for (unsigned frame = 0; emulating && running && frame < framesPerIteration &&
                                             (fastForward || pacer.takeFrame(now, frame == 0 ? displayLead : 0));
                         ++frame)
                    {
                        if (rewinding)
                        {
                            if (rewind.step(*board))
                            {
                                lastBusAccess = {};
                                firstCpuException = {};
                                rememberCpuException();
                                skipBreakpoint = false;
                            }
                            continue;
                        }
                        if (rewindSettings.enabled)
                            rewind.capture(*board, transparencyFilter, ditheringFilter);
                        // Com rewind, os quadros pulados na apresentação também fornecem pixels ao histórico.
                        board->setVideoOutputEnabled(rewindSettings.enabled || !fastForward || fastFrames + 1 == fastFramesPerPresent);
                        const auto previousFrame = board->vdp().frame();
                        const bool checkDebugger = debugOpen && (debugPauseRequested || !breakpoints.empty());
                        const auto &cpu = board->m68k();
                        for (unsigned remaining = cyclesPerFrame; remaining != 0;)
                        {
                            if (checkDebugger && (cpu.atInstructionBoundary() || cpu.halted()))
                            {
                                const auto pc = cpu.state().pc & 0xffffff;
                                const bool hit = !skipBreakpoint && !cpu.stopped() && !cpu.halted() && breakpoints.count(pc);
                                if (debugPauseRequested || hit)
                                {
                                    debugPaused = true;
                                    debugPauseRequested = false;
                                    debugMessage.clear();
                                    if (hit)
                                    {
                                        char message[32];
                                        std::snprintf(message, sizeof message, "Breakpoint at $%06X", pc);
                                        debugMessage = message;
                                    }
                                    break;
                                }
                            }
                            const auto cpuCycles = skipBreakpoint ? cpu.state().cycles : 0;
                            const auto advance = [&]
                            {
                                if (!checkDebugger && !skipBreakpoint)
                                    return board->advanceToM68KEdge(remaining);
                                --remaining;
                                return board->clock();
                            };
                            if (!clockBoard(advance))
                            {
                                clearFrameAudio = true;
                                break;
                            }
                            if (skipBreakpoint && cpu.state().cycles != cpuCycles)
                                skipBreakpoint = false;
                        }
                        if (board->vdp().frame() != previousFrame)
                            frameCounter.record(Clock::now());
                        board->takeAudio(frameAudio[audioFrames]);
                        if (debugPaused)
                        {
                            clearFrameAudio = true;
                            break;
                        }
                        if (running && !fastForward)
                            ++audioFrames;
                    }
                };
                const bool canOverlap = emulating && !rewinding && !debugOpen && !timingReset;
                // A janela copia o quadro concluído antes de o worker voltar a avançar a placa.
                const bool presentWhileEmulating = canOverlap && (!fastForward || fastPresentationPending);
                bool advanced = true;
                if (presentWhileEmulating)
                {
                    fastPresentationPending = false;
                    std::future<void> result;
                    const auto startNextFrame = [&]
                    {
                        // A interface pode abrir um menu, trocar a ROM ou restaurar um estado.
                        if (!resetTiming && !window.isMenuOpen())
                            result = worker.submit(std::packaged_task<void()>(advanceFrames));
                    };
                    try
                    {
                        window.render(startNextFrame);
                    }
                    catch (...)
                    {
                        // A tarefa referencia dados desta iteração e precisa terminar antes de sair.
                        if (result.valid())
                            result.wait();
                        throw;
                    }
                    advanced = result.valid();
                    if (advanced)
                        result.get();
                }
                else if (canOverlap)
                    worker.submit(std::packaged_task<void()>(advanceFrames)).get();
                else
                    advanceFrames();

                if (clearFrameAudio)
                {
                    if (!audio.clear())
                        disableAudio();
                }
                else
                    for (unsigned frame = 0; frame < audioFrames; ++frame)
                    {
                        const auto &samples = frameAudio[frame];
                        if (!audio.submit(samples.data(), samples.size(), Core::Board::AudioChannels))
                            disableAudio();
                    }
                // Entre quadros acelerados, atualiza os comandos para detectar a soltura de Tab ou R2.
                if (running && !debugPaused && fastForward)
                {
                    if (!advanced || ++fastFrames < fastFramesPerPresent)
                        continue;
                    if (canOverlap)
                    {
                        fastFrames = 0;
                        fastPresentationPending = true;
                        continue;
                    }
                }
                fastFrames = 0;
                if (!presentWhileEmulating)
                    window.render();
                if (!vsync && !fastForward)
                {
                    const auto afterRender = SDL_GetTicksNS();
                    if (!emulating)
                        pacer.takeFrame(afterRender);
                    if (afterRender < pacer.deadline())
                        SDL_DelayPrecise(pacer.deadline() - afterRender);
                }
            }
            input.shutdown();
            return 0;
        }
        catch (const std::exception &error)
        {
            std::cerr << "R2MEGA: " << error.what() << '\n';
            return 1;
        }
    }
}
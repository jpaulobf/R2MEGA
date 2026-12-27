#pragma once
#include "Common/AudioSettings.h"
#include "Common/RewindSettings.h"
#include "Common/RenderLayers.h"
#include <memory>
#include <filesystem>
#include <functional>
#include <string>
#include <cstdint>
#include <SDL3/SDL.h>
#include "Systems/KeyboardMapping.h"
#include "Window/DebugWindow.h"

namespace R2MEGA::Systems
{
    enum class ControllerMode;
}

namespace R2MEGA::Core
{
    struct VideoRaster;
    enum class ConsoleRegion : std::uint8_t;
}

namespace R2MEGA::Window
{
    // Gerencia a janela, seus eventos e a apresentação da interface.
    class Window
    {
    public:
        // Carrega o arquivo selecionado e retorna o nome a ser exibido.
        using OpenHandler = std::function<std::string(const std::filesystem::path &)>;

        // Quadro ARGB8888 com stride de 320 pixels e altura de 224 linhas.
        using VideoProvider = std::function<const std::uint32_t *()>;
        using RunningProvider = std::function<bool()>;
        // Dados de execução mostrados junto ao quadro da VDP.
        struct VideoStatus
        {
            struct BusAccess
            {
                std::uint32_t address = 0;
                std::uint16_t data = 0;
                unsigned functionCode = 0;
                bool valid = false;
                bool write = false;
                bool byte = false;
                bool dataValid = false;
            };
            struct CpuException
            {
                std::uint64_t frame = 0;
                std::uint32_t pc = 0;
                std::uint32_t address = 0;
                std::uint16_t opcode = 0;
                unsigned vector = 0;
                bool valid = false;
                bool addressValid = false;
            };
            std::uint64_t frame = 0;
            std::uint32_t pc = 0;
            std::uint16_t opcode = 0;
            std::uint16_t sr = 0;
            std::uint32_t line = 0;
            unsigned width = 256;
            bool displayEnabled = false;
            bool paused = false;
            BusAccess busAccess;
            CpuException exception;
            std::string error;
        };
        using VideoStatusProvider = std::function<VideoStatus()>;
        struct InputCallbacks
        {
            std::function<void(const SDL_Event &, bool)> event;
            std::function<void(const Systems::KeyboardMapping &)> setKeyboardMapping;
            std::function<Systems::ControllerMode(unsigned)> controllerMode;
            std::function<void(unsigned, Systems::ControllerMode)> setControllerMode;
            std::function<Systems::ControllerMode(unsigned)> configuredMode;
        };
        struct EmulationCallbacks
        {
            std::function<void()> togglePause;
            std::function<bool()> isPaused;
            std::function<double()> fps;
            std::function<bool()> hasRom;
            std::function<void()> reset;
            std::function<void()> unload;
            std::function<Core::ConsoleRegion()> consoleRegion;
            std::function<void(Core::ConsoleRegion)> setConsoleRegion;
            std::function<Common::AudioSettings()> audioSettings;
            std::function<void(const Common::AudioSettings &)> setAudioSettings;
            std::function<const Core::VideoRaster *(bool)> raster;
            std::function<void(bool)> setDitheringFilter;
            std::function<void(bool)> setTransparencyFilter;
            std::function<void(bool)> setSpriteTransparencyFilter;
            std::function<void(const Common::RenderLayers &)> setRenderLayers;
            std::function<void(unsigned)> saveState;
            std::function<void(unsigned)> loadState;
            std::function<void(bool)> setSpriteUnlimited;
            std::function<void(unsigned)> setM68KClockPercent;
            std::filesystem::path profileDirectory;
            std::function<std::uint64_t()> romHash;
            std::function<unsigned()> autoLoadLastState;
        };

        explicit Window(OpenHandler openHandler = {}, VideoProvider videoProvider = {}, RunningProvider runningProvider = {},
                        VideoStatusProvider videoStatusProvider = {}, InputCallbacks inputCallbacks = {},
                        EmulationCallbacks emulationCallbacks = {}, DebugCallbacks debugCallbacks = {});

        ~Window();

        Window(const Window &) = delete;

        Window &operator=(const Window &) = delete;

        // Inicializa a janela antes do processamento de eventos e da renderização.
        void open();
        void requestOpen(const std::filesystem::path &path);

        // Retorna falso quando a aplicação deve encerrar.
        bool processEvents();
        // Indica se um menu ou diálogo está aberto.
        bool isMenuOpen() const;
        // Bloqueia a entrada de jogo enquanto a janela ou um diálogo captura o teclado.
        bool acceptsInput() const;
        bool fastForwardEnabled() const;
        Common::RewindSettings rewindSettings() const;
        // Aplica a preferência do menu, suspensa durante o avanço rápido, e retorna o VSync efetivo.
        bool synchronizeVSync(bool fastForward);
        // Intervalo nominal entre atualizações do monitor, em nanossegundos.
        std::uint64_t refreshPeriod() const;
        // Após copiar o vídeo e consultar o estado da emulação, permite sobrepor a apresentação.
        // O callback não é chamado quando o debugger precisa consultar a placa.
        void render(const std::function<void()> &afterVideoUpload = {}, std::uint64_t *presentNs = nullptr);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };
}
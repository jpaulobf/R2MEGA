#pragma once

#include "Core/Audio/SN76489/SN76489.h"
#include "Core/Audio/YM2612/YM2612.h"
#include "Core/Bus/M68KBus.h"
#include "Core/Bus/Z80Bus.h"
#include "Core/CPU/Moto68000/Moto68000.h"
#include "Core/CPU/Z80/Z80.h"
#include "Core/Cartridge/Cartridge.h"
#include "Core/IO/ControllerPorts.h"
#include "Core/Memory/WorkRAM.h"
#include "Core/Memory/AudioRAM.h"
#include "Core/VDP/VDP.h"
#include "Core/Scheduler/Scheduler.h"
#include "Core/PeripheralEvent.h"
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace R2MEGA::Core
{
    // Possui os componentes e os coordena em uma base de tempo comum.
    // O mapa atual cobre ROM, Work RAM, Audio RAM, controles do Z80 e portas do VDP.
    class Board final : public M68KBus, public Z80Bus, private SchedulerTarget
    {
    public:
        static constexpr unsigned AudioSampleRate = 48000;
        static constexpr unsigned AudioChannels = 2;

        Board();
        Board(const Board &) = delete;
        Board &operator=(const Board &) = delete;

        // Instala o cartucho e inicia a leitura dos vetores de reset do 68000.
        void insertCartridge(Cartridge cartridge);
        // Reinicializa a placa com o cartucho já instalado.
        void reset();
        ConsoleRegion consoleRegion() const { return controllers_.consoleRegion(); }
        void setConsoleRegion(ConsoleRegion region) { controllers_.setConsoleRegion(region); }
        // /VRES do conector do cartucho (B27). Verdadeiro representa o nível baixo.
        bool cartridgeVresAsserted() const { return cartridgeVresAsserted_; }
        // Notifica cada mudança de nível de forma síncrona no clock ou na troca do cartucho.
        void setCartridgeVresHandler(std::function<void(bool)> handler);
        const Cartridge &cartridge() const { return cartridge_; }
        std::vector<std::uint8_t> saveState();
        // Prepara outra placa com a mesma ROM sem alterar a execução atual.
        std::unique_ptr<Board> restoredState(const std::vector<std::uint8_t> &data) const;
        // Estados temporários produzidos e consumidos pela mesma placa e pelo mesmo cartucho.
        void captureRewindState(std::vector<std::uint8_t> &data, bool transparency, bool dithering);
        void restoreRewindState(const std::vector<std::uint8_t> &data);

        const Moto68000 &m68k() const { return cpu_; }
        // Inspeciona código sem acionar periféricos ou transferências do barramento.
        std::optional<std::uint16_t> peekM68KInstructionWord(std::uint32_t address) const;
        const VideoRaster *deferComposition(bool enabled, bool smooth = false) { return vdp_.deferComposition(enabled, smooth); }
        const VDP &vdp() const { return vdp_; }
        const Z80 &z80() const { return z80_; }
        const SN76489 &psg() const { return sn76489_; }
        const YM2612 &ym2612() const { return ym2612_; }
        void setVideoOutputEnabled(bool enabled) { vdp_.setVideoOutputEnabled(enabled); }
        void setRenderLayers(const Common::RenderLayers &layers) { vdp_.setRenderLayers(layers); }
        void setSpriteUnlimited(bool enabled) { vdp_.setSpriteUnlimited(enabled); }
        void beginTransparencyCapture(bool planes = true, bool sprites = false) { vdp_.beginTransparencyCapture(planes, sprites); }
        void endTransparencyCapture() { vdp_.endTransparencyCapture(); }

        // Entrega e consome o PCM estéreo intercalado produzido desde a última chamada.
        void takeAudio(std::vector<float> &samples);
        void setAudioSettings(const Common::AudioSettings &settings);

        // Atualiza os botões lógicos das duas portas antes da leitura pela ROM.
        void setSixButtonController(unsigned player, bool enabled) { controllers_.setSixButton(player, enabled); }
        void setControllerButtons(unsigned player, std::uint16_t buttons) { controllers_.setButtons(player, buttons); }
        std::uint16_t controllerButtons(unsigned player) const { return controllers_.buttons(player); }

        // Permite que os componentes da placa apresentem um nível IPL ao 68000.
        void setM68KInterruptLevel(unsigned level);

        // Avança um ciclo mestre e indica a borda do 68000.
        using Z80Bus::clock;
        bool clock();
        // Consome ciclos até a próxima borda do 68000, ou até esgotar o orçamento.
        // Retorna true se atingiu a borda, mesmo quando o DMA suspende a CPU.
        bool advanceToM68KEdge(unsigned &remaining);
        std::uint64_t masterCycles() const { return scheduler_.masterCycles(); }
        void setM68KClockPercent(unsigned percent) { scheduler_.setM68KClockPercent(percent); }

        // Acessos do 68000 aos dispositivos atualmente ligados ao barramento.
        std::uint8_t readByte(std::uint32_t address) override;
        std::uint16_t readWord(std::uint32_t address) override;
        bool tryReadByte(std::uint32_t address, std::uint8_t &value) override;
        bool tryReadWord(std::uint32_t address, std::uint16_t &value) override;
        bool tryWriteByte(std::uint32_t address, std::uint8_t value) override;
        bool tryWriteWord(std::uint32_t address, std::uint16_t value) override;
        bool tryAcknowledgeInterrupt(unsigned level, M68KInterruptResponse &response) override;
        void writeByte(std::uint32_t address, std::uint8_t value) override;
        void writeWord(std::uint32_t address, std::uint16_t value) override;
        std::uint8_t readMemory(std::uint16_t address) const override;
        void writeMemory(std::uint16_t address, std::uint8_t value) override;
        std::uint8_t input(std::uint16_t port) override;
        void output(std::uint16_t port, std::uint8_t value) override;

    private:
        friend class Scheduler;
        friend class PeripheralTrace;
        // A ferramenta de diagnóstico mantém a lista apenas durante a captura.
        std::vector<PeripheralEvent> *events_ = nullptr;
        void record(PeripheralEvent::Kind kind, std::uint16_t value, std::uint32_t address = 0) const
        {
            if (events_)
                events_->push_back({masterCycles(), kind, value, address});
        }
        bool readVdpData(std::uint16_t &value);
        bool writeVdpData(std::uint16_t value);
        unsigned writeVdpControl(std::uint16_t value);
        void archiveState(StateArchive &ar);
        void observe(const M68KPins &pins) override;
        bool m68kBusReady();
        void driveCartridgeVres(bool asserted);
        bool advanceToM68KEdgeSlow(unsigned &remaining);
        template <bool overclock>
        bool advanceToM68KEdgeAtSpeed(unsigned &remaining);
        void clockVDP() override;
        void clockYM2612() override { ym2612_.clock(); }
        void clockM68K() override;
        void updateM68KInterruptLevel();
        void clockZ80() override;
        void sampleAudio();
        void emitAudioSample(std::int64_t left, std::int64_t right);
        bool z80BusGranted() const;
        bool z80BusUnavailable(std::uint32_t address) const;
        void setZ80BusRequest(bool requested);
        void setZ80Reset(bool asserted);
        void writeZ80BankBit(std::uint8_t value);

        void mapCartridgePages();
        bool writeMapper(std::uint32_t address, std::uint16_t value, bool word);
        const std::uint8_t *readPage(std::uint32_t address) const
        {
            return address <= 0xffffff ? readPages_[address >> 16] : nullptr;
        }

        // Uma entrada por 64 KiB. nullptr mantém o acesso pelo dispositivo.
        std::array<const std::uint8_t *, 256> readPages_{};
        Moto68000 cpu_;
        Z80 z80_;
        Cartridge cartridge_;
        WorkRAM workRam_;
        AudioRAM audioRam_;
        VDP vdp_;
        YM2612 ym2612_;
        SN76489 sn76489_;
        ControllerPorts controllers_;
        Scheduler scheduler_;
        std::function<void(bool)> cartridgeVresHandler_;
        bool cartridgeVresAsserted_ = false;
        bool z80BusRequested_ = false;
        bool z80ResetAsserted_ = true;
        std::uint16_t z80Bank_ = 0;
        unsigned externalInterruptLevel_ = 0;
        // Prazos derivados, em ciclos mestres. Zero força a próxima amostragem.
        std::uint64_t nextM68KInterruptCheck_ = 0, nextZ80InterruptCheck_ = 0;
        std::uint64_t sampleHIntAfter_ = 0;
        std::uint64_t sampleVIntAfter_ = 0;
        std::uint64_t nextM68KBusDelay_ = 0;
        unsigned m68kBusWait_ = 0;
        std::uint16_t m68kProgramBusWord_ = 0;
        std::vector<float> audioSamples_;
        double masterAudioGain_ = 1.0;
        unsigned audioPhase_ = 0;
        std::array<std::int64_t, AudioChannels> audioArea_{};
        std::array<double, AudioChannels> audioPreviousInput_{}, audioPreviousOutput_{};
    };

    inline bool Board::advanceToM68KEdge(unsigned &remaining)
    {
        constexpr unsigned period = Scheduler::M68KDivider;
        static_assert(period < Scheduler::Z80Divider && period <= VDP::maxRasterBatch);
        // Orçamentos curtos, fases parciais, overclock e transferências
        // do VDP seguem a agenda de eventos individuais.
        const unsigned phase = scheduler_.fixedPhase_;
        if (scheduler_.m68kClockPercent_ != Scheduler::normalClockPercent ||
            phase % period != 0 || remaining < period || vdp_.hasPendingTransfer())
            return advanceToM68KEdgeSlow(remaining);

        // A 100%, cabe no máximo uma borda do Z80 antes da próxima do 68000.
        const unsigned first = Scheduler::fixedEdges[phase].cycles;
        const bool joint = phase + period == Scheduler::fixedClockPeriod;
        remaining -= period;
        if (first < period)
        {
            scheduler_.masterCycles_ += first;
            scheduler_.fixedPhase_ = phase + first;
            vdp_.advanceRaster(first);
            clockZ80();
            scheduler_.masterCycles_ += period - first;
            scheduler_.fixedPhase_ = phase + period;
            vdp_.advanceRaster(period - first);
        }
        else
        {
            scheduler_.masterCycles_ += period;
            scheduler_.fixedPhase_ = joint ? 0 : phase + period;
            vdp_.advanceRaster(period);
        }
        // Quando as bordas coincidem, o Z80 vem depois do 68000.
        clockYM2612();
        clockM68K();
        if (joint)
            clockZ80();
        return true;
    }
}
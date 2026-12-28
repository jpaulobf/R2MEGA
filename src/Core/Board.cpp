#include "Core/Board.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace R2MEGA::Core
{
    using Event = PeripheralEvent::Kind;

    namespace
    {
        constexpr auto m68kBusDelayInterval = 128 * Scheduler::M68KDivider;
        constexpr auto audioPhaseStep = Board::AudioSampleRate * Scheduler::Z80Divider;
        constexpr auto audioBufferLimit = Board::AudioSampleRate / 4 * Board::AudioChannels;
        constexpr double pcmScale = 1.0 / (32768.0 * Scheduler::MasterClock);
        const double audioHighPass = std::exp(-2.0 * 3.14159265358979323846 * 20.0 / Board::AudioSampleRate);

        constexpr bool unusedIoRegisters(std::uint32_t address)
        {
            return address >= 0xa10020 && address <= 0xa100ff;
        }

        constexpr bool edgeModemWindow(std::uint32_t address)
        {
            return address >= 0xb80000 && address <= 0xb9ffff;
        }

        constexpr bool memoryModeRegister(std::uint32_t address)
        {
            // O modo de memória controla o refresh de cartuchos de desenvolvimento com DRAM.
            return (address & ~1u) == 0xa11000;
        }

        [[noreturn]] void notImplemented()
        {
            throw std::logic_error("R2MEGA machine emulation is not implemented yet");
        }

        // Uma palavra alinhada nunca cruza a página.
        inline std::uint16_t pageWord(const std::uint8_t *page, std::uint32_t address)
        {
            const auto offset = address & 0xffff;
            return (std::uint16_t(page[offset]) << 8) | page[offset + 1];
        }

        constexpr std::uint16_t vdpPortByte(std::uint8_t value)
        {
            // Uma escrita de byte nas portas do VDP entrega o mesmo valor nas duas vias.
            return (std::uint16_t(value) << 8) | value;
        }

        constexpr std::uint32_t decodeVdpAddress(std::uint32_t address)
        {
            // Os blocos $C0, $C8, $D0 e $D8 espelham as portas do VDP a cada $100 bytes.
            if ((address & 0xe700e0) == 0xc00000)
                return 0xc00000 | (address & 0x1f);
            return address;
        }
    }

    Board::Board() : cpu_(*this), z80_(*this), scheduler_(*this)
    {
        static_assert(WorkRAM::size() == 0x10000);
        std::fill(readPages_.begin() + 0xe0, readPages_.end(), workRam_.data());
        sn76489_.reset();
        vdp_.setDmaReader([this](std::uint32_t address)
                          { return readWord(address); });
    }
    void Board::mapCartridgePages()
    {
        for (unsigned page = 0; page <= (Cartridge::windowEnd >> 16); ++page)
            readPages_[page] = cartridge_.readPage(page);
    }

    bool Board::writeMapper(std::uint32_t address, std::uint16_t value, bool word)
    {
        const bool handled = word ? cartridge_.writeControlWord(address, value)
                                  : cartridge_.writeControl(address, std::uint8_t(value));
        if (handled && (cartridge_.ssf2Mapper_ || cartridge_.realtecMapper_ || cartridge_.sf004Mapper_))
            mapCartridgePages();
        return handled;
    }

    void Board::insertCartridge(Cartridge cartridge)
    {
        if (cartridge.rom().empty())
            throw std::invalid_argument("Cartridge has no ROM image");
        cartridge_ = std::move(cartridge);
        reset();
    }

    void Board::reset()
    {
        if (cartridge_.rom().empty())
            return;
        cartridge_.resetMapper();
        mapCartridgePages();
        workRam_.clear();
        audioRam_.clear();
        controllers_.reset();
        vdp_.reset();
        sn76489_.reset();
        ym2612_.reset();
        scheduler_.reset();
        audioSamples_.clear();
        audioPhase_ = 0;
        audioArea_.fill(0);
        audioPreviousInput_.fill(0.0);
        audioPreviousOutput_.fill(0.0);
        nextM68KBusDelay_ = m68kBusDelayInterval;
        m68kBusWait_ = 0;
        m68kProgramBusWord_ = 0;
        cpu_.reset();
        z80_.reset();
        z80BusRequested_ = false;
        z80ResetAsserted_ = true;
        z80Bank_ = 0;
        externalInterruptLevel_ = 0;
        nextM68KInterruptCheck_ = nextZ80InterruptCheck_ = 0;
        sampleHIntAfter_ = 0;
        sampleVIntAfter_ = 0;
        cpu_.setInterruptLevel(0);
        driveCartridgeVres(false);
    }

    void Board::setCartridgeVresHandler(std::function<void(bool)> handler)
    {
        cartridgeVresHandler_ = std::move(handler);
    }

    void Board::observe(const M68KPins &pins)
    {
        // A busca é visível no barramento antes de a instrução atualizar a fila de pré-busca.
        if (pins.active && pins.dataValid && !pins.write && (pins.functionCode & 2) &&
            pins.upperDataStrobe && pins.lowerDataStrobe)
            m68kProgramBusWord_ = pins.data;

        // A espera periódica pertence ao próximo ciclo de barramento, inclusive
        // na ROM. Com AS já ativo, TAS ainda está no mesmo ciclo indivisível.
        if (pins.active && pins.phase == 0 && !pins.addressStrobe &&
            !pins.interruptAcknowledge && scheduler_.masterCycles() >= nextM68KBusDelay_)
        {
            nextM68KBusDelay_ = scheduler_.masterCycles() + m68kBusDelayInterval;
            const bool vdpWrite = pins.write && pins.address >= 0xc00000 && pins.address <= 0xc00007;
            m68kBusWait_ = vdpWrite ? 0 : 2;
        }
        // O RESET emitido pelo 68000 chega ao conector pela rede /VRES.
        if (pins.resetAsserted != cartridgeVresAsserted_)
            driveCartridgeVres(pins.resetAsserted);
    }

    bool Board::m68kBusReady()
    {
        if (m68kBusWait_ == 0)
            return true;
        --m68kBusWait_;
        return false;
    }

    void Board::driveCartridgeVres(bool asserted)
    {
        if (cartridgeVresAsserted_ == asserted)
            return;
        cartridgeVresAsserted_ = asserted;
        if (asserted)
        {
            cartridge_.resetMapper();
            mapCartridgePages();
        }
        if (cartridgeVresHandler_)
            cartridgeVresHandler_(asserted);
    }

    bool Board::clock() { return scheduler_.clockTarget(*this); }

    template <bool overclock>
    bool Board::advanceToM68KEdgeAtSpeed(unsigned &remaining)
    {
        static_assert(Scheduler::M68KDivider <= VDP::maxRasterBatch);
        while (remaining != 0)
        {
            const auto edge = overclock ? scheduler_.overclockedEdge() : Scheduler::fixedEdges[scheduler_.fixedPhase_];
            // Mantém a transferência no ciclo exato, antes dos demais chips.
            if (remaining < edge.cycles ||
                (vdp_.hasPendingTransfer() && vdp_.cyclesUntilAccessSlot() < edge.cycles))
            {
                --remaining;
                if (clock())
                    return true;
                continue;
            }

            remaining -= edge.cycles;
            scheduler_.masterCycles_ += edge.cycles;
            scheduler_.fixedPhase_ = edge.tick.nextPhase;
            const bool m68k = overclock ? scheduler_.advanceM68KPhase(edge.cycles) : edge.tick.ym2612;
            vdp_.advanceRaster(edge.cycles);
            Scheduler::clockChips(*this, edge.tick, m68k);
            if (m68k)
                return true;
        }
        return false;
    }

    bool Board::advanceToM68KEdgeSlow(unsigned &remaining)
    {
        if (scheduler_.m68kClockPercent_ != Scheduler::normalClockPercent)
            return advanceToM68KEdgeAtSpeed<true>(remaining);
        return advanceToM68KEdgeAtSpeed<false>(remaining);
    }

    void Board::setM68KInterruptLevel(unsigned level)
    {
        if (level > 7)
            throw std::invalid_argument("Nível de interrupção do 68000 fora de 0..7");
        externalInterruptLevel_ = level;
        updateM68KInterruptLevel();
    }
    void Board::clockVDP()
    {
        vdp_.clock();
    }

    void Board::updateM68KInterruptLevel()
    {
        const auto instructions = cpu_.state().instructions;
        const auto vdpLevel = vdp_.interruptLevel(instructions >= sampleHIntAfter_, instructions >= sampleVIntAfter_);
        cpu_.driveInterruptLevel(std::max(externalInterruptLevel_, vdpLevel));
        // Uma habilitação tardia depende de instruções concluídas, não do raster.
        if (instructions < sampleHIntAfter_ || instructions < sampleVIntAfter_)
            nextM68KInterruptCheck_ = 0;
        else
            nextM68KInterruptCheck_ = masterCycles() + vdp_.cyclesUntilM68KInterruptChange();
    }

    bool Board::tryAcknowledgeInterrupt(unsigned level, M68KInterruptResponse &response)
    {
        const auto vdpLevel = vdp_.interruptLevel();
        // O VDP reconhece o pedido de maior prioridade quando recebe INTAK.
        if ((level == 6 || level == 4) && vdpLevel >= level)
        {
            record(Event::Acknowledge, vdpLevel);
            vdp_.acknowledgeInterrupt(vdpLevel);
        }
        updateM68KInterruptLevel();
        return M68KBus::tryAcknowledgeInterrupt(level, response);
    }
    void Board::clockM68K()
    {
        if (masterCycles() >= nextM68KInterruptCheck_)
            updateM68KInterruptLevel();
        if (!vdp_.dmaBlocksM68K())
            cpu_.clockBoard();
        else if (scheduler_.masterCycles() >= nextM68KBusDelay_)
            nextM68KBusDelay_ = scheduler_.masterCycles() + m68kBusDelayInterval;
    }
    void Board::clockZ80()
    {
        sampleAudio();
        sn76489_.clock();
        if (!z80ResetAsserted_)
        {
            if (masterCycles() >= nextZ80InterruptCheck_)
            {
                z80_.setIRQ(vdp_.z80InterruptAsserted());
                nextZ80InterruptCheck_ = masterCycles() + vdp_.cyclesUntilZ80InterruptChange();
            }
            z80_.tickWithoutObserver();
        }
    }

    void Board::sampleAudio()
    {
        // Centraliza o PSG e dá ao FM margem de amplitude antes da soma.
        const auto psg = sn76489_.sample();
        const auto &fm = ym2612_.sample();
        const std::int64_t left = psg + fm[0] * 3 / 4;
        const std::int64_t right = psg + fm[1] * 3 / 4;
        audioArea_[0] += left * audioPhaseStep;
        audioArea_[1] += right * audioPhaseStep;
        audioPhase_ += audioPhaseStep;
        if (audioPhase_ >= Scheduler::MasterClock)
            emitAudioSample(left, right);
    }

    void Board::emitAudioSample(std::int64_t left, std::int64_t right)
    {
        const std::array<std::int64_t, AudioChannels> level{left, right};
        audioPhase_ -= Scheduler::MasterClock;
        const bool accept = audioSamples_.size() < audioBufferLimit;
        for (unsigned channel = 0; channel < AudioChannels; ++channel)
        {
            const auto remainder = level[channel] * audioPhase_;
            const double input = (audioArea_[channel] - remainder) * pcmScale;
            audioArea_[channel] = remainder;
            const double output = input - audioPreviousInput_[channel] + audioHighPass * audioPreviousOutput_[channel];
            audioPreviousInput_[channel] = input;
            audioPreviousOutput_[channel] = output;
            if (accept)
                audioSamples_.push_back(static_cast<float>(std::clamp(output, -1.0, 1.0) * masterAudioGain_));
        }
    }

    void Board::setAudioSettings(const Common::AudioSettings &settings)
    {
        masterAudioGain_ = settings.master.effectiveVolume() / 100.0;
        sn76489_.setAudioControls(settings.psg);
        ym2612_.setAudioControls(settings.fm, settings.dac);
    }

    void Board::takeAudio(std::vector<float> &samples)
    {
        samples.clear();
        samples.swap(audioSamples_);
    }
    bool Board::z80BusGranted() const
    {
        return z80ResetAsserted_ ||
               (z80BusRequested_ && (z80_.pins().signals & Z80Pins::BusAck));
    }
    bool Board::z80BusUnavailable(std::uint32_t address) const
    {
        return address >= 0xa00000 && address <= 0xa0ffff && !z80BusGranted();
    }
    void Board::setZ80BusRequest(bool requested)
    {
        z80BusRequested_ = requested;
        z80_.setBusRequest(requested);
    }
    void Board::setZ80Reset(bool asserted)
    {
        if (asserted && !z80ResetAsserted_)
        {
            z80_.reset();
            nextZ80InterruptCheck_ = 0;
            z80_.setBusRequest(z80BusRequested_);
            record(Event::YmReset, 0);
            ym2612_.reset();
        }
        z80ResetAsserted_ = asserted;
    }
    void Board::writeZ80BankBit(std::uint8_t value)
    {
        // Nove escritas seriais formam A15-A23, começando pelo bit menos significativo.
        z80Bank_ = std::uint16_t((z80Bank_ >> 1) | ((value & 1) << 8));
    }
    std::optional<std::uint16_t> Board::peekM68KInstructionWord(std::uint32_t address) const
    {
        address &= 0xffffff;
        if (address & 1)
            return std::nullopt;
        if (cpu_.atInstructionBoundary())
        {
            const auto &state = cpu_.state();
            const auto offset = (address - state.pc) & 0xffffff;
            if (offset <= 2)
                return state.prefetch[offset / 2];
        }
        if (const auto *page = readPage(address))
            return pageWord(page, address);
        if (address <= Cartridge::windowEnd)
            return cartridge_.readWord(address);
        if (address >= 0xa00000 && address <= 0xa03fff && !z80BusUnavailable(address))
        {
            const auto value = audioRam_.read(address & 0x1fff);
            return (std::uint16_t(value) << 8) | value;
        }
        return std::nullopt;
    }

    std::uint8_t Board::readByte(std::uint32_t address)
    {
        if (const auto *page = readPage(address))
            return page[address & 0xffff];
        address = decodeVdpAddress(address);
        // O pré-fetch do 68000 fornece o valor do barramento aberto quando nenhum dispositivo responde.
        if (z80BusUnavailable(address) || (address >= 0x400000 && address <= 0x7fffff) ||
            unusedIoRegisters(address) || (address & ~7u) == 0xc00018)
        {
            const auto word = cpu_.state().prefetch[1];
            return (address & 1) ? std::uint8_t(word) : std::uint8_t(word >> 8);
        }
        if (cartridge_.sf004Mapper_ && (address & 0xffff00) == 0xa13000)
            return (address & 1) ? cartridge_.mapperRegisters_[Cartridge::sf004Bank] : 0;
        // Estado inativo da janela do Edge 16 para jogos executados sem modem.
        if (edgeModemWindow(address))
            return 0;
        if (address <= Cartridge::windowEnd)
        {
            const auto bus = cpu_.state().prefetch[1];
            return cartridge_.readByte(address, std::uint8_t((address & 1) ? bus : bus >> 8));
        }
        if (address >= 0xa10000 && address <= 0xa1001f)
            return controllers_.readByte(address - 0xa10000, scheduler_.masterCycles());
        if (address >= 0xa00000 && address <= 0xa03fff)
            return audioRam_.read(address & 0x1fff);
        if (address >= 0xa04000 && address < 0xa06000)
            return ym2612_.readPort(address & 3);
        if (address == 0xa11100)
            return std::uint8_t(readWord(address) >> 8);
        // RESET do Z80 é somente escrita. CLR.W também lê o barramento antes de escrever.
        if (address == 0xa11200)
            return std::uint8_t(m68kProgramBusWord_ >> 8);
        if (address == 0xa11101 || address == 0xa11201)
            return std::uint8_t(m68kProgramBusWord_);
        if (address >= 0xc00000 && address <= 0xc00007)
        {
            const auto word = readWord(address & ~1u);
            return (address & 1) ? std::uint8_t(word) : std::uint8_t(word >> 8);
        }
        if (address >= 0xc00008 && address <= 0xc0000f)
        {
            const auto counter = vdp_.readHvCounter();
            return (address & 1) ? std::uint8_t(counter) : std::uint8_t(counter >> 8);
        }
        notImplemented();
    }

    std::uint16_t Board::readWord(std::uint32_t address)
    {
        if (address & 1)
            throw std::invalid_argument("Unaligned 68000 word read");
        if (const auto *page = readPage(address))
            return pageWord(page, address);
        address = decodeVdpAddress(address);
        if (address <= Cartridge::windowEnd)
        {
            if (cartridge_.sf004Mapper_)
                return (std::uint16_t(readByte(address)) << 8) | readByte(address + 1);
            return cartridge_.readWord(address);
        }
        if (z80BusUnavailable(address))
            return cpu_.state().prefetch[1];
        if (address >= 0xa00000 && address < 0xa06000)
        {
            const auto value = readByte(address);
            return (std::uint16_t(value) << 8) | value;
        }
        if (address == 0xa11100)
        {
            // O registrador sinaliza BUSACK apenas com o Z80 fora de RESET.
            const bool busAcknowledged = !z80ResetAsserted_ && z80BusGranted();
            return (m68kProgramBusWord_ & 0xfeff) | (busAcknowledged ? 0 : 0x0100);
        }
        if (address == 0xc00004 || address == 0xc00006)
        {
            const auto status = vdp_.readStatus();
            record(Event::Status, status);
            return (m68kProgramBusWord_ & 0xfc00) | status;
        }
        if (address >= 0xc00008 && address <= 0xc0000e)
            return vdp_.readHvCounter();
        if (address == 0xc00000 || address == 0xc00002)
            return vdp_.readData();
        return (std::uint16_t(readByte(address)) << 8) | readByte(address + 1);
    }

    bool Board::readVdpData(std::uint16_t &value)
    {
        const bool ok = vdp_.tryReadData(value);
        record(ok ? Event::DataRead : Event::ReadWait, ok ? value : 0);
        return ok;
    }

    bool Board::writeVdpData(std::uint16_t value)
    {
        const bool ok = vdp_.tryWriteData(value);
        record(ok ? Event::DataWrite : Event::WriteWait, value);
        return ok;
    }

    unsigned Board::writeVdpControl(std::uint16_t value)
    {
        // R0/R1 habilitam os pedidos, R10 recarrega H-INT e R12 muda
        // a posição das duas bordas. A segunda metade de um comando não altera Rn.
        if (!vdp_.commandPending_ && (value & 0xc000) == 0x8000)
        {
            const unsigned reg = (value >> 8) & 31;
            if (reg == 0 || reg == 1 || reg == 10 || reg == 12)
                nextM68KInterruptCheck_ = 0;
            if (reg == 12)
                nextZ80InterruptCheck_ = 0;
        }
        record(Event::Control, value);
        return vdp_.writeControl(value);
    }

    bool Board::tryReadByte(std::uint32_t address, std::uint8_t &value)
    {
        if (!m68kBusReady())
            return false;
        const auto port = decodeVdpAddress(address);
        if ((port & ~7u) == 0xc00010) // O PSG não confirma leituras.
            return false;
        if ((port & ~3u) == 0xc00000)
        {
            std::uint16_t word;
            if (!readVdpData(word))
                return false;
            value = (address & 1) ? std::uint8_t(word) : std::uint8_t(word >> 8);
            return true;
        }
        return M68KBus::tryReadByte(address, value);
    }

    bool Board::tryReadWord(std::uint32_t address, std::uint16_t &value)
    {
        if (!m68kBusReady())
            return false;
        if (const auto *page = readPage(address); page && !(address & 1))
        {
            value = pageWord(page, address);
            return true;
        }
        address = decodeVdpAddress(address);
        if ((address & ~7u) == 0xc00010)
            return false;
        if (address == 0xc00000 || address == 0xc00002)
            return readVdpData(value);
        return M68KBus::tryReadWord(address, value);
    }

    void Board::writeByte(std::uint32_t address, std::uint8_t value)
    {
        address = decodeVdpAddress(address);
        if (z80BusUnavailable(address) || unusedIoRegisters(address) || edgeModemWindow(address) || memoryModeRegister(address))
            return;
        if (writeMapper(address, value, false))
            return;
        if (address <= Cartridge::windowEnd)
        {
            cartridge_.writeByte(address, value);
            return;
        }
        if (address >= 0xc00000 && address <= 0xc00003)
        {
            vdp_.writeData(vdpPortByte(value));
            return;
        }
        if ((address & ~3u) == 0xc00004)
        {
            writeVdpControl(vdpPortByte(value));
            return;
        }
        if (address >= 0xa04000 && address < 0xa06000)
        {
            record(Event::YmWrite, value, address & 3);
            ym2612_.writePort(address & 3, value);
            return;
        }
        if (address >= 0xa06000 && address <= 0xa060ff && !(address & 1))
        {
            writeZ80BankBit(value);
            return;
        }
        if ((address & ~7u) == 0xc00018)
            return; // Porta sem uso e registrador de teste (efeitos de teste não modelados).
        if (address >= 0xc00010 && address <= 0xc00017)
        {
            if (address & 1)
            {
                record(Event::PsgWrite, value);
                sn76489_.write(value);
            }
            return;
        }
        if (address >= 0xa00000 && address <= 0xa03fff)
        {
            audioRam_.write(address & 0x1fff, value);
            return;
        }
        if (address == 0xa11100)
        {
            setZ80BusRequest((value & 1) != 0);
            return;
        }
        if (address == 0xa11101 || address == 0xa11201)
            return; // O registrador usa somente o byte alto.
        if (address == 0xa11200)
        {
            setZ80Reset((value & 1) == 0);
            return;
        }
        if (address >= 0xa10000 && address <= 0xa1001f)
        {
            controllers_.writeByte(address - 0xa10000, value, scheduler_.masterCycles());
            return;
        }
        if (address >= 0xe00000 && address <= 0xffffff)
        {
            workRam_.write(address & 0xffff, value);
            return;
        }
        notImplemented();
    }

    void Board::writeWord(std::uint32_t address, std::uint16_t value)
    {
        if (address & 1)
            throw std::invalid_argument("Unaligned 68000 word write");
        address = decodeVdpAddress(address);
        if (z80BusUnavailable(address) || unusedIoRegisters(address) || edgeModemWindow(address) || memoryModeRegister(address))
            return;
        if (writeMapper(address, value, true))
            return;
        if (address <= Cartridge::windowEnd)
        {
            cartridge_.writeWord(address, value);
            return;
        }
        if (address >= 0xa04000 && address < 0xa06000)
        {
            writeByte(address, std::uint8_t(value >> 8));
            return;
        }
        if (address >= 0xa06000 && address <= 0xa060fe)
        {
            writeByte(address, std::uint8_t(value >> 8));
            return;
        }
        if ((address & ~7u) == 0xc00018)
            return;
        if (address >= 0xc00010 && address <= 0xc00016)
        {
            record(Event::PsgWrite, std::uint8_t(value));
            sn76489_.write(std::uint8_t(value));
            return;
        }
        if (address >= 0xa00000 && address <= 0xa03ffe)
        {
            writeByte(address, std::uint8_t(value >> 8));
            return;
        }
        if (address == 0xa11100 || address == 0xa11200)
        {
            writeByte(address, std::uint8_t(value >> 8));
            return;
        }
        if (address == 0xc00004 || address == 0xc00006)
        {
            writeVdpControl(value);
            return;
        }
        if (address == 0xc00000 || address == 0xc00002)
        {
            vdp_.writeData(value);
            return;
        }
        if (address >= 0xa10000 && address <= 0xa1001e)
        {
            controllers_.writeByte(address + 1 - 0xa10000, static_cast<std::uint8_t>(value), scheduler_.masterCycles());
            return;
        }
        if (address >= 0xe00000 && address < 0xffffff)
        {
            workRam_.write(address & 0xffff, std::uint8_t(value >> 8));
            workRam_.write((address + 1) & 0xffff, std::uint8_t(value));
            return;
        }
        notImplemented();
    }

    bool Board::tryWriteByte(std::uint32_t address, std::uint8_t value)
    {
        if (!m68kBusReady())
            return false;
        // O barramento do Mega Drive confirma o ciclo de TAS sem gravar o byte.
        if (cpu_.pins().readModifyWrite)
            return true;
        address = decodeVdpAddress(address);
        if (address >= 0xc00000 && address <= 0xc00003)
            return writeVdpData(vdpPortByte(value));
        if ((address & ~3u) == 0xc00004)
            return tryWriteWord(address & ~1u, vdpPortByte(value));
        writeByte(address, value);
        return true;
    }

    bool Board::tryWriteWord(std::uint32_t address, std::uint16_t value)
    {
        if (!m68kBusReady())
            return false;
        address = decodeVdpAddress(address);
        if (address == 0xc00000 || address == 0xc00002)
            return writeVdpData(value);
        if (address == 0xc00004 || address == 0xc00006)
        {
            const auto enabledLevel = writeVdpControl(value);
            // A instrução que escreve e a instrução seguinte terminam antes da amostragem.
            if (enabledLevel == 4)
                sampleHIntAfter_ = cpu_.state().instructions + 2;
            else if (enabledLevel == 6)
                sampleVIntAfter_ = cpu_.state().instructions + 2;
            return true;
        }
        writeWord(address, value);
        return true;
    }
    std::uint8_t Board::readMemory(std::uint16_t address) const
    {
        if (address < 0x4000)
            return audioRam_.read(address & 0x1fff);
        if (address >= 0x4000 && address < 0x6000)
            return ym2612_.readPort(address & 3);
        if (address >= 0x6000 && address < 0x7f00)
            return 0xff; // O seletor de banco só aceita escrita. O restante da faixa está livre.
        if (address >= 0x8000)
        {
            const auto mapped = (std::uint32_t(z80Bank_) << 15) | (address & 0x7fff);
            if (const auto *page = readPage(mapped))
                return page[mapped & 0xffff];
            if (mapped <= Cartridge::windowEnd)
                return cartridge_.readByte(mapped, std::uint8_t(cpu_.state().prefetch[1] >> 8));
        }
        notImplemented();
    }
    void Board::writeMemory(std::uint16_t address, std::uint8_t value)
    {
        if (address >= 0x4000 && address < 0x6000)
        {
            record(Event::Z80YmWrite, value, address & 3);
            ym2612_.writePort(address & 3, value);
            return;
        }
        if (address >= 0x6000 && address <= 0x60ff)
        {
            writeZ80BankBit(value);
            return;
        }
        if (address >= 0x6100 && address < 0x7f00)
            return;
        if (address >= 0x8000)
        {
            const auto mapped = (std::uint32_t(z80Bank_) << 15) | (address & 0x7fff);
            if (writeMapper(mapped, value, false))
                return;
            if (mapped <= Cartridge::windowEnd)
            {
                cartridge_.writeByte(mapped, value);
                return;
            }
            if (mapped >= 0xe00000)
            {
                workRam_.write(mapped & 0xffff, value);
                return;
            }
            if (mapped >= 0xc00010 && mapped <= 0xc00017)
            {
                if (mapped & 1)
                {
                    record(Event::Z80PsgWrite, value);
                    sn76489_.write(value);
                }
                return;
            }
            notImplemented();
        }
        if (address == 0x7f11 || address == 0x7f13 ||
            address == 0x7f15 || address == 0x7f17)
        {
            record(Event::Z80PsgWrite, value);
            sn76489_.write(value);
            return;
        }
        if (address < 0x4000)
        {
            audioRam_.write(address & 0x1fff, value);
            return;
        }
        notImplemented();
    }
    // No modo Genesis, o Z80 acessa os periféricos pelo espaço de memória.
    std::uint8_t Board::input(std::uint16_t) { return 0xff; }
    void Board::output(std::uint16_t, std::uint8_t) {}
}
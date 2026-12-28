#include "Core/Board.h"
#include "Common/Hash.h"
#include "Core/State/StateArchive.h"
#include <stdexcept>

namespace R2MEGA::Core
{
    namespace
    {
        constexpr std::uint32_t stateMagic = 0x444d3252; // R2MD
        // Incremente a versão ao alterar os campos ou a ordem da serialização.
        constexpr std::uint32_t stateVersion = 14;
    }

    std::vector<std::uint8_t> Board::saveState()
    {
        if (cartridge_.rom().empty())
            throw std::runtime_error("Load a ROM before saving a state.");
        std::vector<std::uint8_t> data;
        data.reserve(1024 * 1024);
        StateArchive ar(data);
        auto magic = stateMagic, version = stateVersion;
        auto romHash = Common::fnv1a64(cartridge_.rom());
        auto romSize = static_cast<std::uint64_t>(cartridge_.rom().size());
        ar(magic, version, romHash, romSize);
        archiveState(ar);
        bool japaneseConsole = consoleRegion() == ConsoleRegion::Japan;
        ar(japaneseConsole);
        auto checksum = Common::fnv1a64(data);
        ar(checksum);
        return data;
    }

    std::unique_ptr<Board> Board::restoredState(const std::vector<std::uint8_t> &data) const
    {
        if (cartridge_.rom().empty() || data.size() < sizeof(std::uint64_t))
            throw std::runtime_error("No ROM loaded or truncated save state.");

        const auto payloadSize = data.size() - sizeof(std::uint64_t);
        std::uint64_t checksum = 0;
        for (unsigned i = 0; i < sizeof(checksum); ++i)
            checksum |= static_cast<std::uint64_t>(data[payloadSize + i]) << (8 * i);
        if (checksum != Common::fnv1a64(data.data(), payloadSize))
            throw std::runtime_error("Save state checksum mismatch.");

        StateArchive ar(data, payloadSize);
        std::uint32_t magic = 0, version = 0;
        std::uint64_t romHash = 0, romSize = 0;
        ar(magic, version, romHash, romSize);
        if (magic != stateMagic || version != stateVersion ||
            romSize != cartridge_.rom().size() || romHash != Common::fnv1a64(cartridge_.rom()))
            throw std::runtime_error("Save state is incompatible with this ROM or emulator version.");

        auto next = std::make_unique<Board>();
        next->insertCartridge(cartridge_);
        next->setM68KClockPercent(scheduler_.m68kClockPercent_);
        next->archiveState(ar);
        bool japaneseConsole = false;
        ar(japaneseConsole);
        next->setConsoleRegion(japaneseConsole ? ConsoleRegion::Japan : ConsoleRegion::Usa);
        ar.finish();
        return next;
    }

    void Board::captureRewindState(std::vector<std::uint8_t> &data, bool transparency, bool dithering)
    {
        data.clear();
        StateArchive ar(data);
        archiveState(ar);
        vdp_.archiveRewindTransparency(ar, transparency, dithering);
    }

    void Board::restoreRewindState(const std::vector<std::uint8_t> &data)
    {
        StateArchive ar(data, data.size());
        archiveState(ar);
        vdp_.archiveRewindTransparency(ar, false, false);
        ar.finish();
        audioSamples_.clear();
    }

    void Board::archiveState(StateArchive &ar)
    {
        if (ar.reading())
            nextM68KInterruptCheck_ = nextZ80InterruptCheck_ = 0;
        cpu_.archiveState(ar);
        auto z80 = z80_.snapshot();
        z80.stateArchive(ar);
        if (ar.reading())
            z80_.restore(z80);

        cartridge_.archiveState(ar);
        if (ar.reading())
            mapCartridgePages();
        workRam_.archiveState(ar);
        audioRam_.archiveState(ar);
        vdp_.archiveState(ar);
        ym2612_.archiveState(ar);
        sn76489_.archiveState(ar);
        controllers_.archiveState(ar);
        scheduler_.archiveState(ar);
        ar(cartridgeVresAsserted_, z80BusRequested_, z80ResetAsserted_, z80Bank_, externalInterruptLevel_,
           nextM68KBusDelay_, m68kBusWait_, m68kProgramBusWord_, audioPhase_, audioArea_,
           audioPreviousInput_, audioPreviousOutput_, sampleHIntAfter_, sampleVIntAfter_);
        if (ar.reading() && (z80Bank_ > 0x1ff || externalInterruptLevel_ > 7 || audioPhase_ >= Scheduler::MasterClock))
            throw std::runtime_error("Invalid board save state.");
    }

    void Scheduler::archiveState(StateArchive &ar)
    {
        // O formato grava as duas fases fixas separadas.
        auto ym2612Phase = fixedPhase_ % M68KDivider;
        auto z80Phase = fixedPhase_ % Z80Divider;
        auto m68kPhase = m68kClockPercent_ == normalClockPercent ? ym2612Phase * normalClockPercent : m68kPhase_;
        ar(masterCycles_, ym2612Phase, z80Phase, m68kPhase);
        if (!ar.reading())
            return;
        if (ym2612Phase >= M68KDivider || z80Phase >= Z80Divider || m68kPhase >= m68kPhasePeriod)
            throw std::runtime_error("Invalid scheduler save state.");
        // Existe uma única fase comum para cada par, pois os divisores são coprimos.
        fixedPhase_ = ym2612Phase;
        while (fixedPhase_ % Z80Divider != z80Phase)
            fixedPhase_ += M68KDivider;
        m68kPhase_ = m68kPhase;
    }

    void ControllerPorts::archiveState(StateArchive &ar)
    {
        ar(registers_);
        for (auto &pad : pads_)
            ar(pad.sixButton, pad.pulses, pad.deadline, pad.thReleaseDeadline);
        input_.archiveState(ar);
    }

    void ControllerInput::archiveState(StateArchive &ar)
    {
        ar(buttons_);
    }

    void Cartridge::archiveState(StateArchive &ar)
    {
        ar(mapperRegisters_, acclaimEepromSelected_, saveRamEnabled_, saveRamWriteProtected_);
        if (ar.reading() && acclaimEepromSelected_ && (!eeprom_ || eepromWiring_ != EepromWiring::Acclaim32))
            throw std::runtime_error("Invalid cartridge save state.");
        if (ar.reading() && realtecMapper_ &&
            (mapperRegisters_[realtecMode] > realtecGame || mapperRegisters_[realtecBankMask] > 3 ||
             mapperRegisters_[realtecBankSelect] > 3))
            throw std::runtime_error("Invalid Realtec mapper save state.");
        saveRam_.archiveState(ar);
        if (eeprom_)
            eeprom_->archiveState(ar);
    }

    void CartridgeSRAM::archiveState(StateArchive &ar)
    {
        ar(bytes_);
    }

    void EEPROM24Cxx::archiveState(StateArchive &ar)
    {
        ar(bytes_, pendingPage_, writeBase_, writeOffset_, pageDirty_, clock_, masterData_, pullDataLow_,
           phase_, afterAck_, address_, bits_, input_);
        if (ar.reading() && (address_ >= bytes_.size() || writeOffset_ >= writeBufferSize() || bits_ > 8 ||
                             phase_ > Phase::ReadAck || afterAck_ > Phase::ReadAck))
            throw std::runtime_error("Invalid EEPROM save state.");
    }

    void SN76489::archiveState(StateArchive &ar)
    {
        ar(registers_, volumeWritten_, counters_, polarity_, noiseShift_, divider_, latched_);
        if (ar.reading())
        {
            if (latched_ >= registers_.size() || divider_ >= 16 ||
                registers_[1] > 15 || registers_[3] > 15 || registers_[5] > 15 || registers_[7] > 15)
                throw std::runtime_error("Invalid PSG save state.");
            updateOutput();
        }
    }

    void VDP::archiveState(StateArchive &ar)
    {
        if (!ar.reading())
            materialize(); // A captura GPU pode ter buscas de planos pendentes.
        ar(cycleInLine_, line_, frame_, videoOutputEnabled_, interlaceMode_, oddField_, verticalInterruptPending_,
           verticalAdvanced_, z80Interrupt_, verticalInterruptFlag_, horizontalInterruptPending_, horizontalInterruptCounter_, registers_,
           lineHorizontalScroll_, lineVerticalScroll_);
        ar(planes_.next, planes_.stage, planes_.scrollReady);
        if (ar.reading() && (planes_.next > 42 || planes_.stage > 2 ||
                             (planes_.next == 42 && planes_.stage != 0)))
            throw std::runtime_error("Invalid plane fetch state.");
        for (auto &plane : planes_.pairs)
            for (auto &pair : plane)
            {
                ar(pair.pattern, pair.attribute, pair.sourceY, pair.window);
                if (ar.reading() && pair.sourceY >= verticalScrollRange)
                    throw std::runtime_error("Invalid plane row.");
            }
        vram_.archiveState(ar);
        cram_.archiveState(ar);
        vsram_.archiveState(ar);
        if (ar.reading())
        {
            raster_.reset();
            pendingLines_.reset();
            captured_ = captureWidth_ = 0;
        }
        ar(rgbPalette_, pixels_);
        for (auto &row : dithering_->samples)
            for (auto &sample : row)
            {
                ar(sample.color, sample.sourceX);
                if (ar.reading() && sample.sourceX >= horizontalScrollWidth)
                    throw std::runtime_error("Invalid VDP background save state.");
            }
        ar(dithering_->visibleSprites);
        for (auto &pixel : spriteLine_)
        {
            ar(pixel.color, pixel.priority);
            if (ar.reading() && pixel.color >= rgbPalette_.size())
                throw std::runtime_error("Invalid VDP sprite save state.");
        }
        auto &p = sprites_;
        ar(spriteCache_, p.visible, p.scanned, p.link, p.count, p.fetched, p.rowCount, p.index,
           p.column, p.tiles, p.canMask, p.masked);
        for (auto &row : p.rows)
        {
            ar(row.x, row.attribute, row.size, row.row);
            if (ar.reading() && (row.x > 511 || (row.size > 15 && row.size != 255) || row.row > 63))
                throw std::runtime_error("Invalid sprite row.");
        }
        if (ar.reading())
        {
            if (p.scanned > 80 || p.scanned % 2 || p.count > p.scanned || p.fetched > p.count ||
                (p.scanned < 80 && p.link >= 80) || p.rowCount > 80 || p.index > p.rowCount ||
                p.column > 3 || p.tiles > 40)
                throw std::runtime_error("Invalid sprite pipeline.");
            for (auto link : p.visible)
                if (link >= 80)
                    throw std::runtime_error("Invalid sprite link.");
        }
        ar(spriteCollision_, spriteOverflow_, address_, code_, commandPending_, dmaMode_, dmaActive_,
           dmaFillPending_, dmaRemaining_, dmaSource_, dmaSlots_, dmaCopyByte_, dmaFillValue_);
        for (auto &entry : fifo_)
        {
            ar(entry.address, entry.value, entry.code, entry.stage);
            if (ar.reading() && (entry.address > 0x1ffff || entry.stage > FifoStage::Vram128 ||
                                 ((entry.code & 15) == 1) != (entry.stage >= FifoStage::LowByte)))
                throw std::runtime_error("Invalid VDP FIFO entry.");
        }
        ar(fifoHead_, fifoCount_, displayHistory_, latchedHv_, readStage_, readBuffer_, readAddress_, readCode_);
        if (ar.reading() && (line_ >= linesPerFrame || cycleInLine_ >= masterCyclesPerLine ||
                             address_ > 0x1ffff || readAddress_ > 0x1ffff ||
                             readStage_ > ReadStage::Ready || (readCode_ & ~0x0c) != 0 ||
                             (readStage_ == ReadStage::LowByte && readCode_ != 0) ||
                             (readStage_ != ReadStage::Idle && (commandPending_ || readCode_ != (code_ & 0x1f))) ||
                             fifoHead_ >= fifo_.size() || fifoCount_ > fifo_.size() || dmaMode_ > DmaMode::Copy))
            throw std::runtime_error("Invalid VDP save state.");
        if (ar.reading())
        {
            selectRasterSchedule();
            updateWindowRange();
            dithering_->outputPosition = {};
        }
    }

    void VDP::archiveRewindTransparency(StateArchive &ar, bool enabled, bool smoothDithering)
    {
        bool hasOutput = enabled && transparency_ && &transparencyPixels(smoothDithering) == &transparency_->output;
        ar(hasOutput);
        if (ar.reading() && transparency_)
        {
            // O próximo quadro completo volta a fornecer as amostras usadas pelo filtro.
            transparency_->firstCompleteFrame = frame_ + ((line_ == 0 && cycleInLine_ == 0) ? 1 : 2);
            transparency_->outputPosition = {};
        }
        if (!hasOutput)
            return;

        ar(smoothDithering);
        if (ar.reading() && !transparency_)
        {
            // O histórico pode conter a imagem filtrada de antes de desligar o filtro.
            ar.skip(width * height * sizeof(Pixels::value_type));
            return;
        }
        ar(transparency_->output);
        if (ar.reading())
            transparency_->outputPosition = {frame_, line_, cycleInLine_, visibleWidth(), smoothDithering};
    }
}
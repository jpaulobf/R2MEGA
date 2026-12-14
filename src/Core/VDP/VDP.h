#pragma once

#include <cstdint>
#include <array>
#include <bitset>
#include <functional>
#include <memory>
#include "Common/RenderLayers.h"
#include "Core/Memory/VRAM.h"
#include "Core/Memory/CRAM.h"
#include "Core/Memory/VSRAM.h"

namespace R2MEGA::Core
{
    class StateArchive;

    // Base temporal do VDP NTSC em H32 e H40, acionada a cada ciclo mestre.
    class VDP
    {
    public:
        static constexpr std::uint32_t masterCyclesPerLine = 3420;
        static constexpr std::uint32_t masterCyclesPerDot = 10;
        static constexpr std::uint32_t h40MasterCyclesPerDot = 8;
        static constexpr std::uint32_t linesPerFrame = 262;
        static constexpr std::uint32_t visibleLines = 224;
        static constexpr std::uint32_t verticalInterruptCycle = 770;
        static constexpr std::uint32_t horizontalInterruptCycle = 280;

        void reset();
        void clock();
        // Controla apenas a produção de pixels. O estado visível ao jogo continua avançando.
        void setVideoOutputEnabled(bool enabled) { videoOutputEnabled_ = enabled; }
        // Máscara de apresentação aplicada na composição, após a avaliação dos sprites.
        void setRenderLayers(const Common::RenderLayers &layers) { renderLayers_ = layers; }
        void setSpriteUnlimited(bool enabled) { spriteUnlimited_ = enabled; }

        std::uint32_t cycleInLine() const { return cycleInLine_; }
        std::uint32_t dot() const { return cycleInLine_ / ((registers_[12] & 1) ? h40MasterCyclesPerDot : masterCyclesPerDot); }
        std::uint32_t line() const { return line_; }
        std::uint64_t frame() const { return frame_; }

        // Leitura da porta de controle em $C00004/$C00006.
        std::uint16_t readStatus();
        // Em $C00008, V ocupa o byte alto e H ocupa o byte baixo.
        std::uint16_t readHvCounter() const;
        // V-INT tem prioridade sobre H-INT; cada pedido permanece até o reconhecimento.
        unsigned interruptLevel(bool sampleHorizontal = true, bool sampleVertical = true) const
        {
            if (sampleVertical && verticalInterruptPending_ && (registers_[1] & 0x20))
                return 6;
            return sampleHorizontal && horizontalInterruptPending_ && (registers_[0] & 0x10) ? 4 : 0;
        }
        // A saída INT do Z80 vai do disparo vertical até o fim da primeira linha de VBlank.
        bool z80InterruptAsserted() const
        {
            return line_ == visibleLines && cycleInLine_ > verticalInterruptCycle;
        }
        void acknowledgeInterrupt(unsigned level);
        std::uint16_t readData();
        bool tryReadData(std::uint16_t &value);
        // Retorna o nível de uma interrupção pendente habilitada por esta escrita.
        unsigned writeControl(std::uint16_t value);
        void writeData(std::uint16_t value);
        bool tryWriteData(std::uint16_t value);
        void setDmaReader(std::function<std::uint16_t(std::uint32_t)> reader);
        bool dmaActive() const { return dmaActive_; }
        bool dmaBlocksM68K() const { return dmaActive_ && dmaMode_ == DmaMode::Bus; }
        std::uint32_t dmaRemaining() const { return dmaRemaining_; }

        std::uint8_t registerValue(unsigned index) const { return registers_.at(index); }
        std::uint8_t vramByte(std::uint16_t address) const { return vram_.read(address); }
        std::uint16_t cramWord(unsigned index) const { return cram_.read(index); }
        std::uint16_t vsramWord(unsigned index) const { return vsram_.read(index); }
        std::uint16_t dataAddress() const { return address_; }
        static constexpr unsigned h32Width = 256;
        static constexpr unsigned width = 320;
        static constexpr unsigned height = visibleLines;
        unsigned visibleWidth() const { return (registers_[12] & 1) ? width : h32Width; }
        // Em entrelaçamento, o buffer contém um campo de 224 linhas por vez.
        using Pixels = std::array<std::uint32_t, width * height>;
        const Pixels &pixels() const { return pixels_; }
        const Pixels &filteredPixels() const;
        // A captura fica disponível após produzir um quadro completo.
        void beginTransparencyCapture();
        void endTransparencyCapture() { transparency_.reset(); }
        const Pixels &transparencyPixels(bool smoothDithering = false) const;

    private:
        friend class Board;
        static constexpr unsigned activeStart = 860;
        static constexpr unsigned maxRasterBatch = h40MasterCyclesPerDot - 1;
        static constexpr bool atRasterDot(unsigned offset, bool h40)
        {
            return h40 ? offset % h40MasterCyclesPerDot == 0 : offset % masterCyclesPerDot == 0;
        }
        bool hasPendingTransfer() const { return fifoCount_ != 0 || dmaActive_; }
        // Consome até maxRasterBatch ciclos sem FIFO nem DMA ativos.
        void advanceRaster(unsigned cycles);
        void clockRaster();
        void clockDot(unsigned offset, bool h40);
        void archiveState(StateArchive &ar, unsigned version);
        void archiveRewindTransparency(StateArchive &ar, bool enabled, bool smoothDithering);

        static constexpr unsigned horizontalScrollWidth = 1024;
        static constexpr unsigned verticalScrollRange = 2048;
        Common::RenderLayers renderLayers_;
        bool spriteUnlimited_ = true;

        struct PlanePixel
        {
            std::uint8_t color = 0;
            bool priority = false;
            std::uint16_t sourceX = 0;
            std::uint16_t sourceY = 0;
        };
        struct TileRow
        {
            static constexpr unsigned invalidColumn = horizontalScrollWidth / 8;
            unsigned column = invalidColumn;
            std::uint32_t pattern = 0;
            std::uint16_t attribute = 0;
            std::uint16_t sourceY = 0;
            unsigned patternShiftMask = 0;

            std::uint8_t color(unsigned x) const;
            bool priority() const { return (attribute & 0x8000) != 0; }
        };
        struct BackgroundSample
        {
            std::uint32_t color = 0;
            std::uint16_t sourceX = 0;

            unsigned source() const { return color >> 24; }
            bool fromPlane() const { return source() >= 1 && source() <= 4; }
            unsigned plane() const { return (source() - 1) & 1; }
        };
        struct RasterSample
        {
            BackgroundSample background;
            std::uint32_t spriteColor = 0;
        };
        struct TransparencyPlaneSample
        {
            std::uint32_t color = 0;
            PlanePixel pixel;
            bool fromPlane = false;
        };
        struct TransparencySample
        {
            std::array<TransparencyPlaneSample, 2> planes;
            std::uint32_t sprite = 0;
            std::uint32_t backdrop = 0;
            std::uint8_t spriteIndex = 0;
            bool spritePriority = false;
            bool shadowHighlight = false;
        };
        using TransparencyRow = std::array<TransparencySample, width>;
        struct TransparencyFrame
        {
            std::array<TransparencyRow, height> samples{};
            std::array<Pixels, 2> blends{};
            Pixels output{};
            std::uint64_t firstCompleteFrame = 0;
            std::array<std::uint64_t, 5> outputPosition{};

            void detect(unsigned plane, unsigned visible);
            void softenEdges(unsigned plane, unsigned visible);
            void softenSparseTop(unsigned plane, unsigned visible,
                                 const std::array<unsigned, height> &origins);
        };
        using BackgroundRow = std::array<BackgroundSample, width>;
        struct DitheringColumns
        {
            std::array<std::array<std::uint16_t, horizontalScrollWidth>, 2> columns;

            void index(const BackgroundRow &row, unsigned visible);
            unsigned screenX(BackgroundSample sample) const { return columns[sample.plane()][sample.sourceX]; }
        };
        enum class DmaMode
        {
            Bus,
            Fill,
            Copy
        };
        PlanePixel planePixel(unsigned plane, unsigned x, unsigned y, unsigned tileShift);
        PlanePixel windowPixel(unsigned x, unsigned y, unsigned tileShift);
        TileRow fetchPlaneRow(unsigned plane, unsigned column, unsigned x, unsigned y, unsigned tileShift) const;
        TileRow fetchTileRow(unsigned column, unsigned entryAddress, unsigned y, unsigned tileShift) const;
        void invalidateTileRows();
        void updateWindowRange();
        void latchHorizontalScroll(unsigned y);
        void prepareSpriteLine(unsigned y);
        std::uint16_t vramWord(unsigned address) const;
        unsigned patternColor(unsigned tile, unsigned x, unsigned y, unsigned tileShift) const;
        bool interlaceMode2() const { return interlaceMode_ == 3; }
        unsigned rasterLine(unsigned y) const { return interlaceMode2() ? 2 * y + oddField_ : y; }
        bool displayEnabled() const { return (registers_[1] & 0x40) != 0; }
        void seedDisplayHistory() { displayHistory_ = displayEnabled() ? 0xffff : 0; }
        RasterSample renderSample(unsigned x, unsigned y, bool showDisplay, TransparencySample *transparency);
        BackgroundSample backgroundSample(PlanePixel pixel, unsigned plane) const;
        static std::uint32_t composeSprite(std::uint32_t background, bool shadow,
                                           bool shadowHighlight, PlanePixel sprite, std::uint32_t spriteColor);
        void blendBackgroundDithering(unsigned line, unsigned visible,
                                      const std::array<DitheringColumns, 4> &columns) const;
        void blendSparseBackgroundDithering(unsigned line, unsigned visible,
                                            const std::array<DitheringColumns, 4> &columns) const;
        void paintDithering(unsigned line, unsigned x, unsigned count, std::uint32_t rgb,
                            bool preserveBlended = false) const;
        std::uint32_t paletteColor(unsigned index) const { return 0xff000000u | rgbPalette_[index]; }
        std::uint32_t backdropColor() const;
        void startDma(DmaMode mode);
        bool externalAccessSlot();
        void clockAccessSlot();
        void queueDmaWord();
        void clockDma();
        void clockFifo();
        void finishDma();
        void queueDataWrite(std::uint16_t value, bool fromDma);
        void writeDataAt(std::uint16_t address, std::uint8_t code, std::uint16_t value);
        std::uint32_t cycleInLine_ = 0;
        std::uint32_t line_ = 0;
        std::uint64_t frame_ = 0;
        bool videoOutputEnabled_ = true;
        std::uint8_t interlaceMode_ = 0;
        bool oddField_ = false;
        bool verticalInterruptPending_ = false;
        bool verticalInterruptFlag_ = false;
        bool horizontalInterruptPending_ = false;
        std::uint8_t horizontalInterruptCounter_ = 0;
        std::array<std::uint8_t, 24> registers_{};
        std::uint16_t displayHistory_ = 0;
        std::array<std::uint16_t, 2> lineHorizontalScroll_{};
        std::array<std::uint16_t, 2> lineVerticalScroll_{};
        std::array<TileRow, 2> planeRows_{};
        TileRow windowRow_;
        unsigned windowStart_ = 0, windowWidth_ = 0;
        VRAM vram_;
        CRAM cram_;
        std::array<std::uint32_t, CRAM::size()> rgbPalette_{};
        VSRAM vsram_;
        Pixels pixels_{};
        struct DitheringFrame
        {
            std::array<BackgroundRow, height> samples{};
            std::array<std::bitset<width>, height> visibleSprites{};
            Pixels output{};
            std::array<std::uint64_t, 4> outputPosition{};
            bool hasBlendedPixels = false;
        };
        std::unique_ptr<DitheringFrame> dithering_ = std::make_unique<DitheringFrame>();
        std::unique_ptr<TransparencyFrame> transparency_;
        std::array<PlanePixel, width> spriteLine_{};
        bool spriteCollision_ = false;
        bool spriteOverflow_ = false;
        std::uint16_t address_ = 0;
        std::uint8_t code_ = 0;
        bool commandPending_ = false;
        std::function<std::uint16_t(std::uint32_t)> dmaReader_;
        DmaMode dmaMode_ = DmaMode::Bus;
        bool dmaActive_ = false;
        bool dmaFillPending_ = false;
        std::uint32_t dmaRemaining_ = 0;
        std::uint32_t dmaSource_ = 0;
        unsigned dmaSlots_ = 0;
        unsigned dmaQueued_ = 0;
        std::uint8_t dmaCopyByte_ = 0;
        std::uint16_t dmaFillValue_ = 0;
        struct FifoEntry
        {
            std::uint16_t address = 0, value = 0;
            std::uint8_t code = 0, slots = 0;
            bool dma = false;
        };
        std::array<FifoEntry, 4> fifo_{};
        unsigned fifoHead_ = 0, fifoCount_ = 0;
    };
}
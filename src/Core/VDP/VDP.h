#pragma once

#include <cstdint>
#include <array>
#include <bitset>
#include <functional>
#include <memory>
#include "Common/RenderLayers.h"
#include "VideoRaster.h"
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
        // Último clock antes da transição. O efeito é visível após clock().
        static constexpr unsigned verticalInterruptCycle = 619;
        static constexpr unsigned verticalInterruptCycleH40 = 651;
        static constexpr unsigned horizontalInterruptCycle = masterCyclesPerLine - 14 * masterCyclesPerDot - 1;
        static constexpr unsigned horizontalInterruptCycleH40 = masterCyclesPerLine - 16 * h40MasterCyclesPerDot - 1;

        VDP() { selectRasterSchedule(); }
        void reset();
        void clock();
        // Controla apenas a produção de pixels. O estado visível ao jogo continua avançando.
        void setVideoOutputEnabled(bool enabled)
        {
            if (captured_ && !enabled)
                finishCapture();
            videoOutputEnabled_ = enabled;
            selectRasterSchedule();
        }
        // Máscara de apresentação aplicada na composição, após a avaliação dos sprites.
        void setRenderLayers(const Common::RenderLayers &layers)
        {
            if (captured_)
                finishCapture();
            renderLayers_ = layers;
            layerMask_ = (layers.sprites << 15) | (layers.planeA << 16) | (layers.planeB << 17) | (layers.window << 18);
        }
        void setSpriteUnlimited(bool enabled) { spriteUnlimited_ = enabled; }

        std::uint32_t cycleInLine() const { return cycleInLine_; }
        std::uint32_t dot() const;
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
            return z80Interrupt_;
        }
        void acknowledgeInterrupt(unsigned level);
        // Acesso síncrono para diagnóstico. A CPU usa tryReadData e espera por DTACK.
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
        std::uint16_t dataAddress() const { return std::uint16_t(address_); }
        static constexpr unsigned h32Width = 256;
        static constexpr unsigned width = 320;
        static constexpr unsigned height = visibleLines;
        unsigned visibleWidth() const { return (registers_[12] & 1) ? width : h32Width; }
        // Em entrelaçamento, o buffer contém um campo de 224 linhas por vez.
        using Pixels = std::array<std::uint32_t, width * height>;
        const Pixels &pixels() const
        {
            materialize();
            return pixels_;
        }
        const VideoRaster *deferComposition(bool enable, bool smooth = false);
        const Pixels &filteredPixels() const;
        // A captura fica disponível após produzir um quadro completo.
        void beginTransparencyCapture(bool planes = true, bool sprites = false);
        void endTransparencyCapture() { transparency_.reset(); }
        const Pixels &transparencyPixels(bool smoothDithering = false) const;

    private:
        friend class Board;
        static constexpr unsigned activeStart = 860;
        static constexpr unsigned verticalScrollCycle = 280;
        unsigned counterLine() const
        {
            return verticalAdvanced_ ? (line_ + 1 == linesPerFrame ? 0 : line_ + 1) : line_;
        }
        void advanceVerticalCounter();
        void triggerVerticalInterrupt();
        unsigned cyclesUntilVerticalInterrupt() const;
        unsigned cyclesUntilM68KInterruptChange() const;
        unsigned cyclesUntilZ80InterruptChange() const;
        static constexpr unsigned maxRasterBatch = h40MasterCyclesPerDot - 1;
        static constexpr bool atRasterDot(unsigned offset, bool h40)
        {
            return h40 ? offset % h40MasterCyclesPerDot == 0 : offset % masterCyclesPerDot == 0;
        }
        bool hasPendingTransfer() const { return fifoCount_ != 0 || dmaActive_ || readPending(); }
        // Consome até maxRasterBatch ciclos sem transferências nesse intervalo.
        static constexpr unsigned dotFlag = 0x80;
        void selectRasterSchedule() const;
        void advanceRaster(unsigned cycles)
        {
            while (cycles != 0)
            {
                const unsigned info = rasterSchedule_[cycleInLine_];
                const unsigned skip = info & (dotFlag - 1);
                if (skip >= cycles)
                {
                    cycleInLine_ += cycles;
                    return;
                }
                const unsigned event = cycleInLine_ + skip;
                // Um lote não alcança dois dots. O restante do lote também termina
                // antes da borda de linha, mesmo no último dot de H40.
                if (info & dotFlag)
                {
                    cycleInLine_ += cycles;
                    clockDot(event - activeStart, (registers_[12] & 1) != 0);
                    return;
                }
                cycleInLine_ = event;
                cycles -= skip + 1;
                clockRaster();
            }
        }
        void clockRaster();
        void clockDot(unsigned offset, bool h40);
        void archiveState(StateArchive &ar);
        void archiveRewindTransparency(StateArchive &ar, bool enabled, bool smoothDithering);

        static constexpr unsigned horizontalScrollWidth = 1024;
        static constexpr unsigned verticalScrollRange = 2048;
        Common::RenderLayers renderLayers_;
        unsigned layerMask_ = 15u << 15;
        bool spriteUnlimited_ = true;

        struct PlanePixel
        {
            std::uint8_t color = 0;
            bool priority = false;
            std::uint16_t sourceX = 0;
            std::uint16_t sourceY = 0;
        };
        struct SpritePixel
        {
            std::uint8_t color = 0;
            bool priority = false;
        };
        using PlanePair = VideoRaster::Pair;
        struct PlanePipeline
        {
            // O par zero fornece a parte da coluna à esquerda com scroll fino.
            VideoRaster::Pairs pairs{};
            unsigned next = 0, stage = 0;
            bool scrollReady = false;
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
            bool filterPlanes = true, filterSprites = false;
            std::vector<VideoRaster::SpriteOverlap> overlaps;
            struct Span
            {
                unsigned start = width, end = 0;
            };
            std::array<Span, height> spans{};
            std::uint64_t firstCompleteFrame = 0;
            std::array<std::uint64_t, 5> outputPosition{};

            void detect(unsigned plane, unsigned visible);
            const TransparencySample *spriteMesh(unsigned x, unsigned y, unsigned visible) const;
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
        template <unsigned plane, bool window = false>
        static PlanePixel planePixel(unsigned x, const VideoRaster::Pairs &tiles, const VideoRaster::Scroll &scrolls);
        static constexpr unsigned planeWidths[4]{32, 64, 32, 128};
        unsigned fetchPlaneNames(PlanePair &pair, unsigned plane, unsigned group, bool h40) const;
        std::uint32_t fetchPattern(unsigned attribute, unsigned y) const;
        void advancePlanes(unsigned until);
        void finishPlaneRows(bool h40) const;
        void advancePlanePairs(unsigned until, bool h40) const;
        void updateWindowRange();
        void latchHorizontalScroll(unsigned y);
        unsigned spriteTableBase() const
        {
            return unsigned(registers_[5] & ((registers_[12] & 1) ? 0xfe : 0xff)) << 9;
        }
        std::uint16_t *spriteCacheWord(unsigned address);
        void writeVramByte(unsigned address, std::uint8_t value);
        bool vram128Mode() const { return (registers_[1] & 0x84) == 0x84; }
        void writeVram128(unsigned address, std::uint16_t value);
        // O cache de atributos é consumido no HBlank e reutilizado para a linha seguinte.
        struct SpriteRow
        {
            std::uint16_t x = 0, attribute = 0;
            std::uint8_t size = 0, row = 0;
        };
        struct SpritePipeline
        {
            std::array<std::uint8_t, 80> visible{};
            std::array<SpriteRow, 80> rows{};
            unsigned scanned = 0, link = 0, count = 0, fetched = 0;
            unsigned rowCount = 0, index = 0, column = 0, tiles = 0;
            bool canMask = false, masked = false;
        };
        void advanceSprites(unsigned until);
        void scanSprites(unsigned until, unsigned y, bool h40);
        void fetchSpriteAttributes(unsigned until, unsigned y, bool h40);
        void fetchSpritePatterns(unsigned until, bool h40);
        void drawSpriteTile(const SpriteRow &sprite, unsigned column, bool hardware);
        std::uint16_t vramWord(unsigned address) const;
        bool interlaceMode2() const { return interlaceMode_ == 3; }
        unsigned rasterLine(unsigned y) const { return interlaceMode2() ? 2 * y + oddField_ : y; }
        bool displayEnabled() const { return (registers_[1] & 0x40) != 0; }
        void seedDisplayHistory() { displayHistory_ = displayEnabled() ? 0xffff : 0; }
        template <bool capture>
        static RasterSample renderSample(unsigned x, bool showDisplay, TransparencySample *transparency,
                                         const VideoRaster::Pairs &tiles, const VideoRaster::Scroll &scrolls,
                                         const VideoRaster::Palette &palette, unsigned backdropIndex,
                                         bool shadowHighlight, SpritePixel sprite, const Common::RenderLayers &layers);
        static std::uint32_t composeSprite(std::uint32_t background, bool shadow,
                                           bool shadowHighlight, SpritePixel sprite, std::uint32_t spriteColor);
        void blendBackgroundDithering(unsigned line, unsigned visible,
                                      const std::array<DitheringColumns, 4> &columns) const;
        void blendSparseBackgroundDithering(unsigned line, unsigned visible,
                                            const std::array<DitheringColumns, 4> &columns) const;
        void paintDithering(unsigned line, unsigned x, unsigned count, std::uint32_t rgb,
                            bool preserveBlended = false) const;
        void startDma(DmaMode mode);
        using AccessDistances = std::array<std::uint8_t, masterCyclesPerLine>;
        static constexpr AccessDistances makeAccessDistances(bool h40, bool active);
        static const AccessDistances accessDistances_[2][2];
        // A última linha do quadro já busca os sprites da linha zero.
        bool activeAccessLine() const
        {
            return (line_ < visibleLines || line_ == linesPerFrame - 1) && displayEnabled();
        }
        unsigned cyclesUntilAccessSlot() const
        {
            const bool h40 = (registers_[12] & 1) != 0;
            const bool active = activeAccessLine();
            const unsigned external = accessDistances_[h40][active][cycleInLine_];
            if (active && dmaBlocksM68K() && fifoCount_ < fifo_.size())
            {
                const unsigned bus = accessDistances_[h40][false][cycleInLine_];
                return bus < external ? bus : external;
            }
            return external;
        }
        void clockAccessSlot();
        enum class ReadStage : std::uint8_t
        {
            Idle,
            Fetch,
            LowByte,
            Ready
        };
        bool readPending() const { return readStage_ == ReadStage::Fetch || readStage_ == ReadStage::LowByte; }
        bool validReadTarget() const { return (code_ & 0x13) == 0; } // $00, $04, $08, $0C
        void requestRead();
        void clockRead();
        std::uint16_t fifoResidue() const { return fifo_[(fifoHead_ + fifoCount_) % fifo_.size()].value; }
        std::uint16_t readTarget(std::uint16_t address, std::uint8_t code) const;
        void queueDmaWord();
        void clockDma();
        void clockFifo();
        void finishDma();
        void queueDataWrite(std::uint16_t value);
        void writeDataAt(std::uint32_t address, std::uint8_t code, std::uint16_t value);
        mutable const std::uint8_t *rasterSchedule_ = nullptr;
        std::uint32_t cycleInLine_ = 0;
        std::uint32_t line_ = 0;
        std::uint64_t frame_ = 0;
        unsigned fifoCount_ = 0;
        bool dmaActive_ = false;
        ReadStage readStage_ = ReadStage::Idle;
        bool videoOutputEnabled_ = true;
        std::uint8_t interlaceMode_ = 0;
        bool oddField_ = false;
        bool verticalAdvanced_ = false, z80Interrupt_ = false;
        bool verticalInterruptPending_ = false;
        bool verticalInterruptFlag_ = false;
        bool horizontalInterruptPending_ = false;
        std::uint8_t horizontalInterruptCounter_ = 0;
        std::array<std::uint8_t, 24> registers_{};
        std::uint16_t displayHistory_ = 0;
        std::uint16_t latchedHv_ = 0;
        std::array<std::uint16_t, 2> lineHorizontalScroll_{};
        std::array<std::uint16_t, 2> lineVerticalScroll_{};
        mutable PlanePipeline planes_;
        unsigned windowStart_ = 0, windowWidth_ = 0;
        VRAM vram_;
        CRAM cram_;
        std::array<std::uint32_t, CRAM::size()> rgbPalette_{};
        VSRAM vsram_;
        mutable Pixels pixels_{};
        std::unique_ptr<VideoRaster> raster_;
        mutable std::bitset<height> pendingLines_;
        mutable unsigned captureWidth_ = 0, captured_ = 0, captureY_ = 0;
        void finishCapture() const;
        using PlaneRow = std::array<std::uint8_t, width + 16>;
        const std::uint8_t *decodePlaneRow(unsigned plane, unsigned count, PlaneRow &row) const;
        void composeCpuPrefix(unsigned y, unsigned count) const;
        void materialize() const;
        void materializeLine(unsigned y) const;
        void captureGpuLine(VideoRaster::Line &line, unsigned count) const;
        bool captureGroup(unsigned x, bool showDisplay);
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
        std::array<SpritePixel, width> spriteLine_{};
        // Presentation only. The VDP still uses the first opaque dot for collisions.
        std::array<VideoRaster::SpriteOverlap, width> spriteOverlaps_{};
        void captureOverlap(unsigned x, bool display) const;
        bool spriteCollision_ = false;
        bool spriteOverflow_ = false;
        SpritePipeline sprites_;
        // Duas palavras por sprite: Y e tamanho/elo. X e atributos vêm da VRAM.
        std::array<std::uint16_t, 80 * 2> spriteCache_{};
        std::uint32_t address_ = 0;
        std::uint8_t code_ = 0;
        bool commandPending_ = false;
        std::uint16_t readBuffer_ = 0;
        std::uint32_t readAddress_ = 0;
        std::uint8_t readCode_ = 0;
        std::function<std::uint16_t(std::uint32_t)> dmaReader_;
        DmaMode dmaMode_ = DmaMode::Bus;
        bool dmaFillPending_ = false;
        std::uint32_t dmaRemaining_ = 0;
        std::uint32_t dmaSource_ = 0;
        unsigned dmaSlots_ = 0;
        std::uint8_t dmaCopyByte_ = 0;
        std::uint16_t dmaFillValue_ = 0;
        enum class FifoStage : std::uint8_t
        {
            Wait,
            Word,
            LowByte,
            HighByte,
            Vram128
        };
        struct FifoEntry
        {
            std::uint32_t address = 0;
            std::uint16_t value = 0;
            std::uint8_t code = 0;
            FifoStage stage = FifoStage::Word;
        };
        std::array<FifoEntry, 4> fifo_{};
        unsigned fifoHead_ = 0;
    };
}
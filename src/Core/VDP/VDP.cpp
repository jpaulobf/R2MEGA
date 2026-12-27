#include "Core/VDP/VDP.h"
#include <algorithm>
#include <stdexcept>
#include <utility>
#include <type_traits>

namespace R2MEGA::Core
{
    namespace
    {
        // Origem da linha interna: primeiro pixel da borda direita. Em H40,
        // B6 e E4 duram um pixel cada (MD VDP Research, captura da linha 223).
        // O EDCLK se alonga entre E6 e F6 (BlastEm, h40_hsync_cycles).
        constexpr unsigned h40Period(unsigned h)
        {
            if (h == 0xb6 || h == 0xe4)
                return 8;
            if (h == 0xe6 || h == 0xf6)
                return 19;
            if (h > 0xe6 && h < 0xf6)
                return (h - 0xe6) % 4 == 0 ? 18 : 20;
            return 16;
        }

        constexpr auto makeHorizontalCounter(bool h40)
        {
            std::array<std::uint8_t, VDP::masterCyclesPerLine> result{};
            unsigned h = h40 ? 0xad : 0x8c;
            for (unsigned cycle = 0; cycle < result.size();)
            {
                const unsigned clocks = h40 ? h40Period(h) : 20;
                for (unsigned i = 0; i < clocks; ++i)
                    result[cycle++] = std::uint8_t(h);
                if (h == (h40 ? 0xb6u : 0x93u))
                    h = h40 ? 0xe4 : 0xe9;
                else
                    h = (h + 1) & 0xff;
            }
            return result;
        }

        constexpr auto h32Counter = makeHorizontalCounter(false);
        constexpr auto h40Counter = makeHorizontalCounter(true);
        static_assert(h32Counter[VDP::verticalInterruptCycle + 1] == 0 &&
                      h40Counter[VDP::verticalInterruptCycleH40 + 1] == 0);
        static_assert(h32Counter[VDP::horizontalInterruptCycle + 1] == 0x85 &&
                      h40Counter[VDP::horizontalInterruptCycleH40 + 1] == 0xa5);
    }

    static std::uint32_t averageRgb(std::uint32_t a, std::uint32_t b)
    {
        return (a & b & 0x00ffffffu) + (((a ^ b) & 0x00fefefeu) >> 1);
    }

    static std::uint32_t shadowColor(std::uint32_t color)
    {
        return (color & 0xff000000u) | ((color & 0x00fefefeu) >> 1);
    }

    static constexpr unsigned checkerOpacity = 50;
    static constexpr unsigned edgeOpacity = 30;
    // O bit alto separa os pares das heurísticas de borda para xadrez de 1×1.
    static constexpr unsigned pairedCheckerFlag = 0x80;

    static constexpr std::uint32_t cramRgb(std::uint16_t value)
    {
        const auto red = ((value >> 1) & 7) * 36u;
        const auto green = ((value >> 5) & 7) * 36u;
        const auto blue = ((value >> 9) & 7) * 36u;
        return (red << 16) | (green << 8) | blue;
    }

    static std::uint32_t blendTransparency(std::uint32_t foreground, std::uint32_t background)
    {
        const auto opacity = (foreground >> 24) & ~pairedCheckerFlag;
        if (opacity == checkerOpacity)
            return 0xff000000u | averageRgb(foreground, background);

        auto color = 0xff000000u;
        for (const unsigned shift : {0u, 8u, 16u})
        {
            const auto light = (foreground >> shift) & 0xffu;
            const auto behind = (background >> shift) & 0xffu;
            color |= ((opacity * light + (100 - opacity) * behind + 50) / 100) << shift;
        }
        return color;
    }

    void VDP::reset()
    {
        raster_.reset();
        pendingLines_.reset();
        captured_ = captureWidth_ = 0;
        cycleInLine_ = 0;
        line_ = 0;
        frame_ = 0;
        videoOutputEnabled_ = true;
        interlaceMode_ = 0;
        oddField_ = false;
        verticalAdvanced_ = z80Interrupt_ = false;
        verticalInterruptPending_ = false;
        verticalInterruptFlag_ = false;
        horizontalInterruptPending_ = false;
        horizontalInterruptCounter_ = 0;
        registers_.fill(0);
        selectRasterSchedule();
        displayHistory_ = 0;
        latchedHv_ = 0;
        lineHorizontalScroll_.fill(0);
        lineVerticalScroll_.fill(0);
        planes_ = {};
        updateWindowRange();
        vram_.clear();
        cram_.clear();
        rgbPalette_.fill(0);
        vsram_.clear();
        pixels_.fill(0xff000000);
        dithering_->samples.fill({});
        dithering_->visibleSprites.fill({});
        dithering_->outputPosition = {};
        if (transparency_)
            beginTransparencyCapture(transparency_->filterPlanes, transparency_->filterSprites);
        spriteLine_.fill({});
        spriteOverlaps_.fill({});
        spriteCache_.fill(0);
        sprites_ = {};
        spriteCollision_ = false;
        spriteOverflow_ = false;
        address_ = 0;
        code_ = 0;
        commandPending_ = false;
        readStage_ = ReadStage::Idle;
        readBuffer_ = readAddress_ = readCode_ = 0;
        dmaActive_ = false;
        dmaFillPending_ = false;
        dmaRemaining_ = dmaSource_ = dmaSlots_ = 0;
        dmaCopyByte_ = 0;
        dmaFillValue_ = 0;
        fifo_.fill({});
        fifoHead_ = fifoCount_ = 0;
    }

    void VDP::clock()
    {
        if (hasPendingTransfer() && cyclesUntilAccessSlot() == 0)
            clockAccessSlot();
        clockRaster();
    }

    void VDP::selectRasterSchedule() const
    {
        static_assert(verticalScrollCycle < activeStart && verticalInterruptCycleH40 < activeStart);
        static_assert(h40MasterCyclesPerDot <= masterCyclesPerDot);
        // O bit alto marca um dot que pode ser processado diretamente.
        // Os demais bits indicam quantos clocks o scheduler pode pular.
        static_assert(maxRasterBatch < dotFlag);
        constexpr auto makeDistances = [](bool visible, bool firstVBlank, bool h40, unsigned step = 1)
        {
            std::array<std::uint8_t, masterCyclesPerLine> result{};
            unsigned distance = 0, flag = 0;
            for (unsigned cycle = masterCyclesPerLine; cycle-- != 0;)
            {
                const unsigned period = step * (h40 ? h40MasterCyclesPerDot : masterCyclesPerDot);
                const bool dot = visible && (cycle == activeStart ||
                                             (period && cycle > activeStart && (cycle - activeStart) % period == 0));
                const bool event = dot || cycle == activeStart - 1 ||
                                   (visible && cycle == verticalScrollCycle) ||
                                   cycle == (h40 ? horizontalInterruptCycleH40 : horizontalInterruptCycle) ||
                                   (firstVBlank && cycle == (h40 ? verticalInterruptCycleH40 : verticalInterruptCycle)) ||
                                   cycle == masterCyclesPerLine - 1;
                if (event)
                {
                    distance = 0;
                    flag = dot && cycle > activeStart ? dotFlag : 0;
                }
                else
                    distance = std::min(distance + 1, maxRasterBatch);
                result[cycle] = static_cast<std::uint8_t>(distance | flag);
            }
            return result;
        };
        static constexpr auto h32Distances = makeDistances(true, false, false);
        static constexpr auto h40Distances = makeDistances(true, false, true);
        static constexpr auto firstVBlank32 = makeDistances(false, true, false);
        static constexpr auto firstVBlank40 = makeDistances(false, true, true);
        static constexpr auto vblank32 = makeDistances(false, false, false);
        static constexpr auto vblank40 = makeDistances(false, false, true);

        // Em H32, mesmo sem saída, os dots mantêm o atraso do bit de exibição.
        static constexpr auto headless40 = makeDistances(true, false, true, 0);
        static constexpr auto deferred32 = makeDistances(true, false, false, 0);
        static constexpr auto groups32 = makeDistances(true, false, false, 16);
        static constexpr auto groups40 = makeDistances(true, false, true, 16);
        const bool h40 = (registers_[12] & 1) != 0;
        if (captureWidth_)
            rasterSchedule_ = raster_ ? (h40 ? headless40 : deferred32).data()
                                      : (h40 ? groups40 : groups32).data();
        else if (line_ < visibleLines)
            rasterSchedule_ = (!h40 ? h32Distances : videoOutputEnabled_ ? h40Distances
                                                                         : headless40)
                                  .data();
        else if (line_ == visibleLines)
            rasterSchedule_ = (h40 ? firstVBlank40 : firstVBlank32).data();
        else
            rasterSchedule_ = (h40 ? vblank40 : vblank32).data();
    }

    unsigned VDP::cyclesUntilVerticalInterrupt() const
    {
        const auto trigger = visibleLines * masterCyclesPerLine +
                             ((registers_[12] & 1) ? verticalInterruptCycleH40 : verticalInterruptCycle) + 1;
        const auto now = line_ * masterCyclesPerLine + cycleInLine_;
        // A troca H32 -> H40 não rearma um pulso já disparado nesta linha.
        return trigger + (now >= trigger || z80Interrupt_ ? linesPerFrame * masterCyclesPerLine : 0) - now;
    }

    unsigned VDP::cyclesUntilZ80InterruptChange() const
    {
        return z80Interrupt_ ? masterCyclesPerLine - cycleInLine_ : cyclesUntilVerticalInterrupt();
    }

    unsigned VDP::cyclesUntilM68KInterruptChange() const
    {
        // Pedidos pendentes só caem no reconhecimento ou por escrita de registrador.
        unsigned limit = linesPerFrame * masterCyclesPerLine;
        if ((registers_[1] & 0x20) && !verticalInterruptPending_)
            limit = cyclesUntilVerticalInterrupt();
        if ((registers_[0] & 0x10) && !horizontalInterruptPending_)
        {
            const unsigned nextLine = line_ + unsigned(verticalAdvanced_);
            unsigned target = nextLine + horizontalInterruptCounter_;
            // Reavaliar na entrada da linha zero, que já conta para o H-INT.
            if (target >= visibleLines)
                target = std::max(nextLine, linesPerFrame - 1);
            const auto trigger = (registers_[12] & 1) ? horizontalInterruptCycleH40 : horizontalInterruptCycle;
            limit = std::min(limit, (target - line_) * masterCyclesPerLine + trigger + 1 - cycleInLine_);
        }
        return limit;
    }

    void VDP::advanceVerticalCounter()
    {
        verticalAdvanced_ = true;
        // A última recarga do VBlank ocorre na entrada de V=$FF.
        // Na entrada de V=$00 o contador já usa o valor capturado.
        if (counterLine() > visibleLines)
        {
            horizontalInterruptCounter_ = registers_[10];
            return;
        }
        if (horizontalInterruptCounter_ == 0)
        {
            horizontalInterruptPending_ = true;
            horizontalInterruptCounter_ = registers_[10];
        }
        else
            --horizontalInterruptCounter_;
    }

    void VDP::triggerVerticalInterrupt()
    {
        z80Interrupt_ = true;
        verticalInterruptPending_ = true;
        verticalInterruptFlag_ = true;
    }

    void VDP::clockRaster()
    {
        const bool h40 = (registers_[12] & 1) != 0;
        if (!verticalAdvanced_ && cycleInLine_ == (h40 ? horizontalInterruptCycleH40 : horizontalInterruptCycle))
            advanceVerticalCounter();
        if (line_ == visibleLines && !z80Interrupt_ &&
            cycleInLine_ == (h40 ? verticalInterruptCycleH40 : verticalInterruptCycle))
            triggerVerticalInterrupt();
        // A captura da VSRAM ocorre na borda anterior à imagem, após o H-INT.
        if (line_ < visibleLines && cycleInLine_ == verticalScrollCycle)
            lineVerticalScroll_ = {vsram_.read(0), vsram_.read(1)};
        static_assert(masterCyclesPerLine - activeStart == width * h40MasterCyclesPerDot);
        static_assert(masterCyclesPerLine - activeStart == h32Width * masterCyclesPerDot);
        if (cycleInLine_ == activeStart - 1)
            seedDisplayHistory();
        if (line_ < height && cycleInLine_ >= activeStart)
        {
            const auto offset = cycleInLine_ - activeStart;
            if (offset == 0)
            {
                if (!videoOutputEnabled_)
                    advancePlanes(activeStart);
                advanceSprites(activeStart);
            }
            if (atRasterDot(offset, h40))
                clockDot(offset, h40);
        }
        if (++cycleInLine_ != masterCyclesPerLine)
            return;
        if (captured_)
            finishCapture();
        if (line_ < visibleLines || line_ == linesPerFrame - 1)
        {
            advanceSprites(masterCyclesPerLine);
            auto &p = sprites_;
            p.canMask = line_ < visibleLines && p.tiles >= visibleWidth() / 8;
            p.masked = false;
            p.rowCount = p.fetched;
            p.scanned = p.link = p.count = p.fetched = 0;
            p.index = p.column = p.tiles = 0;
            spriteLine_.fill({});
            if (transparency_ && transparency_->filterSprites)
                spriteOverlaps_.fill({});
        }
        planes_.next = planes_.stage = 0;
        planes_.scrollReady = false;
        cycleInLine_ = 0;
        verticalAdvanced_ = z80Interrupt_ = false;
        ++line_;
        if (line_ == visibleLines || line_ == visibleLines + 1)
            selectRasterSchedule();
        if (line_ == visibleLines)
        {
            // O modo é capturado no VBlank. O primeiro campo de um novo modo é par.
            const auto nextMode = (registers_[12] >> 1) & 3;
            oddField_ = (nextMode & 1) && nextMode == interlaceMode_ && !oddField_;
            interlaceMode_ = nextMode;
        }
        if (line_ != linesPerFrame)
            return;
        line_ = 0;
        selectRasterSchedule();
        ++frame_;
    }

    const VideoRaster *VDP::deferComposition(bool enable, bool smooth)
    {
        if (!enable)
        {
            materialize();
            raster_.reset();
            return nullptr;
        }
        if (!raster_)
        {
            finishCapture();
            raster_ = std::make_unique<VideoRaster>();
            for (unsigned y = 0; y < height; ++y)
                std::copy_n(pixels_.data() + y * width, width, raster_->fallback[y].begin());
        }
        finishCapture();
        const bool ready = transparency_ && !interlaceMode2() && frame_ >= transparency_->firstCompleteFrame;
        raster_->transparencyReady = ready && transparency_->filterPlanes;
        raster_->spriteTransparencyReady = ready && transparency_->filterSprites;
        if (raster_->spriteTransparencyReady)
        {
            auto &packed = raster_->overlaps;
            packed.clear();
            for (unsigned y = 0; y < height; ++y)
            {
                const auto span = transparency_->spans[y];
                const unsigned start = span.start / 8;
                const unsigned end = (span.end + 7) / 8;
                raster_->overlapRows[y] = start | (end << 6) | (std::uint32_t(packed.size()) << 12);
                if (start >= end)
                    continue;
                const auto row = transparency_->overlaps.data() + y * width;
                packed.insert(packed.end(), row + start * 8, row + end * 8);
            }
        }
        // A rewind snapshot can contain the final filtered image without its layer history.
        const unsigned visible = visibleWidth();
        if (transparency_ && !ready &&
            transparency_->outputPosition == std::array<std::uint64_t, 5>{frame_, line_, cycleInLine_, visible, smooth})
            return nullptr;
        if (smooth || ready)
        {
            for (unsigned y = 0; y < height; ++y)
            {
                auto &row = raster_->lines[y];
                if (row.count >= visible)
                    continue;
                if (raster_->suffix.empty())
                    raster_->suffix.resize(width * height);
                for (unsigned x = row.count; x < visible; ++x)
                {
                    auto &dst = raster_->suffix[y * width + x];
                    const auto &bg = dithering_->samples[y][x];
                    dst = {};
                    dst.background = bg.color;
                    dst.flags = (unsigned(bg.sourceX) << 16) | (dithering_->visibleSprites[y][x] ? 32768u : 0u);
                    if (!row.count && bg.fromPlane())
                        row.scroll[bg.plane()] = (x - bg.sourceX) & 1023;
                    if (!ready)
                        continue;
                    const auto &src = transparency_->samples[y][x];
                    for (unsigned p = 0; p < 2; ++p)
                    {
                        const auto &layer = src.planes[p];
                        const auto &dot = layer.pixel;
                        dst.geometry[p] = dot.color | (dot.priority << 6) | (layer.fromPlane << 7) |
                                          (unsigned(dot.sourceX) << 8) | (unsigned(dot.sourceY) << 18);
                        dst.colors[p] = layer.color;
                        if (!row.count && layer.fromPlane)
                            row.scroll[p] = (x - dot.sourceX) & 1023;
                    }
                    dst.flags |= src.spriteIndex | (src.spritePriority << 6) | (src.shadowHighlight << 14);
                    dst.sprite = src.sprite;
                    dst.backdrop = src.backdrop;
                }
            }
        }
        return raster_.get();
    }

    void VDP::captureGpuLine(VideoRaster::Line &line, unsigned count) const
    {
        const unsigned groups = 1 + (count + 15) / 16;
        // A escrita que altera a composição fecha a captura antes de mudar
        // a paleta, o modo ou a exibição. Os sprites já estavam prontos no início.
        line.count = count;
        line.palette = rgbPalette_;
        line.scroll = lineHorizontalScroll_;
        line.flags = ((registers_[7] & 63) << 8) | ((registers_[12] & 8) << 11) | layerMask_;
        const unsigned display = displayEnabled() ? 128 : 0;
        for (unsigned x = 0; x < count; ++x)
        {
            const auto sprite = spriteLine_[x];
            line.dots[x] = std::uint8_t(sprite.color | (sprite.priority << 6) | display);
        }
        if (transparency_ && transparency_->filterSprites)
            for (unsigned x = 0; x < count; ++x)
                captureOverlap(x, display != 0);

        // Remova os índices de tile já resolvidos para compartilhar linhas iguais no upload.
        for (unsigned p = 0; p < 2; ++p)
            for (unsigned g = 0; g < groups; ++g)
            {
                const auto &src = planes_.pairs[p][g];
                auto &dst = line.pairs[p][g];
                dst.pattern = src.pattern;
                dst.attribute[0] = src.attribute[0] & 0xe000;
                dst.attribute[1] = src.attribute[1] & 0xe000;
                dst.sourceY = transparency_ ? src.sourceY : 0;
                dst.window = src.window;
            }
    }

    void VDP::captureOverlap(unsigned x, bool display) const
    {
        auto &dot = transparency_->overlaps[line_ * width + x];
        dot = display && renderLayers_.sprites ? spriteOverlaps_[x] : VideoRaster::SpriteOverlap{};
        if (!dot.order)
            return;
        auto &span = transparency_->spans[line_];
        span.start = std::min(span.start, x ? x - 1 : 0);
        span.end = std::max(span.end, std::min(width, x + 2));
        if (dot.behind)
            dot.cram = cramWord(dot.behind & 63);
    }

    bool VDP::captureGroup(unsigned x, bool showDisplay)
    {
        if (x != captured_ || planes_.next < 4 + 2 * (x >> 4))
        {
            finishCapture();
            return false;
        }
        if (!x)
        {
            // H32 can only skip dots while the 16-bit display delay is stable.
            if (visibleWidth() == h32Width && displayHistory_ != (displayEnabled() ? 0xffff : 0))
                return false;
            captureY_ = line_;
            captureWidth_ = visibleWidth();
            selectRasterSchedule();
        }
        if (raster_)
        {
            captured_ = captureWidth_;
            return true;
        }
        if (transparency_ && transparency_->filterSprites)
            for (unsigned i = x; i < x + 16; ++i)
                captureOverlap(i, showDisplay);
        captured_ += 16;
        return true;
    }

    // Os dois bits de paleta e o de prioridade ocupam os bits 4..6.
    // Um pixel transparente não disputa prioridade fora do modo sombra/luz.
    static constexpr auto planePixelPairs = []
    {
        std::array<std::array<std::uint8_t, 2>, 8 * 256> table{};
        for (unsigned index = 0; index < table.size(); ++index)
        {
            const unsigned flags = (index >> 8) << 4;
            const unsigned high = (index >> 4) & 15, low = index & 15;
            table[index] = {std::uint8_t(high ? high | flags : 0),
                            std::uint8_t(low ? low | flags : 0)};
        }
        return table;
    }();

    const std::uint8_t *VDP::decodePlaneRow(unsigned plane, unsigned count, PlaneRow &row) const
    {
        // O primeiro par contém a sobra da rolagem fina. Os padrões já
        // incluem as inversões do tile e as escritas ocorridas durante a linha.
        const unsigned start = 16 - (lineHorizontalScroll_[plane] & 15);
        for (unsigned offset = start & ~7u; offset < start + count; offset += 8)
        {
            const auto &pair = planes_.pairs[plane][offset / 16];
            const unsigned cell = (offset / 8) & 1;
            const unsigned base = (pair.attribute[cell] >> 13) << 8;
            const unsigned pattern = pair.pattern[cell];
            for (unsigned i = 0; i < 4; ++i)
            {
                const auto &pixels = planePixelPairs[base | ((pattern >> (24 - i * 8)) & 255)];
                row[offset + i * 2] = pixels[0];
                row[offset + i * 2 + 1] = pixels[1];
            }
        }
        return row.data() + start;
    }

    void VDP::composeCpuPrefix(unsigned y, unsigned count) const
    {
        auto &samples = dithering_->samples[y];
        auto &sprites = dithering_->visibleSprites[y];
        sprites.reset();
        std::fill(samples.begin() + count, samples.end(), BackgroundSample{});
        auto *out = pixels_.data() + y * width;
        const unsigned backdrop = registers_[7] & 63;
        if (transparency_)
        {
            auto &row = transparency_->samples[y];
            const bool planes = transparency_->filterPlanes;
            const auto span = transparency_->spans[y];
            // Without plane filtering, retain the fast background path. Only sprites
            // and their immediate neighbours can participate in a 2x2 checker.
            const unsigned start = planes ? 0 : span.start;
            const unsigned end = planes ? count : std::min(count, span.end);
            if (planes)
                std::fill(row.begin() + count, row.end(), TransparencySample{});
            for (unsigned x = start; x < end; ++x)
            {
                if (!displayEnabled())
                    row[x] = {};
                const auto sample = renderSample<true>(x, displayEnabled(), &row[x], planes_.pairs, lineHorizontalScroll_,
                                                       rgbPalette_, backdrop, registers_[12] & 8, spriteLine_[x], renderLayers_);
                if (planes)
                {
                    samples[x] = sample.background;
                    if (sample.spriteColor)
                        sprites.set(x);
                    out[x] = sample.spriteColor ? sample.spriteColor : sample.background.color | 0xff000000u;
                }
            }
            if (planes)
                return;
        }
        if (!displayEnabled())
        {
            const auto color = rgbPalette_[backdrop] | 0xff000000u;
            std::fill_n(samples.begin(), count, BackgroundSample{color});
            std::fill_n(out, count, color);
            return;
        }
        // A Window pode substituir A e repetir a coluna vizinha na transição.
        // Com Window, sombra/luz ou camadas desativadas, use a composição geral.
        const auto &pairs = planes_.pairs[0];
        if (layerMask_ == (15u << 15) && !(registers_[12] & 8) &&
            std::none_of(pairs.begin(), pairs.begin() + 1 + (count + 15) / 16,
                         [](const auto &pair)
                         { return pair.window; }))
        {
            PlaneRow rowA, rowB;
            const auto *a = decodePlaneRow(0, count, rowA);
            const auto *b = decodePlaneRow(1, count, rowB);
            const auto back = rgbPalette_[backdrop] | 0xff000000u;
            for (unsigned x = 0; x < count; ++x)
            {
                // A vence empates. Preserve a origem do fundo mesmo sob um sprite.
                const bool useB = !a[x] || (a[x] & 64) < (b[x] & 64);
                const unsigned pixel = useB ? b[x] : a[x];
                const bool priority = pixel & 64;
                BackgroundSample bg{back};
                if (pixel)
                    bg = {rgbPalette_[pixel & 63] | ((1u + useB + 2u * priority) << 24),
                          std::uint16_t((x - lineHorizontalScroll_[useB]) & (horizontalScrollWidth - 1))};
                samples[x] = bg;
                const auto sprite = spriteLine_[x];
                if (sprite.color && (!priority || sprite.priority))
                {
                    sprites.set(x);
                    out[x] = rgbPalette_[sprite.color] | 0xff000000u;
                }
                else
                    out[x] = bg.color | 0xff000000u;
            }
            return;
        }
        for (unsigned x = 0; x < count; ++x)
        {
            const auto sample = renderSample<false>(x, true, nullptr, planes_.pairs, lineHorizontalScroll_,
                                                    rgbPalette_, backdrop, registers_[12] & 8, spriteLine_[x], renderLayers_);
            samples[x] = sample.background;
            if (sample.spriteColor)
                sprites.set(x);
            out[x] = sample.spriteColor ? sample.spriteColor : sample.background.color | 0xff000000u;
        }
    }

    void VDP::finishCapture() const
    {
        if (!captured_)
            return;
        if (cycleInLine_ < masterCyclesPerLine)
        {
            const unsigned period = captureWidth_ == width ? h40MasterCyclesPerDot : masterCyclesPerDot;
            const unsigned elapsed = cycleInLine_ - activeStart;
            captured_ = std::min(captured_, (elapsed + period - 1) / period);
        }
        const auto y = captureY_;
        if (!raster_)
        {
            composeCpuPrefix(y, captured_);
            captured_ = captureWidth_ = 0;
            selectRasterSchedule();
            return;
        }
        auto &line = raster_->lines[y];
        if (captured_ < width)
        {
            // H32 mantém a margem do quadro anterior. Uma pausa pode cortar qualquer linha.
            if (pendingLines_[y] && captured_ < line.count)
                materializeLine(y);
            std::fill(dithering_->samples[y].begin() + captured_, dithering_->samples[y].end(), BackgroundSample{});
            dithering_->visibleSprites[y].reset();
            if (transparency_)
                std::fill(transparency_->samples[y].begin() + captured_, transparency_->samples[y].end(), TransparencySample{});
            std::copy(pixels_.begin() + y * width + captured_, pixels_.begin() + (y + 1) * width,
                      raster_->fallback[y].begin() + captured_);
        }
        // Uma pausa no meio da linha só deve consumir as buscas que já
        // ocorreram até o início do último grupo visível de 16 pixels.
        if (captured_ && planes_.next < 4 + 2 * ((captured_ - 1) >> 4))
        {
            const bool h40 = captureWidth_ == width;
            const auto period = h40 ? h40MasterCyclesPerDot : masterCyclesPerDot;
            if (captured_ == captureWidth_ && !windowWidth_ && !(registers_[11] & 4))
                finishPlaneRows(h40);
            else
                advancePlanePairs(activeStart + ((captured_ - 1) & ~15u) * period + 1, h40);
        }
        captureGpuLine(line, captured_);
        pendingLines_.set(y);
        captured_ = captureWidth_ = 0;
        selectRasterSchedule();
    }

    void VDP::materializeLine(unsigned y) const
    {
        const auto &line = raster_->lines[y];
        auto &samples = dithering_->samples[y];
        auto &sprites = dithering_->visibleSprites[y];
        const auto flags = line.flags;
        const Common::RenderLayers layers{bool(flags & 32768), bool(flags & 65536), bool(flags & 131072), bool(flags & 262144)};
        for (unsigned x = 0; x < line.count; ++x)
        {
            const auto d = line.dots[x];
            auto *target = transparency_ ? &transparency_->samples[y][x] : nullptr;
            if (target)
                *target = {};
            const auto render = [&](auto capture)
            {
                return renderSample<decltype(capture)::value>(x, d & 128, target, line.pairs, line.scroll,
                                                              line.palette, (flags >> 8) & 63, flags & 16384, {std::uint8_t(d & 63), bool(d & 64)}, layers);
            };
            const auto sample = target ? render(std::true_type{}) : render(std::false_type{});
            samples[x] = sample.background;
            sprites[x] = sample.spriteColor != 0;
            pixels_[y * width + x] = sample.spriteColor ? sample.spriteColor : sample.background.color | 0xff000000u;
        }
        pendingLines_.reset(y);
    }

    void VDP::materialize() const
    {
        finishCapture();
        if (!raster_)
            return;
        if (pendingLines_.any())
            for (unsigned y = 0; y < height; ++y)
                if (pendingLines_[y])
                    materializeLine(y);
    }

    void VDP::clockDot(unsigned offset, bool h40)
    {
        // Single-cycle clocks bypass the event table used by advanceRaster.
        if (captureWidth_ && (raster_ || offset % (16 * (h40 ? h40MasterCyclesPerDot : masterCyclesPerDot))))
            return;
        bool showDisplay = displayEnabled();
        if (!h40)
        {
            // Aproximação em H32: o bit de exibição chega à saída 16 pixels depois.
            const bool delayed = (displayHistory_ & 0x8000) != 0;
            displayHistory_ = std::uint16_t((displayHistory_ << 1) | showDisplay);
            showDisplay = delayed;
        }
        if (!videoOutputEnabled_)
            return;

        const auto x = h40 ? offset / h40MasterCyclesPerDot : offset / masterCyclesPerDot;
        if (planes_.next < 4 + 2 * (x >> 4))
            advancePlanes(activeStart + offset + 1);
        if (!x && transparency_ && transparency_->filterSprites)
            transparency_->spans[line_] = {};
        if ((!x || captured_) && captureGroup(x, showDisplay))
            return;
        if (raster_)
        {
            auto &line = raster_->lines[line_];
            if (x < line.count)
            {
                if (pendingLines_[line_])
                    materializeLine(line_);
                std::copy_n(pixels_.data() + line_ * width + x, width - x, raster_->fallback[line_].begin() + x);
                line.count = x;
            }
        }
        auto &samples = dithering_->samples[line_];
        auto &visibleSprites = dithering_->visibleSprites[line_];
        if (transparency_ && transparency_->filterSprites)
            captureOverlap(x, showDisplay);
        auto *transparencyRow = transparency_ ? &transparency_->samples[line_] : nullptr;
        if (x == 0)
        {
            samples.fill({});
            visibleSprites.reset();
            if (transparencyRow)
                transparencyRow->fill({});
        }
        const auto render = [&](auto capture)
        {
            return renderSample<decltype(capture)::value>(x, showDisplay, transparencyRow ? &(*transparencyRow)[x] : nullptr,
                                                          planes_.pairs, lineHorizontalScroll_, rgbPalette_, registers_[7] & 63, registers_[12] & 8, spriteLine_[x], renderLayers_);
        };
        const auto sample = transparencyRow ? render(std::true_type{}) : render(std::false_type{});
        samples[x] = sample.background;
        visibleSprites[x] = sample.spriteColor != 0;
        pixels_[line_ * width + x] = sample.spriteColor ? sample.spriteColor
                                                        : sample.background.color | 0xff000000u;
        if (raster_)
            raster_->fallback[line_][x] = pixels_[line_ * width + x];
    }

    std::uint16_t VDP::readStatus()
    {
        commandPending_ = false;
        advanceSprites(cycleInLine_);
        std::uint16_t status = fifoCount_ == 0 ? 0x0200 : fifoCount_ == fifo_.size() ? 0x0100
                                                                                     : 0;
        if (dmaActive_ || dmaFillPending_)
            status |= 0x0002;
        const auto v = counterLine();
        if (!displayEnabled() || (v >= visibleLines && v < linesPerFrame - 1))
            status |= 0x0008; // VBlank.
        if (oddField_)
            status |= 0x0010;
        const bool h40 = (registers_[12] & 1) != 0;
        const auto h = (h40 ? h40Counter : h32Counter)[cycleInLine_];
        if (h >= (h40 ? 0xb3 : 0x93) || h < 5)
            status |= 0x0004; // HBlank.
        if (verticalInterruptFlag_)
            status |= 0x0080;
        if (spriteCollision_)
            status |= 0x0020;
        if (spriteOverflow_)
            status |= 0x0040;
        verticalInterruptFlag_ = false;
        spriteCollision_ = false;
        spriteOverflow_ = false;
        return status;
    }

    std::uint32_t VDP::dot() const
    {
        if (!(registers_[12] & 1))
            return cycleInLine_ / masterCyclesPerDot;
        // Fora do sincronismo, EDCLK acumula 60 clocks extras por linha.
        if (cycleInLine_ < 176)
            return cycleInLine_ / h40MasterCyclesPerDot;
        if (cycleInLine_ >= 508)
            return (cycleInLine_ - 60) / h40MasterCyclesPerDot;
        unsigned start = 176;
        for (unsigned h = 0xe6;; ++h)
        {
            const unsigned period = h40Period(h);
            if (cycleInLine_ < start + period)
                return 22 + 2 * (h - 0xe6) + (cycleInLine_ >= start + period / 2);
            start += period;
        }
    }

    std::uint16_t VDP::readHvCounter() const
    {
        if (registers_[0] & 0x02)
            return latchedHv_;
        // No NTSC de 224 linhas, V recua de $EA para $E5 no fim do quadro.
        const unsigned v = counterLine();
        unsigned vertical = v <= 0xea ? v : 0xe5 + v - 0xeb;
        if (interlaceMode_ & 1)
        {
            vertical <<= interlaceMode2();
            vertical = (vertical & 0xfe) | ((vertical >> 8) & 1);
        }
        const bool h40 = (registers_[12] & 1) != 0;
        const unsigned horizontal = (h40 ? h40Counter : h32Counter)[cycleInLine_];
        return std::uint16_t((vertical << 8) | horizontal);
    }

    void VDP::acknowledgeInterrupt(unsigned level)
    {
        if (level == 6)
            verticalInterruptPending_ = false;
        else if (level == 4)
            horizontalInterruptPending_ = false;
    }

    void VDP::latchHorizontalScroll(unsigned y)
    {
        // A rolagem horizontal é capturada antes dos pixels da linha.
        static constexpr unsigned lineMasks[4]{0, 7, 0xf8, 0xff};
        const unsigned scrollLine = y & lineMasks[registers_[11] & 3];
        const unsigned address = (unsigned(registers_[13] & 0x3f) << 10) + 4 * scrollLine;
        lineHorizontalScroll_ = {vramWord(address), vramWord(address + 2)};
    }

    std::uint16_t VDP::vramWord(unsigned address) const
    {
        return std::uint16_t((unsigned(vram_.read(std::uint16_t(address))) << 8) |
                             vram_.read(std::uint16_t(address + 1)));
    }

    // Um acesso de 32 bits traz dois nomes. A Window ocupa os slots de A.
    unsigned VDP::fetchPlaneNames(PlanePair &pair, unsigned plane, unsigned group, bool h40) const
    {
        static constexpr unsigned heights[4]{32, 64, 96, 128};
        const unsigned shift = 3 + interlaceMode2();
        const unsigned x = group * 16 - 16;
        unsigned y = rasterLine(line_);
        unsigned address;
        pair.window = !plane && group && x - windowStart_ < windowWidth_;
        if (pair.window)
        {
            const unsigned base = unsigned(registers_[3] & (h40 ? 0x3c : 0x3e)) << 10;
            address = base + 2 * ((y >> shift) * (h40 ? 64 : 32) + (x >> 3));
        }
        else
        {
            unsigned scroll = lineVerticalScroll_[plane];
            if (registers_[11] & 4)
            {
                if (group)
                    scroll = vsram_.read(2 * (group - 1) + plane);
                else
                    scroll = h40 ? (vsram_.read(38) & vsram_.read(39)) : 0;
            }
            y += scroll & ((128u << shift) - 1);
            const unsigned cellsWide = planeWidths[registers_[16] & 3];
            const unsigned cellsHigh = heights[(registers_[16] >> 4) & 3];
            const unsigned row = y >> shift;
            const unsigned cellY = cellsHigh == 96 ? row % 96 : row & (cellsHigh - 1);
            const unsigned cellX = ((x >> 3) - ((lineHorizontalScroll_[plane] >> 3) & ~1u)) & (cellsWide - 1);
            const unsigned base = plane == 0 ? unsigned(registers_[2] & 0x38) << 10
                                             : unsigned(registers_[4] & 7) << 13;
            address = base + ((2 * cellY * cellsWide) & 0x1fff) + 2 * cellX;
        }
        pair.sourceY = std::uint16_t(y & (verticalScrollRange - 1));
        pair.attribute[0] = vramWord(address);
        pair.attribute[1] = vramWord(address + 2);
        return address;
    }

    std::uint32_t VDP::fetchPattern(unsigned attribute, unsigned y) const
    {
        const unsigned shift = 3 + interlaceMode2();
        const unsigned mask = (1u << shift) - 1;
        const unsigned row = (y ^ ((attribute & 0x1000) ? mask : 0)) & mask;
        const unsigned address = (attribute << (shift + 2)) + row * 4;
        // Uma linha de tile é alinhada a quatro bytes, mesmo no fim da VRAM.
        const auto *bytes = vram_.data() + (address & 0xfffc);
        const auto pattern = (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
                             (std::uint32_t(bytes[2]) << 8) | bytes[3];
        if (!(attribute & 0x0800))
            return pattern;
        // Inverte os oito pixels uma vez durante a busca.
        const auto swapped = ((pattern & 0x0f0f0f0f) << 4) | ((pattern >> 4) & 0x0f0f0f0f);
        return (swapped << 24) | ((swapped & 0xff00) << 8) | ((swapped >> 8) & 0xff00) | (swapped >> 24);
    }

    // Antes de cada escrita, conclui os acessos anteriores ao ciclo atual.
    // Sem escritas intermediárias, a composição pode buscar o grupo em lote.
    void VDP::advancePlanes(unsigned until)
    {
        if (line_ >= height)
            return;
        const bool h40 = (registers_[12] & 1) != 0;
        auto &p = planes_;
        if (!p.scrollReady)
        {
            if (until <= (h40 ? 449u : 380u)) // H=$F4.
                return;
            updateWindowRange();
            if (displayEnabled())
                latchHorizontalScroll(line_);
            p.scrollReady = true;
        }
        // Os planos não geram flags ou interrupções. No descarte de vídeo
        // apenas a rolagem horizontal precisa sobreviver à linha.
        if (!videoOutputEnabled_)
            return;
        advancePlanePairs(until, h40);
    }

    void VDP::finishPlaneRows(bool h40) const
    {
        auto &p = planes_;
        const unsigned groups = h40 ? 21 : 17;
        // Uma escrita anterior pode ter separado os nomes dos padrões.
        if (p.stage)
        {
            auto &pair = p.pairs[p.next & 1][p.next >> 1];
            if (p.stage == 1)
                pair.pattern[0] = fetchPattern(pair.attribute[0], pair.sourceY);
            pair.pattern[1] = fetchPattern(pair.attribute[1], pair.sourceY);
            ++p.next;
            p.stage = 0;
        }
        // Sem Window ou rolagem vertical por coluna, a linha da tabela
        // é fixa até o fim. Apenas a coluna dá a volta na largura do plano.
        const unsigned mask = 2 * planeWidths[registers_[16] & 3] - 1;
        for (unsigned plane = 0; plane < 2; ++plane)
        {
            const unsigned start = (p.next + 1 - plane) >> 1;
            if (start >= groups)
                continue;
            auto &pairs = p.pairs[plane];
            const unsigned first = fetchPlaneNames(pairs[start], plane, start, h40);
            const auto y = pairs[start].sourceY;
            for (unsigned group = start; group < groups; ++group)
            {
                auto &pair = pairs[group];
                if (group != start)
                {
                    const unsigned address = (first & ~mask) | ((first + (group - start) * 4) & mask);
                    pair.attribute = {vramWord(address), vramWord(address + 2)};
                    pair.sourceY = y;
                    pair.window = false;
                }
                pair.pattern[0] = fetchPattern(pair.attribute[0], y);
                pair.pattern[1] = fetchPattern(pair.attribute[1], y);
            }
        }
        p.next = groups * 2;
    }

    void VDP::advancePlanePairs(unsigned until, bool h40) const
    {
        auto &p = planes_;
        // Sequência de Kabuto: Hssss AsaaBsbb A~aaBSbb. Primeiro par
        // em H=$F9 para a coluna parcial. O par seguinte começa em H=$01.
        const unsigned slot = h40 ? 16 : 20;
        const unsigned limit = h40 ? 42 : 34;
        unsigned cycle = (h40 ? 540 : 480) + p.next * 4 * slot;
        while (p.next < limit && cycle < until)
        {
            const unsigned plane = p.next & 1;
            const unsigned group = p.next >> 1;
            auto &pair = p.pairs[plane][group];
            if (p.stage == 0)
                fetchPlaneNames(pair, plane, group, h40);
            if (cycle + 3 * slot >= until)
            {
                if (p.stage != 2)
                {
                    p.stage = 1;
                    if (cycle + 2 * slot < until)
                    {
                        pair.pattern[0] = fetchPattern(pair.attribute[0], pair.sourceY);
                        p.stage = 2;
                    }
                }
                return;
            }
            if (p.stage != 2)
                pair.pattern[0] = fetchPattern(pair.attribute[0], pair.sourceY);
            pair.pattern[1] = fetchPattern(pair.attribute[1], pair.sourceY);
            ++p.next;
            p.stage = 0;
            cycle += 4 * slot;
        }
    }

    template <unsigned plane, bool window>
    VDP::PlanePixel VDP::planePixel(unsigned x, const VideoRaster::Pairs &tiles, const VideoRaster::Scroll &scrolls)
    {
        const unsigned scroll = window ? 0 : scrolls[plane];
        const unsigned sourceX = (x - scroll) & (horizontalScrollWidth - 1);
        unsigned group = (x + 16 - (scroll & 15)) >> 4;
        const auto &pairs = tiles[plane];
        // Ao sair da Window à esquerda, o primeiro par de A se repete
        // na parte deslocada porque o par anterior pertence à Window.
        if (!plane && !window && pairs[group].window)
            ++group;
        const auto &pair = pairs[group];
        const unsigned cell = (sourceX >> 3) & 1;
        const unsigned attr = pair.attribute[cell];
        const unsigned shift = (~sourceX & 7) * 4;
        const unsigned index = (pair.pattern[cell] >> shift) & 15;
        const auto color = std::uint8_t(index ? ((attr >> 9) & 0x30) | index : 0);
        return {color, (attr & 0x8000) != 0, std::uint16_t(sourceX), pair.sourceY};
    }

    void VDP::updateWindowRange()
    {
        const unsigned horizontalBoundary = (registers_[17] & 0x1f) * 16;
        const unsigned verticalBoundary = (registers_[18] & 0x1f) * 8;
        const bool entireLine = (registers_[18] & 0x80) ? line_ >= verticalBoundary : line_ < verticalBoundary;
        if (entireLine)
        {
            windowStart_ = 0;
            windowWidth_ = width;
        }
        else if (registers_[17] & 0x80)
        {
            windowStart_ = std::min(horizontalBoundary, width);
            windowWidth_ = width - windowStart_;
        }
        else
        {
            windowStart_ = 0;
            windowWidth_ = horizontalBoundary;
        }
    }

    // Entre escritas e leituras de status, os slots podem ser processados em lote.
    // Uma escrita no próprio ciclo do slot precede a busca do VDP.
    void VDP::advanceSprites(unsigned until)
    {
        if (line_ >= visibleLines && line_ != linesPerFrame - 1)
            return;
        const bool h40 = (registers_[12] & 1) != 0;
        if (line_ < visibleLines && sprites_.index < sprites_.rowCount)
            fetchSpritePatterns(until, h40);
        const unsigned next = line_ == linesPerFrame - 1 ? 0 : line_ + 1;
        if (next >= visibleLines)
            return;
        if (sprites_.scanned < 80)
            scanSprites(until, next, h40);
        if (until > 730 && sprites_.fetched < sprites_.count)
            fetchSpriteAttributes(until, next, h40);
    }

    void VDP::scanSprites(unsigned until, unsigned y, bool h40)
    {
        auto &p = sprites_;
        const unsigned limit = h40 ? 80 : 64;
        const unsigned shift = 3 + interlaceMode2();
        const unsigned target = rasterLine(y) + (16u << shift);
        // Duas entradas por ciclo interno. Fases aproximadas com uma pausa
        // no slot externo do HBlank (Kabuto, Precise details of sprite rendering).
        unsigned end = limit;
        if (until < 730)
        {
            const unsigned start = h40 ? 80 : 70;
            if (until <= start)
                return;
            const unsigned pairs = 1 + (until - start - 1) / (h40 ? 16 : 20);
            const unsigned pause = pairs > (h40 ? 17u : 8u);
            end = std::min(limit, 2 * (pairs - pause));
        }
        if (p.scanned >= end)
            return;
        const unsigned begin = p.scanned;
        p.scanned = end == limit ? 80 : end;
        if (!displayEnabled())
            return;
        const unsigned mask = (64u << shift) - 1;
        for (unsigned i = begin; i < end; ++i)
        {
            const unsigned link = p.link;
            const unsigned size = spriteCache_[link * 2 + 1];
            const unsigned dy = (target - spriteCache_[link * 2]) & mask;
            const unsigned height = (((size >> 8) & 3) + 1) << shift;
            if (dy < height)
            {
                if (p.count == (h40 ? 20u : 16u))
                    spriteOverflow_ = true;
                p.visible[p.count++] = std::uint8_t(link);
            }
            p.link = size & 0x7f;
            if (!p.link || p.link >= limit)
            {
                p.scanned = 80;
                return;
            }
        }
    }

    void VDP::fetchSpriteAttributes(unsigned until, unsigned y, bool h40)
    {
        auto &p = sprites_;
        const unsigned limit = h40 ? 20 : 16;
        const unsigned shift = 3 + interlaceMode2();
        const unsigned base = spriteTableBase() & 0xffff;
        // A lista ocupa os últimos slots, um por bloco de 16 pixels.
        const unsigned first = limit - std::min(p.count, limit);
        while (p.fetched < p.count)
        {
            const unsigned slot = first + std::min(p.fetched, limit - 1);
            if ((h40 ? 756 + slot * 128 : 730 + slot * 160) >= until)
                return;
            const unsigned link = p.visible[p.fetched];
            const unsigned entry = base + link * 8;
            auto &row = p.rows[p.fetched++];
            const unsigned size = (spriteCache_[link * 2 + 1] >> 8) & 15;
            const unsigned dy = (rasterLine(y) - spriteCache_[link * 2]) & ((4u << shift) - 1);
            row.x = vramWord(entry + 6) & 0x1ff;
            row.attribute = vramWord(entry + 4);
            row.size = displayEnabled() ? std::uint8_t(size) : 0xff;
            const unsigned source = (row.attribute & 0x1000) ? (((size & 3) + 1) << shift) - 1 - dy : dy;
            row.row = std::uint8_t(source & ((4u << shift) - 1));
        }
    }

    void VDP::fetchSpritePatterns(unsigned until, bool h40)
    {
        auto &p = sprites_;
        const unsigned limit = h40 ? 40 : 32;
        const unsigned maxRows = h40 ? 20 : 16;
        const bool unlimited = spriteUnlimited_ && videoOutputEnabled_;
        while (p.index < p.rowCount)
        {
            const auto &row = p.rows[p.index];
            if (row.size == 0xff)
            {
                ++p.index;
                continue;
            }
            // Um tile por slot, exceto nos acessos externos do HBlank.
            const unsigned slot = std::min(p.tiles, limit - 1);
            const unsigned cycle = h40 ? slot * 16 + (slot >= 22 ? 16 : 0)
                                       : 10 + slot * 20 + (slot >= 11 ? 20 : 0) + (slot >= 24 ? 20 : 0);
            if (cycle >= until)
                return;
            const bool hardware = p.index < maxRows && p.tiles < limit;
            if (!p.column)
            {
                if (!hardware && p.index < maxRows)
                    spriteOverflow_ = true;
                if (row.x)
                    p.canMask = true;
                else if (p.canMask)
                    p.masked = true;
            }
            if (!hardware && !unlimited && !p.column)
            {
                p.index = p.rowCount;
                return;
            }
            if ((hardware || unlimited) && displayEnabled() && !p.masked)
                drawSpriteTile(row, p.column, hardware);
            if (hardware)
                ++p.tiles;
            if (++p.column > (row.size >> 2))
            {
                ++p.index;
                p.column = 0;
            }
        }
    }

    void VDP::drawSpriteTile(const SpriteRow &row, unsigned column, bool hardware)
    {
        const unsigned x = row.x + column * 8;
        if (x + 8 <= 128 || x >= 128 + visibleWidth())
            return;
        const unsigned shift = 3 + interlaceMode2();
        const bool flip = (row.attribute & 0x0800) != 0;
        const unsigned source = flip ? (row.size >> 2) - column : column;
        const unsigned tile = row.attribute + source * ((row.size & 3) + 1);
        const unsigned address = (tile << (shift + 2)) + row.row * 4;
        const std::uint32_t pattern = (std::uint32_t(vramWord(address)) << 16) | vramWord(address + 2);
        if (!pattern)
            return;
        const unsigned end = std::min(8u, 128 + visibleWidth() - x);
        for (unsigned i = x < 128 ? 128 - x : 0; i < end; ++i)
        {
            const unsigned color = (pattern >> ((flip ? i : 7 - i) * 4)) & 15;
            if (!color)
                continue;
            const auto screenX = x + i - 128;
            auto &pixel = spriteLine_[screenX];
            const SpritePixel dot{std::uint8_t(((row.attribute >> 9) & 0x30) | color), (row.attribute & 0x8000) != 0};
            if (transparency_ && transparency_->filterSprites)
            {
                auto &overlap = spriteOverlaps_[screenX];
                if (!pixel.color)
                    overlap.order = std::uint8_t(sprites_.index + 1);
                else if (!overlap.behind)
                {
                    // Metades espelhadas podem repetir a coluna da emenda.
                    // Preserve a colisão, mas deixe o próximo sprite aparecer sob a malha.
                    bool seam = false;
                    if (overlap.order && pixel.color == dot.color)
                    {
                        const auto &front = sprites_.rows[overlap.order - 1];
                        const unsigned last = 8 * ((row.size >> 2) + 1) - 1;
                        seam = (front.attribute ^ row.attribute) == 0x0800 &&
                               front.size == row.size && front.row == row.row &&
                               (front.x + last == row.x || row.x + last == front.x);
                    }
                    if (!seam)
                        overlap.behind = std::uint8_t(dot.color | (dot.priority << 6));
                }
            }
            if (pixel.color)
                spriteCollision_ |= hardware;
            else
                pixel = dot;
        }
    }

    template <bool capture>
    VDP::RasterSample VDP::renderSample(unsigned x, bool showDisplay, TransparencySample *transparency,
                                        const VideoRaster::Pairs &tiles, const VideoRaster::Scroll &scrolls,
                                        const VideoRaster::Palette &palette, unsigned backdropIndex,
                                        bool shadowHighlight, SpritePixel sprite, const Common::RenderLayers &layers)
    {
        const auto paletteColor = [&](unsigned index)
        { return palette[index] | 0xff000000u; };
        const auto backdrop = paletteColor(backdropIndex);
        if (!showDisplay)
            return {{backdrop}};
        if (!layers.sprites)
            sprite = {};
        const auto spriteColor = sprite.color ? paletteColor(sprite.color) : 0;
        const bool window = tiles[0][1 + (x >> 4)].window;
        PlanePixel a;
        if (window)
        {
            if (layers.window)
                a = planePixel<0, true>(x, tiles, scrolls);
        }
        else if (layers.planeA)
            a = planePixel<0>(x, tiles, scrolls);
        PlanePixel b;
        // A captura precisa de B mesmo sob pixels opacos de A com prioridade alta.
        if (layers.planeB && (capture || !(a.color && a.priority)))
            b = planePixel<1>(x, tiles, scrolls);

        if constexpr (capture)
        {
            transparency->planes[0] = {a.color ? paletteColor(a.color) : 0, a, !window && layers.planeA};
            transparency->planes[1] = {b.color ? paletteColor(b.color) : 0, b, layers.planeB};
            transparency->sprite = spriteColor;
            transparency->spriteIndex = sprite.color;
            transparency->spritePriority = sprite.priority;
            transparency->backdrop = backdrop;
            transparency->shadowHighlight = shadowHighlight;
        }

        const bool useA = a.color && (a.priority || !b.color || !b.priority);
        const auto plane = useA ? a : b;
        BackgroundSample background{backdrop};
        if (plane.color)
            background = useA && window ? BackgroundSample{paletteColor(plane.color)}
                                        : BackgroundSample{palette[plane.color] | ((1u + !useA + 2u * plane.priority) << 24), plane.sourceX};
        // A prioridade dos planos afeta a intensidade mesmo nos pixels transparentes.
        const bool shadow = shadowHighlight && !a.priority && !b.priority;
        if (shadow)
            background.color = shadowColor(background.color);
        if (!sprite.color || (plane.color && plane.priority && !sprite.priority))
            return {background};
        return {background, composeSprite(background.color | 0xff000000u, shadow,
                                          shadowHighlight, sprite, spriteColor)};
    }

    std::uint32_t VDP::composeSprite(std::uint32_t background, bool shadow,
                                     bool shadowHighlight, SpritePixel sprite, std::uint32_t spriteColor)
    {
        if (!shadowHighlight)
            return spriteColor;

        // As duas últimas cores da paleta 3 alteram a intensidade do fundo.
        if (sprite.color == 0x3f)
            return shadow ? background : shadowColor(background);
        if (sprite.color == 0x3e)
            return shadow ? background + (background & 0x00ffffffu)
                          : shadowColor(background) + 0x007e7e7eu;
        if (shadow && !sprite.priority && (sprite.color & 0x0f) != 0x0e)
            return shadowColor(spriteColor);
        return spriteColor;
    }

    void VDP::DitheringColumns::index(const BackgroundRow &row, unsigned visible)
    {
        for (auto &plane : columns)
            plane.fill(width);
        for (unsigned x = 0; x < visible; ++x)
            if (row[x].fromPlane())
                columns[row[x].plane()][row[x].sourceX] = static_cast<std::uint16_t>(x);
    }

    void VDP::beginTransparencyCapture(bool planes, bool sprites)
    {
        materialize();
        transparency_ = std::make_unique<TransparencyFrame>();
        transparency_->filterPlanes = planes;
        transparency_->filterSprites = sprites;
        if (sprites)
        {
            spriteOverlaps_.fill({});
            transparency_->overlaps.resize(width * height);
        }
        transparency_->firstCompleteFrame = frame_ + ((line_ == 0 && cycleInLine_ == 0) ? 1 : 2);
    }

    void VDP::TransparencyFrame::detect(unsigned plane, unsigned visible)
    {
        constexpr unsigned size = 4;
        auto &blend = blends[plane];
        blend.fill(0);
        std::array<std::array<unsigned, horizontalScrollWidth>, size> columns;
        std::array<unsigned, height> origins;
        origins.fill(horizontalScrollWidth);
        for (unsigned y = 0; y < height; ++y)
        {
            auto &index = columns[y % size];
            index.fill(width);
            for (unsigned x = 0; x < visible; ++x)
            {
                const auto &sample = samples[y][x].planes[plane];
                if (sample.fromPlane)
                {
                    index[sample.pixel.sourceX] = x;
                    if (origins[y] == horizontalScrollWidth)
                        origins[y] = (x - sample.pixel.sourceX) & (horizontalScrollWidth - 1);
                }
            }
            if (y + 1 < size)
                continue;

            const unsigned top = y + 1 - size;
            for (unsigned x = 0; x + size <= visible; ++x)
            {
                const auto &first = samples[top][x].planes[plane];
                const auto &next = samples[top][x + 1].planes[plane];
                const auto &third = samples[top][x + 2].planes[plane];
                const bool startsOpaque = first.color != 0;
                const bool startsWithPair = startsOpaque == bool(next.color);
                const auto &second = startsWithPair ? third : next;
                if (!first.fromPlane || !second.fromPlane || startsOpaque == bool(second.color))
                    continue;

                const bool paired = startsWithPair || bool(next.color) == bool(third.color);
                const unsigned pixelsPerColor = paired ? 2 : 1;
                const unsigned phase = paired && !startsWithPair ? 1 : 0;
                const unsigned span = paired ? 6 : size;
                if (x + span > visible)
                    continue;

                const auto &opaque = first.color ? first : second;
                const auto sourceX = first.pixel.sourceX;
                std::array<unsigned, size> starts{};
                bool matches = true;
                // Procura a mesma coluna do plano em cada linha, mesmo com rolagem horizontal.
                for (unsigned row = 0; row < size && matches; ++row)
                {
                    const unsigned start = columns[(top + row) % size][sourceX];
                    starts[row] = start;
                    if (start + span > visible)
                    {
                        matches = false;
                        break;
                    }
                    for (unsigned column = 0; column < span; ++column)
                    {
                        const auto &sample = samples[top + row][start + column].planes[plane];
                        const bool alternate = ((column + phase) & pixelsPerColor) != 0;
                        const bool samePhase = alternate == bool(row & 1);
                        const auto expected = samePhase == startsOpaque ? opaque.color : 0;
                        if (!sample.fromPlane || sample.color != expected ||
                            sample.pixel.priority != opaque.pixel.priority ||
                            sample.pixel.sourceX != ((sourceX + column) & (horizontalScrollWidth - 1)) ||
                            sample.pixel.sourceY != ((first.pixel.sourceY + row) & (verticalScrollRange - 1)))
                        {
                            matches = false;
                            break;
                        }
                    }
                }
                if (matches)
                {
                    const auto opacity = checkerOpacity | (paired ? pairedCheckerFlag : 0u);
                    const auto tint = (opaque.color & 0x00ffffffu) | (opacity << 24);
                    for (unsigned row = 0; row < size; ++row)
                        std::fill_n(blend.data() + (top + row) * width + starts[row], span, tint);
                }
            }
        }
        softenEdges(plane, visible);
        softenSparseTop(plane, visible, origins);
    }

    void VDP::TransparencyFrame::softenEdges(unsigned plane, unsigned visible)
    {
        constexpr int maxEdgeWidth = 4;
        auto &blend = blends[plane];
        for (unsigned y = 0; y < height; ++y)
        {
            auto *tints = blend.data() + y * width;
            const auto &row = samples[y];
            for (int x = 1; x + 1 < static_cast<int>(visible); ++x)
            {
                if (tints[x] >> 24 != checkerOpacity)
                    continue;

                const auto &edge = row[x].planes[plane].pixel;
                for (const int step : {-1, 1})
                {
                    if (tints[x + step] || tints[x - step] != tints[x])
                        continue;

                    // A alternância continua na borda, mas o tile pode usar tons diferentes da mesma paleta.
                    const auto &anchor = row[edge.color ? x : x - step].planes[plane].pixel;
                    int pendingHole = -1;
                    for (int distance = 1; distance <= maxEdgeWidth; ++distance)
                    {
                        const int column = x + step * distance;
                        if (column < 0 || column >= static_cast<int>(visible) || tints[column])
                            break;

                        const auto &sample = row[column].planes[plane];
                        const auto &pixel = sample.pixel;
                        const auto sourceX = (edge.sourceX + step * distance) & (horizontalScrollWidth - 1);
                        const bool shouldBeOpaque = bool(edge.color) != (distance % 2 != 0);
                        if (!sample.fromPlane || pixel.sourceX != sourceX || pixel.sourceY != edge.sourceY ||
                            pixel.priority != anchor.priority || bool(pixel.color) != shouldBeOpaque)
                            break;

                        if (!pixel.color)
                        {
                            pendingHole = column;
                            continue;
                        }
                        if (pixel.color / 16 != anchor.color / 16)
                            break;

                        const auto tint = (sample.color & 0x00ffffffu) | (edgeOpacity << 24);
                        tints[column] = tint;
                        // Só pinta o vão quando encontra outro pixel do padrão do lado de fora.
                        if (pendingHole >= 0)
                            tints[pendingHole] = tint;
                        pendingHole = -1;
                    }
                }
            }
        }
    }

    void VDP::TransparencyFrame::softenSparseTop(unsigned plane, unsigned visible,
                                                 const std::array<unsigned, height> &origins)
    {
        constexpr unsigned maximumRows = 32;
        constexpr unsigned minimumWidth = 16;
        struct Scanline
        {
            unsigned x = 0, first = 0, end = 0, lit = 0;
            std::array<unsigned, 3> rgb{};
        };
        auto &blend = blends[plane];
        // As linhas inferidas ficam acima da semente, onde a busca já passou.
        for (unsigned y = 1; y < height; ++y)
        {
            const auto *seed = blend.data() + y * width;
            for (unsigned start = 0; start + minimumWidth <= visible;)
            {
                if (seed[start] >> 24 != checkerOpacity)
                {
                    ++start;
                    continue;
                }

                unsigned end = start + 1;
                while (end < visible && seed[end] == seed[start])
                    ++end;
                const unsigned span = end - start;
                const unsigned seedX = start;
                start = end;
                if (span < minimumWidth)
                    continue;

                const auto &first = samples[y][seedX].planes[plane].pixel;
                const auto &anchor = samples[y][seedX + (first.color == 0)].planes[plane].pixel;
                const unsigned above = (first.sourceX + origins[y - 1]) & (horizontalScrollWidth - 1);
                if (origins[y - 1] == horizontalScrollWidth || above + span > visible)
                    continue;
                const auto *upper = blend.data() + (y - 1) * width + above;
                if (std::count(upper, upper + span, seed[end - 1]) * 4 >= span * 3)
                    continue;

                std::array<Scanline, maximumRows + 1> rows{};
                rows[0] = {seedX, 0, span, span / 2};
                for (unsigned channel = 0; channel < 3; ++channel)
                    rows[0].rgb[channel] = rows[0].lit * ((seed[end - 1] >> (8 * channel)) & 0xffu);
                unsigned last = 0, populatedRows = 0;
                bool sparse = false;
                for (unsigned distance = 1; distance <= std::min(y, maximumRows); ++distance)
                {
                    const unsigned line = y - distance;
                    auto &row = rows[distance];
                    row.x = (first.sourceX + origins[line]) & (horizontalScrollWidth - 1);
                    if (origins[line] == horizontalScrollWidth || row.x + span > visible)
                        break;

                    bool valid = true, previousLit = false;
                    for (unsigned column = 0; column < span; ++column)
                    {
                        const auto &sample = samples[line][row.x + column].planes[plane];
                        const auto &pixel = sample.pixel;
                        if (!sample.fromPlane || pixel.priority != anchor.priority ||
                            pixel.sourceY != ((first.sourceY - distance) & (verticalScrollRange - 1)) ||
                            (pixel.color && (previousLit || pixel.color / 16 != anchor.color / 16)))
                        {
                            valid = false;
                            break;
                        }

                        previousLit = pixel.color != 0;
                        if (previousLit)
                        {
                            if (row.lit++ == 0)
                                row.first = column;
                            row.end = column + 1;
                            for (unsigned channel = 0; channel < 3; ++channel)
                                row.rgb[channel] += (sample.color >> (8 * channel)) & 0xffu;
                        }
                    }
                    if (!valid || (row.lit > 0 && row.lit < 4) || distance > last + 2)
                        break;
                    if (!row.lit)
                        continue;

                    // A faixa precisa continuar em contato com a última linha pontilhada.
                    const auto overlapStart = std::max(rows[last].first, row.first);
                    const auto overlapEnd = std::min(rows[last].end, row.end);
                    if (overlapEnd <= overlapStart)
                        break;
                    if (distance == last + 2)
                    {
                        auto &gap = rows[distance - 1];
                        gap.first = overlapStart;
                        gap.end = overlapEnd;
                        sparse = true;
                    }
                    sparse |= row.lit * 5 <= (row.end - row.first) * 2;
                    last = distance;
                    ++populatedRows;
                }
                if (!sparse || populatedRows < 3)
                    continue;

                // A cobertura e a cor vêm de três linhas, incluindo os vãos do degradê.
                for (unsigned distance = 1; distance <= last; ++distance)
                {
                    const auto &row = rows[distance];
                    if (row.end <= row.first)
                        continue;
                    unsigned area = 0, lit = 0;
                    std::array<unsigned, 3> rgb{};
                    for (unsigned neighbor = distance - 1; neighbor <= std::min(distance + 1, last); ++neighbor)
                    {
                        const auto &nearby = rows[neighbor];
                        area += nearby.end > nearby.first ? nearby.end - nearby.first : 0;
                        lit += nearby.lit;
                        for (unsigned channel = 0; channel < 3; ++channel)
                            rgb[channel] += nearby.rgb[channel];
                    }
                    if (distance == last)
                        area += row.end - row.first; // O topo perde cobertura na transição para fora do facho.
                    const unsigned opacity = std::min(checkerOpacity, (100 * lit + area / 2) / area);
                    auto tint = opacity << 24;
                    for (unsigned channel = 0; channel < 3; ++channel)
                        tint |= ((rgb[channel] + lit / 2) / lit) << (8 * channel);

                    auto *target = blend.data() + (y - distance) * width + row.x;
                    for (unsigned x = row.first; x < row.end; ++x)
                        if (!target[x])
                            target[x] = tint;
                }
            }
        }
    }

    const VDP::TransparencySample *VDP::TransparencyFrame::spriteMesh(unsigned x, unsigned y, unsigned visible) const
    {
        // A lista de sprites pode mudar a cada linha. Compare a ordem só
        // na horizontal: um vão pode mostrar outro sprite mais atrás.
        const auto before = [&](unsigned row, unsigned a, unsigned b)
        {
            const auto first = overlaps[row * width + a].order;
            const auto second = overlaps[row * width + b].order;
            return first && (!second || first < second);
        };
        for (const unsigned other : {y - 1, y + 1})
        {
            if (other >= height || x < spans[other].start || x >= spans[other].end ||
                (!samples[y][x].sprite && !samples[other][x].sprite))
                continue;
            for (const unsigned col : {x - 1, x + 1})
            {
                if (col >= visible)
                    continue;
                const bool here = before(y, x, col) && before(other, col, x);
                if (!here && !(before(y, col, x) && before(other, x, col)))
                    continue;
                const auto &ink = samples[here ? y : other][x];
                const auto &dot = samples[here ? other : y][col];
                if (ink.sprite && !(ink.shadowHighlight && ink.spriteIndex >= 0x3e) &&
                    dot.sprite == ink.sprite && dot.spriteIndex == ink.spriteIndex &&
                    dot.spritePriority == ink.spritePriority && dot.shadowHighlight == ink.shadowHighlight)
                    return &ink;
            }
        }
        return nullptr;
    }

    const VDP::Pixels &VDP::transparencyPixels(bool smoothDithering) const
    {
        materialize();
        if (!transparency_ || interlaceMode2())
            return smoothDithering ? filteredPixels() : pixels_;

        auto &frame = *transparency_;
        const auto visible = visibleWidth();
        const std::array<std::uint64_t, 5> position{frame_, line_, cycleInLine_, visible, smoothDithering};
        if (frame.outputPosition == position)
            return frame.output;
        if (frame_ < frame.firstCompleteFrame)
            return smoothDithering ? filteredPixels() : pixels_;

        if (frame.filterPlanes)
        {
            frame.detect(0, visible);
            frame.detect(1, visible);
        }
        frame.output = smoothDithering ? filteredPixels() : pixels_;
        for (unsigned y = 0; y < height; ++y)
        {
            const auto span = frame.spans[y];
            const unsigned end = frame.filterPlanes ? visible : std::min(visible, span.end);
            for (unsigned x = frame.filterPlanes ? 0 : span.start; x < end; ++x)
            {
                const unsigned offset = y * width + x;
                const auto *mesh = x >= span.start && x < span.end ? frame.spriteMesh(x, y, visible) : nullptr;
                if (!mesh && !frame.blends[0][offset] && !frame.blends[1][offset])
                    continue;

                const auto &sample = frame.samples[y][x];
                const bool shadow = sample.shadowHighlight &&
                                    !sample.planes[0].pixel.priority && !sample.planes[1].pixel.priority;
                const auto compose = [&](SpritePixel sprite, std::uint32_t rgb)
                {
                    auto color = shadow ? shadowColor(sample.backdrop) : sample.backdrop;
                    // Recompõe de baixo para cima: B, A/Janela e sprite em cada prioridade.
                    for (const bool priority : {false, true})
                    {
                        for (const unsigned plane : {1u, 0u})
                        {
                            const auto &layer = sample.planes[plane];
                            if (layer.pixel.priority != priority)
                                continue;
                            if (const auto blend = frame.blends[plane][offset])
                                color = blendTransparency(shadow ? shadowColor(blend) : blend, color);
                            else if (layer.color)
                                color = shadow ? shadowColor(layer.color) : layer.color;
                        }
                        if (sprite.color && sprite.priority == priority)
                            color = composeSprite(color, shadow, sample.shadowHighlight, sprite, rgb);
                    }
                    return color;
                };
                SpritePixel base{sample.spriteIndex, sample.spritePriority};
                auto rgb = sample.sprite;
                if (mesh == &sample)
                {
                    const auto &under = frame.overlaps[offset];
                    base = {std::uint8_t(under.behind & 63), bool(under.behind & 64)};
                    rgb = cramRgb(under.cram) | 0xff000000u;
                }
                auto color = compose(base, rgb);
                if (mesh)
                    color = 0xff000000u | averageRgb(color, compose({mesh->spriteIndex, mesh->spritePriority}, mesh->sprite));
                frame.output[offset] = color;
            }
        }
        frame.outputPosition = position;
        return frame.output;
    }

    const VDP::Pixels &VDP::filteredPixels() const
    {
        materialize();
        const auto visible = visibleWidth();
        const std::array<std::uint64_t, 4> position{frame_, line_, cycleInLine_, visible};
        auto &frame = *dithering_;
        // Filtra apenas quadros solicitados para exibição e reaproveita o resultado durante a pausa.
        if (frame.outputPosition != position)
        {
            frame.hasBlendedPixels = false;
            std::array<DitheringColumns, 4> columns;
            for (unsigned line = 0; line < height; ++line)
            {
                columns[line % columns.size()].index(frame.samples[line], visible);
                if (line != 0)
                    blendBackgroundDithering(line, visible, columns);
                if (line >= 2)
                    blendSparseBackgroundDithering(line, visible, columns);
            }
            frame.outputPosition = position;
        }
        return frame.hasBlendedPixels ? frame.output : pixels_;
    }

    void VDP::paintDithering(unsigned line, unsigned x, unsigned count, std::uint32_t rgb,
                             bool preserveBlended) const
    {
        auto &frame = *dithering_;
        if (!frame.hasBlendedPixels)
        {
            frame.output = pixels_;
            frame.hasBlendedPixels = true;
        }
        const auto color = 0xff000000u | rgb;
        auto *output = frame.output.data() + line * width;
        const auto *raw = pixels_.data() + line * width;
        const auto &sprites = frame.visibleSprites[line];
        if (!preserveBlended && sprites.none())
        {
            std::fill_n(output + x, count, color);
            return;
        }
        // Preserva sprites visíveis e dá prioridade ao xadrez contínuo.
        for (unsigned column = x; column < x + count; ++column)
            if (!sprites[column] && (!preserveBlended || output[column] == raw[column]))
                output[column] = color;
    }

    void VDP::blendSparseBackgroundDithering(unsigned line, unsigned visible,
                                             const std::array<DitheringColumns, 4> &columns) const
    {
        const auto &samples = dithering_->samples;
        const auto &lower = samples[line];
        const auto &middle = samples[line - 1];
        const auto &upper = samples[line - 2];
        const auto &middleColumns = columns[(line - 1) % columns.size()];
        const auto &upperColumns = columns[(line - 2) % columns.size()];

        constexpr unsigned minimumColumns = 12;
        for (unsigned x = 0; x + minimumColumns <= visible;)
        {
            const auto first = lower[x];
            const auto second = lower[x + 1];
            if (!first.fromPlane() || first.source() != second.source() || first.color == second.color ||
                lower[x + 2].color != first.color)
            {
                ++x;
                continue;
            }

            const auto middleX = middleColumns.screenX(first);
            const auto upperX = upperColumns.screenX(first);
            const auto rightmost = std::max({x, middleX, upperX});
            if (rightmost + minimumColumns > visible || upper[upperX].color != first.color ||
                (middle[middleX].color != first.color && middle[middleX].color != second.color))
            {
                ++x;
                continue;
            }

            const auto solid = middle[middleX].color;
            unsigned count = 0;
            while (rightmost + count < visible)
            {
                const auto sourceX = (first.sourceX + count) & (horizontalScrollWidth - 1);
                const auto color = (count & 1) ? second.color : first.color;
                const auto &a = upper[upperX + count];
                const auto &b = middle[middleX + count];
                const auto &c = lower[x + count];
                if (a.sourceX != sourceX || b.sourceX != sourceX || c.sourceX != sourceX ||
                    a.color != color || b.color != solid || c.color != color)
                    break;
                ++count;
            }
            if (count < minimumColumns)
            {
                ++x;
                continue;
            }

            // Uma linha lisa entre duas pontilhadas dá 75% da cor lisa e 25% da outra.
            const auto rgb = averageRgb(solid, averageRgb(first.color, second.color));
            paintDithering(line - 2, upperX, count, rgb, true);
            paintDithering(line - 1, middleX, count, rgb, true);
            paintDithering(line, x, count, rgb, true);
            x += count;
        }
    }

    void VDP::blendBackgroundDithering(unsigned line, unsigned visible,
                                       const std::array<DitheringColumns, 4> &columns) const
    {
        const unsigned top = line - 1;
        const auto &samples = dithering_->samples;
        const auto &upper = samples[top];
        const auto &lower = samples[line];
        const auto &lowerColumns = columns[line % columns.size()];

        for (unsigned x = 0; x + 3 <= visible;)
        {
            const auto first = upper[x];
            const auto next = upper[x + 1];
            const auto third = upper[x + 2];
            const bool startsWithPair = first.color == next.color;
            const auto second = startsWithPair ? third : next;
            if (!first.fromPlane() || first.source() != second.source() || first.color == second.color)
            {
                ++x;
                continue;
            }

            const unsigned pixelsPerColor = startsWithPair || next.color == third.color ? 2 : 1;
            // Uma borda ou o scroll pode mostrar só o último pixel do primeiro par.
            const unsigned phase = pixelsPerColor == 2 && !startsWithPair ? 1 : 0;
            // Exige duas transições no padrão mais largo para preservar detalhes curtos.
            const unsigned minimumColumns = pixelsPerColor == 2 ? 6 : 3;

            // Alinha as linhas na coordenada do plano, antes do deslocamento horizontal de cada uma.
            const unsigned lowerX = lowerColumns.screenX(first);
            unsigned count = 0;
            while (x + count < visible && lowerX + count < visible)
            {
                const auto &a = upper[x + count];
                const auto &b = lower[lowerX + count];
                const auto sourceX = (first.sourceX + count) & (horizontalScrollWidth - 1);
                // O bit 0 alterna a cada pixel e o bit 1 a cada par.
                const bool alternate = ((count + phase) & pixelsPerColor) != 0;
                if (a.sourceX != sourceX || b.sourceX != sourceX ||
                    a.color != (alternate ? second.color : first.color) ||
                    b.color != (alternate ? first.color : second.color))
                    break;
                ++count;
            }
            if (count < minimumColumns)
            {
                ++x;
                continue;
            }

            // Média RGB por canal. A máscara impede que o deslocamento misture canais vizinhos.
            const auto rgb = averageRgb(first.color, second.color);

            paintDithering(top, x, count, rgb);
            paintDithering(line, lowerX, count, rgb);

            // As duas linhas anteriores ainda podem completar o padrão.
            if (top >= 2)
            {
                const unsigned previousTop = top - 2, previousBottom = top - 1;
                for (unsigned start = 0; start < count;)
                {
                    const auto anchor = upper[x + start];
                    const unsigned previousTopX = columns[previousTop % columns.size()].screenX(anchor);
                    const unsigned previousBottomX = columns[previousBottom % columns.size()].screenX(anchor);
                    unsigned matched = 0;
                    while (start + matched < count &&
                           previousTopX + matched < visible && previousBottomX + matched < visible)
                    {
                        const auto &a = upper[x + start + matched];
                        const auto &b = lower[lowerX + start + matched];
                        const auto &p = samples[previousTop][previousTopX + matched];
                        const auto &q = samples[previousBottom][previousBottomX + matched];
                        if (p.color != a.color || p.sourceX != a.sourceX || q.color != b.color || q.sourceX != b.sourceX)
                            break;
                        ++matched;
                    }
                    if (matched >= std::max(4u, minimumColumns))
                    {
                        paintDithering(previousTop, previousTopX, matched, rgb);
                        paintDithering(previousBottom, previousBottomX, matched, rgb);
                    }
                    start += std::max(1u, matched);
                }
            }
            x += count;
        }
    }

    unsigned VDP::writeControl(std::uint16_t value)
    {
        // Mesmo a primeira metade do comando substitui a seleção anterior.
        readStage_ = ReadStage::Idle;
        if (!commandPending_)
        {
            address_ = (address_ & 0x1c000) | (value & 0x3fff);
            code_ = (code_ & 0x3c) | std::uint8_t(value >> 14);
            if ((value & 0xc000) == 0x8000)
            {
                const auto index = std::size_t((value >> 8) & 0x1f);
                // Os registradores $0B a $17 só aceitam escritas no modo 5.
                const bool mode5 = (registers_[1] & 0x04) != 0;
                if (index < (mode5 ? registers_.size() : 0x0b))
                {
                    if (index == 1 || index == 5 || index == 12)
                        advanceSprites(cycleInLine_);
                    const auto oldValue = registers_[index];
                    const auto enabled = value & ~oldValue;
                    if (index == 0 && (enabled & 0x02))
                        latchedHv_ = readHvCounter();
                    advancePlanes(cycleInLine_);
                    if (captured_ && ((index == 1 && ((oldValue ^ value) & 64)) ||
                                      (index == 7 && ((oldValue ^ value) & 63)) ||
                                      (index == 12 && ((oldValue ^ value) & 9))))
                        finishCapture();
                    registers_[index] = std::uint8_t(value);
                    // Evita perder a borda ao sair de H40 no intervalo entre
                    // os dois disparos. As travas impedem um segundo disparo.
                    if (index == 12 && (oldValue & 1) && !(value & 1))
                    {
                        if (!verticalAdvanced_ && cycleInLine_ > horizontalInterruptCycle)
                            advanceVerticalCounter();
                        if (!z80Interrupt_ && line_ == visibleLines && cycleInLine_ > verticalInterruptCycle)
                            triggerVerticalInterrupt();
                    }
                    if (index == 17 || index == 18)
                        updateWindowRange();
                    if (index == 12 && ((value ^ oldValue) & 1))
                    {
                        selectRasterSchedule();
                        seedDisplayHistory();
                    }
                    if (index == 0 && (enabled & 0x10) && horizontalInterruptPending_)
                        return 4;
                    if (index == 1 && (enabled & 0x20) && verticalInterruptPending_)
                        return 6;
                }
            }
            else
                commandPending_ = true;
            return 0;
        }
        address_ = (address_ & 0x3fff) | ((value & 7u) << 14);
        code_ = (code_ & 3) | std::uint8_t((value >> 2) & 0x3c);
        commandPending_ = false;
        // CD5 só substitui o pedido de Fill quando DMA está habilitada.
        if (registers_[1] & 0x10)
            dmaFillPending_ = false;
        if ((code_ & 0x20) && (registers_[1] & 0x10) && !dmaActive_)
        {
            const auto mode = registers_[23] >> 6;
            if (mode == 2)
                dmaFillPending_ = true;
            else if (mode != 3 || (code_ & 0x10))
                startDma(mode == 3 ? DmaMode::Copy : DmaMode::Bus);
        }
        else if (validReadTarget())
            requestRead();
        return 0;
    }

    void VDP::writeData(std::uint16_t value)
    {
        readStage_ = ReadStage::Idle;
        commandPending_ = false;
        const bool startFill = dmaFillPending_;
        writeDataAt(address_, code_, value);
        address_ = (address_ + registers_[15]) & 0x1ffff;
        if (startFill)
        {
            dmaFillPending_ = false;
            dmaFillValue_ = value;
            startDma(DmaMode::Fill);
        }
    }

    bool VDP::tryWriteData(std::uint16_t value)
    {
        if (fifoCount_ == fifo_.size())
            return false;
        readStage_ = ReadStage::Idle;
        queueDataWrite(value);
        commandPending_ = false;
        // Durante o Fill a VRAM usa o byte alto da última palavra enfileirada.
        if (dmaActive_ && dmaMode_ == DmaMode::Fill)
            dmaFillValue_ = value;
        if (dmaFillPending_)
        {
            // A palavra inicial ocupa a FIFO. Os bytes seguintes são gerados pela DMA.
            dmaFillPending_ = false;
            dmaFillValue_ = value;
            startDma(DmaMode::Fill);
            dmaSlots_ = 0;
        }
        return true;
    }

    void VDP::queueDataWrite(std::uint16_t value)
    {
        const auto target = code_ & 0x0f;
        // A largura da transferência acompanha a entrada até o fim da escrita.
        FifoStage stage = FifoStage::Wait;
        if (target == 1)
            stage = vram128Mode() ? FifoStage::Vram128 : FifoStage::LowByte;
        else if (target == 3 || target == 5)
            stage = FifoStage::Word;
        fifo_[(fifoHead_ + fifoCount_) % fifo_.size()] = {address_, value, code_, stage};
        ++fifoCount_;
        address_ = (address_ + registers_[15]) & 0x1ffff;
    }

    std::uint16_t *VDP::spriteCacheWord(unsigned address)
    {
        // A VRAM física ignora A16, mas o comparador da SAT usa os 17 bits.
        const unsigned offset = address - spriteTableBase();
        if (offset >= ((registers_[12] & 1) ? 640u : 512u) || (offset & 4))
            return nullptr;
        return &spriteCache_[(offset >> 3) * 2 + ((offset >> 1) & 1)];
    }

    void VDP::writeVramByte(unsigned address, std::uint8_t value)
    {
        advanceSprites(cycleInLine_);
        advancePlanes(cycleInLine_);
        vram_.write(std::uint16_t(address), value);
        // O outro byte em cache pode divergir da VRAM após mudar R5.
        if (auto *word = spriteCacheWord(address))
            *word = std::uint16_t((address & 1) ? (*word & 0xff00) | value : (*word & 0xff) | (value << 8));
    }

    void VDP::writeVram128(unsigned address, std::uint16_t value)
    {
        // Modo 5 com R1.7 no Mega Drive de 64 KiB. As duas vias saem em
        // paralelo, mas só o chip da via baixa existe (Kabuto, 128 KB mode).
        advanceSprites(cycleInLine_);
        advancePlanes(cycleInLine_);
        if (auto *word = spriteCacheWord(address))
            *word = value;
        const unsigned physical = ((address >> 1) & 0xfc01) | (address & 0x3fc) | ((address >> 9) & 2);
        vram_.write(std::uint16_t(physical ^ 1), std::uint8_t(value));
    }

    void VDP::writeDataAt(std::uint32_t address, std::uint8_t code, std::uint16_t value)
    {
        switch (code & 0x0f)
        {
        case 1:
        {
            // Interface síncrona de diagnóstico. A CPU real usa clockFifo().
            if (vram128Mode())
                writeVram128(address, value);
            else
            {
                writeVramByte(address ^ 1, std::uint8_t(value));
                writeVramByte(address, std::uint8_t(value >> 8));
            }
            break;
        }
        case 3:
        {
            const auto index = (address >> 1) & 0x3f;
            if (captured_)
                finishCapture();
            cram_.write(index, value & 0x0eee);
            rgbPalette_[index] = cramRgb(value);
            break;
        }
        case 5:
        {
            const unsigned index = (address & 0x7e) >> 1;
            // A escrita usa um slot, mesmo quando o endereço não seleciona uma célula física.
            if (index < VSRAM::size())
            {
                advancePlanes(cycleInLine_);
                vsram_.write(index, value & 0x07ff);
            }
            break;
        }
        default:
            // Códigos sem destino de escrita, incluindo $02 após escrever em um registrador.
            break;
        }
    }

    // Zero identifica o próprio slot. A distância satura no maior lote
    // permitido e termina na borda da linha, onde pode começar o VBlank.
    constexpr VDP::AccessDistances VDP::makeAccessDistances(bool h40, bool active)
    {
        AccessDistances result{};
        if (active)
        {
            // Posições em clocks mestres dos slots externos do modo 5.
            // Fonte: Genesis Plus GX, core/vdp_ctrl.c, fifo_timing_h32/h40.
            constexpr unsigned h32Slots[]{
                230, 510, 810, 970, 1130, 1450, 1610, 1770,
                2090, 2250, 2410, 2730, 2890, 3050, 3350, 3370};
            constexpr unsigned h40Slots[]{
                352, 820, 948, 1076, 1332, 1460, 1588, 1844, 1972,
                2100, 2356, 2484, 2612, 2868, 2996, 3124, 3364, 3380};
            if (h40)
            {
                for (const auto cycle : h40Slots)
                    result[cycle] = 1;
            }
            else
            {
                for (const auto cycle : h32Slots)
                    result[cycle] = 1;
            }
        }
        else
        {
            // Um acesso por par de dots. B6/E4 formam um único par.
            // Os refreshes são estimados pelas lacunas de 32 slots nos
            // blocos da área ativa. Restam 167 acessos H32 e 205 H40.
            for (unsigned cycle = 0; cycle < masterCyclesPerLine;)
            {
                const auto h = h40 ? h40Counter[cycle] : h32Counter[cycle];
                const unsigned clocks = !h40 ? 20 : h == 0xb6 ? 16
                                                              : h40Period(h);
                const unsigned slot = cycle + clocks / 2;
                const unsigned firstRefresh = h40 ? 1204 : 1290;
                const unsigned interval = h40 ? 512 : 640;
                if (slot < firstRefresh || (slot - firstRefresh) % interval != 0)
                    result[slot] = 1;
                cycle += clocks;
            }
        }
        unsigned distance = 0;
        for (unsigned cycle = masterCyclesPerLine; cycle-- != 0;)
        {
            distance = result[cycle] ? 0 : std::min(distance + 1, maxRasterBatch);
            result[cycle] = static_cast<std::uint8_t>(distance);
        }
        return result;
    }

    constexpr VDP::AccessDistances VDP::accessDistances_[2][2]{
        {makeAccessDistances(false, false), makeAccessDistances(false, true)},
        {makeAccessDistances(true, false), makeAccessDistances(true, true)}};

    void VDP::clockAccessSlot()
    {
        const bool h40 = (registers_[12] & 1) != 0;
        const bool active = activeAccessLine();
        if (accessDistances_[h40][active][cycleInLine_] == 0)
        {
            if (fifoCount_)
                clockFifo();
            else if (dmaActive_ && dmaMode_ != DmaMode::Bus)
                clockDma();
            else if (!dmaActive_ && readPending())
                clockRead();
        }

        // O DMA lê o barramento a cada ciclo interno disponível, mesmo durante
        // a exibição. Só a saída do FIFO depende dos slots externos de vídeo.
        if (dmaBlocksM68K() && fifoCount_ < fifo_.size() && accessDistances_[h40][false][cycleInLine_] == 0)
            queueDmaWord();
    }

    void VDP::clockFifo()
    {
        auto &entry = fifo_[fifoHead_];
        switch (entry.stage)
        {
        case FifoStage::LowByte:
            // No barramento de 8 bits a via baixa sai primeiro. A0 inverte
            // os destinos, sem trocar a ordem nem liberar a vaga na FIFO.
            writeVramByte(entry.address ^ 1, std::uint8_t(entry.value));
            entry.stage = FifoStage::HighByte;
            return;
        case FifoStage::HighByte:
            writeVramByte(entry.address, std::uint8_t(entry.value >> 8));
            break;
        case FifoStage::Vram128:
            writeVram128(entry.address, entry.value);
            break;
        case FifoStage::Wait:
            // Códigos sem destino ainda ocupam dois slots.
            entry.stage = FifoStage::Word;
            return;
        case FifoStage::Word:
            writeDataAt(entry.address, entry.code, entry.value);
            break;
        }
        fifoHead_ = (fifoHead_ + 1) % fifo_.size();
        --fifoCount_;
    }

    void VDP::requestRead()
    {
        readAddress_ = address_;
        readCode_ = code_ & 0x1f;
        readStage_ = ReadStage::Fetch;
    }

    void VDP::clockRead()
    {
        // A VRAM de 64 KiB fornece um byte por slot. As demais leituras
        // (inclusive a de 8 bits da VRAM) terminam em um único slot.
        if (readStage_ == ReadStage::LowByte)
            readBuffer_ |= vram_.read(std::uint16_t(readAddress_ | 1));
        else if (readCode_ == 0)
        {
            readBuffer_ = std::uint16_t(vram_.read(readAddress_ & 0xfffe)) << 8;
            readStage_ = ReadStage::LowByte;
            return;
        }
        else
            readBuffer_ = readTarget(std::uint16_t(readAddress_), readCode_);
        address_ = (readAddress_ + registers_[15]) & 0x1ffff;
        readStage_ = ReadStage::Ready;
    }

    bool VDP::tryReadData(std::uint16_t &value)
    {
        if (readStage_ != ReadStage::Ready)
        {
            // Um alvo inválido mantém a CPU em espera sem bloquear a thread do emulador.
            commandPending_ = false;
            if (readStage_ == ReadStage::Idle && validReadTarget() && !dmaActive_ && !dmaFillPending_)
                requestRead();
            return false;
        }
        value = readBuffer_;
        requestRead();
        return true;
    }

    std::uint16_t VDP::readData()
    {
        commandPending_ = false;
        if (!validReadTarget())
            return readTarget(std::uint16_t(address_), code_);
        if (readStage_ == ReadStage::Idle)
            requestRead();
        while (readPending())
            clockRead();
        requestRead();
        return readBuffer_;
    }

    std::uint16_t VDP::readTarget(std::uint16_t address, std::uint8_t code) const
    {
        // Os bits não dirigidos pela memória vêm da próxima entrada de escrita da FIFO.
        const auto residue = fifoResidue();
        switch (code & 0x1f)
        {
        case 0:
            return vramWord(address & 0xfffe);
        case 4:
        {
            const unsigned index = (address & 0x7e) >> 1;
            return (residue & 0xf800) | vsram_.read(index < VSRAM::size() ? index : 0);
        }
        case 8:
            return (residue & 0xf111) | cram_.read((address >> 1) & 0x3f);
        case 12:
            return (residue & 0xff00) | vram_.read(address ^ 1);
        default:
            return residue; // Somente a interface síncrona de diagnóstico.
        }
    }

    void VDP::setDmaReader(std::function<std::uint16_t(std::uint32_t)> reader)
    {
        dmaReader_ = std::move(reader);
    }

    void VDP::startDma(DmaMode mode)
    {
        if (dmaActive_)
            throw std::logic_error("Nova DMA antes do término da anterior");
        if (mode == DmaMode::Bus && !dmaReader_)
            throw std::logic_error("Barramento de origem da DMA não conectado");
        if (mode == DmaMode::Copy && !(code_ & 0x10))
            throw std::logic_error("Comando de cópia de VRAM inválido");
        dmaMode_ = mode;
        dmaRemaining_ = (std::uint32_t(registers_[20]) << 8) | registers_[19];
        if (dmaRemaining_ == 0)
            dmaRemaining_ = 0x10000;
        const auto source = (std::uint32_t(registers_[22]) << 8) | registers_[21];
        dmaSource_ = mode == DmaMode::Bus
                         ? (std::uint32_t(registers_[23] & 0x7f) << 17) | (source << 1)
                         : source;
        dmaSlots_ = mode == DmaMode::Fill ? 2 : 0;
        dmaCopyByte_ = 0;
        dmaActive_ = true;
    }

    void VDP::queueDmaWord()
    {
        const auto value = dmaReader_(dmaSource_);
        queueDataWrite(value);
        dmaSource_ = (dmaSource_ & 0xfe0000u) | ((dmaSource_ + 2) & 0x1ffffu);
        --dmaRemaining_;
        registers_[19] = std::uint8_t(dmaRemaining_);
        registers_[20] = std::uint8_t(dmaRemaining_ >> 8);
        // O 68000 volta a executar enquanto o FIFO conclui as escritas pendentes.
        if (dmaRemaining_ == 0)
            finishDma();
    }

    void VDP::clockDma()
    {
        // O preenchimento espera dois slots após a escrita inicial.
        if (dmaMode_ == DmaMode::Fill && dmaSlots_ != 0)
        {
            --dmaSlots_;
            return;
        }
        if (dmaMode_ == DmaMode::Copy)
        {
            // A leitura ocupa o primeiro slot; a escrita ocorre no segundo.
            if (dmaSlots_ == 0)
            {
                // A cópia usa as mesmas vias da leitura de VRAM de 8 bits ($0C).
                dmaCopyByte_ = vram_.read(std::uint16_t(dmaSource_ ^ 1));
                dmaSlots_ = 1;
                return;
            }
            dmaSlots_ = 0;
            writeVramByte(address_ ^ 1, dmaCopyByte_);
        }
        else if ((code_ & 0x0f) == 1)
        {
            // O byte alto do Fill vai para a via oposta do par na VRAM.
            writeVramByte(address_ ^ 1, std::uint8_t(dmaFillValue_ >> 8));
        }
        else
            // Em CRAM/VSRAM o Fill reutiliza a próxima entrada da FIFO sem consumi-la.
            writeDataAt(address_, code_, fifoResidue());
        dmaSource_ = (dmaSource_ + 1) & 0xffff;
        address_ = (address_ + registers_[15]) & 0x1ffff;
        --dmaRemaining_;
        registers_[19] = std::uint8_t(dmaRemaining_);
        registers_[20] = std::uint8_t(dmaRemaining_ >> 8);
        if (dmaRemaining_ == 0)
            finishDma();
    }

    void VDP::finishDma()
    {
        dmaActive_ = false;
        const auto source = dmaMode_ == DmaMode::Bus ? dmaSource_ >> 1 : dmaSource_;
        registers_[21] = std::uint8_t(source);
        registers_[22] = std::uint8_t(source >> 8);
    }
}
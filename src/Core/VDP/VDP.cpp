#include "Core/VDP/VDP.h"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace R2MEGA::Core
{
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
        cycleInLine_ = 0;
        line_ = 0;
        frame_ = 0;
        videoOutputEnabled_ = true;
        interlaceMode_ = 0;
        oddField_ = false;
        verticalInterruptPending_ = false;
        verticalInterruptFlag_ = false;
        horizontalInterruptPending_ = false;
        horizontalInterruptCounter_ = 0;
        registers_.fill(0);
        displayHistory_ = 0;
        lineHorizontalScroll_.fill(0);
        lineVerticalScroll_.fill(0);
        invalidateTileRows();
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
            beginTransparencyCapture();
        spriteLine_.fill({});
        spriteCollision_ = false;
        spriteOverflow_ = false;
        address_ = 0;
        code_ = 0;
        commandPending_ = false;
        dmaActive_ = false;
        dmaFillPending_ = false;
        dmaRemaining_ = dmaSource_ = dmaSlots_ = dmaQueued_ = 0;
        dmaCopyByte_ = 0;
        dmaFillValue_ = 0;
        fifo_.fill({});
        fifoHead_ = fifoCount_ = 0;
    }

    void VDP::clock()
    {
        if (hasPendingTransfer() && externalAccessSlot())
            clockAccessSlot();
        clockRaster();
    }

    void VDP::advanceRaster(unsigned cycles)
    {
        static_assert(horizontalInterruptCycle < activeStart && verticalInterruptCycle < activeStart);
        static_assert(h40MasterCyclesPerDot <= masterCyclesPerDot);
        // A tabela guarda quantos ciclos sem eventos precedem o próximo evento.
        constexpr auto makeDistances = [](bool visible, bool firstVBlank, bool h40)
        {
            std::array<std::uint8_t, masterCyclesPerLine> result{};
            unsigned distance = 0;
            for (unsigned cycle = masterCyclesPerLine; cycle-- != 0;)
            {
                const bool dot = visible && cycle >= activeStart && atRasterDot(cycle - activeStart, h40);
                const bool event = dot || cycle == activeStart - 1 ||
                                   ((visible || firstVBlank) && cycle == horizontalInterruptCycle) ||
                                   (firstVBlank && cycle == verticalInterruptCycle) ||
                                   cycle == masterCyclesPerLine - 1;
                distance = event ? 0 : std::min(distance + 1, 255u);
                result[cycle] = static_cast<std::uint8_t>(distance);
            }
            return result;
        };
        static constexpr auto h32Distances = makeDistances(true, false, false);
        static constexpr auto h40Distances = makeDistances(true, false, true);
        static constexpr auto firstVBlankDistances = makeDistances(false, true, false);
        static constexpr auto vblankDistances = makeDistances(false, false, false);

        while (cycles != 0)
        {
            const bool visible = line_ < visibleLines;
            const bool h40 = (registers_[12] & 1) != 0;
            const auto &distances = visible ? (h40 ? h40Distances : h32Distances)
                                            : (line_ == visibleLines ? firstVBlankDistances : vblankDistances);
            const unsigned skip = distances[cycleInLine_];
            if (skip >= cycles)
            {
                cycleInLine_ += cycles;
                return;
            }
            cycleInLine_ += skip;
            cycles -= skip + 1;
            // Entre o primeiro dot e o fim da linha visível, a tabela só agenda dots.
            if (visible && cycleInLine_ > activeStart && cycleInLine_ < masterCyclesPerLine - 1)
            {
                clockDot(cycleInLine_ - activeStart, h40);
                // O lote termina antes do próximo dot ou da transição de linha.
                cycleInLine_ += cycles + 1;
                return;
            }
            else
                clockRaster();
        }
    }

    void VDP::clockRaster()
    {
        if (line_ == visibleLines && cycleInLine_ == verticalInterruptCycle)
        {
            verticalInterruptPending_ = true;
            verticalInterruptFlag_ = true;
        }
        // O contador de H-INT ainda avança na primeira linha do VBlank.
        if (line_ <= visibleLines && cycleInLine_ == horizontalInterruptCycle)
        {
            // A rotina de H-INT pode preparar a rolagem vertical da próxima linha.
            lineVerticalScroll_ = {vsram_.read(0), vsram_.read(1)};
            if (horizontalInterruptCounter_ == 0)
            {
                horizontalInterruptPending_ = true;
                horizontalInterruptCounter_ = registers_[10];
            }
            else
                --horizontalInterruptCounter_;
        }
        static_assert(masterCyclesPerLine - activeStart == width * h40MasterCyclesPerDot);
        static_assert(masterCyclesPerLine - activeStart == h32Width * masterCyclesPerDot);
        if (cycleInLine_ == activeStart - 1)
            seedDisplayHistory();
        if (line_ < height && cycleInLine_ >= activeStart)
        {
            const auto offset = cycleInLine_ - activeStart;
            if (offset == 0)
            {
                latchHorizontalScroll(line_);
                invalidateTileRows();
                updateWindowRange();
                prepareSpriteLine(line_);
            }
            const bool h40 = (registers_[12] & 1) != 0;
            if (atRasterDot(offset, h40))
                clockDot(offset, h40);
        }
        if (++cycleInLine_ != masterCyclesPerLine)
            return;
        cycleInLine_ = 0;
        ++line_;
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
        ++frame_;
        horizontalInterruptCounter_ = registers_[10];
    }

    void VDP::clockDot(unsigned offset, bool h40)
    {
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
        auto &samples = dithering_->samples[line_];
        auto &visibleSprites = dithering_->visibleSprites[line_];
        auto *transparencyRow = transparency_ ? &transparency_->samples[line_] : nullptr;
        if (x == 0)
        {
            samples.fill({});
            visibleSprites.reset();
            if (transparencyRow)
                transparencyRow->fill({});
        }
        const auto sample = renderSample(x, line_, showDisplay, transparencyRow ? &(*transparencyRow)[x] : nullptr);
        samples[x] = sample.background;
        visibleSprites[x] = sample.spriteColor != 0;
        pixels_[line_ * width + x] = sample.spriteColor ? sample.spriteColor
                                                        : sample.background.color | 0xff000000u;
    }

    std::uint16_t VDP::readStatus()
    {
        commandPending_ = false;
        std::uint16_t status = fifoCount_ == 0 ? 0x0200 : fifoCount_ == fifo_.size() ? 0x0100
                                                                                     : 0;
        if (dmaActive_ || dmaFillPending_)
            status |= 0x0002;
        if (line_ >= visibleLines)
            status |= 0x0008; // VBlank.
        if (oddField_)
            status |= 0x0010;
        // Janela inicial H32; será ajustada junto ao contador HV e aos modos de vídeo.
        if (cycleInLine_ >= 280 && cycleInLine_ < 860)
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

    std::uint16_t VDP::readHvCounter() const
    {
        // No NTSC de 224 linhas, V recua de $EA para $E5 no fim do quadro.
        unsigned vertical = line_ <= 0xea ? line_ : 0xe5 + line_ - 0xeb;
        if (interlaceMode_ & 1)
        {
            vertical <<= interlaceMode2();
            vertical = (vertical & 0xfe) | ((vertical >> 8) & 1);
        }
        const bool h40 = (registers_[12] & 1) != 0;
        const unsigned firstRange = h40 ? 0xb7 : 0x94;
        const unsigned secondRange = h40 ? 0xe4 : 0xe9;
        const unsigned ticksPerLine = firstRange + 0x100 - secondRange;
        // Em H32, o início da borda direita (H=$8C) coincide com o início da linha interna.
        constexpr unsigned h32RightBorder = 0x8c;
        const unsigned phase = h40 ? 0 : h32RightBorder;
        const unsigned tick = (cycleInLine_ * ticksPerLine / masterCyclesPerLine + phase) % ticksPerLine;
        const unsigned horizontal = tick < firstRange ? tick : secondRange + tick - firstRange;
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

    void VDP::invalidateTileRows()
    {
        planeRows_[0].column = planeRows_[1].column = windowRow_.column = TileRow::invalidColumn;
    }

    std::uint8_t VDP::TileRow::color(unsigned x) const
    {
        const unsigned shift = ((x & 7) * 4) ^ patternShiftMask;
        const auto color = (pattern >> shift) & 15;
        return color ? std::uint8_t(((attribute >> 9) & 0x30) | color) : 0;
    }

    VDP::TileRow VDP::fetchTileRow(unsigned column, unsigned entryAddress, unsigned y, unsigned tileShift) const
    {
        const auto attribute = vramWord(entryAddress);
        const unsigned rowMask = (1u << tileShift) - 1;
        const unsigned tileY = (y ^ ((attribute & 0x1000) ? rowMask : 0)) & rowMask;
        const auto address = std::uint16_t((unsigned(attribute) << (tileShift + 2)) + tileY * 4);
        const auto pattern = (std::uint32_t(vramWord(address)) << 16) | vramWord(address + 2);
        return {column, pattern, attribute, static_cast<std::uint16_t>(y & (verticalScrollRange - 1)),
                attribute & 0x0800 ? 0u : 28u};
    }

    VDP::PlanePixel VDP::planePixel(unsigned plane, unsigned x, unsigned y, unsigned tileShift)
    {
        // Os limites de coluna do scroll vertical coincidem com limites de tiles.
        const unsigned scrollX = (x - lineHorizontalScroll_[plane]) & (horizontalScrollWidth - 1);
        const unsigned column = scrollX >> 3;
        auto &tile = planeRows_[plane];
        if (tile.column != column)
            tile = fetchPlaneRow(plane, column, x, y, tileShift);
        // Preserva a coordenada antes da repetição do plano para distinguir cópias na mesma linha.
        return {tile.color(scrollX), tile.priority(), static_cast<std::uint16_t>(scrollX), tile.sourceY};
    }

    VDP::TileRow VDP::fetchPlaneRow(unsigned plane, unsigned column, unsigned x, unsigned y, unsigned tileShift) const
    {
        static constexpr unsigned widths[4]{32, 64, 32, 128};
        static constexpr unsigned heights[4]{32, 64, 96, 128};
        const unsigned cellsWide = widths[registers_[16] & 3];
        const unsigned cellsHigh = heights[(registers_[16] >> 4) & 3];
        unsigned verticalScroll = lineVerticalScroll_[plane];
        if (registers_[11] & 4)
        {
            const unsigned fineScroll = lineHorizontalScroll_[plane] & 15;
            if (x >= fineScroll)
                verticalScroll = vsram_.read(2 * ((x - fineScroll) >> 4) + plane);
            else
            {
                // A coluna parcial à esquerda usa zero em H32 ou os bits comuns
                // aos dois valores da última coluna de VSRAM em H40.
                verticalScroll = (registers_[12] & 1) ? (vsram_.read(38) & vsram_.read(39)) : 0;
            }
        }
        const unsigned scrolledY = y + (verticalScroll & ((128u << tileShift) - 1));
        const unsigned row = scrolledY >> tileShift;
        const unsigned cellY = cellsHigh == 96 ? row % 96 : row & (cellsHigh - 1);
        const unsigned cellX = column & (cellsWide - 1);
        const unsigned base = plane == 0
                                  ? (unsigned(registers_[2] & 0x38) << 10)
                                  : (unsigned(registers_[4] & 7) << 13);
        // O endereço da tabela de cada plano volta ao início a cada 8 KiB.
        const unsigned rowOffset = (2 * cellY * cellsWide) & 0x1fff;
        return fetchTileRow(column, base + rowOffset + 2 * cellX, scrolledY, tileShift);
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

    VDP::PlanePixel VDP::windowPixel(unsigned x, unsigned y, unsigned tileShift)
    {
        const unsigned column = x >> 3;
        if (windowRow_.column != column)
        {
            const bool h40 = (registers_[12] & 1) != 0;
            const unsigned base = unsigned(registers_[3] & (h40 ? 0x3c : 0x3e)) << 10;
            const unsigned cellsWide = h40 ? 64 : 32;
            windowRow_ = fetchTileRow(column, base + 2 * ((y >> tileShift) * cellsWide + column), y, tileShift);
        }
        return {windowRow_.color(x), windowRow_.priority()};
    }

    std::uint16_t VDP::vramWord(unsigned address) const
    {
        return std::uint16_t((unsigned(vram_.read(std::uint16_t(address))) << 8) |
                             vram_.read(std::uint16_t(address + 1)));
    }

    unsigned VDP::patternColor(unsigned tile, unsigned x, unsigned y, unsigned tileShift) const
    {
        // A VRAM tem 2048 tiles de 8×8 ou 1024 de 8×16. O endereço de 16 bits faz a volta.
        const auto address = std::uint16_t((tile << (tileShift + 2)) + y * 4 + (x >> 1));
        const auto pattern = vram_.read(address);
        return (x & 1) ? pattern & 15 : pattern >> 4;
    }

    void VDP::prepareSpriteLine(unsigned y)
    {
        spriteLine_.fill({});
        if (!(registers_[1] & 0x40))
            return;

        const bool h40 = (registers_[12] & 1) != 0;
        const unsigned tileShift = 3 + interlaceMode2();
        const unsigned tileHeight = 1u << tileShift;
        const unsigned yMask = (64u << tileShift) - 1;
        const unsigned spriteY = rasterLine(y) + (16u << tileShift);
        const unsigned maxSprites = h40 ? 80 : 64;
        const unsigned maxLineSprites = h40 ? 20 : 16;
        const unsigned base = unsigned(registers_[5] & (h40 ? 0x7e : 0x7f)) << 9;
        unsigned link = 0;
        unsigned lineSprites = 0;
        unsigned remainingDots = visibleWidth();
        const bool drawUnlimited = spriteUnlimited_ && videoOutputEnabled_;
        // A ordem da lista define qual sprite conserva o pixel em uma sobreposição.
        for (unsigned visited = 0; visited < maxSprites; ++visited)
        {
            const unsigned entry = base + link * 8;
            const unsigned positionY = vramWord(entry) & yMask;
            const unsigned sizeAndLink = vramWord(entry + 2);
            const unsigned attribute = vramWord(entry + 4);
            const unsigned positionX = vramWord(entry + 6) & 0x1ff;
            const unsigned tilesWide = ((sizeAndLink >> 10) & 3) + 1;
            const unsigned tilesHigh = ((sizeAndLink >> 8) & 3) + 1;
            const unsigned localY = (spriteY - positionY) & yMask;
            const unsigned next = sizeAndLink & 0x7f;

            if (localY < tilesHigh * tileHeight)
            {
                const bool withinHardwareBudget = lineSprites < maxLineSprites && remainingDots != 0;
                if (!withinHardwareBudget)
                {
                    spriteOverflow_ = true;
                    if (!drawUnlimited)
                        break;
                }
                ++lineSprites;
                const unsigned spriteWidth = tilesWide * 8;
                // Só os pixels que cabem no hardware podem sinalizar colisão à ROM.
                const unsigned hardwareDots = withinHardwareBudget ? std::min(spriteWidth, remainingDots) : 0;
                remainingDots -= hardwareDots;
                const unsigned drawnDots = drawUnlimited ? spriteWidth : hardwareDots;

                // X igual a zero oculta os sprites seguintes desta linha.
                if (positionX == 0)
                    break;

                const unsigned sourceY = (attribute & 0x1000) ? tilesHigh * tileHeight - 1 - localY : localY;
                for (unsigned localX = 0; localX < drawnDots; ++localX)
                {
                    const int x = int(positionX) - 128 + int(localX);
                    if (x < 0 || x >= int(visibleWidth()))
                        continue;
                    const unsigned sourceX = (attribute & 0x0800) ? spriteWidth - 1 - localX : localX;
                    // Os tiles de um sprite avançam primeiro na vertical.
                    const unsigned tile = attribute + (sourceX >> 3) * tilesHigh + (sourceY >> tileShift);
                    const unsigned color = patternColor(tile, sourceX & 7, sourceY & (tileHeight - 1), tileShift);
                    if (color == 0)
                        continue;
                    auto &pixel = spriteLine_[unsigned(x)];
                    if (pixel.color)
                    {
                        if (localX < hardwareDots)
                            spriteCollision_ = true;
                        continue;
                    }
                    pixel = {std::uint8_t(((attribute >> 9) & 0x30) | color), (attribute & 0x8000) != 0};
                }
            }
            if (next == 0 || next >= maxSprites)
                break;
            link = next;
        }
    }

    VDP::RasterSample VDP::renderSample(unsigned x, unsigned y, bool showDisplay,
                                        TransparencySample *transparency)
    {
        if (!showDisplay)
            return {{backdropColor()}};
        const bool shadowHighlight = (registers_[12] & 8) != 0;
        const auto sprite = renderLayers_.sprites ? spriteLine_[x] : PlanePixel{};
        const auto spriteColor = sprite.color ? paletteColor(sprite.color) : 0;
        // A janela substitui o plano A inclusive nos pixels transparentes.
        // A subtração sem sinal também exclui os pixels à esquerda da faixa.
        const bool window = x - windowStart_ < windowWidth_;
        const unsigned tileShift = 3 + interlaceMode2();
        const unsigned rasterY = rasterLine(y);
        PlanePixel a;
        if (window && renderLayers_.window)
            a = windowPixel(x, rasterY, tileShift);
        else if (!window && renderLayers_.planeA)
            a = planePixel(0, x, rasterY, tileShift);
        PlanePixel b;
        if (renderLayers_.planeB && (transparency || !(a.color && a.priority)))
            b = planePixel(1, x, rasterY, tileShift);

        if (transparency)
        {
            transparency->planes[0] = {a.color ? paletteColor(a.color) : 0, a, !window && renderLayers_.planeA};
            transparency->planes[1] = {b.color ? paletteColor(b.color) : 0, b, renderLayers_.planeB};
            transparency->sprite = spriteColor;
            transparency->spriteIndex = sprite.color;
            transparency->spritePriority = sprite.priority;
            transparency->backdrop = backdropColor();
            transparency->shadowHighlight = shadowHighlight;
        }

        const bool useA = a.color && (a.priority || !b.color || !b.priority);
        const auto plane = useA ? a : b;
        BackgroundSample background{backdropColor()};
        if (plane.color)
            background = useA && window ? BackgroundSample{paletteColor(plane.color)}
                                        : backgroundSample(plane, useA ? 0 : 1);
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
                                     bool shadowHighlight, PlanePixel sprite, std::uint32_t spriteColor)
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

    VDP::BackgroundSample VDP::backgroundSample(PlanePixel pixel, unsigned plane) const
    {
        // Usa o byte alto para guardar plano e prioridade. Janela e backdrop ficam com $FF.
        const auto source = 1u + plane + 2u * pixel.priority;
        return {rgbPalette_[pixel.color] | (source << 24), pixel.sourceX};
    }

    void VDP::DitheringColumns::index(const BackgroundRow &row, unsigned visible)
    {
        for (auto &plane : columns)
            plane.fill(width);
        for (unsigned x = 0; x < visible; ++x)
            if (row[x].fromPlane())
                columns[row[x].plane()][row[x].sourceX] = static_cast<std::uint16_t>(x);
    }

    void VDP::beginTransparencyCapture()
    {
        transparency_ = std::make_unique<TransparencyFrame>();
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

    const VDP::Pixels &VDP::transparencyPixels(bool smoothDithering) const
    {
        if (!transparency_ || interlaceMode2())
            return smoothDithering ? filteredPixels() : pixels_;

        auto &frame = *transparency_;
        const auto visible = visibleWidth();
        const std::array<std::uint64_t, 5> position{frame_, line_, cycleInLine_, visible, smoothDithering};
        if (frame.outputPosition == position)
            return frame.output;
        if (frame_ < frame.firstCompleteFrame)
            return smoothDithering ? filteredPixels() : pixels_;

        frame.detect(0, visible);
        frame.detect(1, visible);
        frame.output = smoothDithering ? filteredPixels() : pixels_;
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < visible; ++x)
            {
                const unsigned offset = y * width + x;
                if (!frame.blends[0][offset] && !frame.blends[1][offset])
                    continue;

                const auto &sample = frame.samples[y][x];
                const bool shadow = sample.shadowHighlight &&
                                    !sample.planes[0].pixel.priority && !sample.planes[1].pixel.priority;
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
                    if (sample.sprite && sample.spritePriority == priority)
                        color = composeSprite(color, shadow, sample.shadowHighlight,
                                              {sample.spriteIndex, priority}, sample.sprite);
                }
                frame.output[offset] = color;
            }
        frame.outputPosition = position;
        return frame.output;
    }

    const VDP::Pixels &VDP::filteredPixels() const
    {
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

    std::uint32_t VDP::backdropColor() const
    {
        return paletteColor(registers_[7] & 0x3f);
    }

    unsigned VDP::writeControl(std::uint16_t value)
    {
        if (!commandPending_)
        {
            address_ = (address_ & 0xc000) | (value & 0x3fff);
            code_ = (code_ & 0x3c) | std::uint8_t(value >> 14);
            if ((value & 0xc000) == 0x8000)
            {
                const auto index = std::size_t((value >> 8) & 0x1f);
                // Os registradores $0B a $17 só aceitam escritas no modo 5.
                const bool mode5 = (registers_[1] & 0x04) != 0;
                if (index < (mode5 ? registers_.size() : 0x0b))
                {
                    const auto oldValue = registers_[index];
                    const auto enabled = value & ~oldValue;
                    registers_[index] = std::uint8_t(value);
                    invalidateTileRows();
                    if (index == 17 || index == 18)
                        updateWindowRange();
                    if (index == 12 && ((value ^ oldValue) & 1))
                        seedDisplayHistory();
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
        address_ = (address_ & 0x3fff) | std::uint16_t((value & 3) << 14);
        code_ = (code_ & 3) | std::uint8_t((value >> 2) & 0x3c);
        commandPending_ = false;
        if ((code_ & 0x20) && (registers_[1] & 0x10))
        {
            const auto mode = registers_[23] >> 6;
            if (mode == 2)
                dmaFillPending_ = true;
            else
                startDma(mode == 3 ? DmaMode::Copy : DmaMode::Bus);
        }
        return 0;
    }

    void VDP::writeData(std::uint16_t value)
    {
        commandPending_ = false;
        const bool startFill = dmaFillPending_;
        writeDataAt(address_, code_, value);
        address_ = std::uint16_t(address_ + registers_[15]);
        if (startFill)
        {
            dmaFillPending_ = false;
            dmaFillValue_ = value;
            startDma(DmaMode::Fill);
        }
    }

    bool VDP::tryWriteData(std::uint16_t value)
    {
        if (dmaFillPending_)
        {
            writeData(value);
            return true;
        }
        if (fifoCount_ == fifo_.size())
            return false;
        queueDataWrite(value, false);
        commandPending_ = false;
        return true;
    }

    void VDP::queueDataWrite(std::uint16_t value, bool fromDma)
    {
        // CRAM e VSRAM usam um slot. A VRAM e os códigos sem destino usam dois.
        const auto target = code_ & 0x0f;
        const auto slots = std::uint8_t(target == 3 || target == 5 ? 1 : 2);
        fifo_[(fifoHead_ + fifoCount_) % fifo_.size()] = {address_, value, code_, slots, fromDma};
        ++fifoCount_;
        address_ = std::uint16_t(address_ + registers_[15]);
    }

    void VDP::writeDataAt(std::uint16_t address, std::uint8_t code, std::uint16_t value)
    {
        switch (code & 0x0f)
        {
        case 1:
        {
            const auto aligned = address & 0xfffe;
            if (address & 1)
                value = std::uint16_t((value << 8) | (value >> 8));
            vram_.write(aligned, std::uint8_t(value >> 8));
            vram_.write(aligned + 1, std::uint8_t(value));
            invalidateTileRows();
            break;
        }
        case 3:
        {
            const auto index = (address >> 1) & 0x3f;
            cram_.write(index, value & 0x0eee);
            const auto red = ((value >> 1) & 7) * 36u;
            const auto green = ((value >> 5) & 7) * 36u;
            const auto blue = ((value >> 9) & 7) * 36u;
            rgbPalette_[index] = (red << 16) | (green << 8) | blue;
            break;
        }
        case 5:
        {
            const unsigned index = (address & 0x7e) >> 1;
            // A escrita usa um slot, mesmo quando o endereço não seleciona uma célula física.
            if (index < VSRAM::size())
            {
                vsram_.write(index, value & 0x07ff);
                invalidateTileRows();
            }
            break;
        }
        default:
            // Códigos sem destino de escrita, incluindo $02 após escrever em um registrador.
            break;
        }
    }

    bool VDP::externalAccessSlot()
    {
        const bool h40 = (registers_[12] & 1) != 0;
        if (line_ < visibleLines && displayEnabled())
        {
            // Posições em clocks mestres medidas para os slots externos do modo 5.
            // Fonte: Genesis Plus GX, core/vdp_ctrl.c, fifo_timing_h32/h40.
            constexpr std::uint8_t h32Mask = 1, h40Mask = 2;
            static constexpr auto slots = []
            {
                constexpr unsigned h32Slots[]{
                    230, 510, 810, 970, 1130, 1450, 1610, 1770,
                    2090, 2250, 2410, 2730, 2890, 3050, 3350, 3370};
                constexpr unsigned h40Slots[]{
                    352, 820, 948, 1076, 1332, 1460, 1588, 1844, 1972,
                    2100, 2356, 2484, 2612, 2868, 2996, 3124, 3364, 3380};
                std::array<std::uint8_t, masterCyclesPerLine> result{};
                for (const auto cycle : h32Slots)
                    result[cycle] |= h32Mask;
                for (const auto cycle : h40Slots)
                    result[cycle] |= h40Mask;
                return result;
            }();
            return (slots[cycleInLine_] & (h40 ? h40Mask : h32Mask)) != 0;
        }

        if (!h40)
        {
            // Em H32, quatro clocks seriais formam um acesso de 20 clocks mestres.
            // A fase dos quatro refreshes em branco ainda é uma estimativa.
            if (cycleInLine_ % 20 != 10)
                return false;
            const unsigned slot = cycleInLine_ / 20;
            return slot != 31 && slot != 63 && slot != 95 && slot != 127;
        }

        // H40 alterna os divisores do clock na região de sincronismo. A fase
        // dos slots e refreshes em branco ainda precisa de medição; preservamos
        // 210 slots por linha e os cinco ciclos reservados ao refresh da VRAM.
        const unsigned next = (cycleInLine_ + 1) * 210 / masterCyclesPerLine;
        if (next == cycleInLine_ * 210 / masterCyclesPerLine)
            return false;
        const unsigned slot = next - 1;
        return slot != 41 && slot != 83 && slot != 125 && slot != 167 && slot != 209;
    }

    void VDP::clockAccessSlot()
    {
        // A FIFO drena antes de um novo pedido de DMA. Um slot nunca atende
        // duas operações de VRAM/CRAM/VSRAM.
        const bool fifoOccupied = fifoCount_ != 0;
        if (fifoOccupied)
            clockFifo();
        else if (dmaActive_ && dmaMode_ != DmaMode::Bus)
            clockDma();

        // A DMA pelo barramento lê uma palavra e a coloca na mesma FIFO.
        // A leitura pode ocorrer enquanto o slot drena a entrada anterior.
        if (dmaActive_ && dmaMode_ == DmaMode::Bus && dmaRemaining_ && fifoCount_ < fifo_.size())
            queueDmaWord();
    }

    void VDP::clockFifo()
    {
        auto &entry = fifo_[fifoHead_];
        if (--entry.slots)
            return;
        writeDataAt(entry.address, entry.code, entry.value);
        const bool fromDma = entry.dma;
        fifoHead_ = (fifoHead_ + 1) % fifo_.size();
        --fifoCount_;
        if (fromDma && --dmaQueued_ == 0 && dmaRemaining_ == 0)
            finishDma();
    }

    bool VDP::tryReadData(std::uint16_t &value)
    {
        // A leitura da porta de dados espera as escritas pendentes da FIFO.
        if (fifoCount_ != 0)
            return false;
        value = readData();
        return true;
    }

    std::uint16_t VDP::readData()
    {
        commandPending_ = false;
        std::uint16_t value = 0;
        switch (code_ & 0x1f)
        {
        case 0:
        {
            const auto aligned = address_ & 0xfffe;
            value = (std::uint16_t(vram_.read(aligned)) << 8) | vram_.read(aligned + 1);
            break;
        }
        case 4:
            if (((address_ & 0x7e) >> 1) >= VSRAM::size())
                throw std::logic_error("Endereço de VSRAM fora da área física");
            value = vsram_.read((address_ & 0x7e) >> 1);
            break;
        case 8:
            value = cram_.read((address_ >> 1) & 0x3f);
            break;
        default:
            throw std::logic_error("Modo de leitura de dados do VDP ainda não implementado");
        }
        address_ = std::uint16_t(address_ + registers_[15]);
        return value;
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
        dmaQueued_ = 0;
        dmaCopyByte_ = 0;
        dmaActive_ = true;
    }

    void VDP::queueDmaWord()
    {
        const auto value = dmaReader_(dmaSource_);
        queueDataWrite(value, true);
        ++dmaQueued_;
        dmaSource_ = (dmaSource_ & 0xfe0000u) | ((dmaSource_ + 2) & 0x1ffffu);
        --dmaRemaining_;
        registers_[19] = std::uint8_t(dmaRemaining_);
        registers_[20] = std::uint8_t(dmaRemaining_ >> 8);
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
                dmaCopyByte_ = vram_.read(dmaSource_ & 0xffff);
                dmaSlots_ = 1;
                return;
            }
            dmaSlots_ = 0;
            vram_.write(address_, dmaCopyByte_);
            invalidateTileRows();
            dmaSource_ = (dmaSource_ + 1) & 0xffff;
            address_ = std::uint16_t(address_ + registers_[15]);
        }
        else
        {
            if ((code_ & 0x0f) == 1)
            {
                // O byte alto do Fill vai para a via oposta do par na VRAM.
                vram_.write(address_ ^ 1, std::uint8_t(dmaFillValue_ >> 8));
                invalidateTileRows();
                address_ = std::uint16_t(address_ + registers_[15]);
            }
            else
                writeData(dmaFillValue_);
        }
        --dmaRemaining_;
        registers_[19] = std::uint8_t(dmaRemaining_);
        registers_[20] = std::uint8_t(dmaRemaining_ >> 8);
        if (dmaRemaining_ == 0)
            finishDma();
    }

    void VDP::finishDma()
    {
        dmaActive_ = false;
        if (dmaMode_ != DmaMode::Fill)
        {
            const auto source = dmaMode_ == DmaMode::Bus ? dmaSource_ >> 1 : dmaSource_;
            registers_[21] = std::uint8_t(source);
            registers_[22] = std::uint8_t(source >> 8);
        }
    }
}
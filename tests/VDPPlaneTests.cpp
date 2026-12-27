#include "Core/VDP/VDP.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>

#include "VDPFilterScenes.h"

static void requireAt(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Falha no teste dos planos da VDP na linha %d\n", line);
        throw std::runtime_error("Falha no teste dos planos da VDP");
    }
}
#define require(condition) requireAt((condition), __LINE__)

static void writeVsram(VDP &vdp, unsigned index, std::uint16_t value)
{
    vdp.writeControl(std::uint16_t(0x4000 | (index << 1)));
    vdp.writeControl(0x0010);
    vdp.writeData(value);
}

static void testDeferredComposition()
{
    auto cpu = std::make_unique<VDP>();
    // A captura de transparência na CPU mantém a composição dot a dot.
    // Compare os pixels brutos antes de aplicar qualquer filtro.
    auto reference = std::make_unique<VDP>();
    auto direct = std::make_unique<VDP>();
    for (auto *vdp : {cpu.get(), direct.get(), reference.get()})
    {
        vdp->reset();
        setRegister(*vdp, 1, 0x44);
        setRegister(*vdp, 2, 0x30);
        setRegister(*vdp, 4, 7);
        writeCram(*vdp, 1, 0x00e0);
        for (unsigned address = 0; address < 32; address += 2)
            writeVram(*vdp, address, 0x1111);
    }
    reference->beginTransparencyCapture();
    for (unsigned mode : {1u, 0u, 9u, 8u})
    {
        require(direct->deferComposition(true));
        for (auto *vdp : {cpu.get(), direct.get(), reference.get()})
        {
            setRegister(*vdp, 12, mode);
            while (vdp->cycleInLine() < 1500)
                vdp->clock();
            writeCram(*vdp, 1, mode & 1 ? 0x000e : 0x0e00);
            // Each change must leave the captured prefix intact, even though
            // backdrop, intensity and layer enables are now shared by the row.
            const auto until = [&](unsigned y)
            {
                while (vdp->line() < y || vdp->cycleInLine() < 1561)
                    vdp->clock();
            };
            until(1);
            setRegister(*vdp, 12, mode ^ 8);
            until(2);
            vdp->setRenderLayers({false, false, false, false});
            until(3);
            setRegister(*vdp, 12, mode ^ 1);
            setRegister(*vdp, 7, 1);
            while (vdp->line() < 4 || vdp->cycleInLine() < 1800)
                vdp->clock();
        }
        require(cpu->pixels() == reference->pixels());
        require(cpu->pixels() == direct->pixels());
        for (auto *vdp : {cpu.get(), direct.get(), reference.get()})
            clockFrame(*vdp);
        direct->deferComposition(false);
        require(cpu->pixels() == reference->pixels());
        require(cpu->pixels() == direct->pixels());
        require(cpu->filteredPixels() == reference->filteredPixels());
        require(cpu->filteredPixels() == direct->filteredPixels());
        for (auto *vdp : {cpu.get(), direct.get(), reference.get()})
        {
            setRegister(*vdp, 7, 0);
            vdp->setRenderLayers({});
        }
    }
}

static void testPlaneRowComposition(bool h40)
{
    auto cpu = std::make_unique<VDP>();
    auto reference = std::make_unique<VDP>();
    for (auto *vdp : {cpu.get(), reference.get()})
    {
        vdp->reset();
        setRegister(*vdp, 12, h40);
        setupBackgroundDithering(*vdp); // Inclui sprites de ambas as prioridades.
        setRegister(*vdp, 17, 0);       // Sem Window.
        setRegister(*vdp, 11, 3);       // Rolagem independente por linha.
        for (unsigned palette = 0; palette < 4; ++palette)
        {
            writeCram(*vdp, palette * 16 + 1, 0x000e | (palette << 5));
            writeCram(*vdp, palette * 16 + 2, 0x0e00 | (palette << 5));
        }
        // Mistura tiles opacos e vazados, incluindo empates e inversões.
        for (unsigned i = 0; i < 32 * 3; ++i)
        {
            writeVram(*vdp, 0xc000 + i * 2, ((i & 7) << 13) | (i & 8 ? 0x0800 : 0) | 2);
            writeVram(*vdp, 0xe000 + i * 2, ((i & 1 ? 5 : 2) << 13) | (i & 2 ? 1 : 2));
        }
        for (unsigned y = 0; y < 24; ++y)
        {
            writeVram(*vdp, 0xf000 + y * 4, 0x3f0 | (y & 15));
            writeVram(*vdp, 0xf002 + y * 4, 15 - (y & 15));
        }
        clockFrame(*vdp);
    }

    // A captura força a implementação de referência a compor ponto a ponto.
    reference->beginTransparencyCapture();
    const unsigned period = h40 ? VDP::h40MasterCyclesPerDot : VDP::masterCyclesPerDot;
    const unsigned start = VDP::masterCyclesPerLine - cpu->visibleWidth() * period;
    unsigned y = 16;
    for (unsigned count : {1u, 7u, 8u, 9u, 15u, 16u, 17u, cpu->visibleWidth() - 1})
    {
        for (auto *vdp : {cpu.get(), reference.get()})
            while (vdp->line() < y || vdp->cycleInLine() < start + count * period)
                vdp->clock();
        require(cpu->pixels() == reference->pixels());
        ++y;
    }
    clockFrame(*cpu);
    clockFrame(*reference);
    require(cpu->pixels() == reference->pixels());
    require(cpu->filteredPixels() == reference->filteredPixels());
}

static void testH32DisplayBlanking(bool deferred)
{
    VDP vdp;
    vdp.reset();
    vdp.deferComposition(deferred);
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x30);
    setRegister(vdp, 4, 7);
    writeCram(vdp, 1, 0x00e0);
    for (unsigned address = 0; address < 32; address += 2)
        writeVram(vdp, address, 0x1111);

    constexpr unsigned activeStart = VDP::masterCyclesPerLine - VDP::h32Width * VDP::masterCyclesPerDot;
    const auto clockToPixel = [&](unsigned y, unsigned x)
    {
        while (vdp.line() != y || vdp.cycleInLine() < activeStart + x * VDP::masterCyclesPerDot)
            vdp.clock();
    };

    clockToPixel(0, 40);
    setRegister(vdp, 1, 0x04);
    require(vdp.registerValue(1) == 0x04);
    clockToPixel(0, 44);
    setRegister(vdp, 1, 0x44);
    clockToPixel(0, 244);
    setRegister(vdp, 1, 0x04);
    clockToPixel(1, 1);

    const auto &pixels = vdp.pixels();
    require(pixels[55] == 0xff00fc00 && pixels[56] == 0xff000000);
    require(pixels[59] == 0xff000000 && pixels[60] == 0xff00fc00);
    require(pixels[255] == 0xff00fc00 && pixels[VDP::width] == 0xff000000);
}

static void testPlaneFetches(bool h40)
{
    auto storage = std::make_unique<VDP>();
    auto &vdp = *storage;
    const auto until = [&](unsigned target)
    {
        require(target < VDP::masterCyclesPerLine && target >= vdp.cycleInLine());
        while (vdp.cycleInLine() < target)
            vdp.clock();
    };
    const auto setup = [&]
    {
        vdp.reset();
        setRegister(vdp, 1, 0x44);
        setRegister(vdp, 12, h40);
        setRegister(vdp, 2, 0x30);
        setRegister(vdp, 3, 0x28);
        setRegister(vdp, 4, 7);
        setRegister(vdp, 13, 0x3c);
        writeCram(vdp, 1, 0x000e);
        writeCram(vdp, 2, 0x00e0);
        writeCram(vdp, 3, 0x0e00);
        for (unsigned i = 0; i < 4; i += 2)
        {
            writeVram(vdp, 32 + i, 0x1111);
            writeVram(vdp, 36 + i, 0x2222);
            writeVram(vdp, 64 + i, 0x3333);
        }
    };
    constexpr auto red = 0xfffc0000u, green = 0xff00fc00u, blue = 0xff0000fcu, black = 0xff000000u;
    const unsigned slot = h40 ? 16 : 20;
    const unsigned firstA = h40 ? 668 : 640;
    // Os dois nomes chegam juntos. Os dois padrões têm slots independentes.
    for (unsigned base : {0xc000u, 0xe000u, 0xa000u})
    {
        setup();
        if (base == 0xa000)
            setRegister(vdp, 17, 0x80);
        const unsigned names = firstA + (base == 0xe000 ? 4 * slot : 0);
        until(names);
        writeVram(vdp, base, 1);
        writeVram(vdp, base + 2, 1);
        until(names + 1);
        writeVram(vdp, base, 2);
        writeVram(vdp, base + 2, 2);
        until(names + 2 * slot + 1);
        writeVram(vdp, 32, 0x2222);
        until(names + 3 * slot + 1);
        writeVram(vdp, 32, 0x3333);
        until(861);
        require(vdp.pixels()[0] == red);
        writeCram(vdp, 1, 0x0e00);
        until(1020);
        require(vdp.pixels()[1] == blue && vdp.pixels()[8] == green);
    }

    setup();
    writeVram(vdp, 0xc000, 1);
    until(h40 ? 449 : 380);
    writeVram(vdp, 0xf000, 8);
    vdp.clock();
    writeVram(vdp, 0xf000, 0);
    until(1020);
    require(vdp.pixels()[0] == black && vdp.pixels()[8] == red);

    setup();
    setRegister(vdp, 11, 4);
    writeVram(vdp, 0xc000, 1);
    writeVram(vdp, 0xc004, 1);
    writeVram(vdp, 0xa008, 2);
    until(firstA);
    writeVsram(vdp, 0, 1);
    vdp.clock();
    writeVsram(vdp, 0, 0);
    until(firstA + 8 * slot + 1);
    setRegister(vdp, 17, 0x80);
    until(1200);
    require(vdp.pixels()[0] == green && vdp.pixels()[16] == red && vdp.pixels()[32] == blue);

    // Ao sair da Window, a borda parcial repete a segunda célula do primeiro par de A.
    setup();
    setRegister(vdp, 17, 1);
    writeVram(vdp, 0xf000, 3);
    writeVram(vdp, 0xa002, 2);
    writeVram(vdp, 0xc004, 2);
    writeVram(vdp, 0xc006, 1);
    until(1120);
    require(vdp.pixels()[15] == blue && vdp.pixels()[16] == red);
    require(vdp.pixels()[18] == red && vdp.pixels()[19] == blue);
}

static void testDeferredPlaneRows()
{
    auto cpu = std::make_unique<VDP>();
    auto gpu = std::make_unique<VDP>();
    for (unsigned mode : {0u, 1u})
        for (unsigned size : {0u, 1u, 2u, 3u})
        {
            for (auto *vdp : {cpu.get(), gpu.get()})
            {
                vdp->reset();
                setRegister(*vdp, 1, 0x44);
                setRegister(*vdp, 2, 0x30);
                setRegister(*vdp, 4, 7);
                setRegister(*vdp, 12, mode);
                setRegister(*vdp, 13, 0x3c);
                setRegister(*vdp, 16, size);
                writeVram(*vdp, 0xf000, 67); // Ambos os planos dão a volta em colunas distintas.
                writeVram(*vdp, 0xf002, 99);
                writeCram(*vdp, 1, 0x000e);
                writeCram(*vdp, 2, 0x00e0);
                for (unsigned i = 0; i < 128; ++i)
                {
                    writeVram(*vdp, 0xc000 + 2 * i, i % 3 ? 0x0801 : 0);
                    writeVram(*vdp, 0xe000 + 2 * i, i % 5 ? 2 : 1);
                }
                for (unsigned row = 0; row < 8; ++row)
                {
                    writeVram(*vdp, 32 + row * 4, 0x1001);
                    writeVram(*vdp, 64 + row * 4, 0x2222);
                }
                if (vdp == gpu.get())
                    vdp->deferComposition(true);
                // Interrompa a busca do par 12 após os nomes e após o primeiro padrão.
                const unsigned slot = mode ? 16 : 20;
                const unsigned names = (mode ? 540 : 480) + 12 * 4 * slot;
                for (unsigned y = 0; y < 3; ++y)
                {
                    while (vdp->cycleInLine() < names + y * slot + 1)
                        vdp->clock();
                    writeVram(*vdp, 32 + y * 4, 0x2222);
                    while (vdp->line() == y)
                        vdp->clock();
                }
                clockFrame(*vdp);
            }
            require(gpu->pixels() == cpu->pixels());
            require(gpu->filteredPixels() == cpu->filteredPixels());
        }
}

static void testTileWritesDuringLine()
{
    VDP vdp;
    vdp.setRenderLayers({false, false, true, true});
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 3, 0x28);
    setRegister(vdp, 4, 7);
    setRegister(vdp, 11, 4);
    writeCram(vdp, 1, 0x000e);
    writeCram(vdp, 2, 0x00e0);
    writeCram(vdp, 3, 0x0e00);
    writeVram(vdp, 0xc002, 1);
    writeVram(vdp, 0xa004, 1);
    writeVram(vdp, 0xe002, 0x0101);
    writeVram(vdp, 0x101 * 32, 0x3333);
    writeVram(vdp, 0x101 * 32 + 2, 0x3333);
    writeVram(vdp, 0x102 * 32, 0x1111);
    writeVram(vdp, 32, 0x1111);
    writeVram(vdp, 34, 0x1111);
    writeVram(vdp, 38, 0x3333);
    writeVram(vdp, 64, 0x2222);
    writeVram(vdp, 66, 0x2222);
    writeVram(vdp, 68, 0x3333);
    writeVram(vdp, 70, 0x3333);

    while (vdp.cycleInLine() < 800)
        vdp.clock();
    vdp.writeControl(0x6002);
    vdp.writeControl(0x0003);
    require(vdp.tryWriteData(2));
    // A via baixa troca $0101 por $0102 no slot 810. A via alta só
    // seleciona $0002 no slot 970, antes de desenhar o pixel 11.
    require(vdp.vramByte(0xe002) == 1 && vdp.vramByte(0xe003) == 1);
    while (vdp.cycleInLine() < 970)
        vdp.clock();
    require(vdp.vramByte(0xe002) == 1 && vdp.vramByte(0xe003) == 2);
    vdp.clock();
    require(vdp.vramByte(0xe002) == 0 && vdp.vramByte(0xe003) == 2);
    while (vdp.cycleInLine() < 990)
        vdp.clock();
    writeVsram(vdp, 1, 1);
    while (vdp.cycleInLine() < 1000)
        vdp.clock();
    writeVram(vdp, 70, 0x1111);
    while (vdp.cycleInLine() < 1010)
        vdp.clock();
    setRegister(vdp, 4, 6);
    while (vdp.cycleInLine() < 1020)
        vdp.clock();
    setRegister(vdp, 18, 1);
    while (vdp.cycleInLine() < 1030)
        vdp.clock();
    setRegister(vdp, 18, 0);
    while (vdp.cycleInLine() < 1040)
        vdp.clock();

    const auto &pixels = vdp.pixels();
    // B já buscou $0101 e o padrão azul antes do primeiro byte da FIFO.
    for (unsigned x = 8; x < 16; ++x)
        require(pixels[x] == 0xff0000fc);
    // A mudança de Window após a busca do grupo seguinte também é tardia.
    require(pixels[16] == 0xff000000 && pixels[17] == 0xff000000);
}

static void testColumnScrollWithHorizontalOffset()
{
    VDP vdp;
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x30);
    setRegister(vdp, 4, 7);
    setRegister(vdp, 11, 4);
    setRegister(vdp, 13, 0x3c);
    writeVram(vdp, 0xf000, 0xfff8); // Plano A se desloca 8 pixels à esquerda.
    writeVram(vdp, 0xf002, 3);      // Plano B se desloca 3 pixels à direita.
    writeVsram(vdp, 0, 1);
    writeVsram(vdp, 1, 2);
    writeVsram(vdp, 2, 3);
    writeVsram(vdp, 3, 4);
    writeVsram(vdp, 38, 7);
    writeVsram(vdp, 39, 5);
    for (unsigned row = 0; row < 6; ++row)
    {
        const unsigned color = row + 1;
        writeCram(vdp, color, std::uint16_t(2 * color));
        writeVram(vdp, row * 4, std::uint16_t(0x1111 * color));
        writeVram(vdp, row * 4 + 2, std::uint16_t(0x1111 * color));
    }

    vdp.setRenderLayers({false, true, false, false});
    clockFrame(vdp);
    const auto &pixels = vdp.pixels();
    require(pixels[7] == 0xff240000 && pixels[8] == 0xff480000);
    require(pixels[23] == 0xff480000 && pixels[24] == 0xff900000);

    vdp.setRenderLayers({false, false, true, false});
    clockFrame(vdp);
    require(pixels[2] == 0xff240000 && pixels[3] == 0xff6c0000);
    require(pixels[18] == 0xff6c0000 && pixels[19] == 0xffb40000);

    setRegister(vdp, 12, 0x81);
    clockFrame(vdp);
    require(pixels[2] == 0xffd80000 && pixels[3] == 0xff6c0000);
    vdp.setRenderLayers({false, true, false, false});
    clockFrame(vdp);
    require(pixels[7] == 0xffd80000 && pixels[8] == 0xff480000);
}

static void testInterlaceMode2()
{
    VDP vdp;
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x30);  // Plano A em $C000.
    setRegister(vdp, 3, 0x2c);  // Janela em $B000.
    setRegister(vdp, 5, 0x5c);  // Sprites em $B800.
    setRegister(vdp, 12, 0x87); // H40 entrelaçado, tiles de 8×16.
    setRegister(vdp, 16, 0x30); // 32×128 células.
    setRegister(vdp, 17, 0x82); // Janela a partir de x=32.
    writeCram(vdp, 1, 0x000e);
    writeCram(vdp, 2, 0x00e0);
    writeCram(vdp, 3, 0x0e00);

    writeVsram(vdp, 0, 0x0401);
    writeVram(vdp, 0xd000, 0x0401); // Linha 64 do plano A, tile 1 (bit 10 ignorado).
    writeVram(vdp, 64 + 4, 0x1000);
    writeVram(vdp, 64 + 8, 0x2000);
    writeVram(vdp, 0xb008, 0x1002); // Tile 2 da janela, com inversão vertical.
    writeVram(vdp, 128 + 15 * 4, 0x2000);
    writeVram(vdp, 128 + 14 * 4, 0x1000);
    writeVram(vdp, 0xb800, 257); // Primeiro pixel na linha ímpar 1, após o viés de 256.
    writeVram(vdp, 0xb804, 3);
    writeVram(vdp, 0xb806, 144);
    writeVram(vdp, 192, 0x3000);

    clockFrame(vdp); // O VBlank captura o modo entrelaçado e prepara o campo par.
    require((vdp.readStatus() & 0x0010) == 0);
    while (vdp.line() != 128)
        vdp.clock();
    require(vdp.readHvCounter() == 0x01ad); // Bit 8 do contador ocupa o bit 0.
    clockFrame(vdp);
    require((vdp.readStatus() & 0x0010) != 0);
    require(vdp.pixels()[0] == 0xfffc0000);
    require(vdp.pixels()[16] == 0xff000000);
    require(vdp.pixels()[32] == 0xff00fc00);

    clockFrame(vdp);
    require((vdp.readStatus() & 0x0010) == 0);
    require(vdp.pixels()[0] == 0xff00fc00);
    require(vdp.pixels()[16] == 0xff0000fc);
    require(vdp.pixels()[32] == 0xfffc0000);
}

static void testPlaneNameTableWrap()
{
    VDP vdp;
    vdp.reset();
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x28);  // Plano A em $A000.
    setRegister(vdp, 16, 0x13); // 128 por 64 células nos registradores.
    writeCram(vdp, 1, 0x000e);
    writeCram(vdp, 2, 0x00e0);
    writeVsram(vdp, 0, 0x07fa); // -6 pixels no topo da tela.

    writeVram(vdp, 32 + 2 * 4, 0x1000);
    writeVram(vdp, 64 + 2 * 4, 0x2000);
    writeVram(vdp, 0xbf02, 1); // Linha 31, coluna 1.
    writeVram(vdp, 0xdf02, 2); // Linha 63 sem o limite de endereçamento.
    writeVram(vdp, 0xa002, 2); // Linha 0, coluna 1.
    writeVram(vdp, 64, 0x2000);

    clockFrame(vdp);
    require(vdp.pixels()[8] == 0xfffc0000);
    require(vdp.pixels()[6 * VDP::width + 8] == 0xff00fc00);
}

static void testBackgroundDithering()
{
    VDP vdp;
    vdp.reset();
    setupBackgroundDithering(vdp);
    clockFrame(vdp); // A primeira avaliação da linha zero ocorre no fim do VBlank.
    clockFrame(vdp);
    constexpr auto first = 0xff240000u, second = 0xff6c00fcu;
    require(vdp.pixels()[1] == first && vdp.pixels()[2] == second);
    const auto &filtered = vdp.filteredPixels();
    const auto pixel = [&filtered](unsigned x, unsigned y)
    { return filtered[y * VDP::width + x]; };
    require(pixel(0, 0) == 0xff000000);
    for (unsigned y = 0; y < 8; ++y)
        for (unsigned x = 1; x <= 16; ++x)
            require(pixel(x, y) == 0xff48007e);
    require(pixel(21, 0) == first && pixel(22, 0) == second);
    require(pixel(26, 0) == first && pixel(27, 0) == 0xff00fc00);
    require(pixel(26, 1) == 0xff00fc00 && pixel(27, 1) == first);
    require(pixel(40, 0) == first && pixel(41, 0) == second);
    require(pixel(48, 0) == first && pixel(49, 0) == second);
    for (unsigned y = 0; y < 3; ++y)
        for (unsigned x = 57; x <= 64; ++x)
            require(pixel(x, y) == 0xff48007e);
    require(pixel(57, 3) == 0xff000000);
    for (unsigned y = 0; y < 2; ++y)
    {
        for (unsigned x = 73; x <= 77; ++x)
            require(pixel(x, y) == 0xff48007e);
        for (unsigned x = VDP::h32Width - 3; x < VDP::h32Width; ++x)
            require(pixel(x, y) == 0xff48007e);
    }
    require(pixel(89, 0) == 0xff48007e && pixel(92, 3) == 0xff48007e);
    for (unsigned y = 0; y < 2; ++y)
        for (unsigned x = 105; x <= 108; ++x)
            require(pixel(x, y) == 0xff48007e);
    require(pixel(109, 0) == first && pixel(109, 1) == 0xff00fc00);
    require(pixel(110, 0) == 0xff48007e && pixel(110, 1) == 0xff48007e);
    require(pixel(111, 0) == 0xff00fc00 && pixel(105, 2) == 0xff000000);
    require(vdp.pixels()[1] == first && vdp.pixels()[2] == second); // Alternar na pausa recupera o quadro original.
    writeVram(vdp, 0xe01a, 0x8008);                                 // Plano B alto cobre o sprite baixo.
    writeVram(vdp, 0xd00c, 9);
    clockFrame(vdp);
    require(vdp.pixels()[VDP::width + 109] == second);
    require(vdp.filteredPixels()[VDP::width + 109] == 0xff48007e);
    writeCram(vdp, 1, 0x000e);
    clockFrame(vdp);
    require(vdp.filteredPixels()[1] == 0xffb4007e);

    // O deslocamento por linha alinha a fase na tela, mas o xadrez do plano continua alternado.
    setRegister(vdp, 11, 3);
    writeVram(vdp, 0xe008, 10);
    for (unsigned y = 0; y < 8; ++y)
    {
        writeVram(vdp, 0xf002 + 4 * y, std::uint16_t(y + 1));
        writeVram(vdp, 320 + 4 * y, 0x1212);
        writeVram(vdp, 322 + 4 * y, 0x1212);
    }
    clockFrame(vdp);
    const auto raw = [&vdp](unsigned x, unsigned y)
    { return vdp.pixels()[y * VDP::width + x]; };
    require(raw(4, 0) == second && raw(4, 1) == second);
    require(vdp.filteredPixels()[4] == 0xffb4007e && pixel(4, 1) == 0xffb4007e);
    require(raw(36, 0) == second && raw(36, 1) == 0xfffc0000);
    require(pixel(36, 0) == raw(36, 0) && pixel(36, 1) == raw(36, 1));
    for (unsigned y = 0; y < 4; ++y)
        for (unsigned x = 89 + y; x <= 92 + y; ++x)
            require(pixel(x, y) == 0xffb4007e);

    vdp.reset();
    require(vdp.filteredPixels()[1] == 0xff000000);
}

static void testSparseBackgroundDithering()
{
    VDP vdp;
    setupSparseBackgroundDithering(vdp);
    clockFrame(vdp);

    constexpr auto red = 0xfffc0000u, blue = 0xff0000fcu, green = 0xff00fc00u;
    constexpr auto sparse = 0xffbd003fu, dense = 0xff7e007eu;
    const auto &raw = vdp.pixels();
    const auto &filtered = vdp.filteredPixels();
    require(raw[1] == red && raw[2] == blue && raw[VDP::width + 3] == red);
    for (unsigned y = 0; y < 6; ++y)
        for (unsigned x = 2; x < 16; ++x)
            require(filtered[y * VDP::width + x] == sparse);
    require(filtered[6 * VDP::width + 2] == dense && filtered[7 * VDP::width + 2] == dense);
    require(filtered[VDP::width + 27] == red && filtered[26] == blue);
    require(filtered[VDP::width + 44] == green && filtered[44] == blue);
    require(raw[2] == blue);
}

static void testPairedBackgroundDithering()
{
    VDP vdp;
    setupPairedBackgroundDithering(vdp);
    clockFrame(vdp); // Prepara os sprites da linha zero.
    vdp.beginTransparencyCapture();
    clockFrame(vdp);

    constexpr auto red = 0xfffc0000u, blue = 0xff0000fcu, green = 0xff00fc00u, mixed = 0xff7e007eu;
    const auto &raw = vdp.pixels();
    const auto &filtered = vdp.filteredPixels();
    require(raw[0] == red && raw[1] == blue && raw[2] == blue && raw[3] == red);
    for (unsigned y = 0; y < 8; ++y)
        for (unsigned x = 2; x < 15; ++x)
            require(filtered[y * VDP::width + x] == ((x == 4 && y == 0) ? green : mixed));
    require(filtered[0] == mixed && filtered[1] == mixed);
    require(raw[23] == red && raw[24] == red && filtered[23] == red && filtered[24] == red);
    require(raw[41] == blue && filtered[41] == blue);
    require(raw[0] == red && raw[4] == green);
    require(vdp.transparencyPixels(true)[0] == mixed);
}

static void testSpriteTransparency()
{
    VDP vdp;
    vdp.beginTransparencyCapture(false, true);
    vdp.reset();
    setupCheckerboardTransparency(vdp);
    clockFrame(vdp);
    clockFrame(vdp);
    constexpr auto red = 0xfffc0000u, green = 0xff00fc00u, blue = 0xff0000fcu;
    constexpr auto redGreen = 0xff7e7e00u, redBlue = 0xff7e007eu;
    const auto &raw = vdp.pixels();
    const auto &filtered = vdp.transparencyPixels();
    require(raw[32] == red && raw[33] == green && raw[35] == blue);
    require(vdp.filteredPixels()[32] == red && vdp.filteredPixels()[33] == green);
    for (unsigned y = 0; y < 3; ++y)
    {
        const auto start = y * VDP::width + 32;
        for (unsigned x = 0; x < 7; ++x)
            require(filtered[start + x] == ((x == 2 || x == 3) ? redBlue : redGreen));
        require(filtered[start + 7] == 0xfffcfc00);
    }
    require(filtered[3 * VDP::width + 32] == redGreen);
    require(filtered[3 * VDP::width + 37] == 0xfffcfc00);
    require(filtered[1] == raw[1]); // Plano A sem filtro.
    require(filtered[48] == 0xff7e0000 && filtered[49] == 0xff7e0000);
    require(filtered[VDP::width + 48] == 0xff7e0000 && filtered[VDP::width + 49] == 0xff7e0000);
    require(filtered[50] == raw[50]);
    require(raw[64] == red && raw[65] == green);
    require(filtered[64] == redBlue && filtered[65] == redGreen);
    require(filtered[VDP::width + 64] == redGreen && filtered[VDP::width + 65] == redBlue);
    require(filtered[66] == green && filtered[VDP::width + 66] == blue);
    require(raw[87] == red && raw[VDP::width + 87] == green);
    require(filtered[87] == redBlue && filtered[VDP::width + 87] == redGreen);
    require(vdp.readStatus() & 0x20); // A sobreposição continua gerando colisão.
}

static void testCheckerboardTransparency()
{
    VDP vdp;
    vdp.reset();
    require(&vdp.transparencyPixels() == &vdp.pixels());
    vdp.beginTransparencyCapture();
    setupCheckerboardTransparency(vdp);
    clockFrame(vdp); // Prepara os sprites da linha zero.

    clockFrame(vdp);
    constexpr auto red = 0xfffc0000u, green = 0xff00fc00u, blue = 0xff0000fcu;
    constexpr auto redGreen = 0xff7e7e00u, redBlue = 0xff7e007eu, halfBlue = 0xff00007eu;
    constexpr auto edgeBlue = 0xff00b04cu, edgeYellow = 0xff4cfc00u;
    const auto &raw = vdp.pixels();
    const auto &filtered = vdp.transparencyPixels();
    require(raw[0] == red && raw[1] == blue && raw[VDP::width] == green);
    require(filtered[0] == redBlue && filtered[1] == blue);
    require(filtered[4] == edgeBlue && filtered[5] == edgeYellow && filtered[6] == edgeYellow);
    require(filtered[VDP::width + 4] == edgeBlue && filtered[VDP::width + 5] == edgeBlue);
    for (unsigned y = 0; y < 4; ++y)
    {
        const auto start = y * VDP::width;
        if (y != 0)
            require(filtered[start] == redGreen && filtered[start + 1] == redGreen);
        require(filtered[start + 2] == redBlue && filtered[start + 3] == redBlue);
        require(filtered[start + 7] == green); // O vão externo não recebe cor.
        if (y >= 2)
            require(filtered[start + 4] == green);                             // Sem xadrez na borda.
        require(filtered[start + 8] == green && filtered[start + 9] == green); // B alto.
        require(filtered[start + 16] == raw[start + 16] && filtered[start + 17] == raw[start + 17]);
        for (unsigned x = 24; x < 28; ++x)
            require(filtered[start + x] == halfBlue);
    }
    require(raw[0] == red && raw[VDP::width] == green);
    require(filtered[32] == red && filtered[33] == green); // Sprites sem filtro.

    setRegister(vdp, 11, 3); // Rolagem horizontal por linha.
    for (unsigned row = 0; row < 4; ++row)
        writeVram(vdp, 0xf000 + row * 4, std::uint16_t(row));
    clockFrame(vdp);
    const auto &scrolled = vdp.transparencyPixels();
    require(raw[VDP::width + 1] == green && scrolled[VDP::width + 1] == redGreen);
    require(scrolled[VDP::width + 5] == edgeBlue && scrolled[VDP::width + 6] == edgeBlue);
    require(raw[2 * VDP::width + 2] == red && scrolled[2 * VDP::width + 2] == redBlue);

    // A captura precisa do plano oculto, mas não pode alterar a saída normal.
    const auto captured = std::make_unique<VDP::Pixels>(raw);
    const auto filteredCapture = std::make_unique<VDP::Pixels>(vdp.filteredPixels());
    vdp.endTransparencyCapture();
    require(&vdp.transparencyPixels() == &raw);
    clockFrame(vdp);
    require(raw == *captured);
    require(vdp.filteredPixels() == *filteredCapture);
    for (unsigned cycle = 0; cycle < VDP::masterCyclesPerLine; ++cycle)
        vdp.clock();
    vdp.beginTransparencyCapture();
    clockFrame(vdp);
    require(&vdp.transparencyPixels() == &raw);
    clockFrame(vdp);
    require(vdp.transparencyPixels()[2 * VDP::width + 2] == redBlue);
}

static void testPairedTransparency()
{
    VDP vdp;
    vdp.beginTransparencyCapture();
    setupPairedTransparency(vdp);
    clockFrame(vdp);

    constexpr auto red = 0xfffc0000u, green = 0xff00fc00u, blue = 0xff0000fcu;
    constexpr auto redGreen = 0xff7e7e00u, redBlue = 0xff7e007eu;
    const auto &raw = vdp.pixels();
    require(raw[0] == red && raw[1] == green && raw[4] == red && raw[5] == blue);
    require(vdp.filteredPixels()[0] == red && vdp.filteredPixels()[1] == green);
    for (const bool smoothDithering : {false, true})
    {
        const auto &filtered = vdp.transparencyPixels(smoothDithering);
        for (unsigned y = 0; y < 8; ++y)
            for (unsigned x = 4; x < 13; ++x)
                require(filtered[y * VDP::width + x] == ((x & 4) ? redBlue : redGreen));
        require(filtered[0] == redGreen && filtered[1] == redGreen);
        require(filtered[14] == redBlue);
        for (unsigned x = 23; x < 38; ++x)
            require(filtered[x] == raw[x]); // O detalhe curto e as listras ficam intactos.
    }
}

static void testSparseTransparencyGradient()
{
    VDP vdp;
    vdp.reset();
    vdp.beginTransparencyCapture();
    setupSparseTransparencyGradient(vdp);
    clockFrame(vdp);
    const auto &raw = vdp.pixels();
    const auto &filtered = vdp.transparencyPixels();
    constexpr auto green = 0xff00fc00u;
    require(filtered[6] == green);
    require(filtered[VDP::width + 6] == 0xff19e300u); // 10% de cobertura no topo.
    require(raw[2 * VDP::width + 6] == green);
    require(filtered[2 * VDP::width + 6] == 0xff35c700u); // 21% na linha vazia entre duas pontilhadas.
    require(filtered[2 * VDP::width + 13] == green);
    require(filtered[VDP::width + 32] == raw[VDP::width + 32]);
    require(filtered[9 * VDP::width + 6] == 0xff7e7e00u); // 50% no miolo.

    setRegister(vdp, 11, 3);
    for (unsigned row = 0; row < 16; ++row)
        writeVram(vdp, 0xf000 + row * 4, std::uint16_t(row));
    clockFrame(vdp);
    require(vdp.transparencyPixels()[2 * VDP::width + 8] == 0xff35c700u);
}

int main(int argc, char **argv)
{
    testDeferredComposition();
    testPlaneRowComposition(false);
    testPlaneRowComposition(true);
    testH32DisplayBlanking(false);
    testH32DisplayBlanking(true);
    testPlaneFetches(false);
    testPlaneFetches(true);
    testDeferredPlaneRows();
    testTileWritesDuringLine();
    testColumnScrollWithHorizontalOffset();
    testInterlaceMode2();
    require(argc == 2);
    testPlaneNameTableWrap();
    testBackgroundDithering();
    testSparseBackgroundDithering();
    testPairedBackgroundDithering();
    testCheckerboardTransparency();
    testSpriteTransparency();
    testPairedTransparency();
    testSparseTransparencyGradient();
    VDP vdp;
    vdp.reset();
    setRegister(vdp, 1, 0x44); // Exibição ativa.
    setRegister(vdp, 2, 0x30); // Plano A em $C000.
    setRegister(vdp, 4, 0x07); // Plano B em $E000.
    setRegister(vdp, 15, 2);
    setRegister(vdp, 16, 0);    // Planos de 32 por 32 células.
    setRegister(vdp, 13, 0x3c); // Tabela de rolagem vazia em $F000.
    writeCram(vdp, 1, 0x000e);  // Vermelho.
    writeCram(vdp, 2, 0x00e0);  // Verde.
    writeCram(vdp, 3, 0x0e00);  // Azul.
    writeCram(vdp, 4, 0x00ee);  // Amarelo.
    writeCram(vdp, 18, 0x0e0e); // Paleta 1, cor 2: magenta.

    for (unsigned row = 0; row < 8; ++row)
        for (unsigned word = 0; word < 2; ++word)
        {
            writeVram(vdp, 32 + row * 4 + word * 2, 0x1111);
            writeVram(vdp, 64 + row * 4 + word * 2, 0x2222);
        }
    writeVram(vdp, 96 + 7 * 4 + 2, 0x0004); // Canto inferior direito do padrão 3.

    for (unsigned row = 0; row < 28; ++row)
        for (unsigned column = 0; column < 32; ++column)
            writeVram(vdp, 0xe000 + 2 * (row * 32 + column),
                      std::uint16_t((row + column) & 1 ? 1 : 2));
    for (unsigned column = 0; column < 6; ++column)
        writeVram(vdp, 0xe000 + 2 * column,
                  std::uint16_t(1 | ((column == 1 || column == 2) ? 0x8000 : 0)));
    writeVram(vdp, 0xc000, 2);      // A baixa cobre B baixa.
    writeVram(vdp, 0xc002, 2);      // B alta cobre A baixa.
    writeVram(vdp, 0xc004, 0x8002); // A alta cobre B alta.
    writeVram(vdp, 0xc008, 0x1803); // Espelhamento horizontal e vertical.
    writeVram(vdp, 0xc00a, 0x2002); // Seleção da segunda paleta.

    clockFrame(vdp);
    const auto &pixels = vdp.pixels();
    require(pixels[0] == 0xff00fc00);
    require(pixels[8] == 0xfffc0000);
    require(pixels[16] == 0xff00fc00);
    require(pixels[24] == 0xfffc0000); // Índice zero é transparente.
    require(pixels[32] == 0xfffcfc00);
    require(pixels[40] == 0xfffc00fc);
    require(pixels[8 * VDP::width] == 0xfffc0000);

    const auto directory = std::filesystem::path(argv[1]);
    std::filesystem::create_directories(directory);
    std::ofstream frame(directory / "planos-a-b.ppm", std::ios::binary);
    frame << "P6\n"
          << VDP::width << ' ' << VDP::height << "\n255\n";
    for (const auto pixel : pixels)
    {
        const char rgb[3]{char(pixel >> 16), char(pixel >> 8), char(pixel)};
        frame.write(rgb, 3);
    }
    require(bool(frame));

    vdp.reset();
    require(vdp.pixels()[0] == 0xff000000);
    setRegister(vdp, 1, 0x04);
    setRegister(vdp, 2, 0x30);
    setRegister(vdp, 4, 0x07);
    setRegister(vdp, 15, 2);
    writeCram(vdp, 1, 0x000e);
    writeVram(vdp, 32, 0x1000); // Apenas o primeiro pixel do padrão 1.
    writeVram(vdp, 0xe000, 1);
    clockFrame(vdp);
    require(vdp.pixels()[0] == 0xff000000); // Exibição desligada oculta os planos.
    setRegister(vdp, 1, 0x44);
    clockFrame(vdp);
    require(vdp.pixels()[0] == 0xfffc0000 && vdp.pixels()[1] == 0xff000000);

    VDP scroll;
    scroll.reset();
    setRegister(scroll, 1, 0x44);
    setRegister(scroll, 4, 7);
    setRegister(scroll, 13, 0x3c);
    setRegister(scroll, 15, 2);
    writeCram(scroll, 1, 0x000e);
    writeCram(scroll, 2, 0x00e0);
    writeCram(scroll, 3, 0x0e00);
    for (unsigned row = 0; row < 8; ++row)
        for (unsigned word = 0; word < 2; ++word)
        {
            writeVram(scroll, 32 + row * 4 + word * 2, 0x1111);
            writeVram(scroll, 64 + row * 4 + word * 2, 0x2222);
            writeVram(scroll, 96 + row * 4 + word * 2, 0x3333);
        }
    writeVram(scroll, 0xe000, 1);
    writeVram(scroll, 0xe002, 2);
    writeVram(scroll, 0xe004, 1);
    writeVram(scroll, 0xe040, 3); // Segunda linha de células do plano B.
    writeVram(scroll, 0xf002, 8); // Desloca B oito pixels para a direita.
    clockFrame(scroll);
    require(scroll.pixels()[0] == 0xff000000);
    require(scroll.pixels()[8] == 0xfffc0000);
    require(scroll.pixels()[16] == 0xff00fc00);

    while (scroll.cycleInLine() < 500)
        scroll.clock();
    writeVsram(scroll, 1, 8); // Após a captura da VSRAM, antes dos pixels visíveis.
    require(scroll.vsramWord(1) == 8);
    while (scroll.cycleInLine() < 1000)
        scroll.clock();
    writeVram(scroll, 0xf002, 0);
    clockFrame(scroll);
    require(scroll.pixels()[16] == 0xff00fc00);         // A linha em andamento usa a rolagem anterior.
    require(scroll.pixels()[VDP::width] == 0xff0000fc); // A próxima linha usa as duas novas rolagens.
    writeVram(scroll, 0xf002, 8);

    writeVsram(scroll, 1, 8); // Desce a leitura do plano B uma célula.
    clockFrame(scroll);
    require(scroll.pixels()[8] == 0xff0000fc);
    writeVsram(scroll, 1, 0);

    setRegister(scroll, 11, 3); // Deslocamento horizontal por linha.
    writeVram(scroll, 0xf002, 0);
    writeVram(scroll, 0xf006, 8);
    clockFrame(scroll);
    require(scroll.pixels()[0] == 0xfffc0000);
    require(scroll.pixels()[VDP::width] == 0xff000000);

    setRegister(scroll, 11, 4); // Deslocamento vertical por coluna de 16 pixels.
    writeVsram(scroll, 1, 8);
    clockFrame(scroll);
    require(scroll.pixels()[0] == 0xff0000fc);
    require(scroll.pixels()[16] == 0xfffc0000);

    setRegister(scroll, 11, 0);
    writeVsram(scroll, 1, 0);
    setRegister(scroll, 16, 1); // Plano com 64 células por linha.
    writeVram(scroll, 0xe080, 2);
    clockFrame(scroll);
    require(scroll.pixels()[8 * VDP::width] == 0xff00fc00);

    VDP window;
    window.reset();
    setRegister(window, 1, 0x44);
    setRegister(window, 2, 0x30); // Plano A em $C000.
    setRegister(window, 3, 0x2c); // Janela em $B000.
    setRegister(window, 4, 7);    // Plano B em $E000.
    setRegister(window, 13, 0x3c);
    setRegister(window, 15, 2);
    writeCram(window, 1, 0x000e);
    writeCram(window, 2, 0x00e0);
    writeCram(window, 3, 0x0e00);
    writeCram(window, 4, 0x00ee);
    for (unsigned row = 0; row < 8; ++row)
        for (unsigned word = 0; word < 2; ++word)
        {
            writeVram(window, 32 + row * 4 + word * 2, 0x1111);
            writeVram(window, 64 + row * 4 + word * 2, 0x2222);
            writeVram(window, 96 + row * 4 + word * 2, 0x3333);
            writeVram(window, 128 + row * 4 + word * 2, 0x4444);
        }
    writeVram(window, 0xc000, 1);
    writeVram(window, 0xc004, 1);
    writeVram(window, 0xc040, 1);
    writeVram(window, 0xc044, 1);
    writeVram(window, 0xe000, 2);
    writeVram(window, 0xe004, 2);
    writeVram(window, 0xe006, 2);
    writeVram(window, 0xe040, 2);
    writeVram(window, 0xe044, 2);
    writeVram(window, 0xb004, 3);
    writeVram(window, 0xb044, 4);  // Linha 1 da tabela H32.
    writeVram(window, 0xb084, 3);  // Linha 1 da tabela H40.
    setRegister(window, 17, 0x81); // Janela à direita de x=16.
    clockFrame(window);
    require(window.pixels()[0] == 0xfffc0000);
    require(window.pixels()[16] == 0xff0000fc);
    require(window.pixels()[24] == 0xff00fc00); // Janela transparente revela B, não A.

    writeVram(window, 0xe004, 0x8002); // B alto cobre janela baixa.
    clockFrame(window);
    require(window.pixels()[16] == 0xff00fc00);
    writeVram(window, 0xb004, 0x8003); // Janela alta cobre B alto.
    clockFrame(window);
    require(window.pixels()[16] == 0xff0000fc);
    writeVram(window, 0xe004, 2);
    writeVram(window, 0xb004, 3);

    setRegister(window, 17, 0);    // Nenhuma coluna da janela à esquerda.
    setRegister(window, 18, 0x81); // Janela abaixo da primeira linha de células.
    clockFrame(window);
    require(window.pixels()[16] == 0xfffc0000);
    require(window.pixels()[8 * VDP::width + 16] == 0xfffcfc00);
    setRegister(window, 12, 1); // H40 usa 64 entradas por linha na janela.
    clockFrame(window);
    require(window.pixels()[8 * VDP::width + 16] == 0xff0000fc);
    setRegister(window, 18, 0);
    setRegister(window, 17, 0x80); // Janela cobre a largura inteira em H40.
    writeVram(window, 0xb000 + 39 * 2, 3);
    clockFrame(window);
    require(window.pixels()[319] == 0xff0000fc);
}
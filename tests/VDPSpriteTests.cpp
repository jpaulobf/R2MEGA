#include "Core/VDP/VDP.h"
#include <cstdio>
#include <stdexcept>

using R2MEGA::Core::VDP;

static void requireAt(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Falha no teste dos sprites da VDP na linha %d\n", line);
        throw std::runtime_error("Falha no teste dos sprites da VDP");
    }
}
#define require(condition) requireAt((condition), __LINE__)

static void setRegister(VDP &vdp, unsigned index, unsigned value)
{
    vdp.writeControl(std::uint16_t(0x8000 | (index << 8) | value));
}

static void writeVram(VDP &vdp, unsigned address, std::uint16_t value)
{
    vdp.writeControl(std::uint16_t(0x4000 | (address & 0x3fff)));
    vdp.writeControl(std::uint16_t((address >> 14) & 3));
    vdp.writeData(value);
}

static void writeCram(VDP &vdp, unsigned index, std::uint16_t value)
{
    vdp.writeControl(std::uint16_t(0xc000 | (index << 1)));
    vdp.writeControl(0);
    vdp.writeData(value);
}

static void fillTile(VDP &vdp, unsigned tile, unsigned color)
{
    const auto pattern = std::uint16_t(color * 0x1111);
    for (unsigned row = 0; row < 8; ++row)
        for (unsigned half = 0; half < 2; ++half)
            writeVram(vdp, tile * 32 + row * 4 + half * 2, pattern);
}

static void setSprite(VDP &vdp, unsigned index, unsigned x, unsigned y,
                      unsigned size, unsigned attribute, unsigned next)
{
    const unsigned address = 0xd000 + index * 8;
    writeVram(vdp, address, std::uint16_t(y));
    writeVram(vdp, address + 2, std::uint16_t(size | next));
    writeVram(vdp, address + 4, std::uint16_t(attribute));
    writeVram(vdp, address + 6, std::uint16_t(x));
}

static void clockFrame(VDP &vdp)
{
    const auto next = vdp.frame() + 1;
    while (vdp.frame() != next || vdp.line() != VDP::visibleLines)
        vdp.clock();
}

static std::uint32_t pixel(const VDP &vdp, unsigned x, unsigned y)
{
    return vdp.pixels()[y * VDP::width + x];
}

static void setup(VDP &vdp)
{
    vdp.reset();
    // Monta a cena no VBlank, antes da avaliação dos sprites da linha zero.
    while (vdp.line() != VDP::visibleLines)
        vdp.clock();
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x30);
    setRegister(vdp, 4, 7);
    setRegister(vdp, 5, 0x68); // Tabela de sprites em $D000.
    setRegister(vdp, 13, 0x3c);
    setRegister(vdp, 15, 2);
    writeCram(vdp, 1, 0x000e);
    writeCram(vdp, 2, 0x00e0);
    writeCram(vdp, 3, 0x0e00);
    writeCram(vdp, 4, 0x00ee);
    fillTile(vdp, 1, 1);
    fillTile(vdp, 2, 2);
    fillTile(vdp, 3, 3);
    fillTile(vdp, 4, 4);
}

static void testShadowHighlight()
{
    VDP vdp;
    setup(vdp);
    setRegister(vdp, 3, 0x2c);
    setRegister(vdp, 7, 3);
    setRegister(vdp, 12, 0x89); // H40 com Shadow/Highlight.
    setRegister(vdp, 17, 0x8a); // Janela a partir de x=160.
    fillTile(vdp, 5, 14);
    fillTile(vdp, 6, 15);
    writeCram(vdp, 14, 0x0eee);
    writeCram(vdp, 62, 0x00ee);
    writeCram(vdp, 63, 0x00ee);

    for (unsigned x = 0; x < 104; x += 8)
        writeVram(vdp, 0xc000 + x / 4, 1);
    writeVram(vdp, 0xc000 + 8 / 4, 0x8001);
    writeVram(vdp, 0xc000 + 48 / 4, 0x8001);
    writeVram(vdp, 0xc000 + 64 / 4, 0x8001);
    writeVram(vdp, 0xe000 + 16 / 4, 0x8000); // B transparente clareia A.
    writeVram(vdp, 0xc000 + 96 / 4, 0x8001);
    writeVram(vdp, 0xb000 + 160 / 4, 0x8000); // Janela transparente clareia B.
    writeVram(vdp, 0xe000 + 160 / 4, 2);

    setSprite(vdp, 0, 128 + 32, 128, 0, 0x6005, 1);
    setSprite(vdp, 1, 128 + 48, 128, 0, 0xe005, 2);
    setSprite(vdp, 2, 128 + 64, 128, 0, 0xe006, 3);
    setSprite(vdp, 3, 128 + 72, 128, 0, 2, 4);
    setSprite(vdp, 4, 128 + 80, 128, 0, 0x8002, 5);
    setSprite(vdp, 5, 128 + 88, 128, 0, 5, 6);
    setSprite(vdp, 6, 128 + 96, 128, 0, 0x6006, 7);
    setSprite(vdp, 7, 128 + 112, 128, 0, 0x6005, 8);
    setSprite(vdp, 8, 128 + 112, 128, 0, 0x8002, 0);

    constexpr auto red = 0xfffc0000u, shadowRed = 0xff7e0000u;
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == shadowRed);
    require(pixel(vdp, 8, 0) == red && pixel(vdp, 16, 0) == red);
    require(pixel(vdp, 32, 0) == red && pixel(vdp, 48, 0) == 0xfffc7e7eu);
    require(pixel(vdp, 64, 0) == shadowRed && pixel(vdp, 72, 0) == 0xff007e00u);
    require(pixel(vdp, 80, 0) == 0xff00fc00u && pixel(vdp, 88, 0) == 0xfffcfcfcu);
    require(pixel(vdp, 96, 0) == red);
    require(pixel(vdp, 104, 0) == 0xff00007eu && pixel(vdp, 112, 0) == 0xff0000fcu);
    require(pixel(vdp, 160, 0) == 0xff00fc00u);
    require((vdp.readStatus() & 0x0020) != 0);

    setRegister(vdp, 12, 0x81);
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == red && pixel(vdp, 32, 0) == 0xfffcfc00u);
    require(pixel(vdp, 112, 0) == 0xfffcfc00u);
}

static void testRenderLayers()
{
    VDP vdp;
    setup(vdp);
    setRegister(vdp, 3, 0x2c);  // Janela em $B000.
    setRegister(vdp, 17, 0x81); // Janela a partir de x=16.
    writeVram(vdp, 0xc000, 2);
    writeVram(vdp, 0xc004, 2);
    writeVram(vdp, 0xe000, 1);
    writeVram(vdp, 0xe004, 1);
    writeVram(vdp, 0xb004, 3);
    setSprite(vdp, 0, 128, 128, 0, 4, 1);
    setSprite(vdp, 1, 128, 128, 0, 3, 0);

    constexpr auto red = 0xfffc0000u, green = 0xff00fc00u, blue = 0xff0000fcu;
    constexpr auto yellow = 0xfffcfc00u, backdrop = 0xff000000u;
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == yellow && pixel(vdp, 16, 0) == blue);
    vdp.readStatus();

    R2MEGA::Common::RenderLayers layers;
    layers.sprites = false;
    vdp.setRenderLayers(layers);
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == green);
    require((vdp.readStatus() & 0x0020) != 0); // A colisão continua visível para a ROM.

    layers.planeA = false;
    vdp.setRenderLayers(layers);
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == red && pixel(vdp, 16, 0) == blue);

    layers.planeB = false;
    vdp.setRenderLayers(layers);
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == backdrop && pixel(vdp, 16, 0) == blue);

    layers.window = false;
    layers.planeA = layers.planeB = true;
    vdp.setRenderLayers(layers);
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == green && pixel(vdp, 16, 0) == red);
    require(vdp.filteredPixels()[16] == red);
}

static void testUnlimitedSprites(bool h40)
{
    constexpr auto green = 0xff00fc00u, blue = 0xff0000fcu, yellow = 0xfffcfc00u, backdrop = 0xff000000u;
    constexpr unsigned overflow = 0x0040, collision = 0x0020;
    VDP vdp;
    setup(vdp);
    setRegister(vdp, 12, h40);
    const unsigned limit = h40 ? 20 : 16;
    for (unsigned i = 0; i <= limit; ++i)
        setSprite(vdp, i, 128 + i * 8, 128, 0, 2, i + 1);
    setSprite(vdp, limit + 1, 128 + limit * 8, 128, 0, 3, 0);

    clockFrame(vdp);
    require(pixel(vdp, limit * 8, 0) == green); // Sprites extras respeitam a ordem da lista.
    require((vdp.readStatus() & (overflow | collision)) == overflow);
    vdp.setSpriteUnlimited(false);
    clockFrame(vdp);
    require(pixel(vdp, limit * 8 - 1, 0) == green);
    require(pixel(vdp, limit * 8, 0) == backdrop);
    require((vdp.readStatus() & (overflow | collision)) == overflow);

    setup(vdp);
    setRegister(vdp, 12, h40);
    const unsigned wideSprites = (h40 ? 320 : 256) / 32 - 1;
    for (unsigned i = 0; i < wideSprites; ++i)
        setSprite(vdp, i, 1, 128, 0x0c00, 1, i + 1);
    setSprite(vdp, wideSprites, 1, 128, 0x0800, 1, wideSprites + 1); // Restam 8 pixels do orçamento.
    setSprite(vdp, wideSprites + 1, 128, 128, 0x0c00, 1, wideSprites + 2);
    setSprite(vdp, wideSprites + 2, 128 + 32, 128, 0, 3, 0);

    clockFrame(vdp);
    require(pixel(vdp, 8, 0) == backdrop);
    require(pixel(vdp, 32, 0) == backdrop);
    require((vdp.readStatus() & (overflow | collision)) == overflow);
    vdp.setSpriteUnlimited(true);
    clockFrame(vdp);
    require(pixel(vdp, 8, 0) == green && pixel(vdp, 31, 0) == yellow);
    require(pixel(vdp, 32, 0) == blue);
    require((vdp.readStatus() & (overflow | collision)) == overflow);
}

static void testSpriteCache(bool h40)
{
    VDP vdp;
    setup(vdp);
    setRegister(vdp, 12, h40);
    setSprite(vdp, 0, 128, 128, 0, 1, 1);
    setSprite(vdp, 1, 136, 128, 0x0400, 1, 0);
    // Mudar a base conserva Y, tamanho e elos. X e atributos vêm da nova tabela.
    const unsigned base = h40 ? 0xd800 : 0xda00;
    writeVram(vdp, base + 4, 2);
    writeVram(vdp, base + 6, 144);
    writeVram(vdp, base + 12, 3);
    writeVram(vdp, base + 14, 152);
    setRegister(vdp, 5, 0x6d);
    clockFrame(vdp);
    require(pixel(vdp, 16, 0) == 0xff00fc00);
    require(pixel(vdp, 24, 0) == 0xff0000fc && pixel(vdp, 32, 0) == 0xfffcfc00);
    // A16 diferente grava na VRAM física sem atingir a SAT.
    setRegister(vdp, 5, 0xed);
    writeVram(vdp, base, 32);
    clockFrame(vdp);
    require(vdp.vramByte(base + 1) == 32 && pixel(vdp, 16, 0) == 0xff00fc00);
    vdp.writeControl(0x4000 | (base & 0x3fff));
    vdp.writeControl(7);
    require(vdp.tryWriteData(0));
    clockFrame(vdp);
    require(pixel(vdp, 16, 0) == 0xff000000);

    // Uma escrita enfileirada só compara a base quando chega à VRAM.
    setup(vdp);
    setRegister(vdp, 12, h40);
    setSprite(vdp, 0, 128, 128, 0, 2, 0);
    vdp.writeControl(0x5000);
    vdp.writeControl(3);
    require(vdp.tryWriteData(0));
    setRegister(vdp, 5, 0x70);
    for (unsigned i = 0; i < 850; ++i)
        vdp.clock();
    setRegister(vdp, 5, 0x68);
    clockFrame(vdp);
    require(vdp.vramByte(0xd001) == 0 && pixel(vdp, 0, 0) == 0xff00fc00);

    // Trocar a base entre os slots deixa Y=$0080 no cache e $0180 na VRAM.
    writeVram(vdp, 0xd000, 0);
    vdp.writeControl(0x5000);
    vdp.writeControl(3);
    require(vdp.tryWriteData(0x0180));
    while (vdp.cycleInLine() < 11)
        vdp.clock();
    require(vdp.vramByte(0xd000) == 0 && vdp.vramByte(0xd001) == 0x80);
    setRegister(vdp, 5, 0x70);
    while (vdp.cycleInLine() < 31)
        vdp.clock();
    setRegister(vdp, 5, 0x68);
    clockFrame(vdp);
    require(vdp.vramByte(0xd000) == 1 && pixel(vdp, 0, 0) == 0xff00fc00);
}

static void testSpriteDma()
{
    for (unsigned mode : {0u, 0x80u, 0xc0u})
    {
        VDP vdp;
        setup(vdp);
        setSprite(vdp, 0, 128, 0, 0, 2, 0);
        writeVram(vdp, 0x100, 128);
        vdp.setDmaReader([](std::uint32_t)
                         { return std::uint16_t(128); });
        setRegister(vdp, 1, 0x14);
        setRegister(vdp, 19, 1);
        setRegister(vdp, 22, 1);
        setRegister(vdp, 23, mode);
        vdp.writeControl(mode == 0x80 ? 0x4ffe : 0x5000);
        vdp.writeControl(mode == 0xc0 ? 0xc3 : 0x83);
        if (mode == 0x80)
            require(vdp.tryWriteData(0x8000));
        for (unsigned i = 0; i < 200; ++i)
            vdp.clock();
        require(!vdp.dmaActive() && vdp.vramByte(0xd001) == 128);
        setRegister(vdp, 1, 0x44);
        clockFrame(vdp);
        require(pixel(vdp, 0, 0) == 0xff00fc00);
    }
}

static void testSpriteMasking(bool h40, bool unlimited)
{
    VDP vdp;
    setup(vdp);
    vdp.setSpriteUnlimited(unlimited);
    setRegister(vdp, 12, h40);
    const unsigned count = h40 ? 10 : 8;
    // A linha zero esgota exatamente o orçamento, inclusive após o mascaramento.
    for (unsigned i = 0; i < count; ++i)
        setSprite(vdp, i, i == 1 ? 0 : 1, 121, 0x0c00, 1, i + 1);
    setSprite(vdp, count, 0, 129, 0, 1, count + 1);
    setSprite(vdp, count + 1, 0, 129, 0, 1, count + 2);
    setSprite(vdp, count + 2, 128, 129, 0, 2, 0);
    clockFrame(vdp);
    require(pixel(vdp, 0, 1) == 0xff000000);
    require(pixel(vdp, 0, 2) == 0xff00fc00);
    require((vdp.readStatus() & 0x60) == 0);
    // X não nulo fora da tela também habilita o mascaramento.
    setSprite(vdp, count, 1, 129, 0, 1, count + 1);
    clockFrame(vdp);
    require(pixel(vdp, 0, 2) == 0xff000000);
    setSprite(vdp, 0, 128, 128, 0, 2, 1);
    setSprite(vdp, 1, 128, 128, 0, 2, 1);
    clockFrame(vdp);
    require((vdp.readStatus() & 0x60) == 0x60);
}

static void testSpritePipeline(bool h40)
{
    VDP vdp;
    setup(vdp);
    setRegister(vdp, 12, h40);
    setSprite(vdp, 0, 128, 128, 0, 1, 1);
    setSprite(vdp, 1, 136, 128, 0, 3, 0);
    const auto until = [&](unsigned cycle)
    {
        require(vdp.cycleInLine() <= cycle && cycle < VDP::masterCyclesPerLine);
        while (vdp.cycleInLine() < cycle)
            vdp.clock();
    };
    const auto nextLine = [&]
    {
        do
            vdp.clock();
        while (vdp.cycleInLine());
    };
    while (vdp.line() != VDP::linesPerFrame - 1)
        nextLine();
    until(200);
    // Já selecionado. A segunda leitura de Y muda a linha do padrão para 8.
    writeVram(vdp, 0xd000, 120);
    until(3100);
    // Entre os dois últimos slots de atributos. Só o segundo X muda nesta linha.
    writeVram(vdp, 0xd006, 160);
    writeVram(vdp, 0xd00e, 144);
    nextLine();
    until(12);
    // O primeiro padrão já foi lido, o segundo ainda pode mudar.
    writeVram(vdp, 64, 0x1111);
    writeVram(vdp, 96, 0x4444);
    nextLine();
    require(pixel(vdp, 0, 0) == 0xff00fc00);
    require(pixel(vdp, 8, 0) == 0xff000000);
    require(pixel(vdp, 16, 0) == 0xfffcfc00);
    require(pixel(vdp, 32, 0) == 0xff000000);
    nextLine();
    require(pixel(vdp, 0, 1) == 0xff000000 && pixel(vdp, 16, 1) == 0xff0000fc);

    setSprite(vdp, 0, 128, 128, 0, 1, 1);
    setSprite(vdp, 1, 128, 128, 0, 2, 0);
    nextLine();
    until(h40 ? 16 : 30);
    require(!(vdp.readStatus() & 0x20));
    vdp.clock();
    require(vdp.readStatus() & 0x20);
    require(!(vdp.readStatus() & 0x20));

    const unsigned limit = h40 ? 20 : 16;
    for (unsigned i = 0; i <= limit; ++i)
        setSprite(vdp, i, 128, 128, 0, 1, i == limit ? 0 : i + 1);
    until(100);
    require(!(vdp.readStatus() & 0x40));
    until(400);
    require(vdp.readStatus() & 0x40);
}

int main()
{
    testSpriteDma();
    for (bool h40 : {false, true})
    {
        testSpritePipeline(h40);
        testSpriteCache(h40);
        testSpriteMasking(h40, false);
        testSpriteMasking(h40, true);
    }
    testShadowHighlight();
    testRenderLayers();
    testUnlimitedSprites(false);
    testUnlimitedSprites(true);
    VDP vdp;
    setup(vdp);
    writeVram(vdp, 0xe000, 1); // Plano B vermelho atrás dos sprites.
    setSprite(vdp, 0, 128, 128, 0, 2, 0);
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == 0xff00fc00);
    require(pixel(vdp, 7, 7) == 0xff00fc00);
    require(pixel(vdp, 8, 0) == 0xff000000);

    writeVram(vdp, 2 * 32, 0x0222); // Cor zero deixa o plano aparecer.
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == 0xfffc0000);
    require(pixel(vdp, 1, 0) == 0xff00fc00);
    fillTile(vdp, 2, 2);

    writeVram(vdp, 0xe000, 0x8001); // Plano B alto cobre sprite baixo.
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == 0xfffc0000);
    setSprite(vdp, 0, 128, 128, 0, 0x8002, 0);
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == 0xff00fc00);

    setup(vdp);
    setSprite(vdp, 0, 144, 128, 0, 2, 2);
    setSprite(vdp, 2, 144, 128, 0, 3, 0);
    clockFrame(vdp);
    require(pixel(vdp, 16, 0) == 0xff00fc00); // Primeiro elo vence a sobreposição.
    require((vdp.readStatus() & 0x0020) != 0);
    require((vdp.readStatus() & 0x0020) == 0);
    setSprite(vdp, 0, 144, 128, 0, 0, 2); // Transparência revela o próximo elo.
    clockFrame(vdp);
    require(pixel(vdp, 16, 0) == 0xff0000fc);

    setup(vdp);
    fillTile(vdp, 10, 1);
    fillTile(vdp, 11, 2);
    fillTile(vdp, 12, 3);
    fillTile(vdp, 13, 4);
    setSprite(vdp, 0, 168, 168, 0x0500, 10, 0); // Dois tiles por eixo.
    clockFrame(vdp);
    require(pixel(vdp, 40, 40) == 0xfffc0000);
    require(pixel(vdp, 48, 40) == 0xff0000fc);
    require(pixel(vdp, 40, 48) == 0xff00fc00);
    require(pixel(vdp, 48, 48) == 0xfffcfc00);
    setSprite(vdp, 0, 168, 168, 0x0500, 0x180a, 0);
    clockFrame(vdp);
    require(pixel(vdp, 40, 40) == 0xfffcfc00);
    require(pixel(vdp, 55, 55) == 0xfffc0000);

    setup(vdp);
    setRegister(vdp, 12, 1); // H40: a área visível alcança o pixel 319.
    setSprite(vdp, 0, 440, 128, 0, 2, 0);
    clockFrame(vdp);
    require(pixel(vdp, 312, 0) == 0xff00fc00);
    require(pixel(vdp, 319, 0) == 0xff00fc00);

    setup(vdp);
    setSprite(vdp, 0, 128, 128, 0, 2, 1);
    setSprite(vdp, 1, 0, 128, 0, 2, 2); // X zero mascara os elos posteriores.
    setSprite(vdp, 2, 144, 128, 0, 3, 0);
    clockFrame(vdp);
    require(pixel(vdp, 0, 0) == 0xff00fc00);
    require(pixel(vdp, 16, 0) == 0xff000000);

    setup(vdp);
    vdp.setSpriteUnlimited(false);
    for (unsigned i = 0; i < 17; ++i)
        setSprite(vdp, i, 128 + i * 8, 128, 0, 2, i == 16 ? 0 : i + 1);
    clockFrame(vdp);
    require(pixel(vdp, 120, 0) == 0xff00fc00);
    require(pixel(vdp, 128, 0) == 0xff000000);
    require((vdp.readStatus() & 0x0040) != 0);

    // O quadro descartado ainda atualiza os flags, e a próxima imagem volta a ser composta.
    setSprite(vdp, 0, 144, 128, 0, 3, 1);
    setSprite(vdp, 1, 144, 128, 0, 2, 2);
    vdp.setVideoOutputEnabled(false);
    const auto previousFrame = vdp.frame();
    clockFrame(vdp);
    require(vdp.frame() == previousFrame + 1);
    require((vdp.readStatus() & 0x0060) == 0x0060);
    require(pixel(vdp, 16, 0) == 0xff00fc00);
    vdp.setVideoOutputEnabled(true);
    clockFrame(vdp);
    require(pixel(vdp, 16, 0) == 0xff0000fc);
}
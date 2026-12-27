#pragma once
#include "Core/VDP/VDP.h"

using R2MEGA::Core::VDP;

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

static void clockFrame(VDP &vdp)
{
    const auto next = vdp.frame() + 1;
    while (vdp.frame() != next)
        vdp.clock();
}

static void setupBackgroundDithering(VDP &vdp)
{
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x30); // Plano A em $C000.
    setRegister(vdp, 3, 0x2c); // Janela em $B000.
    setRegister(vdp, 4, 7);    // Plano B em $E000.
    setRegister(vdp, 5, 0x68); // Sprites em $D000.
    setRegister(vdp, 13, 0x3c);
    setRegister(vdp, 15, 2);
    setRegister(vdp, 17, 0x83); // Janela a partir de x=48.
    writeCram(vdp, 1, 0x0002);
    writeCram(vdp, 2, 0x0e06);
    writeCram(vdp, 3, 0x00e0);
    for (unsigned row = 0; row < 8; ++row)
        for (unsigned word = 0; word < 2; ++word)
        {
            writeVram(vdp, 32 + row * 4 + word * 2, (row & 1) ? 0x2121 : 0x1212);
            writeVram(vdp, 64 + row * 4 + word * 2, (row & 1) ? 0x0101 : 0x1010);
            writeVram(vdp, 96 + row * 4 + word * 2, 0x3333);
        }
    writeVram(vdp, 130, 0x1200);
    writeVram(vdp, 134, 0x2100);
    writeVram(vdp, 354, 0x1210);
    writeVram(vdp, 358, 0x2120);
    for (unsigned row = 0; row < 4; ++row)
    {
        const auto checker = (row & 1) ? 0x2121 : 0x1212;
        if (row < 3)
        {
            writeVram(vdp, 160 + row * 4, checker);
            writeVram(vdp, 162 + row * 4, checker);
        }
        if (row < 2)
        {
            writeVram(vdp, 192 + row * 4, checker);
            writeVram(vdp, 194 + row * 4, checker & 0xf000);
            writeVram(vdp, 256 + row * 4, checker);
            writeVram(vdp, 258 + row * 4, checker & 0xff00);
        }
        writeVram(vdp, 224 + row * 4, checker);
    }
    writeVram(vdp, 0xe000, 1);
    writeVram(vdp, 0xe002, 1);
    writeVram(vdp, 0xe004, 4); // Xadrez isolado de 2×2.
    writeVram(vdp, 0xe006, 3);
    writeVram(vdp, 0xe00e, 5);  // 8×3.
    writeVram(vdp, 0xe012, 6);  // 5×2.
    writeVram(vdp, 0xe016, 7);  // 4×4.
    writeVram(vdp, 0xe01a, 8);  // 6×2.
    writeVram(vdp, 0xe03e, 11); // 3×2 nas últimas três colunas visíveis.
    writeVram(vdp, 0xc006, 2);  // Xadrez transparente sobre o verde de B.
    writeVram(vdp, 0xf002, 1);  // Desloca B um pixel para testar xadrez fora da grade.
    writeVram(vdp, 0xd000, 128);
    writeVram(vdp, 0xd002, 1);
    writeVram(vdp, 0xd004, 1);
    writeVram(vdp, 0xd006, 168); // Sprite quadriculado em x=40.
    writeVram(vdp, 0xd008, 128);
    writeVram(vdp, 0xd00c, 0x8009);
    writeVram(vdp, 0xd00e, 237); // Sprite alto sobre o xadrez 6×2, começando em x=109.
    writeVram(vdp, 288, 0x1033); // A cor em x=109 coincide com a cor do fundo.
    writeVram(vdp, 292, 0x3033); // O pixel transparente em x=110 revela o fundo.
    writeVram(vdp, 0xb00c, 1);   // Janela quadriculada em x=48.
}

static void setupSparseBackgroundDithering(VDP &vdp)
{
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 4, 7); // Plano B em $E000.
    setRegister(vdp, 11, 3);
    setRegister(vdp, 13, 0x3c);
    writeCram(vdp, 1, 0x000e);
    writeCram(vdp, 2, 0x0e00);
    writeCram(vdp, 3, 0x00e0);
    for (unsigned y = 0; y < 8; ++y)
        for (unsigned word = 0; word < 2; ++word)
        {
            const auto stipple = y == 7 ? 0x2121 : (y & 1) ? 0x1111
                                                           : 0x1212;
            writeVram(vdp, 32 + y * 4 + word * 2, stipple);
            writeVram(vdp, 64 + y * 4 + word * 2, (y & 1) ? 0x3333 : 0x1212);
        }
    writeVram(vdp, 0xe000, 1);
    writeVram(vdp, 0xe002, 1);
    writeVram(vdp, 0xe006, 1); // Trecho curto isolado.
    writeVram(vdp, 0xe00a, 2);
    writeVram(vdp, 0xe00c, 2); // A linha lisa tem uma terceira cor.
    writeVram(vdp, 0xf002, 1);
    writeVram(vdp, 0xf006, 2);
}

static void setupPairedBackgroundDithering(VDP &vdp)
{
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 4, 7);    // Plano B em $E000.
    setRegister(vdp, 5, 0x68); // Sprites em $D000.
    setRegister(vdp, 11, 3);   // Scroll horizontal por linha.
    setRegister(vdp, 13, 0x3c);
    writeCram(vdp, 1, 0x000e);
    writeCram(vdp, 2, 0x0e00);
    writeCram(vdp, 3, 0x00e0);
    for (unsigned y = 0; y < 8; ++y)
    {
        const auto checker = (y & 1) ? 0x2211 : 0x1122;
        writeVram(vdp, 32 + y * 4, checker);
        writeVram(vdp, 34 + y * 4, checker);
        writeVram(vdp, 64 + y * 4, checker); // Só um período.
        writeVram(vdp, 96 + y * 4, 0x1122);
        writeVram(vdp, 98 + y * 4, 0x1122); // Listras sem alternância entre linhas.
    }
    writeVram(vdp, 0xe000, 1);
    writeVram(vdp, 0xe002, 1);
    writeVram(vdp, 0xe006, 2);
    writeVram(vdp, 0xe00a, 3);
    writeVram(vdp, 0xf002, 0x03ff); // Primeiro par parcialmente fora da tela.
    writeVram(vdp, 0xf006, 1);
    writeVram(vdp, 0xd000, 128);
    writeVram(vdp, 0xd004, 4);
    writeVram(vdp, 0xd006, 132); // Sprite em x=4.
    writeVram(vdp, 128, 0x3000);
}

static void setupCheckerboardTransparency(VDP &vdp)
{
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x30); // Plano A em $C000.
    setRegister(vdp, 4, 7);    // Plano B em $E000.
    setRegister(vdp, 5, 0x68); // Sprites em $D000.
    setRegister(vdp, 13, 0x3c);
    writeCram(vdp, 1, 0x000e); // Vermelho.
    writeCram(vdp, 2, 0x00e0); // Verde.
    writeCram(vdp, 3, 0x0e00); // Azul.
    writeCram(vdp, 4, 0x00ee); // Amarelo.

    for (unsigned row = 0; row < 4; ++row)
    {
        writeVram(vdp, 32 + row * 4, (row & 1) ? 0x0101 : 0x1010);
        writeVram(vdp, 64 + row * 4, 0x2233);
        writeVram(vdp, 66 + row * 4, 0x2222);
        writeVram(vdp, 96 + row * 4, (row & 1) ? 0x0303 : 0x3030);
    }
    writeVram(vdp, 34, 0x3040); // Borda alternada com duas cores.
    writeVram(vdp, 38, 0x0300); // A borda afunila na linha seguinte.
    writeVram(vdp, 128, 0x1000);
    writeVram(vdp, 132, 0x0100); // Xadrez de apenas 2×2.
    writeVram(vdp, 160, 0x3000); // Sprite de um pixel opaco.
    writeVram(vdp, 0xc000, 0x8001);
    writeVram(vdp, 0xc002, 1);
    writeVram(vdp, 0xc004, 4);
    writeVram(vdp, 0xe000, 2);
    writeVram(vdp, 0xe002, 0x8002);
    writeVram(vdp, 0xe006, 3);
    writeVram(vdp, 0xd000, 128);
    writeVram(vdp, 0xd002, 1);
    writeVram(vdp, 0xd004, 5);
    writeVram(vdp, 0xd006, 128); // Sprite baixo atrás de A.
    writeVram(vdp, 0xd008, 128);
    writeVram(vdp, 0xd00c, 0x8005);
    writeVram(vdp, 0xd00e, 129); // Sprite alto à frente de A.

    // Barra vazada sobre fundo multicolorido, com borda sólida e um trecho curto.
    for (unsigned row = 0; row < 4; ++row)
    {
        writeVram(vdp, 192 + row * 4, (row & 1) ? 0x0101 : 0x1010);
        writeVram(vdp, 194 + row * 4, (row & 1) ? 0x0104 : 0x1014);
    }
    writeVram(vdp, 206, 0x0444);
    writeVram(vdp, 0xe008, 2);
    writeVram(vdp, 0xd00a, 2);
    writeVram(vdp, 0xd010, 128);
    writeVram(vdp, 0xd014, 0x8006);
    writeVram(vdp, 0xd016, 160);
    writeVram(vdp, 0xd012, 3);
    writeVram(vdp, 0xd018, 128);
    writeVram(vdp, 0xd01c, 0x8004); // Xadrez mínimo de 2×2.
    writeVram(vdp, 0xd01e, 176);

    // Outro xadrez sobre dois sprites opacos. O primeiro muda de cor sob a malha.
    writeVram(vdp, 0xd01a, 4);
    for (unsigned i = 4; i <= 6; ++i)
    {
        const unsigned entry = 0xd000 + 8 * i;
        writeVram(vdp, entry, 128);
        writeVram(vdp, entry + 2, i == 6 ? 0 : i + 1);
        writeVram(vdp, entry + 4, i == 4 ? 0x8004 : i == 5 ? 7
                                                           : 8);
        writeVram(vdp, entry + 6, 192);
    }
    writeVram(vdp, 224, 0x3222);
    writeVram(vdp, 228, 0x2333);
    writeVram(vdp, 256, 0x4444);
    writeVram(vdp, 260, 0x4444);

    // Duas metades espelhadas compartilham x=87. O terceiro sprite fica atrás.
    writeVram(vdp, 0xd032, 7);
    for (unsigned i = 7; i <= 9; ++i)
    {
        const unsigned entry = 0xd000 + 8 * i;
        writeVram(vdp, entry, 128);
        writeVram(vdp, entry + 2, i == 9 ? 0 : i + 1);
        writeVram(vdp, entry + 4, i == 7 ? 0x8804 : i == 8 ? 0x8004
                                                           : 7);
        writeVram(vdp, entry + 6, 128 + (i == 7 ? 80 : 87));
    }
}

static void setupPairedTransparency(VDP &vdp)
{
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x30); // Plano A em $C000.
    setRegister(vdp, 4, 7);    // Plano B em $E000.
    setRegister(vdp, 11, 3);
    setRegister(vdp, 13, 0x3c);
    writeCram(vdp, 1, 0x000e);
    writeCram(vdp, 2, 0x00e0);
    writeCram(vdp, 3, 0x0e00);
    for (unsigned y = 0; y < 8; ++y)
    {
        const auto checker = (y & 1) ? 0x0011 : 0x1100;
        writeVram(vdp, 32 + y * 4, checker);
        writeVram(vdp, 34 + y * 4, checker);
        writeVram(vdp, 64 + y * 4, 0x2222);
        writeVram(vdp, 66 + y * 4, 0x3333);
        writeVram(vdp, 96 + y * 4, checker); // Só um período.
        writeVram(vdp, 128 + y * 4, 0x1100); // Listras sem alternância entre linhas.
        writeVram(vdp, 130 + y * 4, 0x1100);
    }
    writeVram(vdp, 0xc000, 1);
    writeVram(vdp, 0xc002, 1);
    writeVram(vdp, 0xc006, 3);
    writeVram(vdp, 0xc008, 4);
    for (unsigned x = 0; x < 5; ++x)
        writeVram(vdp, 0xe000 + x * 2, 2);
    writeVram(vdp, 0xf000, 0x03ff); // A primeira linha começa no meio do par.
    writeVram(vdp, 0xf004, 1);
    writeVram(vdp, 0xf008, 2);
    writeVram(vdp, 0xf00c, 3);
}

static void setupSparseTransparencyGradient(VDP &vdp)
{
    setRegister(vdp, 1, 0x44);
    setRegister(vdp, 2, 0x30); // Plano A em $C000.
    setRegister(vdp, 7, 2);    // Fundo verde.
    setRegister(vdp, 13, 0x3c);
    writeCram(vdp, 1, 0x000e); // Vermelho.
    writeCram(vdp, 2, 0x00e0); // Verde.
    writeCram(vdp, 3, 0x0e00); // Azul.

    constexpr std::array<std::uint16_t, 8> gradient{0, 0x1000, 0, 0x1000, 0, 0x1000, 0x1010, 0x0303};
    for (unsigned row = 0; row < 8; ++row)
        for (unsigned word = 0; word < 2; ++word)
        {
            writeVram(vdp, 32 + row * 4 + 2 * word, gradient[row]);
            writeVram(vdp, 64 + row * 4 + 2 * word, row & 1 ? 0x0101 : 0x1010);
        }
    writeVram(vdp, 0xc000, 1);
    writeVram(vdp, 0xc002, 1);
    writeVram(vdp, 0xc008, 1); // Faixa pontilhada sem xadrez de apoio embaixo.
    writeVram(vdp, 0xc00a, 1);
    writeVram(vdp, 0xc040, 2);
    writeVram(vdp, 0xc042, 2);
}
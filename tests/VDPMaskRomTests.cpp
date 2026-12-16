#include "Core/Board.h"
#include <iostream>
#include <memory>
#include <vector>

using namespace R2MEGA::Core;

static bool checkResults(const VDP &vdp, unsigned width)
{
    if (vdp.visibleWidth() != width)
        return false;
    // As nove linhas de resultado usam dois padrões verdes de 32 x 8 pixels.
    for (unsigned row = 0; row < 9; ++row)
    {
        unsigned green = 0, red = 0;
        const unsigned top = 48 + row * 8;
        for (unsigned y = top; y < top + 8; ++y)
            for (unsigned x = 216; x < 248; ++x)
            {
                const auto color = vdp.pixels()[y * VDP::width + x];
                green += color == 0xff00fc00;
                red += color == 0xfffc0000;
            }
        if (red || green != (row < 3 || row == 8 ? 216u : 142u))
        {
            std::cerr << "H" << width / 8 << " teste " << row + 1 << " verde=" << green
                      << " vermelho=" << red << '\n';
            return false;
        }
    }
    return true;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 1;
    auto board = std::make_unique<Board>();
    board->insertCartridge(Cartridge::load(argv[1]));
    board->setSpriteUnlimited(false);
    std::vector<float> audio;
    for (unsigned frame = 0; frame < 105; ++frame)
    {
        // A ROM lê o bit 5 da porta de controle para mudar para H40.
        board->setControllerButtons(0, frame >= 51 && frame < 61 ? ControllerInput::Start | ControllerInput::C : 0);
        unsigned remaining = VDP::masterCyclesPerLine * VDP::linesPerFrame;
        if (frame == 49 || frame == 104)
        {
            // A linha 87 esgota os pixels. A linha 88 começa com X zero.
            unsigned previous = 0;
            for (unsigned point : {87 * VDP::masterCyclesPerLine + 200, 87 * VDP::masterCyclesPerLine + 3000,
                                   88 * VDP::masterCyclesPerLine, 88 * VDP::masterCyclesPerLine + 120})
            {
                unsigned prefix = point - previous;
                previous = point;
                remaining -= prefix;
                while (prefix)
                    board->advanceToM68KEdge(prefix);
                board->readWord(0xc00004); // Sincroniza as buscas até este ciclo.
                const auto saved = board->saveState();
                board = board->restoredState(saved);
                board->setSpriteUnlimited(false);
                if (board->saveState() != saved)
                    return 1;
            }
        }
        while (remaining)
            board->advanceToM68KEdge(remaining);
        board->takeAudio(audio);
        if (frame == 49 && !checkResults(board->vdp(), VDP::h32Width))
            return 1;
    }
    return checkResults(board->vdp(), VDP::width) ? 0 : 1;
}
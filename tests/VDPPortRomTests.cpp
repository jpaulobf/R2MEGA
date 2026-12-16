#include "Core/Board.h"
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace R2MEGA::Core;

int main(int argc, char **argv)
{
    if (argc != 2)
        return 1;
    auto board = std::make_unique<Board>();
    board->insertCartridge(Cartridge::load(argv[1]));
    std::vector<float> audio;
    // O último registro desta revisão da ROM termina em $FF558A.
    constexpr unsigned end = 0xff558a;
    for (unsigned frame = 0; frame < 900; ++frame)
    {
        board->setControllerButtons(0, frame % 45 >= 10 && frame % 45 < 20 ? ControllerInput::A : 0);
        unsigned remaining = VDP::masterCyclesPerLine * VDP::linesPerFrame;
        while (remaining)
            board->advanceToM68KEdge(remaining);
        board->takeAudio(audio);
        if (board->readWord(end) == 0xffff)
            break;
    }

    unsigned pos = 0xff0000;
    unsigned groups = 0, failures = 0;
    while (pos < end)
    {
        const auto lines = board->readWord(pos);
        pos += 2;
        if (lines == 0x8000) // Separador de página.
            continue;
        if (!lines || lines == 0xffff || pos + 4 > end)
            break;
        const auto nameSize = board->readWord(pos);
        const auto size = board->readWord(pos + 2);
        pos += 4;
        if (!nameSize || !size || pos + nameSize + 2 > end)
            break;
        std::string name;
        for (unsigned i = 0; i < nameSize; ++i)
            name += char(board->readByte(pos++));
        const auto reference = board->readWord(pos);
        pos += 2;
        if (pos + size * (reference == 1 ? 2u : 1u) > end)
            break;
        if (reference == 1)
        {
            ++groups;
            for (unsigned i = 0; i < size; ++i)
            {
                if (board->readByte(pos + i) != board->readByte(pos + size + i))
                {
                    std::cerr << name << " divergiu no byte " << i << '\n';
                    ++failures;
                    break;
                }
            }
            pos += size;
        }
        pos += size;
    }
    std::cout << groups - failures << "/122 grupos aprovados\n";
    return pos == end && board->readWord(end) == 0xffff && groups == 122 && !failures ? 0 : 1;
}
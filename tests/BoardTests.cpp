#include "Core/Board.h"
#include "Common/Hash.h"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace R2MEGA::Core;

static void requireAt(bool value, int line)
{
    if (!value)
    {
        std::fprintf(stderr, "Falha no teste da placa na linha %d\n", line);
        throw std::runtime_error("Falha no teste da placa");
    }
}
#define require(value) requireAt((value), __LINE__)

static void testInterruptPrediction(const std::filesystem::path &rom)
{
    auto board = std::make_unique<Board>();
    board->insertCartridge(Cartridge::load(rom));
    M68KInterruptResponse response;
    const auto control = [&](std::uint16_t value)
    { board->writeWord(0xc00004, value); };
    const auto advance = [&](unsigned cycles)
    {
        while (cycles)
            board->advanceToM68KEdge(cycles);
    };

    // BRA.S com SR=$2700 mantém as interrupções pendentes até nosso reconhecimento.
    // Verifica os pinos em cada borda contra os pedidos efetivos do VDP.
    for (unsigned speed : {100u, 137u, 200u})
        for (unsigned h40 : {0u, 1u})
        {
            board->reset();
            board->setM68KClockPercent(speed);
            control(0x8124);
            control(0x8010);
            control(0x8c00 | h40);
            control(0x8a05);
            board->writeByte(0xa00000, 0x18); // JR -2
            board->writeByte(0xa00001, 0xfe);
            board->writeByte(0xa11200, 1);
            unsigned horizontal = 0, vertical = 0, z80Pulses = 0;
            const auto duration = (VDP::linesPerFrame + 12) * VDP::masterCyclesPerLine;
            for (unsigned i = 1; i <= duration; ++i)
            {
                const bool edge = board->clock();
                if (edge)
                {
                    const auto level = board->vdp().interruptLevel();
                    require(board->m68k().interruptLevel() == level);
                    if (level)
                    {
                        horizontal += level == 4;
                        vertical += level == 6;
                        require(board->tryAcknowledgeInterrupt(level, response));
                        require(board->m68k().interruptLevel() == board->vdp().interruptLevel());
                    }
                }
                if (i % Scheduler::Z80Divider == 0)
                {
                    require(board->z80().state().irq == board->vdp().z80InterruptAsserted());
                    z80Pulses += board->z80().state().irq;
                }
            }
            require(horizontal == 40 && vertical == 1);
            const unsigned trigger = h40 ? VDP::verticalInterruptCycleH40 : VDP::verticalInterruptCycle;
            require(z80Pulses == VDP::masterCyclesPerLine / Scheduler::Z80Divider - trigger / Scheduler::Z80Divider - 1);
        }

    board->reset();
    board->setM68KClockPercent(100);
    control(0x8104);
    advance(VDP::masterCyclesPerLine);
    require(!board->m68k().interruptLevel());
    // Ao habilitar H-INT pendente pelo barramento da CPU, aguarda duas instruções.
    const auto after = board->m68k().state().instructions + 2;
    require(board->tryWriteWord(0xc00004, 0x8010));
    for (unsigned i = 0; i < 500 && board->m68k().state().instructions < after; ++i)
    {
        advance(1);
        require(!board->m68k().interruptLevel());
    }
    advance(Scheduler::M68KDivider);
    require(board->m68k().interruptLevel() == 4);
    board->setM68KInterruptLevel(5);
    require(board->m68k().interruptLevel() == 5);
    board->setM68KInterruptLevel(0);
    require(board->m68k().interruptLevel() == 4);
    control(0x8000);
    advance(Scheduler::M68KDivider);
    require(!board->m68k().interruptLevel());

    // A restauração precisa invalidar a previsão antiga, inclusive durante VBlank.
    board->reset();
    control(0x8124);
    board->writeByte(0xa11200, 1);
    advance(VDP::visibleLines * VDP::masterCyclesPerLine + 610);
    std::vector<std::uint8_t> rewind;
    board->captureRewindState(rewind, false, false);
    advance(VDP::masterCyclesPerLine);
    require(board->tryAcknowledgeInterrupt(6, response));
    board->restoreRewindState(rewind);
    advance(32);
    require(board->m68k().interruptLevel() == 6 && board->z80().state().irq);
    board->writeByte(0xa11200, 0);
    board->writeByte(0xa11200, 1);
    advance(Scheduler::Z80Divider);
    require(board->z80().state().irq);
}

static void testAdvanceToM68KEdge(const std::filesystem::path &rom)
{
    auto single = std::make_unique<Board>();
    single->insertCartridge(Cartridge::load(rom));
    auto grouped = single->restoredState(single->saveState());
    std::vector<float> singleAudio, groupedAudio;
    const auto compare = [&](unsigned cycles)
    {
        while (cycles != 0)
        {
            unsigned budget = std::min(cycles, 1u + unsigned(single->masterCycles() % 113));
            const auto originalBudget = budget;
            bool singleEdge = false;
            unsigned used = 0;
            do
            {
                singleEdge = single->clock();
                ++used;
            } while (!singleEdge && used < originalBudget);
            require(grouped->advanceToM68KEdge(budget) == singleEdge);
            require(originalBudget - budget == used);
            require(single->masterCycles() == grouped->masterCycles());
            require(single->vdp().cycleInLine() == grouped->vdp().cycleInLine());
            require(single->vdp().line() == grouped->vdp().line());
            require(single->vdp().z80InterruptAsserted() == grouped->vdp().z80InterruptAsserted());
            require(single->vdp().dmaRemaining() == grouped->vdp().dmaRemaining());
            require(single->vdp().dataAddress() == grouped->vdp().dataAddress());
            require(single->m68k().state().cycles == grouped->m68k().state().cycles);
            cycles -= used;
        }
        single->takeAudio(singleAudio);
        grouped->takeAudio(groupedAudio);
        require(singleAudio == groupedAudio);
        require(single->saveState() == grouped->saveState());
    };

    for (auto *board : {single.get(), grouped.get()})
    {
        board->writeWord(0xc00004, 0x8154); // Exibição e DMA habilitados em H32.
        board->writeWord(0xc00004, 0x8f02);
        board->writeWord(0xc00004, 0xc000); // Escrita na CRAM via FIFO.
        board->writeWord(0xc00006, 0);
        require(board->tryWriteWord(0xc00000, 0x000e));
        require(board->tryWriteWord(0xc00000, 0x0e00));
    }
    compare(230);
    require(grouped->vdp().cramWord(0) == 0);
    compare(1);
    require(grouped->vdp().cramWord(0) == 0x000e);
    // O segundo acesso já enfileirado deve usar o novo modo na mesma linha.
    for (auto *board : {single.get(), grouped.get()})
        board->writeWord(0xc00004, 0x8c01);
    compare(352 - 231);
    require(grouped->vdp().cramWord(1) == 0);
    compare(913 - 352);
    require(grouped->vdp().cramWord(1) == 0x0e00);

    for (auto *board : {single.get(), grouped.get()})
    {
        board->writeWord(0xc00004, 0x9301);
        board->writeWord(0xc00004, 0x9400);
        board->writeWord(0xc00004, 0x9523);
        board->writeWord(0xc00004, 0x9600);
        board->writeWord(0xc00004, 0x9700);
        board->writeWord(0xc00004, 0xc000);
        board->writeWord(0xc00006, 0x0080); // DMA pelo barramento para a CRAM.
        require(board->vdp().dmaBlocksM68K());
    }
    compare(VDP::masterCyclesPerLine * VDP::linesPerFrame);
    require(grouped->vdp().cramWord(0) == 0x00e0);
    require(grouped->vdp().frame() == 1);

    grouped = single->restoredState(single->saveState());
    for (auto *board : {single.get(), grouped.get()})
        board->setM68KClockPercent(137);
    compare(VDP::masterCyclesPerLine);
    for (unsigned percent = 100; percent <= 200; ++percent)
    {
        for (auto *board : {single.get(), grouped.get()})
            board->setM68KClockPercent(percent);
        compare(211); // Duas voltas da fase fixa e um ciclo para variar o alinhamento.
    }
    for (auto *board : {single.get(), grouped.get()})
        board->setM68KClockPercent(100);
    compare(VDP::masterCyclesPerLine);

    const auto compareDma = [&](unsigned speed, unsigned h40)
    {
        single->reset();
        grouped->reset();
        for (auto *board : {single.get(), grouped.get()})
        {
            board->setM68KClockPercent(speed);
            board->writeWord(0xc00004, 0x8154);
            board->writeWord(0xc00004, 0x8c00 | h40);
            board->writeWord(0xc00004, 0x8f02);
            board->writeWord(0xc00004, 0x9304);
            board->writeWord(0xc00004, 0x9700);
            board->writeWord(0xc00004, 0x4000);
            board->writeWord(0xc00004, 0x0080);
        }
        // Quatro leituras do barramento antes do primeiro slot externo.
        compare(100);
        require(!single->vdp().dmaBlocksM68K());
        for (auto *board : {single.get(), grouped.get()})
        {
            require((board->readWord(0xc00004) & 0x0302) == 0x0100);
            board->writeWord(0xc00004, 0x8006);
        }
        const auto held = single->vdp().readHvCounter();
        grouped = single->restoredState(single->saveState());
        compare(800);
        for (auto *board : {single.get(), grouped.get()})
        {
            require((board->readWord(0xc00004) & 0x0302) == 0);
            board->writeWord(0xc00004, 0x8006);
            board->writeWord(0xc00004, 0x8b08);
        }
        compare(VDP::masterCyclesPerLine);
        for (auto *board : {single.get(), grouped.get()})
        {
            require((board->readWord(0xc00004) & 0x0302) == 0x0200);
            require(board->readWord(0xc0000e) == held);
            require(board->readByte(0xc00009) == std::uint8_t(held));
            board->writeWord(0xc00004, 0x8004);
            const auto live = board->readWord(0xc00008);
            require(live != held);
            board->writeWord(0xc00004, 0x8006);
            require(board->readWord(0xc00008) == live);
        }
    };
    for (unsigned speed : {100u, 137u, 200u})
        for (unsigned h40 : {0u, 1u})
            compareDma(speed, h40);
    for (auto *board : {single.get(), grouped.get()})
        board->setM68KClockPercent(100);

    // Restaura entre os slots de uma palavra ímpar e troca H32 por H40.
    for (auto *board : {single.get(), grouped.get()})
    {
        board->reset();
        board->writeWord(0xc00004, 0x8144);
        board->writeWord(0xc00004, 0x8f02);
        board->writeWord(0xc00004, 0x7fff);
        board->writeWord(0xc00006, 3);
        require(board->tryWriteWord(0xc00000, 0xabcd));
    }
    compare(231);
    require(single->vdp().vramByte(0xfffe) == 0xcd && single->vdp().vramByte(0xffff) == 0);
    require(single->vdp().dataAddress() == 1);
    grouped = single->restoredState(single->saveState());
    std::vector<std::uint8_t> rewind;
    single->captureRewindState(rewind, false, false);
    for (auto *board : {single.get(), grouped.get()})
        board->writeWord(0xc00004, 0x8c81);
    compare(122);
    require(grouped->vdp().vramByte(0xffff) == 0xab);
    single->restoreRewindState(rewind);
    require(single->vdp().vramByte(0xfffe) == 0xcd && single->vdp().vramByte(0xffff) == 0);
    single->writeWord(0xc00004, 0x8c81);
    for (unsigned i = 0; i < 122; ++i)
        single->clock();
    require(single->saveState() == grouped->saveState());

    // Sem saída H40, o lote pula dots de apresentação e preserva os
    // eventos do raster. A restauração e a volta do vídeo mudam a tabela.
    for (auto *board : {single.get(), grouped.get()})
    {
        board->reset();
        board->writeWord(0xc00004, 0x8164);
        board->writeWord(0xc00004, 0x8c81);
        board->setVideoOutputEnabled(false);
    }
    compare(VDP::visibleLines * VDP::masterCyclesPerLine + 500);
    grouped = single->restoredState(single->saveState());
    compare((VDP::linesPerFrame - VDP::visibleLines) * VDP::masterCyclesPerLine + 800);
    for (auto *board : {single.get(), grouped.get()})
        board->setVideoOutputEnabled(true);
    compare(VDP::masterCyclesPerLine * 2);

    // A troca de largura entre as bordas H32 e H40 não deve perder nem
    // duplicar um pedido de interrupção, inclusive ao restaurar o estado.
    for (unsigned h40 : {0u, 1u})
    {
        for (auto *board : {single.get(), grouped.get()})
        {
            board->reset();
            board->writeWord(0xc00004, 0x8164);
            board->writeWord(0xc00004, 0x8010);
            board->writeWord(0xc00004, 0x8c00 | h40);
        }
        compare(3284);
        for (auto *board : {single.get(), grouped.get()})
        {
            require(board->vdp().interruptLevel() == (h40 ? 0u : 4u));
            board->writeWord(0xc00004, 0x8c00 | (1 - h40));
            require(board->vdp().interruptLevel() == 4 && (board->readWord(0xc00008) >> 8) == 1);
            M68KInterruptResponse response;
            require(board->tryAcknowledgeInterrupt(4, response));
        }
        grouped = single->restoredState(single->saveState());
        compare(16);
        require(grouped->vdp().interruptLevel() == 0);
        compare(VDP::visibleLines * VDP::masterCyclesPerLine + 630 - 3300);
        for (auto *board : {single.get(), grouped.get()})
        {
            require(board->vdp().z80InterruptAsserted() == bool(h40));
            board->writeWord(0xc00004, 0x8c00 | h40);
            require(board->vdp().z80InterruptAsserted() && board->vdp().interruptLevel() == 6);
            require(board->readWord(0xc00004) & 0x80);
            M68KInterruptResponse response;
            require(board->tryAcknowledgeInterrupt(6, response));
        }
        grouped = single->restoredState(single->saveState());
        compare(30);
        require(grouped->vdp().interruptLevel() != 6 && grouped->vdp().z80InterruptAsserted());
        require(!(grouped->readWord(0xc00004) & 0x80));
    }

    // Clock normal com Z80 ativo. Compare cada borda do 68000 ao longo
    // das 15 fases, inclusive a borda comum no ciclo mestre 105.
    for (auto *board : {single.get(), grouped.get()})
    {
        board->reset();
        board->writeByte(0xc00011, 0x82); // Tom 0 do PSG, período 2.
        board->writeByte(0xc00011, 0x00);
        board->writeByte(0xc00011, 0x90);
        board->writeByte(0xa00000, 0x04); // INC B
        board->writeByte(0xa00001, 0x18); // JR -3
        board->writeByte(0xa00002, 0xfd);
        board->writeByte(0xa11200, 1);
    }
    for (unsigned i = 0; i < Scheduler::Z80Divider; ++i)
        compare(Scheduler::M68KDivider);
    require(grouped->z80().state().cycles == Scheduler::M68KDivider);

    // O divisor do PSG muda a saída no ciclo 240, entre as bordas
    // 238 e 245 do 68000. Restaura com 15 dos 16 clocks já consumidos.
    compare(238 - 105);
    require(grouped->psg().sample() < 0);
    grouped = single->restoredState(single->saveState());
    compare(Scheduler::M68KDivider);
    require(grouped->psg().sample() > 0);
    compare(VDP::masterCyclesPerLine);
    require(!groupedAudio.empty());

    // Mantém a DMA pendente durante toda a exibição, VBlank e início do quadro seguinte.
    const auto compareFill = [&](unsigned speed, unsigned h40)
    {
        single->reset();
        grouped->reset();
        for (auto *board : {single.get(), grouped.get()})
        {
            board->setM68KClockPercent(speed);
            board->writeWord(0xc00004, 0x8154);
            board->writeWord(0xc00004, 0x8c00 | h40);
            board->writeWord(0xc00004, 0x8f01);
            board->writeWord(0xc00004, 0x9300);
            board->writeWord(0xc00004, 0x9400); // Comprimento zero representa 65536 bytes.
            board->writeWord(0xc00004, 0x9780);
            board->writeWord(0xc00004, 0x4000);
            board->writeWord(0xc00006, 0x0080);
            board->writeWord(0xc00000, 0x5a00);
            require(board->vdp().dmaActive());
        }
        const unsigned activeSlots = h40 ? 18 : 16;
        const unsigned blankSlots = h40 ? 205 : 167;
        const unsigned blankLines = VDP::linesPerFrame - VDP::visibleLines;
        // Os dois primeiros slots iniciam o preenchimento.
        const unsigned afterVisible = 65536 + 2 - activeSlots * VDP::visibleLines;
        compare(VDP::visibleLines * VDP::masterCyclesPerLine - 3);
        require(grouped->vdp().dmaRemaining() == afterVisible);
        grouped = single->restoredState(single->saveState());
        compare(blankLines * VDP::masterCyclesPerLine + 6);
        // A linha de pré-renderização já usa os slots da exibição.
        const unsigned afterBlank = afterVisible - blankSlots * (blankLines - 1) - activeSlots;
        require(grouped->vdp().dmaRemaining() == afterBlank);
        compare(VDP::masterCyclesPerLine);
        require(grouped->vdp().dmaRemaining() == afterBlank - activeSlots);
    };
    for (unsigned speed : {100u, 137u})
        for (unsigned h40 : {0u, 1u})
            compareFill(speed, h40);
}

static void testPendingVdpInterrupts(const std::filesystem::path &directory)
{
    std::vector<std::uint8_t> rom(0x100);
    const auto putWord = [&](unsigned address, std::uint16_t value)
    {
        rom[address] = static_cast<std::uint8_t>(value >> 8);
        rom[address + 1] = static_cast<std::uint8_t>(value);
    };
    putWord(0, 0x00ff);
    putWord(2, 0xff00);
    putWord(6, 0x20);
    putWord(0x20, 0x46fc); // MOVE #$2000,SR
    putWord(0x22, 0x2000);
    putWord(0x24, 0x4a38); // TST.B ($FFFE00).W
    putWord(0x26, 0xfe00);
    putWord(0x28, 0x67fa); // BEQ $24
    putWord(0x2a, 0x33fc); // MOVE.W #$8010,($C00004).L
    putWord(0x2c, 0x8010);
    putWord(0x2e, 0x00c0);
    putWord(0x30, 0x0004);
    putWord(0x32, 0x33fc); // MOVE.W #$8120,($C00004).L
    putWord(0x34, 0x8120);
    putWord(0x36, 0x00c0);
    putWord(0x38, 0x0004);
    putWord(0x3a, 0x60fe); // BRA $3A
    putWord(0x40, 0x5280); // H-INT: ADDQ.L #1,D0
    putWord(0x42, 0x4e73);
    putWord(0x50, 0x7201); // V-INT: MOVEQ #1,D1
    putWord(0x52, 0x4e73);
    putWord(28 * 4 + 2, 0x40);
    putWord(30 * 4 + 2, 0x50);

    const auto path = directory / "board-pending-vdp-interrupts.bin";
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(rom.data()), rom.size());
        require(bool(file));
    }
    auto board = std::make_unique<Board>();
    board->insertCartridge(Cartridge::load(path));
    const auto vblank = VDP::visibleLines * VDP::masterCyclesPerLine;
    while (board->masterCycles() <= vblank + VDP::verticalInterruptCycle)
        board->clock();
    board->writeByte(0xfffe00, 1);

    const auto deadline = vblank + 3000;
    while (board->masterCycles() < deadline && board->m68k().state().pc != 0x32)
        board->clock();
    require(board->m68k().state().pc == 0x32 && board->vdp().interruptLevel() == 4);
    auto restored = board->restoredState(board->saveState());

    for (auto *machine : {board.get(), restored.get()})
    {
        while (machine->masterCycles() < deadline && machine->m68k().state().pc != 0x40)
            machine->clock();
        require(machine->m68k().state().pc == 0x40 && machine->readWord(0xfffefe) == 0x3a);
        require(machine->vdp().registerValue(1) == 0x20 && machine->vdp().interruptLevel() == 4);
        while (machine->masterCycles() < deadline)
            machine->clock();
        require(machine->m68k().state().data[0] == 2 && machine->m68k().state().data[1] == 0);
        require(machine->vdp().interruptLevel() == 0);
    }
}

static void testVdpPortMirrors()
{
    auto board = std::make_unique<Board>();
    require(board->tryWriteWord(0xd00004, 0x8104));
    require(board->vdp().registerValue(1) == 0x04);
    board->writeWord(0xc8ff04, 0x8f02); // Incremento de dois bytes.
    board->writeWord(0xd80004, 0x4000); // Escrita na VRAM a partir de zero.
    board->writeWord(0xc0ff06, 0);

    require(board->tryWriteWord(0xd80002, 0x1234));
    require(board->tryWriteByte(0xc80101, 0x56));
    require(board->tryWriteWord(0xd00000, 0x789a));
    require(board->tryWriteWord(0xc00000, 0xbcde));
    require(!board->tryWriteWord(0xd80000, 0xffff));
    require(board->readByte(0xd80004) & 1); // FIFO cheia.
    for (unsigned i = 0; i < 51; ++i)
        board->clock();
    require(board->vdp().vramByte(2) == 0 && board->vdp().vramByte(3) == 0x56);
    for (unsigned i = 0; i < 512 && !(board->readWord(0xc80104) & 0x0200); ++i)
        board->clock();
    require(board->readWord(0xc80104) & 0x0200);
    require(board->vdp().vramByte(0) == 0x12 && board->vdp().vramByte(1) == 0x34);
    require(board->vdp().vramByte(2) == 0x56 && board->vdp().vramByte(3) == 0x56);

    board->writeWord(0xd00004, 0); // Leitura da VRAM a partir de zero.
    board->writeWord(0xd00006, 0);
    require(board->readWord(0xc80102) == 0x1234);
    for (unsigned cycle = 0; cycle < VDP::masterCyclesPerLine; ++cycle)
        board->clock();
    const auto counter = board->vdp().readHvCounter();
    for (unsigned offset = 8; offset <= 0x0e; offset += 2)
    {
        std::uint16_t word = 0;
        require(board->tryReadWord(0xc00000 + offset, word) && word == counter);
        require(board->readWord(0xd80100 + offset) == counter);
        require(board->readByte(0xc80000 + offset) == std::uint8_t(counter >> 8));
        require(board->readByte(0xc80001 + offset) == std::uint8_t(counter));
    }
}

static void testMemoryPages(const std::filesystem::path &directory)
{
    const auto path = directory / "page-boundaries.bin";
    auto board = std::make_unique<Board>();
    // Troca de cartucho com páginas completas, cauda ímpar e espelhos menores que 64 KiB.
    for (unsigned size : {0x400000u, 0x20003u, 0x10000u, 0x2000u})
    {
        std::vector<std::uint8_t> bytes(size);
        for (unsigned i = 0; i < size; ++i)
            bytes[i] = static_cast<std::uint8_t>((i >> 16) * 7 + i);
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(bytes.data()), bytes.size());
        file.close();
        require(bool(file));
        board->insertCartridge(Cartridge::load(path));
        for (unsigned page = 0; page < 64; ++page)
            for (unsigned offset : {0u, 2u, 0x7ffeu, 0x8000u, 0xfffeu})
            {
                const unsigned address = (page << 16) | offset;
                const auto expected = board->cartridge().readWord(address);
                std::uint16_t value = 0;
                require(board->readWord(address) == expected);
                require(board->tryReadWord(address, value) && value == expected);
                require(board->readByte(address) == expected >> 8);
                require(board->readByte(address + 1) == (expected & 0xff));
                for (unsigned bit = 0; bit < 9; ++bit)
                    board->writeMemory(0x6000, (address >> (15 + bit)) & 1);
                const auto banked = 0x8000 | (address & 0x7fff);
                require(board->readMemory(banked) == expected >> 8);
                require(board->readMemory(banked + 1) == (expected & 0xff));
            }
    }

    board->writeWord(0xfffffe, 0x5ac3);
    board->writeByte(0xe00000, 0x81);
    for (unsigned page = 0xe0; page <= 0xff; ++page)
    {
        const auto address = page << 16;
        require(board->readByte(address) == 0x81);
        require(board->readWord(address + 0xfffe) == 0x5ac3);
        require(board->peekM68KInstructionWord(address + 0xfffe) == 0x5ac3);
    }
    auto restored = board->restoredState(board->saveState());
    board.reset();
    require(restored->readWord(0xe0fffe) == 0x5ac3);
    bool rejected = false;
    try
    {
        std::uint16_t word;
        restored->tryReadWord(0xffffff, word);
    }
    catch (const std::invalid_argument &)
    {
        rejected = true;
    }
    require(rejected);
}

static void testSf004Mapper(const std::filesystem::path &directory)
{
    const auto path = directory / "sf004-test.md";
    std::vector<std::uint8_t> rom(0x200000);
    std::copy_n("SEGA", 4, rom.begin() + 0x100);
    std::copy_n("SF-004", 6, rom.begin() + 0x180);
    for (unsigned bank = 0; bank < 8; ++bank)
        rom[bank * 0x40000] = 0x80 + bank;
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(rom.data()), rom.size());
        require(bool(file));
    }
    auto board = std::make_unique<Board>();
    board->insertCartridge(Cartridge::load(path));
    require(board->readByte(0xa13001) == 0 && board->readWord(0x1c0000) == 0x8000);
    board->writeByte(0x200001, 0x11); // SRAM desabilitada no reset.
    board->writeByte(0x0d01, 0x80);
    require(board->readByte(0x200001) == 0xff);
    board->writeByte(0x206001, 0x42);
    require(board->readWord(0x2f6000) == 0xff42);
    board->writeByte(0x0f01, 0x63);
    require(board->readByte(0xa13005) == 0x60 && board->readWord(0x40000) == 0x8600);
    board->writeByte(0x0e01, 0xc0);
    require(board->readWord(0x40000) == 0x8700 && board->readWord(0x80000) == 0x8000);
    require(board->readByte(0x100000) == 0x82 && board->readWord(0x140000) == board->m68k().state().prefetch[1]);
    const auto state = board->saveState();
    board->writeWord(0x0f00, 0x0010);
    require(board->readWord(0xa13008) == 0x10 && board->readByte(0) == 0x81);
    board->writeByte(0x0e01, 0xa0);
    require(board->cartridge().readByte(0, 0x55) == 0x55);
    board->writeByte(0x0e01, 0x40); // Trava o mapeador até o próximo reset.
    board->writeByte(0x0f01, 0x30);
    require(board->readByte(0) == 0x81);
    board->reset();
    require(board->readByte(0) == 0x80 && board->readByte(0x40000) == 0x80);
    auto restored = board->restoredState(state);
    require(restored->readByte(0) == 0x86 && restored->readByte(0x40000) == 0x87);
    require(restored->readByte(0x206001) == 0x42);
}

static void testRealtecMapper(const std::filesystem::path &directory)
{
    const auto path = directory / "realtec-test.bin";
    std::vector<std::uint8_t> rom(0x80000);
    rom[0x00000] = 0x10;
    rom[0x20000] = 0x20;
    rom[0x40000] = 0x30;
    rom[0x60000] = 0x40;
    rom[0x7e000] = 0x90;
    std::copy_n("SEGA", 4, rom.begin() + 0x7e100);
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(rom.data()), static_cast<std::streamsize>(rom.size()));
        require(bool(file));
    }

    auto board = std::make_unique<Board>();
    board->insertCartridge(Cartridge::load(path));
    require(board->readWord(0) == 0x9000 && board->readByte(0x20000) == 0x90);
    board->writeByte(0x400001, 1); // A via baixa não habilita a ROM do jogo.
    require(board->readByte(0) == 0x90);
    board->writeByte(0x402000, 3);
    board->writeWord(0x404000, 0x0200);
    auto boot = board->restoredState(board->saveState());
    require(boot->readByte(0) == 0x90);
    boot->writeWord(0x400000, 0x0100);
    require(boot->readByte(0) == 0x30 && boot->readByte(0x20000) == 0x30);
    boot->writeByte(0x404000, 1); // O banco já foi travado.
    require(boot->readByte(0) == 0x30);
    auto game = boot->restoredState(boot->saveState());
    require(game->readByte(0) == 0x30);
    game->reset();
    require(game->readByte(0) == 0x90);
    game->writeByte(0x400000, 1);
    require(game->readByte(0) == 0x10 && game->readByte(0x20000) == 0x20);
}

static void testSaveState(const std::filesystem::path &directory, const std::filesystem::path &otherRom)
{
    const auto path = directory / "board-state.bin";
    constexpr unsigned char rom[]{0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x08,
                                  0x52, 0x79, 0x00, 0xe0, 0x00, 0x10, // ADDQ.W #1, ($E00010).L
                                  0x60, 0xf8};                        // BRA.S $8
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(rom), sizeof(rom));
        require(bool(file));
    }
    auto board = std::make_unique<Board>();
    board->setConsoleRegion(ConsoleRegion::Japan);
    board->insertCartridge(Cartridge::load(path));
    require(board->readByte(0xa10001) == 0x20 && board->readWord(0xa10000) == 0x0020);
    {
        // Salva depois de S0/S1 e volta durante outra leitura da fila.
        auto live = board->restoredState(board->saveState());
        const auto nextFetch = [&]
        {
            for (unsigned i = 0; i < 1000; ++i)
            {
                if (!live->clock())
                    continue;
                const auto &p = live->m68k().pins();
                if (p.active && !p.write && !p.phase && p.functionCode == 6)
                    return p.address;
            }
            throw std::runtime_error("Pré-busca não encontrada");
        };
        const auto address = nextFetch();
        auto resumed = live->restoredState(live->saveState());
        for (unsigned i = 0; i < 3 * Scheduler::M68KDivider; ++i)
            require(live->clock() == resumed->clock());
        require(live->saveState() == resumed->saveState());
        std::vector<std::uint8_t> rewind;
        live->captureRewindState(rewind, false, false);
        require(nextFetch() != address);
        live->restoreRewindState(rewind);
        for (unsigned i = 0; i < 1000; ++i)
            require(live->clock() == resumed->clock());
        require(live->saveState() == resumed->saveState());
    }
    constexpr std::uint8_t z80Program[]{0x21, 0x00, 0x01, 0x34, 0x18, 0xfd}; // LD HL,$100; INC (HL); JR $3
    for (unsigned i = 0; i < sizeof(z80Program); ++i)
        board->writeMemory(static_cast<std::uint16_t>(i), z80Program[i]);
    board->writeByte(0xa11200, 1);

    const auto fm = [&](std::uint8_t reg, std::uint8_t data)
    {
        board->writeByte(0xa04000, reg);
        board->writeByte(0xa04001, data);
    };
    fm(0xb0, 0x07);
    fm(0xb4, 0xc0);
    fm(0x3c, 1);
    fm(0x5c, 0x1f);
    fm(0xa4, 0x24);
    fm(0xa0, 0x3b);
    fm(0x28, 0x80);
    fm(0x24, 0xff);
    fm(0x25, 3);
    fm(0x27, 5);
    board->writeByte(0xc00011, 0x86);
    board->writeByte(0xc00011, 0x90);
    board->setSixButtonController(0, true);
    board->setControllerButtons(0, ControllerInput::X);
    board->writeByte(0xa10009, 0x40);
    board->writeByte(0xa10003, 0x40);

    for (unsigned cycle = 0; cycle < 1155; ++cycle)
        board->clock();
    for (unsigned cycle = 0; cycle < 1000 &&
                             (!board->m68k().pins().addressStrobe || board->z80().instructionBoundary());
         ++cycle)
        board->clock();
    require(board->m68k().pins().addressStrobe && !board->z80().instructionBoundary());
    require(board->readWord(0xe00010) > 0 && board->readMemory(0x100) > 0);
    board->writeWord(0xc00004, 0x8104);
    board->writeWord(0xc00004, 0x8f02);
    board->writeWord(0xc00004, 0x4000);
    board->writeWord(0xc00004, 0);
    require(board->tryWriteWord(0xc00000, 0x1234));
    require(board->tryWriteWord(0xc00000, 0x5678));

    std::vector<float> originalAudio, restoredAudio;
    board->takeAudio(originalAudio);
    const auto saved = board->saveState();
    auto restored = board->restoredState(saved);
    require(restored->consoleRegion() == ConsoleRegion::Japan && restored->readByte(0xa10001) == 0x20);
    require(board->psg().sample() != 0 && restored->psg().sample() == board->psg().sample());
    require(restored->saveState() == saved);
    require(restored->vdp().filteredPixels() == board->vdp().filteredPixels());
    for (unsigned cycle = 0; cycle < 25000; ++cycle)
    {
        require(restored->clock() == board->clock());
        require(restored->ym2612().sample() == board->ym2612().sample());
    }
    board->takeAudio(originalAudio);
    restored->takeAudio(restoredAudio);
    require(!originalAudio.empty() && restoredAudio == originalAudio);
    require(restored->saveState() == board->saveState());
    require(restored->vdp().vramByte(0) == 0x12 && restored->vdp().vramByte(3) == 0x78);

    restored->setM68KClockPercent(137);
    const auto normalCpuCycles = board->m68k().state().cycles;
    const auto fastCpuCycles = restored->m68k().state().cycles;
    for (unsigned cycle = 0; cycle < 14003; ++cycle)
    {
        board->clock();
        restored->clock();
        require(restored->ym2612().sample() == board->ym2612().sample());
    }
    require(restored->m68k().state().cycles - fastCpuCycles > board->m68k().state().cycles - normalCpuCycles);
    require(restored->z80().state().cycles == board->z80().state().cycles);
    require(restored->vdp().line() == board->vdp().line() &&
            restored->vdp().cycleInLine() == board->vdp().cycleInLine());
    board->takeAudio(originalAudio);
    restored->takeAudio(restoredAudio);
    require(!originalAudio.empty() && restoredAudio == originalAudio);

    auto fastReplay = restored->restoredState(restored->saveState());
    for (unsigned cycle = 0; cycle < 701; ++cycle)
        require(fastReplay->clock() == restored->clock());
    require(fastReplay->saveState() == restored->saveState());

    const auto rejects = [](const Board &active, const std::vector<std::uint8_t> &data)
    {
        try
        {
            active.restoredState(data);
        }
        catch (const std::runtime_error &)
        {
            return true;
        }
        return false;
    };
    auto damaged = saved;
    damaged[damaged.size() / 2] ^= 1;
    require(rejects(*board, damaged));
    // O checksum deve ser válido para que o teste alcance a verificação de versão.
    for (unsigned version : {13u, 15u})
    {
        auto incompatible = saved;
        incompatible[4] = static_cast<std::uint8_t>(version);
        const auto size = incompatible.size() - sizeof(std::uint64_t);
        const auto checksum = R2MEGA::Common::fnv1a64(incompatible.data(), size);
        for (unsigned i = 0; i < sizeof(checksum); ++i)
            incompatible[size + i] = static_cast<std::uint8_t>(checksum >> (8 * i));
        require(rejects(*board, incompatible));
    }
    const auto cycles = board->masterCycles();
    require(rejects(*board, {saved.begin(), saved.begin() + 10}));
    require(board->masterCycles() == cycles);
    board->insertCartridge(Cartridge::load(otherRom));
    require(rejects(*board, saved));
}

int main(int argc, char **argv)
{
    require(argc == 2);
    const auto directory = std::filesystem::path(argv[1]);
    std::filesystem::create_directories(directory);
    const auto path = directory / "board-reset.bin";
    const std::vector<unsigned char> rom{0x00, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x08,
                                         0x4e, 0x71, 0x42, 0x54, // NOP; CLR.W (A4), com A4 em zero.
                                         0x4e, 0x71, 0x4e, 0x71};
    {
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(rom.data()), rom.size());
        require(bool(file));
    }

    testSaveState(directory, path);
    testVdpPortMirrors();
    testPendingVdpInterrupts(directory);
    testMemoryPages(directory);
    testSf004Mapper(directory);
    testRealtecMapper(directory);

    auto boardStorage = std::make_unique<Board>();
    Board &board = *boardStorage;
    require(board.masterCycles() == 0 && !board.m68k().resetVectorsLoaded());
    for (unsigned i = 0; i < 14; ++i)
        board.clock();
    require(board.masterCycles() == 14 && board.m68k().state().cycles == 2);
    board.insertCartridge(Cartridge::load(path));
    require(board.masterCycles() == 0 && !board.m68k().resetVectorsLoaded());
    require(board.tryWriteByte(1, 0x5a));
    require(board.readByte(0) == 0 && board.readWord(0) == 0x00ff);
    require(board.readByte(0xa04000) == 0 && board.readWord(0xa04000) == 0);
    board.writeByte(0xa04000, 0x22);
    board.writeByte(0xa04001, 0x5a);
    board.writeByte(0xa04002, 0x33);
    board.writeByte(0xa04003, 0xa5);
    require(board.ym2612().registerValue(0, 0x22) == 0x5a &&
            board.ym2612().registerValue(1, 0x33) == 0xa5);
    require(board.readMemory(0x4000) == 0x80 && board.readWord(0xa04000) == 0x8080 &&
            board.readByte(0xa05000) == 0x80 && board.readByte(0xa04001) == 0);
    board.writeMemory(0x4000, 0x44);
    board.writeMemory(0x4001, 0x66);
    require(board.ym2612().registerValue(0, 0x44) == 0x66);
    require(board.readWord(2) == 0xff00);
    require(board.readWord(0xa10000) == 0x00a0);
    require(board.tryWriteWord(0xa11000, 0)); // Seleciona o modo ROM na inicialização de Lotus II.
    require(board.tryWriteByte(0xa11000, 0) && board.tryWriteByte(0xa11001, 0));
    require(board.readWord(0xc00004) == 0x0208);
    require(board.readWord(0xc00006) == 0x0208);
    require(board.readByte(0xc00004) == 0x02 && board.readByte(0xc00005) == 8);
    {
        auto counterBoard = std::make_unique<Board>();
        require(counterBoard->readWord(0xc00008) == 0x008c);
        for (unsigned i = 0; i < 20; ++i)
            counterBoard->clock();
        require(counterBoard->readWord(0xc00008) == 0x008d &&
                counterBoard->readByte(0xc00008) == 0 &&
                counterBoard->readByte(0xc00009) == 0x8d);
        // Turrican inicializa a porta de controle com MOVE.B. O VDP recebe o byte nas duas vias.
        require(counterBoard->tryWriteByte(0xc00004, 0x80));
        require(counterBoard->vdp().registerValue(0) == 0x80);
        counterBoard->writeByte(0xc00007, 0x81);
        require(counterBoard->vdp().registerValue(1) == 0x81);
        counterBoard->writeWord(0xc00004, 0x8000);
        counterBoard->writeWord(0xc00004, 0x8104);
        counterBoard->writeWord(0xc00004, 0x8f02);
        counterBoard->writeWord(0xc00004, 0x4000);
        counterBoard->writeWord(0xc00004, 0);
        for (unsigned i = 0; i < 3; ++i)
            require(counterBoard->tryWriteWord(0xc00000, std::uint16_t(0x2000 + i)));
        require(counterBoard->tryWriteByte(0xc00003, 0x47));
        require(!counterBoard->tryWriteWord(0xc00000, 0x9999));
        require(!counterBoard->tryWriteByte(0xc00000, 0x99) && counterBoard->vdp().dataAddress() == 8);
        require((counterBoard->readWord(0xc00004) & 0x0300) == 0x0100);
        for (unsigned i = 0; i < 512 && (counterBoard->readWord(0xc00004) & 0x0100); ++i)
            counterBoard->clock();
        require(counterBoard->tryWriteByte(0xc00000, 0x53));
        for (unsigned i = 0; i < 512 && !(counterBoard->readWord(0xc00004) & 0x0200); ++i)
            counterBoard->clock();
        require(counterBoard->readWord(0xc00004) & 0x0200);
        require(counterBoard->vdp().vramByte(6) == 0x47 && counterBoard->vdp().vramByte(7) == 0x47);
        require(counterBoard->vdp().vramByte(8) == 0x53 && counterBoard->vdp().vramByte(9) == 0x53);
        counterBoard->writeByte(0xc00002, 0x66);
        require(counterBoard->vdp().vramByte(10) == 0x66 && counterBoard->vdp().vramByte(11) == 0x66);

        counterBoard->writeWord(0xc00004, 0x8114); // Habilita DMA.
        counterBoard->writeWord(0xc00004, 0x8f01); // Incremento de um byte.
        counterBoard->writeWord(0xc00004, 0x9304);
        counterBoard->writeWord(0xc00004, 0x9400);
        counterBoard->writeWord(0xc00004, 0x9780); // DMA Fill.
        counterBoard->writeWord(0xc00004, 0x4100);
        counterBoard->writeWord(0xc00004, 0x0080);
        require(counterBoard->tryWriteByte(0xc00000, 0x5a) && counterBoard->vdp().dmaActive());
        for (unsigned i = 0; i < 512 && counterBoard->vdp().dmaActive(); ++i)
            counterBoard->clock();
        require(!counterBoard->vdp().dmaActive());
        require(counterBoard->vdp().vramByte(0x103) == 0x5a &&
                counterBoard->vdp().vramByte(0x104) == 0 &&
                counterBoard->vdp().vramByte(0x105) == 0x5a);
    }
    {
        auto interruptBoard = std::make_unique<Board>();
        interruptBoard->writeWord(0xc00004, 0x8010); // IE1 solicita H-INT de nível 4.
        for (unsigned i = 0; i <= VDP::horizontalInterruptCycle; ++i)
            interruptBoard->clock();
        require(interruptBoard->vdp().interruptLevel() == 4);
        M68KInterruptResponse response;
        require(interruptBoard->tryAcknowledgeInterrupt(4, response));
        require(response.kind == M68KInterruptResponse::Kind::Autovector &&
                interruptBoard->vdp().interruptLevel() == 0);
    }
    board.writeWord(0xc00004, 0x8104);
    board.writeWord(0xc00004, 0x8f02); // Incremento automático de dois bytes.
    board.writeWord(0xc00004, 0xc000); // Endereço zero da CRAM.
    board.writeWord(0xc00006, 0x0000);
    board.writeWord(0xc00000, 0x00e0);
    require(board.vdp().cramWord(0) == 0x00e0);
    board.writeWord(0xc00004, 0x0000); // Leitura da VRAM.
    board.writeWord(0xc00004, 0x0000);
    require(board.readWord(0xc00002) == 0);
    require(board.readWord(0xa10008) == 0 && board.readWord(0xa1000c) == 0);
    require(board.readByte(0xa10003) == 0x7f);
    board.writeWord(0xa10008, 0x0040); // TH da porta 1 como saída.
    board.writeByte(0xa10003, 0);
    require(board.readWord(0xa10008) == 0x0040 && board.readByte(0xa10003) == 0x33);
    board.writeByte(0xa10008, 0xff); // Byte alto da palavra não altera o registrador.
    require(board.readWord(0xa10008) == 0x0040);
    board.writeWord(0xa10008, 0); // Devolve TH ao estado de entrada.
    require(board.readByte(0xa10003) == 0x73);
    for (unsigned i = 0; i < 279; ++i)
        board.clock();
    require(board.readByte(0xa10003) == 0x7f);
    require(board.m68k().resetVectorsLoaded() && !board.m68k().resetComplete() && board.m68k().state().cycles == 39);
    board.clock();
    require(board.m68k().resetComplete() && board.m68k().state().cycles == 40);
    require(board.m68k().state().address[7] == 0x00ffff00);
    require(board.m68k().state().pc == 8);

    board.writeWord(0xa10008, 0x0040);
    board.writeWord(0xa10008, 0); // Usa o tempo atual também em escritas de palavra.
    require(board.readWord(0xa10002) == 0x0073);

    require(board.m68k().state().prefetch[0] == 0x4e71);
    for (unsigned i = 0; i < 28; ++i)
        board.clock();
    require(board.m68k().state().pc == 10 && board.m68k().state().instructions == 1);

    for (unsigned i = 0; i < 12 * Scheduler::M68KDivider; ++i)
        board.clock();
    require(board.m68k().state().pc == 12 && board.m68k().state().instructions == 2);
    require(board.readWord(0) == 0x00ff && board.m68k().lastException().serial == 0);

    board.writeByte(0xff0000, 0x5a);
    board.writeByte(0xa00000, 0x5a);
    board.reset();
    require(board.masterCycles() == 0 && !board.m68k().resetVectorsLoaded());
    require(board.readWord(0xff0000) == 0 && board.readByte(0xa00000) == 0);
    require(board.vdp().cramWord(0) == 0 && board.ym2612().registerValue(0, 0x22) == 0);
    for (unsigned i = 0; i < 40 * Scheduler::M68KDivider; ++i)
        board.clock();
    require(board.m68k().resetComplete() && board.m68k().state().pc == 8 &&
            board.m68k().state().prefetch[0] == 0x4e71);

    board.writeWord(0xff0000, 0x1234);
    require(board.readByte(0xe00000) == 0x12 && board.readByte(0xffffff) == 0);
    require(board.readWord(0xe10000) == 0x1234);
    board.writeByte(0xffffff, 0x56);
    require(board.readByte(0xefffff) == 0x56);
    bool rejected = false;
    try
    {
        board.readWord(0xff0001);
    }
    catch (const std::invalid_argument &)
    {
        rejected = true;
    }
    require(rejected);
    const auto prefetchedWord = board.m68k().state().prefetch[1];
    require(board.readWord(0x400000) == prefetchedWord);
    require(board.readByte(0x41586d) == std::uint8_t(prefetchedWord));
    require(board.readByte(0x7ffffe) == std::uint8_t(prefetchedWord >> 8));
    require(board.readByte(0xa10020) == std::uint8_t(prefetchedWord >> 8));
    require(board.readWord(0xa100fe) == prefetchedWord);
    require(board.readByte(0xa100ff) == std::uint8_t(prefetchedWord));
    board.writeWord(0xa100fe, 0xffff);
    require(board.readWord(0xa100fe) == prefetchedWord);
    board.writeByte(0xb8000c, 0xff);
    board.writeWord(0xb9fffe, 0xffff);
    require(board.readByte(0xb8000c) == 0);
    require(board.readWord(0xb9fffe) == 0);
    rejected = false;
    try
    {
        board.readByte(0x800000);
    }
    catch (const std::logic_error &)
    {
        rejected = true;
    }
    require(rejected);

    const auto memoryPath = directory / "board-memory.bin";
    const std::vector<unsigned char> memoryRom{
        0, 0, 0, 0, 0, 0, 0, 8,
        0x41, 0xf8, 0xff, 0x00, // LEA $FF00.W,A0
        0x70, 0x34,             // MOVEQ #$34,D0
        0x30, 0x80,             // MOVE.W D0,(A0)
        0x32, 0x10,             // MOVE.W (A0),D1
        0x4e, 0x71, 0x4e, 0x71, 0x4e, 0x71};
    {
        std::ofstream file(memoryPath, std::ios::binary);
        file.write(reinterpret_cast<const char *>(memoryRom.data()), memoryRom.size());
        require(bool(file));
    }
    auto memoryBoardStorage = std::make_unique<Board>();
    Board &memoryBoard = *memoryBoardStorage;
    memoryBoard.insertCartridge(Cartridge::load(memoryPath));
    for (unsigned i = 0; i < 68 * 7; ++i)
        memoryBoard.clock();
    require(memoryBoard.m68k().state().cycles == 68 && memoryBoard.m68k().state().pc == 18);
    require(memoryBoard.readWord(0xe0ff00) == 0x34 && memoryBoard.m68k().state().data[1] == 0x34);

    const auto longPath = directory / "board-long.bin";
    const std::vector<unsigned char> longRom{
        0, 0, 0, 0, 0, 0, 0, 8,
        0x41, 0xf8, 0xff, 0x00, // LEA $FF00.W,A0
        0x70, 0xff, 0x50, 0x80, // MOVEQ #-1,D0; ADDQ.L #8,D0
        0x20, 0x80, 0x22, 0x10, // MOVE.L D0,(A0); MOVE.L (A0),D1
        0x4e, 0x71, 0x4e, 0x71, 0x4e, 0x71};
    {
        std::ofstream file(longPath, std::ios::binary);
        file.write(reinterpret_cast<const char *>(longRom.data()), longRom.size());
        require(bool(file));
    }
    auto longBoardStorage = std::make_unique<Board>();
    Board &longBoard = *longBoardStorage;
    longBoard.insertCartridge(Cartridge::load(longPath));
    for (unsigned i = 0; i < 84 * 7; ++i)
        longBoard.clock();
    require(longBoard.m68k().state().pc == 20 && longBoard.m68k().state().data[1] == 7);
    require(longBoard.readWord(0xe0ff00) == 0 && longBoard.readWord(0xe0ff02) == 7);

    const auto interruptPath = directory / "board-interrupt.bin";
    std::vector<unsigned char> interruptRom(0x100);
    const auto putWord = [&](unsigned address, std::uint16_t value)
    {
        interruptRom[address] = static_cast<unsigned char>(value >> 8);
        interruptRom[address + 1] = static_cast<unsigned char>(value);
    };
    putWord(0, 0x00ff);
    putWord(2, 0xff00); // SSP na Work RAM.
    putWord(4, 0);
    putWord(6, 8); // PC inicial.
    putWord(8, 0x4e73);
    putWord(10, 0x4e71); // RTE prepara SR com máscara zero.
    putWord(0x20, 0x4e71);
    putWord(0x22, 0x4e71);
    putWord(0x24, 0x4e71);
    putWord(0x30, 0x4e73); // Tratador: RTE.
    putWord(28 * 4, 0);
    putWord(28 * 4 + 2, 0x30); // Autovetor de nível 4.
    {
        std::ofstream file(interruptPath, std::ios::binary);
        file.write(reinterpret_cast<const char *>(interruptRom.data()), interruptRom.size());
        require(bool(file));
    }
    auto interruptBoardStorage = std::make_unique<Board>();
    Board &interruptBoard = *interruptBoardStorage;
    interruptBoard.insertCartridge(Cartridge::load(interruptPath));
    interruptBoard.writeWord(0xffff00, 0x2000);
    interruptBoard.writeWord(0xffff02, 0);
    interruptBoard.writeWord(0xffff04, 0x20);
    for (unsigned i = 0; i < 60 * 7; ++i)
        interruptBoard.clock();
    require(interruptBoard.m68k().state().pc == 0x20);
    interruptBoard.setM68KInterruptLevel(4);
    for (unsigned i = 0; i < 44 * 7; ++i)
        interruptBoard.clock();
    require(interruptBoard.m68k().state().pc == 0x30 &&
            interruptBoard.m68k().state().sr == 0x2400);
    require(interruptBoard.readWord(0xffff00) == 0x2000 &&
            interruptBoard.readWord(0xffff04) == 0x20);
    interruptBoard.setM68KInterruptLevel(0);
    for (unsigned i = 0; i < 20 * 7; ++i)
        interruptBoard.clock();
    require(interruptBoard.m68k().state().pc == 0x20 &&
            interruptBoard.m68k().state().sr == 0x2000);

    const auto verticalPath = directory / "board-vertical-interrupt.bin";
    std::vector<unsigned char> verticalRom(0x100);
    const auto putVerticalWord = [&](unsigned address, std::uint16_t value)
    {
        verticalRom[address] = static_cast<unsigned char>(value >> 8);
        verticalRom[address + 1] = static_cast<unsigned char>(value);
    };
    putVerticalWord(0, 0x00ff);
    putVerticalWord(2, 0xff00); // SSP na Work RAM.
    putVerticalWord(6, 8);      // O RTE inicial restaura SR e PC da pilha.
    putVerticalWord(8, 0x4e73);
    putVerticalWord(0x20, 0x60fe); // Aguarda a interrupção em um laço.
    putVerticalWord(0x40, 0x7001); // Tratador vertical: MOVEQ #1,D0.
    putVerticalWord(0x42, 0x4e73);
    putVerticalWord(30 * 4, 0);
    putVerticalWord(30 * 4 + 2, 0x40); // Autovetor de nível 6.
    {
        std::ofstream file(verticalPath, std::ios::binary);
        file.write(reinterpret_cast<const char *>(verticalRom.data()), verticalRom.size());
        require(bool(file));
    }
    auto verticalBoard = std::make_unique<Board>();
    verticalBoard->insertCartridge(Cartridge::load(verticalPath));
    verticalBoard->writeWord(0xffff00, 0x2000);
    verticalBoard->writeWord(0xffff02, 0);
    verticalBoard->writeWord(0xffff04, 0x20);
    verticalBoard->writeWord(0xc00004, 0x8120);
    const auto deadline = VDP::visibleLines * VDP::masterCyclesPerLine + 2000;
    while (verticalBoard->masterCycles() < deadline && verticalBoard->m68k().state().data[0] != 1)
        verticalBoard->clock();
    require(verticalBoard->m68k().state().data[0] == 1 && verticalBoard->vdp().interruptLevel() == 0);

    const auto dmaPath = directory / "board-dma.bin";
    std::vector<unsigned char> dmaRom(0x100);
    dmaRom[3] = 0x80;
    dmaRom[7] = 8;
    dmaRom[8] = 0x60;
    dmaRom[9] = 0xfe; // BRA para si mesmo.
    dmaRom[10] = 0x4e;
    dmaRom[11] = 0x71; // NOP vem no pré-fetch, mas não é executado.
    dmaRom[0x40] = 0x12;
    dmaRom[0x41] = 0x34;
    dmaRom[0x42] = 0x56;
    dmaRom[0x43] = 0x78;
    dmaRom[0x44] = 0x00;
    dmaRom[0x45] = 0x0e; // Vermelho na entrada zero da CRAM.
    dmaRom[0x46] = 0x00;
    dmaRom[0x47] = 0xe0; // Verde.
    dmaRom[0x48] = 0x0e;
    dmaRom[0x49] = 0x00; // Azul.
    {
        std::ofstream file(dmaPath, std::ios::binary);
        file.write(reinterpret_cast<const char *>(dmaRom.data()), dmaRom.size());
        require(bool(file));
    }
    testAdvanceToM68KEdge(dmaPath);
    testInterruptPrediction(dmaPath);
    auto dmaBoardStorage = std::make_unique<Board>();
    Board &dmaBoard = *dmaBoardStorage;
    dmaBoard.insertCartridge(Cartridge::load(dmaPath));
    dmaBoard.writeWord(0xc00004, 0x8114); // Habilita DMA.
    dmaBoard.writeWord(0xc00004, 0x8f02); // Incremento de dois bytes.
    dmaBoard.writeWord(0xc00004, 0x9302); // Duas palavras.
    dmaBoard.writeWord(0xc00004, 0x9400);
    dmaBoard.writeWord(0xc00004, 0x9520); // Origem: $000040.
    dmaBoard.writeWord(0xc00004, 0x9600);
    dmaBoard.writeWord(0xc00004, 0x9700);
    dmaBoard.writeWord(0xc00004, 0x4000); // Destino: VRAM $0000.
    dmaBoard.writeWord(0xc00006, 0x0080);
    require(dmaBoard.vdp().dmaBlocksM68K());
    for (unsigned i = 0; i < 100 && dmaBoard.vdp().dmaActive(); ++i)
    {
        const auto cpuCycles = dmaBoard.m68k().state().cycles;
        dmaBoard.clock();
        if (dmaBoard.vdp().dmaActive())
            require(dmaBoard.m68k().state().cycles == cpuCycles);
    }
    require(!dmaBoard.vdp().dmaBlocksM68K() && dmaBoard.vdp().vramByte(0) == 0);
    require(dmaBoard.vdp().vramByte(1) == 0x34 && dmaBoard.vdp().dmaRemaining() == 0);
    const auto releasedCycles = dmaBoard.m68k().state().cycles;
    for (unsigned i = 0; i < 10; ++i)
        dmaBoard.clock();
    require(dmaBoard.m68k().state().cycles > releasedCycles && dmaBoard.vdp().vramByte(0) == 0);
    for (unsigned i = 0; i < 80 && !(dmaBoard.readWord(0xc00004) & 0x0200); ++i)
        dmaBoard.clock();
    require(dmaBoard.vdp().vramByte(0) == 0x12 && dmaBoard.vdp().vramByte(1) == 0x34);
    require(dmaBoard.vdp().vramByte(2) == 0x56 && dmaBoard.vdp().vramByte(3) == 0x78);
    dmaBoard.writeWord(0xc00004, 0x4004); // Escrita na VRAM $0004.
    dmaBoard.writeWord(0xc00006, 0x0000);
    require(dmaBoard.tryWriteWord(0xc00000, 0xabcd));
    dmaBoard.writeWord(0xc00004, 0x0004); // Leitura da mesma palavra com a escrita ainda na fila.
    dmaBoard.writeWord(0xc00006, 0x0000);
    std::uint16_t vramRead = 0;
    require(!dmaBoard.tryReadWord(0xc80002, vramRead)); // Espelho da porta de dados.
    require(vramRead == 0 && dmaBoard.vdp().dataAddress() == 4);
    bool vramReadReady = false;
    for (unsigned i = 0; i < VDP::masterCyclesPerLine && !vramReadReady; ++i)
    {
        dmaBoard.clock();
        vramReadReady = dmaBoard.tryReadWord(0xc80002, vramRead);
    }
    require(vramReadReady && vramRead == 0xabcd && dmaBoard.vdp().dataAddress() == 6);
    dmaBoard.writeWord(0xc00004, 0x4000); // Limpa o padrão zero antes do teste de fundo.
    dmaBoard.writeWord(0xc00004, 0x0000);
    dmaBoard.writeWord(0xc00000, 0);
    dmaBoard.writeWord(0xc00000, 0);
    dmaBoard.writeWord(0xc00004, 0x8154); // DMA e exibição habilitadas.
    dmaBoard.writeWord(0xc00004, 0x9301);
    dmaBoard.writeWord(0xc00004, 0x9400);
    dmaBoard.writeWord(0xc00004, 0x9522); // Origem: cor em $000044.
    dmaBoard.writeWord(0xc00004, 0x9600);
    dmaBoard.writeWord(0xc00004, 0x9700);
    dmaBoard.writeWord(0xc00004, 0xc000); // Destino: CRAM, entrada zero.
    dmaBoard.writeWord(0xc00006, 0x0080);
    while (dmaBoard.vdp().frame() == 0)
        dmaBoard.clock();
    require(dmaBoard.vdp().cramWord(0) == 0x000e);
    require(dmaBoard.vdp().pixels().front() == 0xfffc0000);
    require(dmaBoard.vdp().pixels()[(VDP::height - 1) * VDP::width + VDP::h32Width - 1] == 0xfffc0000);
    const auto dmaColor = [&](std::uint8_t sourceWord)
    {
        dmaBoard.writeWord(0xc00004, 0x9301);
        dmaBoard.writeWord(0xc00004, 0x9400);
        dmaBoard.writeWord(0xc00004, 0x9500 | sourceWord);
        dmaBoard.writeWord(0xc00004, 0x9600);
        dmaBoard.writeWord(0xc00004, 0x9700);
        dmaBoard.writeWord(0xc00004, 0xc000);
        dmaBoard.writeWord(0xc00006, 0x0080);
    };
    while (dmaBoard.vdp().line() < 74)
        dmaBoard.clock();
    dmaColor(0x23); // Verde a partir da linha 74.
    while (dmaBoard.vdp().line() < 148)
        dmaBoard.clock();
    dmaColor(0x24); // Azul a partir da linha 148.
    while (dmaBoard.vdp().frame() == 1)
        dmaBoard.clock();
    require(dmaBoard.vdp().pixels()[0] == 0xfffc0000);
    require(dmaBoard.vdp().pixels()[100 * VDP::width] == 0xff00fc00);
    require(dmaBoard.vdp().pixels()[200 * VDP::width] == 0xff0000fc);
    {
        const auto busStatusPath = directory / "board-bus-status.bin";
        const std::uint8_t busStatusRom[]{
            0, 0, 0, 0, 0, 0, 0, 8,
            0x08, 0x39, 0x00, 0x00, 0x00, 0xa1, 0x11, 0x00, // BTST #0,$A11100.L
            0x67, 0xf6,                                     // BEQ.S volta ao BTST até o bit ficar em 1.
            0x70, 0x01,                                     // MOVEQ #1,D0
            0x60, 0xfe, 0x4e, 0x71};                        // BRA.S para si mesmo; NOP para pré-busca.
        {
            std::ofstream file(busStatusPath, std::ios::binary);
            file.write(reinterpret_cast<const char *>(busStatusRom), sizeof(busStatusRom));
            require(bool(file));
        }
        auto busStatusBoard = std::make_unique<Board>();
        busStatusBoard->insertCartridge(Cartridge::load(busStatusPath));
        for (unsigned i = 0; i < 128 * Scheduler::M68KDivider; ++i)
            busStatusBoard->clock();
        require(busStatusBoard->m68k().state().data[0] == 1);
    }
    auto z80Board = std::make_unique<Board>();
    z80Board->insertCartridge(Cartridge::load(dmaPath));
    require(z80Board->readWord(0xa11100) == 0x0100 && z80Board->z80().state().cycles == 0);
    z80Board->writeWord(0xa11100, 0x0100); // BUSREQ com RESET ativo ainda não sinaliza BUSACK.
    require(z80Board->readByte(0xa11100) == 1);
    z80Board->writeWord(0xa11100, 0);
    z80Board->writeWord(0xa00000, 0x7600); // A palavra escreve o byte alto na RAM do Z80.
    require(z80Board->readMemory(0) == 0x76 && z80Board->readWord(0xa00000) == 0x7676);
    z80Board->writeByte(0xa11200, 1); // Libera RESET; o Z80 passa a executar.
    for (unsigned i = 0; i < 15; ++i)
        z80Board->clock();
    require(z80Board->z80().state().cycles == 1 && z80Board->readWord(0xa11100) == 0x0100);
    z80Board->writeWord(0xa11100, 0x0100);
    require(z80Board->readWord(0xa11100) == 0x0100); // Ainda termina o M-cycle atual.
    for (unsigned i = 0; i < 60; ++i)
        z80Board->clock();
    require(z80Board->readWord(0xa11100) == 0);
    z80Board->writeByte(0xa00001, 0x12);
    require(z80Board->readMemory(1) == 0x12);
    for (unsigned i = 0; i < 256 && !z80Board->m68k().resetComplete(); ++i)
        z80Board->clock();
    require(z80Board->m68k().resetComplete());
    z80Board->writeWord(0xa11100, 0);
    constexpr std::uint16_t openBus = 0x4e71;
    require(z80Board->readWord(0xa11200) == openBus);
    require(z80Board->readByte(0xa11200) == 0x4e && z80Board->readByte(0xa11201) == 0x71);
    require(z80Board->readWord(0xa11100) == (openBus | 0x0100));
    require(z80Board->readByte(0xa11100) == 0x4f && z80Board->readByte(0xa11101) == 0x71);
    require(z80Board->readWord(0xa00000) == openBus);
    require(z80Board->readByte(0xa00000) == std::uint8_t(openBus >> 8));
    require(z80Board->readByte(0xa00001) == std::uint8_t(openBus));
    z80Board->writeWord(0xa00000, 0x9900);
    z80Board->writeByte(0xa00001, 0x99);
    require(z80Board->readMemory(0) == 0x76 && z80Board->readMemory(1) == 0x12);
    z80Board->writeMemory(0x5000, 0x22);
    z80Board->writeMemory(0x5001, 0x08);
    require(z80Board->readMemory(0x5000) == 0x80 && z80Board->ym2612().registerValue(0, 0x22) == 8);
    z80Board->writeWord(0xa11200, 0); // RESET mantém o bit de status em 1.
    require(z80Board->readWord(0xa11200) == openBus);
    require(z80Board->readWord(0xa11100) == (openBus | 0x0100) && z80Board->z80().state().cycles == 0);
    require(z80Board->readByte(0xa11100) == 0x4f && z80Board->readByte(0xa11101) == 0x71);
    require(z80Board->readMemory(0x4000) == 0 && z80Board->ym2612().registerValue(0, 0x22) == 0);
    z80Board->writeByte(0xc00011, 0x82); // O 68000 escreve o PSG pelo byte ímpar.
    z80Board->writeByte(0xc00013, 0x00);
    z80Board->writeWord(0xc00010, 0x0090); // A palavra usa o byte baixo.
    require(z80Board->psg().registerValue(0) == 2);
    require(z80Board->psg().registerValue(1) == 0);
    z80Board->writeMemory(0x7f11, 0x9f); // O Z80 também alcança o PSG.
    require(z80Board->psg().registerValue(1) == 15);
    // Banco $C00000: o endereço $8011 do Z80 alcança a porta PSG do 68000.
    for (unsigned bit = 0; bit < 9; ++bit)
        z80Board->writeMemory(0x6000, std::uint8_t((0x180 >> bit) & 1));
    z80Board->writeMemory(0x8010, 0x91); // O byte par não altera o PSG.
    require(z80Board->psg().registerValue(1) == 15);
    z80Board->writeMemory(0x8011, 0x93);
    require(z80Board->psg().registerValue(1) == 3);
    z80Board->insertCartridge(Cartridge::load(dmaPath));
    z80Board->writeByte(0xc00011, 0x82);
    z80Board->writeByte(0xc00011, 0x00);
    z80Board->writeByte(0xc00011, 0x90);
    require(z80Board->psg().sample() < 0);
    for (unsigned i = 0; i < 240; ++i)
        z80Board->clock(); // O divisor mestre/15 fornece 16 entradas ao PSG.
    require(z80Board->psg().sample() > 0);
    require(z80Board->readMemory(0x8000) == dmaRom[0]); // Banco inicial: ROM na origem.
    // A faixa sem dispositivo não interfere na seleção de banco.
    z80Board->writeMemory(0x678f, 1);
    require(z80Board->readMemory(0x6100) == 0xff && z80Board->readMemory(0x678f) == 0xff &&
            z80Board->readMemory(0x7eff) == 0xff && z80Board->readMemory(0x8000) == dmaRom[0]);
    for (unsigned bit = 0; bit < 9; ++bit)
        z80Board->writeMemory(0x6000, std::uint8_t((0x1fe >> bit) & 1));
    z80Board->writeByte(0xff0000, 0x5a);
    require(z80Board->readMemory(0x6000) == 0xff && z80Board->readMemory(0x60ff) == 0xff);
    require(z80Board->readMemory(0x8000) == 0x5a); // Banco $FF0000: Work RAM.
    z80Board->writeMemory(0x8001, 0x3c);
    require(z80Board->readByte(0xff0001) == 0x3c);
    z80Board->insertCartridge(Cartridge::load(dmaPath));
    require(z80Board->readMemory(0x8000) == dmaRom[0]); // Inserir cartucho reinicia o banco.
    for (unsigned bit = 0; bit < 9; ++bit)
        z80Board->writeWord(0xa06000, std::uint16_t(((0x1fe >> bit) & 1) << 8));
    z80Board->writeByte(0xff0000, 0x76);
    require(z80Board->readMemory(0x8000) == 0x76); // O 68000 também programa o banco.

    {
        std::vector<unsigned char> acclaimRom(0x400000);
        const std::string_view console = "SEGA MEGA DRIVE";
        std::copy(console.begin(), console.end(), acclaimRom.begin() + 0x100);
        acclaimRom[0x200000] = 0x12;
        acclaimRom[0x200001] = 0x34;
        acclaimRom[0x2fffff] = 0x56;
        acclaimRom[0x300000] = 0x78;
        const auto insertAcclaim = [&](std::string_view product, const char *filename)
        {
            std::copy(product.begin(), product.end(), acclaimRom.begin() + 0x180);
            const auto path = directory / filename;
            std::ofstream file(path, std::ios::binary);
            file.write(reinterpret_cast<const char *>(acclaimRom.data()), acclaimRom.size());
            file.close();
            require(bool(file));
            board.insertCartridge(Cartridge::load(path));
        };
        insertAcclaim("GM T-81406 -00", "board-acclaim-eeprom.bin");

        const auto clock = [&](bool high)
        { board.writeByte(0x200000, high); };
        const auto data = [&](bool high)
        { board.writeByte(0x200001, high); };
        const auto start = [&]
        {
            data(true);
            clock(true);
            data(false);
            clock(false);
        };
        const auto stop = [&]
        {
            data(false);
            clock(true);
            data(true);
        };
        const auto send = [&](std::uint8_t value)
        {
            for (unsigned bit = 0x80; bit; bit >>= 1)
            {
                data(value & bit);
                clock(true);
                clock(false);
            }
            data(true);
            clock(true);
            const bool acknowledged = board.readWord(0x200000) == 0;
            clock(false);
            return acknowledged;
        };
        const auto receive = [&](bool acknowledge)
        {
            std::uint8_t value = 0;
            for (unsigned bit = 0; bit < 8; ++bit)
            {
                clock(true);
                value = std::uint8_t((value << 1) | board.readByte(0x200001));
                clock(false);
            }
            data(!acknowledge);
            clock(true);
            clock(false);
            data(true);
            return value;
        };

        require(board.readWord(0x200000) == 0x1234 && board.readByte(0x2fffff) == 0x56);
        board.writeWord(0x2ffffe, 0);
        require(board.readWord(0x200000) == 1 && board.readByte(0x300000) == 0x78);
        data(false);
        require(board.readByte(0x200001) == 0);
        data(true);
        require(board.readByte(0x200001) == 1);
        start();
        require(!send(0x80));
        stop();
        start();
        require(send(0xa2) && send(0x0f) && send(0x42) && send(0x73));
        stop();
        board.writeWord(0x200000, 1);
        require(board.readWord(0x200000) == 0x1234);
        board.writeWord(0x200000, 0);
        board.reset();
        require(board.readWord(0x200000) == 0x1234);
        board.writeWord(0x200000, 0);
        start();
        require(send(0xa2) && send(0x00));
        start();
        require(send(0xa3));
        require(receive(true) == 0x73 && receive(false) == 0xff);
        stop();
        start();
        require(send(0xa2) && send(0x0f));
        start();
        require(send(0xa3) && receive(false) == 0x42);
        stop();

        // NFL Quarterback Club 96: os oito blocos da 24C16 devem ser independentes.
        insertAcclaim("GM T-081586-00", "board-acclaim-c16.bin");
        board.writeWord(0x200000, 0);
        for (unsigned block = 0; block < 8; ++block)
        {
            start();
            require(send(0xa0 | (block << 1)) && send(0xff) && send(0x40 + block) && send(0x50 + block));
            stop();
        }
        board.reset();
        require(board.readWord(0x200000) == 0x1234);
        board.writeWord(0x200000, 0);
        for (unsigned block = 0; block < 8; ++block)
        {
            const auto control = std::uint8_t(0xa0 | (block << 1));
            start();
            require(send(control) && send(0xff));
            start();
            require(send(control | 1) && receive(false) == 0x40 + block);
            stop();
            // A segunda escrita volta ao início da mesma página de 16 bytes.
            start();
            require(send(control) && send(0xf0));
            start();
            require(send(control | 1) && receive(false) == 0x50 + block);
            stop();
        }

        for (const auto *product : {"GM T-81576 -00", "GM T-81476 -00"})
        {
            insertAcclaim(product, "board-acclaim-c65.bin");
            require(board.readWord(0x200000) == 0x1234);
            board.writeWord(0x200000, 0);
            require(board.readWord(0x200000) == 1 && board.readByte(0x300000) == 0x78);
            start();
            require(send(0xa0) && send(0x12) && send(0xf7));
            require(send(0x19) && send(0x38) && send(0x57)); // A cache atravessa o limite de oito bytes.
            stop();
            board.reset();
            require(board.readWord(0x200000) == 0x1234);
            board.writeWord(0x200000, 0);
            start();
            require(send(0xa0) && send(0x12) && send(0xf7));
            start();
            require(send(0xa1));
            const auto snapshot = board.saveState();
            auto restored = board.restoredState(snapshot);
            require(restored->saveState() == snapshot);
            require(receive(true) == 0x19 && receive(true) == 0x38 && receive(false) == 0x57);
            stop();
            start();
            require(send(0xa0) && send(0x02) && send(0xf7));
            start();
            require(send(0xa1) && receive(false) == 0xff);
            stop();
        }
    }

    {
        std::vector<unsigned char> rom(0x200000);
        const std::string_view console = "SEGA GENESIS", product = "GM MK-1228 -00";
        std::copy(console.begin(), console.end(), rom.begin() + 0x100);
        std::copy(product.begin(), product.end(), rom.begin() + 0x180);
        const auto path = directory / "board-sega-eeprom.bin";
        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char *>(rom.data()), rom.size());
        file.close();
        require(bool(file));
        board.insertCartridge(Cartridge::load(path));

        const auto start = [&]
        {
            board.writeByte(0x200001, 3);
            board.writeByte(0x200001, 2);
            board.writeByte(0x200001, 0);
        };
        const auto send = [&](std::uint8_t value)
        {
            for (unsigned bit = 0x80; bit; bit >>= 1)
            {
                const std::uint16_t sda = (value & bit) != 0;
                board.writeWord(0x200000, sda);
                board.writeWord(0x200000, sda | 2);
                board.writeWord(0x200000, sda);
            }
            board.writeByte(0x200001, 1);
            board.writeByte(0x200001, 3);
            require(board.readWord(0x3ffffe) == 0); // ACK também no espelho.
            board.writeByte(0x200001, 1);
        };
        const auto stop = [&]
        {
            board.writeByte(0x200001, 0);
            board.writeByte(0x200001, 2);
            board.writeByte(0x200001, 3);
        };
        const auto receive = [&](bool acknowledge, unsigned dataBit = 0)
        {
            std::uint8_t value = 0;
            for (unsigned bit = 0; bit < 8; ++bit)
            {
                board.writeByte(0x200001, 3);
                value = std::uint8_t((value << 1) | (board.readByte(0x200001) >> dataBit));
                board.writeByte(0x200001, 1);
            }
            const std::uint8_t sda = !acknowledge;
            board.writeByte(0x200001, sda);
            board.writeByte(0x200001, sda | 2);
            board.writeByte(0x200001, sda);
            return value;
        };

        require(board.readWord(0x200000) == 1);
        board.writeByte(0x200000, 0); // A via alta não aciona o chip.
        require(board.readByte(0x200001) == 1);
        start();
        send(0xfe); // Endereço $7F no próprio byte de controle, com R/W = 0.
        send(0x42);
        send(0x73); // A escrita volta ao início da página de quatro bytes ($7C).
        stop();
        board.reset();
        start();
        send(0xf9); // Leitura direta de $7C.
        require(receive(false) == 0x73);
        stop();
        start();
        send(0xff);
        const auto snapshot = board.saveState();
        require(board.restoredState(snapshot)->saveState() == snapshot);
        require(receive(true) == 0x42 && receive(false) == 0xff); // Leitura sequencial de $7F para $00.
        stop();

        for (const auto *revision : {"GM T-081326 00", "GM T-081326 01"})
        {
            std::copy_n(revision, 14, rom.begin() + 0x180);
            const auto nba = directory / "board-nba-jam.bin";
            std::ofstream out(nba, std::ios::binary);
            out.write(reinterpret_cast<const char *>(rom.data()), rom.size());
            out.close();
            require(bool(out));
            board.insertCartridge(Cartridge::load(nba));
            require(board.readWord(0x200000) == 2);
            board.writeByte(0x200000, 0); // As duas vias acionam o chip da Acclaim.
            require(board.readByte(0x3fffff) == 0);
            start();
            send(0xa0);
            send(0xff);
            send(0x42);
            send(0x73); // A página de quatro bytes retorna a $FC.
            stop();
            board.reset();
            for (const auto address : {0xfc, 0xff})
            {
                start();
                send(0xa0);
                send(address);
                start();
                send(0xa1);
                require(receive(false, 1) == (address == 0xfc ? 0x73 : 0x42));
                stop();
            }
        }
    }

    {
        std::vector<unsigned char> saveRom(0x100000);
        const char console[] = "SEGA GENESIS";
        std::copy_n(console, sizeof(console) - 1, saveRom.begin() + 0x100);
        const auto makeSaveRom = [&](const std::filesystem::path &romPath, std::string_view product)
        {
            std::copy(product.begin(), product.end(), saveRom.begin() + 0x180);
            std::ofstream file(romPath, std::ios::binary);
            file.write(reinterpret_cast<const char *>(saveRom.data()), saveRom.size());
            file.close();
            require(bool(file));
            return Cartridge::load(romPath);
        };
        saveRom[1] = 0x19;
        saveRom[0x4001] = 0x27;
        board.insertCartridge(makeSaveRom(directory / "board-buck-rogers-save.bin", "GM T-50286 -00"));
        require(board.readWord(0x200004) == 0xffff);
        board.writeByte(0x200005, 0x12);
        board.writeByte(0x200007, 0x34);
        board.writeWord(0x203ffe, 0xabcd);
        board.writeByte(0x204001, 0x56);
        board.writeByte(0xa130f1, 0);
        require(board.readWord(0x200004) == 0xff12 && board.readByte(0x200007) == 0x34);
        board.reset();
        require(board.readWord(0x203ffe) == 0xffcd && board.readByte(0x204001) == 0x27);

        saveRom.resize(0x200000);

        board.insertCartridge(makeSaveRom(directory / "board-madden98-save.bin", "GM T-172196-00"));
        require(board.readWord(0x200000) == 0xffff && board.readByte(0x204575) == 0xff);
        board.writeByte(0x200001, 0x12);
        board.writeByte(0x204575, 0x34);
        board.writeWord(0x20fffe, 0xab56);
        board.reset();
        require(board.readWord(0x200000) == 0xff12 && board.readByte(0x204575) == 0x34);
        require(board.readWord(0x20fffe) == 0xff56 && board.readByte(1) == 0x19);

        // NBA Live 98 testa o último byte da SRAM antes de carregar os dados dos jogadores.
        board.insertCartridge(makeSaveRom(directory / "board-nba-live98-save.bin", "GM T-172186-00"));
        require(board.readByte(0x203fff) == 0xff);
        board.writeByte(0x203fff, 0);
        board.writeWord(0x200000, 0x1234);
        board.reset();
        require(board.readWord(0x203ffe) == 0xff00 && board.readWord(0x200000) == 0xff34);
        require(board.readByte(0x204001) == 0x27);

        const auto savePath = directory / "board-save-ram.bin";
        board.insertCartridge(makeSaveRom(savePath, "GM T-172156-01"));
        require(board.readWord(0x200000) == 0xffff && board.readByte(0x200001) == 0xff);
        require(board.readByte(0x204001) == 0x27);
        board.writeByte(0x200000, 0x23);
        require(board.readWord(0x200000) == 0xffff);
        board.writeWord(0x200000, 0x34a5);
        require(board.readWord(0x200000) == 0xffa5 && board.readByte(1) == 0x19);
        board.writeByte(0x203fff, 0x6b);
        require(board.readWord(0x203ffe) == 0xff6b);
        for (unsigned bit = 0; bit < 9; ++bit)
            board.writeMemory(0x6000, std::uint8_t((0x40 >> bit) & 1));
        require(board.readMemory(0x8001) == 0xa5);
        board.writeMemory(0x8001, 0x41);
        board.reset();
        require(board.readWord(0x200000) == 0xff41);
        board.insertCartridge(Cartridge::load(path));
        require(board.readWord(0x200000) == 0x00ff);
        board.insertCartridge(Cartridge::load(savePath));
        require(board.readWord(0x200000) == 0xffff);

        saveRom[0x401] = 0x2b;
        saveRom[6] = 0x20;
        saveRom[0x2000] = 0x4e;
        saveRom[0x2001] = 0x70; // RESET.
        board.insertCartridge(makeSaveRom(directory / "board-banked-save.bin", "GM MK-1079 -00"));
        require(board.readWord(0x200000) == 0x0019);
        board.writeByte(0x200001, 0x39);
        board.writeByte(0xa130f0, 1);
        require(board.readWord(0x200000) == 0x0019);
        board.writeWord(0xa130f0, 0x0003);
        require(board.readWord(0x200000) == 0xffff && board.readByte(0x200401) == 0x2b);
        board.writeWord(0x200000, 0xab42);
        board.writeByte(0x2003ff, 0x6b);
        require(board.readWord(0x200000) == 0xff42 && board.readWord(0x2003fe) == 0xff6b);
        board.writeByte(0xa130f1, 2);
        require(board.readWord(0x200000) == 0x0019);
        board.writeByte(0xa130f1, 1);
        require(board.readWord(0x200000) == 0xff42);
        for (unsigned cycle = 0; cycle < 1000 && !board.cartridgeVresAsserted(); ++cycle)
            board.clock();
        require(board.cartridgeVresAsserted() && board.readWord(0x200000) == 0x0019);
        for (unsigned cycle = 0; cycle < 1000 && board.cartridgeVresAsserted(); ++cycle)
            board.clock();
        require(!board.cartridgeVresAsserted() && board.readWord(0x200000) == 0x0019);
        board.writeByte(0xa130f1, 1);
        require(board.readWord(0x200000) == 0xff42);
        board.reset();
        require(board.readWord(0x200000) == 0x0019);
        board.writeByte(0xa130f1, 1);
        require(board.readWord(0x200000) == 0xff42 && board.readWord(0x2003fe) == 0xff6b);

        // SRAM declarada no cabeçalho de um cartucho cuja ROM ocupa a mesma janela.
        saveRom.resize(0x400000);
        const unsigned char ramHeader[]{'R', 'A', 0xf8, 0x20, 0, 0x20, 0, 0, 0, 0x20, 0xff, 0xff};
        std::copy(std::begin(ramHeader), std::end(ramHeader), saveRom.begin() + 0x1b0);
        saveRom[0x080000] = 0x5a;
        saveRom[0x200000] = 0x12;
        saveRom[0x200001] = 0x34;
        saveRom[0x210001] = 0x56;
        // Triple Play: ROM compactada com preenchimento ou já alinhada ao mapa do cartucho.
        std::fill(saveRom.begin() + 0x300000, saveRom.end(), 0xff);
        board.insertCartridge(makeSaveRom(directory / "board-triple-play.bin", "GM T-172026-04"));
        require(board.readWord(0x300000) == 0x1234 && board.cartridge().readByte(0x310001) == 0x56);
        require(board.readWord(0x200000) == 0xffff);
        board.writeWord(0x2f0000, 0x9876);
        board.writeByte(0x20ffff, 0x42);
        board.reset();
        require(board.readWord(0x200000) == 0xff76 && board.readByte(0x2fffff) == 0x42);
        require(board.readWord(0x300000) == 0x1234);
        std::fill(saveRom.begin() + 0x300000, saveRom.end(), 0);
        board.insertCartridge(makeSaveRom(directory / "board-triple-gold.bin", "GM T-172116-00"));
        require(board.readWord(0x300000) == 0 && board.readWord(0x210000) == 0xffff);

        board.insertCartridge(makeSaveRom(directory / "board-header-save.bin", "GM 00000000-00"));
        // Cartuchos sem o mapeador SSF2 ignoram escritas nos registradores de banco.
        require(board.tryWriteByte(0xa130f3, 0));
        require(board.tryWriteWord(0xa130fe, 0));
        require(board.readByte(0x080000) == 0x5a);
        require(board.readWord(0x200000) == 0x1234);
        board.writeWord(0x200000, 0x789a);
        board.writeByte(0xa130f1, 1);
        require(board.readWord(0x200000) == 0xffff);
        board.writeWord(0x200000, 0xab06);
        board.writeByte(0x20ffff, 0xcd);
        board.writeByte(0x210001, 0xef);
        require(board.readWord(0x200000) == 0xff06);
        require(board.readWord(0x20fffe) == 0xffcd && board.readByte(0x210001) == 0x56);
        board.writeWord(0xa130f0, 3);
        board.writeWord(0x200000, 0x0bcd);
        require(board.readWord(0x200000) == 0xff06);
        board.writeByte(0xa130f1, 0);
        require(board.readWord(0x200000) == 0x1234);
        board.writeByte(0xa130f1, 1);
        board.writeByte(0x200001, 0x65);
        board.reset();
        require(board.readWord(0x200000) == 0x1234);
        board.writeByte(0xa130f1, 1);
        require(board.readWord(0x200000) == 0xff65 && board.readWord(0x20fffe) == 0xffcd);
        const auto saved = board.saveState();
        board.writeByte(0x200001, 0x12);
        board.writeByte(0xa130f1, 0);
        auto restored = board.restoredState(saved);
        require(restored->readWord(0x200000) == 0xff65 && restored->readWord(0x20fffe) == 0xffcd);
    }

    {
        constexpr unsigned bankSize = 0x80000;
        std::vector<unsigned char> bankedRom(10 * bankSize);
        const std::string_view console = "SEGA GENESIS", product = "GM T-12056 -00";
        std::copy(console.begin(), console.end(), bankedRom.begin() + 0x100);
        std::copy(product.begin(), product.end(), bankedRom.begin() + 0x180);
        for (unsigned bank = 0; bank < 10; ++bank)
        {
            bankedRom[bank * bankSize + 0x200] = static_cast<unsigned char>(bank);
            bankedRom[bank * bankSize + 0x201] = 0xa5;
        }
        const auto mapperPath = directory / "board-ssf2.bin";
        std::ofstream file(mapperPath, std::ios::binary);
        file.write(reinterpret_cast<const char *>(bankedRom.data()), bankedRom.size());
        file.close();
        require(bool(file));
        board.insertCartridge(Cartridge::load(mapperPath));
        for (unsigned slot = 0; slot < 8; ++slot)
            require(board.readWord(slot * bankSize + 0x200) == (slot << 8 | 0xa5));

        board.writeByte(0xa130f2, 8);
        require(board.readWord(0x080200) == 0x01a5);
        board.writeByte(0xa130f3, 0x18);
        board.writeWord(0xa130fc, 0x0809);
        board.writeWord(0xa130f0, 0x0009);
        require(board.readWord(0x080200) == 0x08a5 && board.readWord(0x300200) == 0x09a5);
        require(board.readWord(0x000200) == 0x00a5 && board.readWord(0x380200) == 0x07a5);
        for (unsigned bit = 0; bit < 9; ++bit)
            board.writeMemory(0x6000, std::uint8_t((0x10 >> bit) & 1));
        require(board.readMemory(0x8200) == 8);
        std::vector<std::uint8_t> rewind;
        board.captureRewindState(rewind, false, false);
        board.writeWord(0xa130f2, 9);
        require(board.readMemory(0x8200) == 9);
        board.restoreRewindState(rewind);
        require(board.readMemory(0x8200) == 8 && board.readWord(0x080200) == 0x08a5);
        auto restored = board.restoredState(board.saveState());
        require(restored->readWord(0x080200) == 0x08a5);
        for (unsigned bit = 0; bit < 9; ++bit)
            board.writeMemory(0x6000, std::uint8_t(((0xa130f3 >> 15) >> bit) & 1));
        board.writeMemory(0xb0f3, 9);
        require(board.readWord(0x080200) == 0x09a5);
        board.writeByte(0xa130f3, 0x0f);
        require(board.readWord(0x080200) == 0xffff);
        board.reset();
        require(board.readWord(0x080200) == 0x01a5 && board.readWord(0x300200) == 0x06a5);
    }

    const auto framePath = directory / "vdp-dma-frame.ppm";
    {
        std::ofstream frame(framePath, std::ios::binary);
        frame << "P6\n"
              << VDP::width << ' ' << VDP::height << "\n255\n";
        for (const auto pixel : dmaBoard.vdp().pixels())
        {
            const char rgb[3]{char(pixel >> 16), char(pixel >> 8), char(pixel)};
            frame.write(rgb, 3);
        }
        require(bool(frame));
    }
    return 0;
}
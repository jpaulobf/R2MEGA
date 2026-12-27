#include "Core/VDP/VDP.h"
#include <cstdio>
#include <memory>
#include <stdexcept>

using namespace R2MEGA::Core;

static void requireAt(bool condition, int line)
{
    if (!condition)
    {
        std::fprintf(stderr, "Falha no teste do VDP na linha %d\n", line);
        throw std::runtime_error("Falha no teste do VDP");
    }
}
#define require(condition) requireAt((condition), __LINE__)

static void testSpecialReads()
{
    auto storage = std::make_unique<VDP>();
    auto &vdp = *storage;
    vdp.writeControl(0x8104);
    vdp.writeControl(0x8f02);
    vdp.writeControl(0x4000);
    vdp.writeControl(0x0010);
    vdp.writeData(0x0123);
    vdp.writeControl(0xc000);
    vdp.writeControl(0);
    vdp.writeData(0x0aaa);
    vdp.writeControl(0x4000);
    vdp.writeControl(0);
    for (auto value : {0x9922, 0x3344, 0x5566, 0x7788})
        require(vdp.tryWriteData(value));
    for (unsigned i = 0; i < 160; ++i)
        vdp.clock();

    // A próxima entrada da FIFO ainda contém $9922.
    vdp.writeControl(0x0050);
    vdp.writeControl(0x0010);
    require(vdp.readData() == 0x9923);
    vdp.writeControl(0);
    vdp.writeControl(0x0020);
    require(vdp.readData() == 0x9baa);
    vdp.writeControl(0x8f01);
    vdp.writeControl(0);
    vdp.writeControl(0x0030);
    require(vdp.readData() == 0x9922);
    require(vdp.readData() == 0x9999);
    require(vdp.readData() == 0x9944);

    vdp.writeControl(0x4000);
    vdp.writeControl(0);
    std::uint16_t data = 0x1234;
    require(!vdp.tryReadData(data) && data == 0x1234 && vdp.dataAddress() == 0);
}

static void testReadSlots()
{
    auto storage = std::make_unique<VDP>();
    auto &vdp = *storage;
    const auto until = [&](unsigned cycle)
    {
        require(cycle < VDP::masterCyclesPerLine && vdp.cycleInLine() <= cycle);
        while (vdp.cycleInLine() < cycle)
            vdp.clock();
    };
    const auto command = [&](unsigned address, unsigned code)
    {
        vdp.writeControl((address & 0x3fff) | ((code & 3) << 14));
        vdp.writeControl((address >> 14) | ((code & 0x3c) << 2));
    };
    std::uint16_t data = 0x5555;
    vdp.writeControl(0x8144);
    vdp.writeControl(0x8f02);
    command(0, 1);
    require(vdp.tryWriteData(0xabcd));
    command(0, 0);
    until(511); // Os slots 230 e 510 pertencem à escrita.
    require(vdp.vramByte(0) == 0xab && !vdp.tryReadData(data) && data == 0x5555);
    until(970);
    require(!vdp.tryReadData(data) && vdp.dataAddress() == 0);
    vdp.clock();
    require(vdp.dataAddress() == 2); // A busca já incrementou, antes do consumo.
    until(1451);
    require(vdp.tryReadData(data) && data == 0xabcd && vdp.dataAddress() == 2);
    require(!vdp.tryReadData(data) && data == 0xabcd);
    until(1611);
    command(1, 12); // Cancela a meia palavra e seleciona a via alta.
    until(1770);
    require(!vdp.tryReadData(data));
    vdp.clock();
    require(vdp.tryReadData(data) && data == 0xab && vdp.dataAddress() == 3);

    vdp.reset();
    vdp.writeControl(0x8144);
    vdp.writeControl(0x8c81);
    vdp.writeControl(0x8f02);
    command(0, 3);
    vdp.writeData(0x00ee);
    command(0, 5);
    vdp.writeData(0x0321);
    command(0, 8);
    until(352);
    require(!vdp.tryReadData(data));
    vdp.clock();
    require(vdp.tryReadData(data) && data == 0x00ee);
    command(0x50, 4);
    until(820);
    require(!vdp.tryReadData(data));
    vdp.clock();
    require(vdp.tryReadData(data) && data == 0x0321);
    until(949); // Descarta uma palavra pronta com uma escrita de registrador.
    vdp.writeControl(0x8f01);
    require(!vdp.tryReadData(data));

    vdp.reset();
    vdp.writeControl(0x8114);
    vdp.writeControl(0x8f01);
    vdp.writeControl(0x9301);
    vdp.writeControl(0x9780);
    command(0, 0x21);
    require(vdp.tryWriteData(0x1234));
    require(vdp.vramByte(0) == 0);
    until(11);
    require(vdp.vramByte(0) == 0 && vdp.vramByte(1) == 0x34 && vdp.dmaRemaining() == 1);
    until(31);
    require(vdp.vramByte(0) == 0x12 && vdp.dmaActive());
    until(51);
    require(!vdp.dmaActive());
    command(0, 0);
    until(90);
    require(!vdp.tryReadData(data));
    vdp.clock();
    require(vdp.tryReadData(data) && data == 0x1234);

    // A primeira palavra de Fill entra na FIFO cheia só após a liberação de vagas.
    vdp.reset();
    vdp.writeControl(0x8114);
    vdp.writeControl(0x8f02);
    command(0, 1);
    for (auto word : {0xabcd, 0x0444, 0x0666, 0x0888})
        require(vdp.tryWriteData(word));
    vdp.writeControl(0x9302);
    vdp.writeControl(0x95ff);
    vdp.writeControl(0x9780);
    command(0, 0x23);
    require(!vdp.tryWriteData(0x0aaa) && !vdp.dmaActive());
    until(31);
    require(vdp.tryWriteData(0x0aaa));
    until(211);
    require(!vdp.dmaActive() && vdp.registerValue(21) == 1 && vdp.registerValue(22) == 1);
    require(vdp.cramWord(0) == 0x0aaa && vdp.cramWord(1) == 0x0444 && vdp.cramWord(2) == 0x0444);

    // Uma nova palavra durante o Fill muda a via alta dos bytes restantes.
    vdp.writeControl(0x9302);
    command(0, 0x21);
    require(vdp.tryWriteData(0x1234));
    until(271);
    require(vdp.dmaRemaining() == 1 && vdp.vramByte(3) == 0x12);
    require(vdp.tryWriteData(0x5678));
    until(331);
    require(!vdp.dmaActive() && vdp.vramByte(7) == 0x56);

    // A leitura aguarda os dois slots da cópia, sem consumir o slot de escrita.
    vdp.writeControl(0x9301);
    vdp.writeControl(0x9500);
    vdp.writeControl(0x9600);
    vdp.writeControl(0x97c0);
    command(8, 0x31);
    command(8, 12);
    until(351);
    require(vdp.dmaRemaining() == 1 && vdp.vramByte(9) == 0);
    until(371);
    require(!vdp.dmaActive() && !vdp.tryReadData(data));
    until(391);
    require(vdp.tryReadData(data) && (data & 0xff) == 0x34);
}

static void testWriteSlots(bool h40)
{
    auto storage = std::make_unique<VDP>();
    auto &vdp = *storage;
    const auto until = [&](unsigned cycle)
    {
        require(cycle < VDP::masterCyclesPerLine && vdp.cycleInLine() <= cycle);
        while (vdp.cycleInLine() < cycle)
            vdp.clock();
    };
    const unsigned first = h40 ? 352 : 230;
    const unsigned second = h40 ? 820 : 510;
    for (unsigned odd : {0u, 1u})
    {
        vdp.reset();
        vdp.writeControl(0x8144);
        vdp.writeControl(0x8c00 | h40);
        vdp.writeControl(0x8f02);
        vdp.writeControl(0x4000);
        vdp.writeControl(0);
        vdp.writeData(0x1234);
        vdp.writeControl(0x4000 | odd);
        vdp.writeControl(0);
        require(vdp.tryWriteData(0xabcd));
        require(vdp.dataAddress() == odd + 2);
        until(first);
        require(vdp.vramByte(0) == 0x12 && vdp.vramByte(1) == 0x34);
        vdp.clock();
        require(vdp.vramByte(odd ^ 1) == 0xcd && vdp.vramByte(odd) == (odd ? 0x34 : 0x12));
        require(vdp.dataAddress() == odd + 2 && !(vdp.readStatus() & 0x300));
        vdp.writeControl(0x8f04);
        vdp.writeControl(0xc000);
        vdp.writeControl(0);
        require(vdp.tryWriteData(0x0eee));
        until(second);
        require(vdp.vramByte(odd) == (odd ? 0x34 : 0x12));
        vdp.clock();
        require(vdp.vramByte(odd) == 0xab && vdp.vramByte(odd ^ 1) == 0xcd);
        require(vdp.cramWord(0) == 0 && vdp.dataAddress() == 4);
        until(h40 ? 949 : 811);
        require(vdp.cramWord(0) == 0x0eee && (vdp.readStatus() & 0x200));
    }

    // Em modo 128 KiB, A0 é ignorado e A16 participa da seleção física.
    vdp.reset();
    vdp.writeControl(0x8184);
    vdp.writeControl(0x8c00 | h40);
    vdp.writeControl(0x8f02);
    vdp.writeControl(0x4401);
    vdp.writeControl(4);
    require(vdp.tryWriteData(0xabcd) && vdp.tryWriteData(0x1234));
    until(11);
    require(vdp.vramByte(0x8003) == 0xcd && vdp.vramByte(0x8002) == 0);
    until(31);
    require(vdp.vramByte(0x8002) == 0x34 && (vdp.readStatus() & 0x200));

    vdp.reset();
    vdp.setDmaReader([](std::uint32_t address)
                     { return std::uint16_t(0xab10 + address); });
    vdp.writeControl(0x8194);
    vdp.writeControl(0x8c00 | h40);
    vdp.writeControl(0x8f02);
    vdp.writeControl(0x9302);
    vdp.writeControl(0x9700);
    vdp.writeControl(0x4000);
    vdp.writeControl(0x0080);
    until(11);
    require(vdp.dmaRemaining() == 1 && vdp.vramByte(1) == 0);
    until(31);
    require(!vdp.dmaActive() && vdp.vramByte(1) == 0x10 && vdp.vramByte(0) == 0);
    until(51);
    require(vdp.vramByte(0) == 0x12 && (vdp.readStatus() & 0x200));
}

static void testRasterTiming(bool h40)
{
    auto storage = std::make_unique<VDP>();
    auto &vdp = *storage;
    vdp.writeControl(0x8164);
    vdp.writeControl(h40 ? 0x8c81 : 0x8c00);
    vdp.writeControl(0x8010);
    const auto at = [&](unsigned cycle, unsigned h)
    {
        require(cycle < VDP::masterCyclesPerLine && vdp.cycleInLine() <= cycle);
        while (vdp.cycleInLine() < cycle)
            vdp.clock();
        require((vdp.readHvCounter() & 0xff) == h);
    };
    at(0, h40 ? 0xad : 0x8c);
    at(h40 ? 95 : 139, h40 ? 0xb2 : 0x92);
    require(!(vdp.readStatus() & 4));
    at(h40 ? 96 : 140, h40 ? 0xb3 : 0x93);
    require(vdp.readStatus() & 4);
    if (h40)
    {
        at(144, 0xb6);
        at(151, 0xb6);
        at(152, 0xe4);
        at(159, 0xe4);
        at(160, 0xe5);
        at(176, 0xe6);
        at(194, 0xe6);
        at(195, 0xe7);
        at(254, 0xe9);
        at(255, 0xea);
        at(273, 0xeb);
        at(507, 0xf6);
        at(508, 0xf7);
    }
    const unsigned zero = h40 ? 652 : 620;
    at(zero - 1, 0xff);
    at(zero, 0);
    at(h40 ? 731 : 719, 4);
    require(vdp.readStatus() & 4);
    at(h40 ? 732 : 720, 5);
    require(!(vdp.readStatus() & 4));
    at(860, h40 ? 0x0d : 0x0c);
    require(vdp.dot() == (h40 ? 100u : 86u));
    const unsigned increment = h40 ? 3292 : 3280;
    at(increment - 1, h40 ? 0xa4 : 0x84);
    require(!vdp.interruptLevel());
    at(increment, h40 ? 0xa5 : 0x85);
    require(vdp.interruptLevel() == 4 && (vdp.readHvCounter() >> 8) == 1);
    at(3419, h40 ? 0xac : 0x8b);
    require(vdp.dot() == (h40 ? 419u : 341u));
    while (vdp.line() != 223)
        vdp.clock();
    vdp.acknowledgeInterrupt(4);
    at(increment - 1, h40 ? 0xa4 : 0x84);
    require(!(vdp.readStatus() & 8));
    vdp.clock();
    require(vdp.line() == 223 && (vdp.readHvCounter() >> 8) == 224);
    require((vdp.readStatus() & 8) && vdp.interruptLevel() == 4);
    vdp.acknowledgeInterrupt(4);
    while (vdp.line() != 224)
        vdp.clock();
    at(zero - 1, 0xff);
    require(!vdp.interruptLevel() && !vdp.z80InterruptAsserted());
    at(zero, 0);
    require(vdp.interruptLevel() == 6 && vdp.z80InterruptAsserted());
    require((vdp.readStatus() & 0x8c) == 0x8c);
    vdp.acknowledgeInterrupt(6);
    while (vdp.line() != 260)
        vdp.clock();
    at(increment - 1, h40 ? 0xa4 : 0x84);
    require(vdp.readStatus() & 8);
    vdp.clock();
    require(!(vdp.readStatus() & 8) && (vdp.readHvCounter() >> 8) == 0xff);
    while (vdp.line() != 261)
        vdp.clock();
    at(increment, h40 ? 0xa5 : 0x85);
    require((vdp.readHvCounter() >> 8) == 0 && vdp.interruptLevel() == 4);
}

static void testHorizontalReloadAfterVBlank(bool h40)
{
    auto vdp = std::make_unique<VDP>();
    vdp->writeControl(0x8144);
    vdp->writeControl(h40 ? 0x8c01 : 0x8c00);
    vdp->writeControl(0x8010);
    while (vdp->line() != VDP::visibleLines + 1)
        vdp->clock();
    vdp->acknowledgeInterrupt(4);
    vdp->writeControl(0x8a57); // 87 durante o VBlank.
    while (vdp->readStatus() & 8)
        vdp->clock();
    require((vdp->readHvCounter() >> 8) == 0xff);
    vdp->writeControl(0x8a5f); // 95 para a recarga após o primeiro H-INT.
    const auto trigger = h40 ? VDP::horizontalInterruptCycleH40 : VDP::horizontalInterruptCycle;
    for (unsigned line : {86u, 182u})
    {
        while (vdp->line() != line || vdp->cycleInLine() != trigger)
            vdp->clock();
        require(vdp->interruptLevel() == 0);
        vdp->clock();
        require(vdp->interruptLevel() == 4);
        vdp->acknowledgeInterrupt(4);
    }
}

int main()
{
    testHorizontalReloadAfterVBlank(false);
    testHorizontalReloadAfterVBlank(true);
    testWriteSlots(false);
    testWriteSlots(true);
    testRasterTiming(false);
    testRasterTiming(true);
    testSpecialReads();
    testReadSlots();
    VDP vdp;
    require(vdp.frame() == 0 && vdp.line() == 0 && vdp.dot() == 0);
    require(vdp.readStatus() == 0x0208);
    vdp.writeControl(0x8144);
    for (unsigned i = 0; i < 139; ++i)
        vdp.clock();
    require(vdp.dot() == 13 && vdp.readStatus() == 0x0200);
    vdp.clock();
    require(vdp.dot() == 14 && vdp.readStatus() == 0x0204);
    vdp.writeControl(0x8104);
    require(vdp.readStatus() == 0x020c && vdp.interruptLevel() == 0);
    vdp.writeControl(0x8144);
    require(vdp.readStatus() == 0x0204);
    for (unsigned i = 140; i < 860; ++i)
        vdp.clock();
    require(vdp.dot() == 86 && vdp.readStatus() == 0x0200);
    for (unsigned i = 860; i < VDP::masterCyclesPerLine; ++i)
        vdp.clock();
    require(vdp.line() == 1 && vdp.dot() == 0);
    for (unsigned line = 1; line < VDP::visibleLines; ++line)
        for (unsigned cycle = 0; cycle < VDP::masterCyclesPerLine; ++cycle)
            vdp.clock();
    require(vdp.line() == 224 && vdp.readStatus() == 0x0208);
    for (unsigned line = 224; line < VDP::linesPerFrame; ++line)
        for (unsigned cycle = 0; cycle < VDP::masterCyclesPerLine; ++cycle)
            vdp.clock();
    require(vdp.frame() == 1 && vdp.line() == 0 && vdp.readStatus() == 0x0280);
    require(vdp.readStatus() == 0x0200);
    vdp.clock();
    vdp.reset();
    require(vdp.frame() == 0 && vdp.line() == 0 && vdp.cycleInLine() == 0);

    vdp.writeControl(0x8b03); // Primeiro registrador exclusivo do modo 5.
    require(vdp.registerValue(11) == 0);
    vdp.writeControl(0x8104);
    vdp.writeControl(0x8f02);
    vdp.writeControl(0x8120); // Desliga o modo 5, como na abertura de Bass Masters.
    vdp.writeControl(0x8a05);
    vdp.writeControl(0x8c81);
    vdp.writeControl(0x8f01);
    vdp.writeControl(0x9001);
    vdp.writeControl(0x8164);
    require(vdp.registerValue(10) == 5 && vdp.registerValue(15) == 2);
    require(vdp.visibleWidth() == VDP::h32Width && vdp.registerValue(16) == 0);
    vdp.writeControl(0x8c81);
    vdp.writeControl(0x9001);
    require(vdp.visibleWidth() == VDP::width && vdp.registerValue(16) == 1);
    vdp.reset();

    VDP vertical;
    vertical.writeControl(0x8120); // Habilita a interrupção vertical com a imagem desligada.
    for (std::uint32_t i = 0; i < VDP::visibleLines * VDP::masterCyclesPerLine + VDP::verticalInterruptCycle; ++i)
        vertical.clock();
    require(vertical.line() == VDP::visibleLines && vertical.interruptLevel() == 0);
    require(vertical.readStatus() == 0x020c);
    vertical.clock();
    require(vertical.interruptLevel() == 6 && vertical.readStatus() == 0x028c);
    require(vertical.readStatus() == 0x020c && vertical.interruptLevel() == 6);
    vertical.acknowledgeInterrupt(6);
    require(vertical.interruptLevel() == 0);
    vertical.reset();
    require(vertical.interruptLevel() == 0 && vertical.readStatus() == 0x0208);

    VDP horizontal;
    horizontal.writeControl(0x8010); // IE1 habilita o pedido horizontal de nível 4.
    horizontal.writeControl(0x8a01); // Um pedido a cada duas linhas.
    for (unsigned i = 0; i <= VDP::horizontalInterruptCycle; ++i)
        horizontal.clock();
    require(horizontal.interruptLevel() == 4);
    horizontal.readStatus();
    require(horizontal.interruptLevel() == 4); // A leitura de estado não reconhece H-INT.
    horizontal.acknowledgeInterrupt(4);
    require(horizontal.interruptLevel() == 0);
    while (horizontal.line() != 1)
        horizontal.clock();
    for (unsigned i = 0; i <= VDP::horizontalInterruptCycle; ++i)
        horizontal.clock();
    require(horizontal.interruptLevel() == 0);
    while (horizontal.line() != 2)
        horizontal.clock();
    for (unsigned i = 0; i <= VDP::horizontalInterruptCycle; ++i)
        horizontal.clock();
    require(horizontal.interruptLevel() == 4);
    horizontal.writeControl(0x8000); // Desabilitar IE1 mascara o pedido pendente.
    require(horizontal.interruptLevel() == 0);
    horizontal.writeControl(0x8010);
    require(horizontal.interruptLevel() == 4);
    horizontal.acknowledgeInterrupt(4);

    horizontal.writeControl(0x8a00); // Um pedido por linha, enquanto o contador está ativo.
    while (horizontal.line() != VDP::visibleLines - 1)
        horizontal.clock();
    horizontal.acknowledgeInterrupt(4);
    while (horizontal.cycleInLine() < VDP::horizontalInterruptCycle)
        horizontal.clock();
    require(horizontal.interruptLevel() == 0);
    horizontal.clock();
    require(horizontal.interruptLevel() == 4); // A primeira linha do VBlank ainda gera H-INT.
    horizontal.acknowledgeInterrupt(4);
    while (horizontal.line() != VDP::visibleLines)
        horizontal.clock();
    while (horizontal.cycleInLine() <= VDP::horizontalInterruptCycle)
        horizontal.clock();
    require(horizontal.interruptLevel() == 0);
    horizontal.reset();
    require(horizontal.interruptLevel() == 0);

    auto counter = std::make_unique<VDP>();
    counter->reset();
    require(counter->readHvCounter() == 0x008c);
    for (unsigned i = 0; i < 20; ++i)
        counter->clock();
    require(counter->readHvCounter() == 0x008d);
    while (counter->cycleInLine() != 159)
        counter->clock();
    require(counter->readHvCounter() == 0x0093);
    counter->clock();
    require(counter->readHvCounter() == 0x00e9); // H32 salta a faixa de sincronismo.
    while (counter->cycleInLine() != 619)
        counter->clock();
    require(counter->readHvCounter() == 0x00ff);
    counter->clock();
    require(counter->readHvCounter() == 0x0000);
    constexpr auto activeH32Start = VDP::masterCyclesPerLine - VDP::h32Width * VDP::masterCyclesPerDot;
    while (counter->cycleInLine() != activeH32Start)
        counter->clock();
    require(counter->readHvCounter() == 0x000c); // Primeiro pixel ativo após a borda esquerda.
    while (counter->cycleInLine() != VDP::masterCyclesPerLine - 1)
        counter->clock();
    require(counter->readHvCounter() == 0x018b);
    counter->clock();
    require(counter->readHvCounter() == 0x018c);
    while (counter->line() != 234)
        counter->clock();
    require(counter->readHvCounter() == 0xea8c);
    while (counter->line() != 235)
        counter->clock();
    require(counter->readHvCounter() == 0xe58c); // V recua durante o VBlank NTSC.
    while (counter->line() != 261)
        counter->clock();
    require(counter->readHvCounter() == 0xff8c);
    while (counter->frame() == 0)
        counter->clock();
    require(counter->readHvCounter() == 0x008c);

    auto wideCounter = std::make_unique<VDP>();
    wideCounter->reset();
    wideCounter->writeControl(0x8104);
    wideCounter->writeControl(0x8c01); // H40.
    while (wideCounter->readHvCounter() != 0x00b6)
        wideCounter->clock();
    while ((wideCounter->readHvCounter() & 0xff) == 0xb6)
        wideCounter->clock();
    require(wideCounter->readHvCounter() == 0x00e4);
    while (wideCounter->cycleInLine() != 3419)
        wideCounter->clock();
    require(wideCounter->readHvCounter() == 0x01ac);

    auto fifo = std::make_unique<VDP>();
    fifo->reset();
    fifo->writeControl(0x8144); // Exibição ativa reduz os slots disponíveis.
    fifo->writeControl(0x8f02);
    fifo->writeControl(0x4000); // VRAM $0000.
    fifo->writeControl(0);
    for (unsigned i = 0; i < 4; ++i)
        require(fifo->tryWriteData(std::uint16_t(0x1100 + i)));
    require(fifo->readStatus() == 0x0100 && fifo->dataAddress() == 8);
    require(!fifo->tryWriteData(0x9999) && fifo->dataAddress() == 8);
    require(fifo->vramByte(0) == 0); // A escrita aguarda o slot da VDP.
    fifo->writeControl(0xc000);      // Alterar o comando não muda entradas já aceitas.
    fifo->writeControl(0);
    for (unsigned i = 0; i < 231; ++i)
        fifo->clock();
    require((fifo->readStatus() & 0x0300) == 0x0100 && !fifo->tryWriteData(0xffff));
    for (unsigned i = 231; i < 511; ++i)
        fifo->clock();
    require(fifo->vramByte(0) == 0x11 && fifo->vramByte(1) == 0x00);
    require((fifo->readStatus() & 0x0300) == 0);
    require(fifo->tryWriteData(0x00e0)); // A vaga livre aceita escrita na CRAM.
    for (unsigned i = 0; i < 3000 && !(fifo->readStatus() & 0x0200); ++i)
        fifo->clock();
    require((fifo->readStatus() & 0x0300) == 0x0200);
    require(fifo->vramByte(6) == 0x11 && fifo->vramByte(7) == 0x03);
    require(fifo->cramWord(0) == 0x00e0);

    auto interruptedWrite = std::make_unique<VDP>();
    interruptedWrite->writeControl(0x8104);
    interruptedWrite->writeControl(0x8f02);
    interruptedWrite->writeControl(0x50b2);
    interruptedWrite->writeControl(0x0003); // Escrita na VRAM em $D0B2.
    require(interruptedWrite->tryWriteData(0x869a));
    interruptedWrite->writeControl(0x8aff); // Escritas de registrador da H-INT.
    interruptedWrite->writeControl(0x8164); // Código $02 e endereço $C164.
    require(interruptedWrite->tryWriteData(0x869b));
    require(interruptedWrite->dataAddress() == 0xc166);
    while (interruptedWrite->cycleInLine() <= 510)
        interruptedWrite->clock();
    require(interruptedWrite->vramByte(0xd0b2) == 0x86 && interruptedWrite->vramByte(0xd0b3) == 0x9a);
    require((interruptedWrite->readStatus() & 0x0300) == 0);
    while (interruptedWrite->cycleInLine() <= 810)
        interruptedWrite->clock();
    require((interruptedWrite->readStatus() & 0x0300) == 0); // Primeiro slot da escrita com código $02.
    while (interruptedWrite->cycleInLine() <= 970)
        interruptedWrite->clock();
    require((interruptedWrite->readStatus() & 0x0300) == 0x0200);
    require(interruptedWrite->vramByte(0xc164) == 0 && interruptedWrite->vramByte(0xc165) == 0);
    require(interruptedWrite->cramWord(0x32) == 0);

    auto blankFifo = std::make_unique<VDP>();
    blankFifo->reset();
    blankFifo->writeControl(0xc000);
    blankFifo->writeControl(0);
    require(blankFifo->tryWriteData(0x000e));
    for (unsigned i = 0; i < 22; ++i)
        blankFifo->clock();
    require(blankFifo->readStatus() == 0x0208 && blankFifo->cramWord(0) == 0x000e);

    auto h32Slots = std::make_unique<VDP>();
    h32Slots->writeControl(0x8144);
    h32Slots->writeControl(0xc000);
    h32Slots->writeControl(0);
    require(h32Slots->tryWriteData(0x000e));
    for (unsigned i = 0; i < 230; ++i)
        h32Slots->clock();
    require(h32Slots->cramWord(0) == 0);
    h32Slots->clock(); // Primeiro slot externo H32: ciclo mestre 230.
    require(h32Slots->cramWord(0) == 0x000e);

    auto h40Slots = std::make_unique<VDP>();
    h40Slots->writeControl(0x8144);
    h40Slots->writeControl(0x8c01);
    h40Slots->writeControl(0xc000);
    h40Slots->writeControl(0);
    require(h40Slots->tryWriteData(0x000e));
    for (unsigned i = 0; i < 352; ++i)
        h40Slots->clock();
    require(h40Slots->cramWord(0) == 0);
    h40Slots->clock(); // Primeiro slot externo H40: ciclo mestre 352.
    require(h40Slots->cramWord(0) == 0x000e);

    auto contested = std::make_unique<VDP>();
    contested->setDmaReader([](std::uint32_t)
                            { return std::uint16_t(0x00e0); });
    contested->writeControl(0x8154); // Exibição e DMA habilitadas.
    contested->writeControl(0x8f02);
    contested->writeControl(0x9301);
    contested->writeControl(0x9400);
    contested->writeControl(0x9500);
    contested->writeControl(0x9600);
    contested->writeControl(0x9700);
    contested->writeControl(0xc000);
    contested->writeControl(0);
    require(contested->tryWriteData(0x000e)); // Escrita da CPU já na FIFO.
    contested->writeControl(0xc002);
    contested->writeControl(0x0080); // DMA de uma palavra para a CRAM seguinte.
    for (unsigned i = 0; i < 231; ++i)
        contested->clock();
    require(contested->cramWord(0) == 0x000e);
    require(contested->cramWord(1) == 0 && !contested->dmaActive());
    require((contested->readStatus() & 0x0302) == 0);
    for (unsigned i = 231; i < 511; ++i)
        contested->clock();
    require(contested->cramWord(1) == 0x00e0 && !contested->dmaActive());

    for (unsigned h40 = 0; h40 < 2; ++h40)
    {
        auto timedFill = std::make_unique<VDP>();
        timedFill->writeControl(0x8114);
        timedFill->writeControl(std::uint16_t(0x8c00 | h40));
        timedFill->writeControl(0x8f01);
        timedFill->writeControl(0x932c); // 300 bytes de preenchimento.
        timedFill->writeControl(0x9401);
        timedFill->writeControl(0x9780);
        timedFill->writeControl(0x4000);
        timedFill->writeControl(0x0080);
        timedFill->writeData(0x1200);
        for (unsigned cycle = 0; cycle < VDP::masterCyclesPerLine; ++cycle)
            timedFill->clock();
        // Dois slots de partida, depois 165 acessos H32 ou 203 H40.
        require(timedFill->dmaRemaining() == (h40 ? 97u : 135u));
    }

    VDP priority;
    priority.writeControl(0x8010);
    priority.writeControl(0x8120);
    for (std::uint32_t i = 0; i <= VDP::visibleLines * VDP::masterCyclesPerLine + VDP::verticalInterruptCycle; ++i)
        priority.clock();
    require(priority.interruptLevel() == 6); // V-INT prevalece sobre H-INT pendente.
    priority.acknowledgeInterrupt(6);
    require(priority.interruptLevel() == 4);
    priority.acknowledgeInterrupt(4);
    require(priority.interruptLevel() == 0);

    vdp.writeControl(0x8104);
    vdp.writeControl(0x8f02); // Incremento automático de dois bytes.
    vdp.writeControl(0x5234); // Escrita na VRAM em $1234.
    vdp.writeControl(0x0000);
    vdp.writeData(0xabcd);
    vdp.writeData(0x1234);
    require(vdp.vramByte(0x1234) == 0xab && vdp.vramByte(0x1235) == 0xcd);
    require(vdp.vramByte(0x1236) == 0x12 && vdp.dataAddress() == 0x1238);
    vdp.writeControl(0x1234); // Leitura da mesma posição.
    vdp.writeControl(0x0000);
    require(vdp.readData() == 0xabcd);

    vdp.writeControl(0x8700); // Cor de fundo: entrada zero da CRAM.
    vdp.writeControl(0xc000); // Escrita na CRAM.
    vdp.writeControl(0x0000);
    vdp.writeData(0x000e);
    require(vdp.cramWord(0) == 0x000e);
    vdp.writeControl(0x0000); // Leitura da CRAM: código 8.
    vdp.writeControl(0x0020);
    require(vdp.readData() == 0x000e);
    vdp.writeControl(0x4000); // Escrita na VSRAM: código 5.
    vdp.writeControl(0x0010);
    vdp.writeData(0x03ab);
    require(vdp.vsramWord(0) == 0x03ab);
    vdp.writeControl(0x0000); // Leitura da VSRAM: código 4.
    vdp.writeControl(0x0010);
    require(vdp.readData() == 0x03ab);
    vdp.writeControl(0x404e); // Última palavra física da VSRAM.
    vdp.writeControl(0x0010);
    require(vdp.tryWriteData(0x0456));
    require(vdp.tryWriteData(0x07ff) && vdp.dataAddress() == 0x52);
    vdp.writeControl(0x407e); // Último endereço da janela de 128 bytes.
    vdp.writeControl(0x0010);
    require(vdp.tryWriteData(0x07fe));
    require(vdp.tryWriteData(0x0123) && vdp.dataAddress() == 0x82);
    require((vdp.readStatus() & 0x0300) == 0x0100);
    for (unsigned i = 0; i < 128; ++i)
        vdp.clock();
    require((vdp.readStatus() & 0x0300) == 0x0200 &&
            vdp.vsramWord(39) == 0x0456 && vdp.vsramWord(0) == 0x0123 &&
            vdp.vsramWord(1) == 0);
    vdp.writeControl(0x8144); // Habilita a exibição.
    require(vdp.readStatus() == 0x0200);
    for (unsigned i = 0; i <= 860; ++i)
        vdp.clock();
    require(vdp.pixels()[0] == 0xfffc0000);
    require(vdp.visibleWidth() == 256 && vdp.pixels()[319] == 0xff000000);
    vdp.writeControl(0x8c01); // H40: 320 pixels ativos por linha.
    const auto wideFrame = vdp.frame();
    while (vdp.frame() == wideFrame)
        vdp.clock();
    require(vdp.visibleWidth() == 320 && vdp.pixels()[319] == 0xfffc0000);
    require(vdp.pixels()[(VDP::height - 1) * VDP::width + 319] == 0xfffc0000);
    vdp.reset();
    require(vdp.cramWord(0) == 0 && vdp.vramByte(0x1234) == 0);

    VDP dma;
    dma.writeControl(0x8114); // Habilita DMA com a exibição desligada.
    dma.writeControl(0x8f01); // Incremento de um byte.
    dma.writeControl(0x9310); // Comprimento: 16 bytes.
    dma.writeControl(0x9400);
    dma.writeControl(0x9780); // Modo Fill.
    dma.writeControl(0x4000);
    dma.writeControl(0x0080);
    require(!dma.dmaActive() && (dma.readStatus() & 2));
    dma.writeData(0x12ab);
    require(dma.dmaActive() && dma.dmaRemaining() == 16);
    for (unsigned i = 0; i < 400 && dma.dmaActive(); ++i)
        dma.clock();
    require(!dma.dmaActive() && dma.dmaRemaining() == 0);
    require(dma.vramByte(0) == 0x12 && dma.vramByte(1) == 0xab);
    require(dma.vramByte(15) == 0x12 && dma.vramByte(16) == 0 && dma.vramByte(17) == 0x12);
    require(dma.registerValue(19) == 0);

    dma.writeControl(0x9303); // Copia três bytes da posição $0002 para $0100.
    dma.writeControl(0x9400);
    dma.writeControl(0x9502);
    dma.writeControl(0x9600);
    dma.writeControl(0x97c0);
    dma.writeControl(0x4100);
    dma.writeControl(0x00c0);
    require(dma.dmaActive() && !dma.dmaBlocksM68K());
    for (unsigned i = 0; i < 200 && dma.dmaActive(); ++i)
        dma.clock();
    require(!dma.dmaActive() && dma.vramByte(0x100) == 0x12 && dma.vramByte(0x101) == 0x12);
    require(dma.vramByte(0x102) == 0 && dma.vramByte(0x103) == 0x12);

    dma.setDmaReader([](std::uint32_t address)
                     { return std::uint16_t(0xa000 | address); });
    dma.writeControl(0x8f02);
    dma.writeControl(0x9302);
    dma.writeControl(0x9400);
    dma.writeControl(0x9502);
    dma.writeControl(0x9600);
    dma.writeControl(0x9700); // Origem: palavra 2 no barramento do 68000.
    dma.writeControl(0x4200);
    dma.writeControl(0x0080);
    require(dma.dmaActive() && dma.dmaBlocksM68K());
    for (unsigned i = 0; i < 100 && dma.dmaActive(); ++i)
        dma.clock();
    require(!dma.dmaActive() && (dma.readStatus() & 0x0302) == 0);
    for (unsigned i = 0; i < 100 && !(dma.readStatus() & 0x0200); ++i)
        dma.clock();
    require(dma.vramByte(0x200) == 0xa0 && dma.vramByte(0x201) == 4);
    require(dma.vramByte(0x202) == 0xa0 && dma.vramByte(0x203) == 6);
    require(dma.registerValue(21) == 4 && dma.registerValue(22) == 0);

    // O scroll por linha pode preencher cada byte de um plano com DMA e incremento de quatro.
    dma.writeControl(0x8f04);
    for (unsigned lane = 0; lane < 2; ++lane)
    {
        dma.writeControl(0x9302);
        dma.writeControl(0x9400);
        dma.writeControl(0x9780);
        dma.writeControl(std::uint16_t(0x7800 + lane));
        dma.writeControl(0x0082);
        dma.writeData(lane == 0 ? 0x3400 : 0x1200);
        for (unsigned i = 0; i < 200 && dma.dmaActive(); ++i)
            dma.clock();
        require(!dma.dmaActive());
    }
    for (unsigned address : {0xb804u, 0xb808u})
    {
        require(dma.vramByte(address) == 0x12 && dma.vramByte(address + 1) == 0x34);
        require(dma.vramByte(address + 2) == 0 && dma.vramByte(address + 3) == 0);
    }
}
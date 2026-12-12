#include "Core/CPU/Moto68000/Moto68000.h"
#include "Core/CPU/Moto68000/Disassembler.h"
#include "Core/Bus/M68KBus.h"
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

using namespace R2MEGA::Core;

struct Bus : M68KBus
{
    std::array<std::uint16_t, 8> words{0x00ff, 0xff00, 0x0000, 0x0008,
                                       0x4e71, 0x4e71, 0x4e71, 0x4e71};
    std::vector<std::uint32_t> reads;
    std::vector<std::uint64_t> readCycles;
    unsigned stalls = 0;
    std::vector<M68KPins> trace;
    std::uint64_t now = 0;
    std::uint8_t readByte(std::uint32_t) override { throw std::logic_error("byte"); }
    std::uint16_t readWord(std::uint32_t address) override { return words.at(address / 2); }
    bool tryReadWord(std::uint32_t address, std::uint16_t &value) override
    {
        reads.push_back(address);
        readCycles.push_back(now);
        if (stalls)
        {
            --stalls;
            return false;
        }
        value = readWord(address);
        return true;
    }
    void observe(const M68KPins &pins) override { trace.push_back(pins); }
    void writeByte(std::uint32_t, std::uint8_t) override { throw std::logic_error("write"); }
    void writeWord(std::uint32_t, std::uint16_t) override { throw std::logic_error("write"); }
};

static void require(bool condition)
{
    if (!condition)
        throw std::runtime_error("Falha no teste do 68000");
}

static void tick(Moto68000 &cpu, Bus &bus, unsigned count)
{
    for (unsigned i = 0; i < count; ++i)
    {
        bus.now = cpu.state().cycles + 1;
        cpu.clock();
    }
}

static void testDisassembler()
{
    const auto decode = [](std::uint32_t start, std::vector<std::uint16_t> words)
    {
        return disassemble68000(start, [&](std::uint32_t address) -> std::optional<std::uint16_t>
                                {
            const auto offset = ((address - start) & 0xffffff) / 2;
            return offset < words.size() ? std::optional<std::uint16_t>(words[offset]) : std::nullopt; });
    };
    const auto move = decode(0x100, {0x23fc, 0x1234, 0x5678, 0x00ff, 0x0000});
    require(move.next == 0x10a && move.words == "23FC 1234 5678 00FF 0000" &&
            move.text == "MOVE.L #$12345678,$00FF0000.L");
    const auto movem = decode(0x200, {0x48e7, 0x8002});
    require(movem.next == 0x204 && movem.text == "MOVEM.L D0/A6,-(A7)");
    const auto branch = decode(0xfffffe, {0x6600, 0xfffe});
    require(branch.next == 2 && branch.text == "BNE.W $FFFFFE");
    const auto indexed = decode(0x200, {0x41fb, 0x98fc});
    require(indexed.next == 0x204 && indexed.text == "LEA -4(PC,A1.L),A0");
    require(decode(0x200, {0x4e74, 0x0000}).next == 0x202); // RTD é do 68010.
    require(decode(0x200, {0x4e72}).text == "<unreadable instruction>");
    require(decode(0x200, {}).text == "<unmapped>");
}

int main()
{
    testDisassembler();
    Bus bus;
    Moto68000 cpu(bus);
    tick(cpu, bus, 8);
    require(!cpu.resetComplete() && bus.reads.empty());
    cpu.reset();
    bus.trace.clear();
    require(!cpu.resetVectorsLoaded() && !cpu.resetComplete() && cpu.state().sr == 0x2700);
    tick(cpu, bus, 18);
    require(bus.reads.empty() && cpu.state().cycles == 18);
    bus.stalls = 2;
    tick(cpu, bus, 4);
    require(bus.reads == std::vector<std::uint32_t>({0, 0, 0}));
    require(bus.readCycles == std::vector<std::uint64_t>({19, 20, 21}));
    require(bus.trace[18].active && bus.trace[18].phase == 2 && bus.trace[18].waiting);
    require(bus.trace[18].addressStrobe && bus.trace[18].upperDataStrobe && bus.trace[18].lowerDataStrobe);
    require(bus.trace[18].functionCode == 6 && !bus.trace[18].dataValid);
    require(bus.trace[21].phase == 3 && bus.trace[21].dataValid && bus.trace[21].data == 0x00ff);
    tick(cpu, bus, 20);
    require(cpu.resetComplete() && cpu.resetVectorsLoaded() && cpu.state().cycles == 42);
    require(cpu.state().address[7] == 0x00ffff00 && cpu.state().pc == 8);
    require(cpu.state().prefetch == std::array<std::uint16_t, 2>{0x4e71, 0x4e71});
    require(bus.reads == std::vector<std::uint32_t>({0, 0, 0, 2, 4, 6, 8, 10}));
    require(bus.readCycles == std::vector<std::uint64_t>({19, 20, 21, 25, 29, 33, 37, 41}));
    bus.stalls = 2;
    tick(cpu, bus, 4);
    require(cpu.state().pc == 8 && cpu.state().instructions == 0);
    require(cpu.pins().waiting && cpu.pins().phase == 2 && !cpu.pins().dataValid);
    tick(cpu, bus, 2);
    require(cpu.state().pc == 10 && cpu.state().instructions == 1);
    require(bus.reads.back() == 12 && bus.readCycles.back() == 47);
    tick(cpu, bus, 4);
    require(cpu.state().pc == 12 && cpu.state().instructions == 2);
    cpu.reset();
    require(!cpu.resetComplete() && cpu.state().pc == 0 && cpu.state().instructions == 0);
}
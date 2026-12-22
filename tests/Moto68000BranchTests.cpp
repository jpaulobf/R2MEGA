#include "Core/CPU/Moto68000/Moto68000.h"
#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

using namespace R2MEGA::Core;

struct Bus : M68KBus
{
    std::array<std::uint16_t, 32> words{};
    std::vector<std::uint32_t> reads;
    std::uint8_t readByte(std::uint32_t) override { throw std::logic_error("byte"); }
    std::uint16_t readWord(std::uint32_t address) override
    {
        reads.push_back(address);
        return words.at(address / 2);
    }
    void writeByte(std::uint32_t, std::uint8_t) override { throw std::logic_error("write"); }
    void writeWord(std::uint32_t, std::uint16_t) override { throw std::logic_error("write"); }
};

static void require(bool value)
{
    if (!value)
        throw std::runtime_error("Falha no teste de Bcc/DBcc");
}

static void tick(Moto68000 &cpu, unsigned cycles)
{
    while (cycles--)
        cpu.clock();
}

static void testByteAndBranch()
{
    struct PollBus : Bus
    {
        unsigned waits = 2;
        std::uint8_t value = 0x80;
        bool tryReadByte(std::uint32_t address, std::uint8_t &result) override
        {
            require(address == 0xffff81);
            if (waits)
            {
                --waits;
                return false;
            }
            reads.push_back(address);
            result = value;
            return true;
        }
    } bus;
    bus.words[4] = 0x4a38; // TST.B ($FF81).W
    bus.words[5] = 0xff81;
    bus.words[6] = 0x66fa; // BNE.S para 8
    bus.words[7] = 0x7001;
    bus.words[8] = 0x4e71;
    Moto68000 cpu(bus);
    Moto68000::State state{};
    state.pc = 8;
    state.sr = 0x0017;
    state.prefetch = {bus.words[4], bus.words[5]};
    cpu.restoreInstructionBoundary(state, 0x1000, 0x2000);
    tick(cpu, 8);
    require(cpu.pins().waiting && cpu.pins().functionCode == 1 && cpu.pins().lowerDataStrobe &&
            !cpu.pins().upperDataStrobe && cpu.state().sr == 0x0017);
    cpu.clock();
    bus.value = 0; // A primeira leitura já foi confirmada. Só a segunda deve ver zero.
    tick(cpu, 5);
    require(cpu.atInstructionBoundary() && cpu.state().pc == 12 && cpu.state().sr == 0x0018);
    tick(cpu, 10);
    require(cpu.atInstructionBoundary() && cpu.state().pc == 8);
    tick(cpu, 12);
    require(cpu.atInstructionBoundary() && cpu.state().pc == 12 && cpu.state().sr == 0x0014);
    tick(cpu, 8);
    require(cpu.atInstructionBoundary() && cpu.state().pc == 14 && cpu.state().instructions == 4);
    require(cpu.state().prefetch[0] == 0x7001 && cpu.state().prefetch[1] == 0x4e71);
    require(bus.reads == std::vector<std::uint32_t>{12, 0xffff81, 14, 8, 10, 12, 0xffff81, 14, 16});
}

static void delayedBranchPrefetch()
{
    struct DelayedBus : Bus
    {
        unsigned waits = 2;
        bool tryReadWord(std::uint32_t address, std::uint16_t &value) override
        {
            if (address == 14 && waits)
            {
                --waits;
                return false;
            }
            return Bus::tryReadWord(address, value);
        }
    } bus;
    bus.words[3] = 8;
    bus.words[4] = 0x6004; // BRA.S para 14
    bus.words[7] = 0x7001;
    bus.words[8] = 0x4e71;
    Moto68000 cpu(bus);
    cpu.reset();
    tick(cpu, 40);
    bus.reads.clear();
    tick(cpu, 4); // Dois ciclos internos e as duas primeiras fases da busca.
    cpu.setInterruptLevel(7);
    for (unsigned i = 0; i < 2; ++i)
    {
        cpu.clock();
        const auto &pins = cpu.pins();
        require(pins.active && pins.address == 14 && pins.phase == 2 && pins.waiting &&
                pins.addressStrobe && pins.upperDataStrobe && pins.lowerDataStrobe && bus.reads.empty());
    }
    cpu.setInterruptLevel(0);
    cpu.clock();
    bus.words[7] = 0x7002; // A palavra anterior já foi amostrada em DTACK.
    tick(cpu, 4);
    require(!cpu.atInstructionBoundary() && cpu.state().pc == 8 && cpu.state().instructions == 0);
    cpu.clock();
    require(cpu.atInstructionBoundary() && cpu.state().cycles == 52 && cpu.state().pc == 14 &&
            cpu.state().prefetch[0] == 0x7001 && cpu.state().prefetch[1] == 0x4e71);
    require(bus.reads == std::vector<std::uint32_t>{14, 16});
    cpu.clock(); // A borda de nível 7 retida interrompe antes do MOVEQ.
    require(!cpu.atInstructionBoundary() && !cpu.pins().active && cpu.state().instructions == 1);
}

int main()
{
    testByteAndBranch();
    delayedBranchPrefetch();
    // Valores esperados com C=V=0 para N, Z e resultado positivo não nulo.
    constexpr std::array<unsigned, 3> conditions{
        0xa954, // N=1
        0x9598, // Z=1
        0x5554  // N=Z=0
    };
    for (unsigned flags = 0; flags < 3; ++flags)
        for (unsigned condition = 2; condition < 16; ++condition)
            for (bool word : {false, true})
            {
                Bus bus;
                bus.words[3] = 8;
                bus.words[4] = flags == 0 ? 0x70ff : flags == 1 ? 0x7000
                                                                : 0x7001;
                bus.words[5] = std::uint16_t(0x6000 | (condition << 8) | (word ? 0 : 4));
                bus.words[6] = word ? 6 : 0x7201;
                bus.words[7] = word ? 0x7201 : 0x4e71;
                bus.words[8] = word ? 0x4e71 : 0x7202;
                bus.words[9] = word ? 0x7202 : 0x4e71;
                bus.words[10] = 0x4e71;
                bus.words[11] = 0x4e71;
                Moto68000 cpu(bus);
                cpu.reset();
                tick(cpu, 44); // Reset e MOVEQ que define as flags.
                const bool taken = (conditions[flags] & (1u << condition)) != 0;
                const auto before = bus.reads.size();
                const unsigned duration = taken ? 10 : word ? 12
                                                            : 8;
                tick(cpu, duration - 1);
                require(cpu.state().pc == 10 && cpu.state().instructions == 1);
                tick(cpu, 1);
                const unsigned target = taken ? (word ? 18 : 16) : (word ? 14 : 12);
                require(cpu.state().pc == target && cpu.state().cycles == 44 + duration);
                require(bus.reads.size() - before == (taken || word ? 2u : 1u));
                require(bus.reads[before] == (taken ? target : word ? 14u
                                                                    : 14u));
                require(cpu.state().prefetch[0] == (taken ? 0x7202 : 0x7201));
                tick(cpu, 4);
                require(cpu.state().data[1] == (taken ? 2u : 1u));
            }

    // DBcc não modifica CCR e decrementa somente a palavra baixa de Dn.
    for (unsigned scenario = 0; scenario < 4; ++scenario)
    {
        Bus bus;
        bus.words[3] = 8;
        bus.words[4] = scenario == 0 ? 0x7201 : scenario == 1 ? 0x7200
                                            : scenario == 2   ? 0x7200
                                                              : 0x72ff;
        bus.words[5] = scenario == 2 ? 0x57c9 : 0x51c9; // DBEQ ou DBF D1.
        bus.words[6] = 8;                               // Destino em $14.
        bus.words[7] = 0x7401;
        bus.words[8] = 0x4e71;
        bus.words[9] = 0x4e71;
        bus.words[10] = 0x7402;
        bus.words[11] = 0x4e71;
        Moto68000 cpu(bus);
        cpu.reset();
        tick(cpu, 44);
        const auto flagsBefore = cpu.state().sr;
        const auto readsBefore = bus.reads.size();
        const unsigned duration = scenario == 0 || scenario == 3 ? 10 : scenario == 1 ? 14
                                                                                      : 12;
        tick(cpu, duration - 1);
        require(cpu.state().pc == 10 && cpu.state().instructions == 1);
        tick(cpu, 1);
        require(cpu.state().cycles == 44 + duration && cpu.state().instructions == 2);
        require(cpu.state().pc == (scenario == 0 || scenario == 3 ? 20u : 14u));
        require(cpu.state().sr == flagsBefore);
        require(bus.reads.size() - readsBefore == (scenario == 1 ? 3u : 2u));
        require(cpu.state().prefetch[0] == (scenario == 0 || scenario == 3 ? 0x7402 : 0x7401));
        require(cpu.state().data[1] == (scenario == 0 ? 0u : scenario == 1 ? 0x0000ffffu
                                                         : scenario == 2   ? 0u
                                                                           : 0xfffffffeu));
    }
}
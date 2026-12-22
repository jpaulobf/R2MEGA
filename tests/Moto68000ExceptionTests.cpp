#include "Core/CPU/Moto68000/Moto68000.h"
#include <cstdint>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

using namespace R2MEGA::Core;

namespace
{
    struct Bus : M68KBus
    {
        std::unordered_map<std::uint32_t, std::uint16_t> words;
        std::vector<std::uint32_t> reads, writes;
        std::vector<M68KPins> trace;
        std::uint32_t failingAddress = 0xffffffff;
        bool failingWrite = false;
        unsigned waits = 0;

        std::uint8_t readByte(std::uint32_t) override { throw std::logic_error("byte inesperado"); }
        std::uint16_t readWord(std::uint32_t address) override
        {
            if (!failingWrite && address == failingAddress)
                throw M68KBusError("falha de leitura");
            reads.push_back(address);
            return words.count(address) ? words.at(address) : 0x4e71;
        }
        bool tryReadWord(std::uint32_t address, std::uint16_t &value) override
        {
            if (address == failingAddress && waits)
            {
                --waits;
                return false;
            }
            value = readWord(address);
            return true;
        }
        void writeByte(std::uint32_t, std::uint8_t) override { throw std::logic_error("byte inesperado"); }
        void writeWord(std::uint32_t address, std::uint16_t value) override
        {
            if (failingWrite && address == failingAddress)
                throw M68KBusError("falha de escrita");
            writes.push_back(address);
            words[address] = value;
        }
        void observe(const M68KPins &pins) override { trace.push_back(pins); }
    };

    void check(bool condition, const char *message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void run(Moto68000 &cpu, unsigned cycles)
    {
        while (cycles--)
            cpu.clock();
    }

    void setup(Bus &bus, std::uint16_t operandAddress, std::uint16_t opcode)
    {
        bus.words[0] = 0;
        bus.words[2] = 0x1000; // SSP
        bus.words[4] = 0;
        bus.words[6] = 0x0100; // PC
        bus.words[8] = 0;
        bus.words[10] = 0x0300; // Erro de barramento
        bus.words[12] = 0;
        bus.words[14] = 0x0200; // Erro de endereço
        bus.words[0x100] = 0x41f8;
        bus.words[0x102] = operandAddress;
        bus.words[0x104] = opcode;
        bus.words[0x106] = 0x4e71;
        bus.words[0x108] = 0x4e71;
        bus.words[0x200] = bus.words[0x300] = 0x7412; // MOVEQ #$12,D2
        bus.words[0x202] = bus.words[0x302] = 0x4e71;
        bus.words[0x204] = bus.words[0x304] = 0x4e71;
    }

    void checkBusErrorFrame(const Bus &bus, std::uint16_t opcode,
                            std::uint16_t address, std::uint16_t status)
    {
        check(bus.words.at(0xff2) == 0x2700, "SR salvo");
        check(bus.words.at(0xff4) == 0 && bus.words.at(0xff6) == 0x104, "PC salvo");
        check(bus.words.at(0xff8) == opcode, "IR salvo");
        check(bus.words.at(0xffa) == 0 && bus.words.at(0xffc) == address, "endereço salvo");
        check(bus.words.at(0xffe) == status, "estado da transferência salvo");
        check(bus.writes.size() == 7, "sete palavras de exceção");
    }

    void checkAddressErrorFrame(const Bus &bus, std::uint16_t opcode,
                                std::uint16_t address, std::uint16_t status,
                                std::uint16_t pc, std::uint16_t sr = 0x2700)
    {
        check(bus.words.at(0xffa) == sr, "SR salvo no erro de endereço");
        check(bus.words.at(0xffc) == 0 && bus.words.at(0xffe) == pc, "PC salvo no erro de endereço");
        check(bus.words.at(0xff8) == opcode, "IR salvo no erro de endereço");
        check(bus.words.at(0xff4) == 0 && bus.words.at(0xff6) == address, "endereço salvo no erro de endereço");
        check(bus.words.at(0xff2) == status, "estado da transferência salvo no erro de endereço");
        check(bus.writes.size() == 7, "sete palavras de exceção");
    }
}

int main()
{
    // O barramento só vê 24 bits. Após dois ciclos de espera, o erro de
    // pré-busca ainda precisa registrar o endereço lógico inteiro.
    for (const bool supervisor : {false, true})
    {
        Bus bus;
        Moto68000 cpu(bus);
        Moto68000::State initial;
        initial.pc = 0xab000100;
        initial.prefetch = {0x4e71, 0x4e71};
        initial.sr = supervisor ? 0x2700 : 0;
        cpu.restoreInstructionBoundary(initial, 0x2000, 0x1000);
        bus.failingAddress = 0x104;
        bus.waits = 2;
        run(cpu, 5);
        check(bus.trace.size() == 5 && bus.reads.empty(), "pré-busca interrompida");
        for (unsigned i = 0; i < bus.trace.size(); ++i)
        {
            const auto &p = bus.trace[i];
            check(p.active && !p.write && !p.dataValid && p.address == 0x104 &&
                      p.functionCode == (supervisor ? 6u : 2u) && p.phase == (i < 2 ? i : 2) &&
                      p.addressStrobe == (i != 0) && p.upperDataStrobe == (i != 0) &&
                      p.lowerDataStrobe == (i != 0) && p.waiting == (i == 2 || i == 3),
                  "sinais durante espera e erro de pré-busca");
        }
        const auto &fault = cpu.lastException();
        check(fault.vector == 2 && fault.addressValid && fault.address == 0xab000104 &&
                  cpu.state().instructions == 0 && cpu.state().prefetch == initial.prefetch,
              "erro de pré-busca preserva endereço e fila");
        cpu.clock();
        check(!cpu.pins().active, "a exceção deve encerrar a busca");
    }

    Bus odd;
    setup(odd, 0x0101, 0x3010); // MOVE.W (A0),D0 em endereço ímpar
    Moto68000 oddCpu(odd);
    oddCpu.reset();
    run(oddCpu, 48);
    check(oddCpu.state().pc == 0x104, "LEA concluído");
    const auto oddStart = odd.trace.size();
    run(oddCpu, 58);
    check(!oddCpu.halted() && oddCpu.state().pc == 0x200, "vetor de erro de endereço");
    check(oddCpu.state().address[7] == 0xff2, "pilha da exceção");
    checkAddressErrorFrame(odd, 0x3010, 0x0101, 0x3015, 0x106);
    check(odd.writes == std::vector<std::uint32_t>({0xffe, 0xffa, 0xffc, 0xff8, 0xff6, 0xff2, 0xff4}),
          "MOVE desalinhado escreve o quadro de endereço na ordem do 68000");
    for (unsigned phase = 0; phase < 4; ++phase)
    {
        const auto &pins = odd.trace.at(oddStart + phase);
        check(pins.addressError && !pins.addressStrobe && pins.address == 0x0100 &&
                  !pins.write && pins.phase == phase && pins.functionCode == 5,
              "leitura desalinhada apresenta o endereço durante quatro ciclos sem AS");
    }
    check(oddCpu.lastException().serial == 1 && oddCpu.lastException().vector == 3 &&
              oddCpu.lastException().pc == 0x104 && oddCpu.lastException().opcode == 0x3010 &&
              oddCpu.lastException().addressValid && oddCpu.lastException().address == 0x0101,
          "diagnóstico preserva a origem do erro de endereço");
    for (const auto &pins : odd.trace)
        check(!(pins.active && pins.address == 0x0101), "acesso ímpar não chegou ao barramento");
    run(oddCpu, 4);
    check(oddCpu.state().data[2] == 0x12 && oddCpu.state().pc == 0x202,
          "execução do tratador");

    Bus oddWrite;
    setup(oddWrite, 0x0101, 0x3080); // MOVE.W D0,(A0) em endereço ímpar
    Moto68000 oddWriteCpu(oddWrite);
    oddWriteCpu.reset();
    run(oddWriteCpu, 48 + 58);
    check(oddWriteCpu.state().pc == 0x200, "vetor de escrita desalinhada");
    checkAddressErrorFrame(oddWrite, 0x3080, 0x0101, 0x3085, 0x108, 0x2704);
    for (const auto &pins : oddWrite.trace)
        check(!(pins.active && pins.address == 0x0101), "escrita ímpar não chegou ao barramento");

    Bus oddLongWrite;
    setup(oddLongWrite, 0x0400, 0x2290); // MOVE.L (A0),(A1).
    oddLongWrite.words[0x400] = 0x8001;
    oddLongWrite.words[0x402] = 0x0001;
    Moto68000::State longMove;
    longMove.pc = 0x104;
    longMove.sr = 0x271f;
    longMove.prefetch = {0x2290, 0x4e71};
    longMove.address[0] = 0x400;
    longMove.address[1] = 0x501;
    Moto68000 longWriteCpu(oddLongWrite);
    longWriteCpu.restoreInstructionBoundary(longMove, 0, 0x1000);
    run(longWriteCpu, 66);
    check(longWriteCpu.state().pc == 0x200 &&
              oddLongWrite.reads == std::vector<std::uint32_t>({0x400, 0x402, 12, 14, 0x200, 0x202}),
          "MOVE.L lê a origem antes da tentativa de escrita, sem pré-busca antecipada");
    checkAddressErrorFrame(oddLongWrite, 0x2290, 0x0501, 0x2285, 0x108, 0x2710);

    Bus oddShift;
    setup(oddShift, 0x0401, 0xe3df); // LSL.W (A7)+ em modo usuário.
    Moto68000::State shiftState;
    shiftState.pc = 0x104;
    shiftState.sr = 0x0019;
    shiftState.prefetch = {0xe3df, 0x4e71};
    Moto68000 shiftCpu(oddShift);
    shiftCpu.restoreInstructionBoundary(shiftState, 0x0401, 0x1000);
    run(shiftCpu, 58);
    check(shiftCpu.atInstructionBoundary() && shiftCpu.state().pc == 0x200 &&
              shiftCpu.supervisorStackPointer() == 0xff2 && shiftCpu.userStackPointer() == 0x0403,
          "LSL.W desalinhado conserva o pós-incremento e usa o SSP");
    checkAddressErrorFrame(oddShift, 0xe3df, 0x0401, 0xe3d1, 0x106, 0x0019);
    for (unsigned phase = 0; phase < 4; ++phase)
    {
        const auto &pins = oddShift.trace.at(phase);
        check(pins.addressError && !pins.addressStrobe && pins.address == 0x0400 &&
                  !pins.write && pins.phase == phase && pins.functionCode == 1,
              "LSL.W apresenta a leitura desalinhada durante quatro ciclos sem AS");
    }

    for (unsigned sr : {0u, 0x2700u})
        for (std::uint16_t opcode : {0x6001, 0x6600, 0x51cf, 0x50cf}) // BRA.B, BNE.W, DBF, DBT
            for (unsigned count : {0xabcd0000u, 0xabcd0002u})
            {
                Bus bus;
                setup(bus, 0, 0);
                Moto68000 cpu(bus);
                Moto68000::State initial;
                initial.pc = 0x100;
                initial.sr = sr;
                initial.data[7] = count;
                initial.prefetch = {opcode, 1};
                cpu.restoreInstructionBoundary(initial, 0x1800, 0x1000);
                if (opcode == 0x50cf)
                {
                    run(cpu, 12);
                    check(cpu.state().pc == 0x104 && cpu.state().data[7] == count &&
                              bus.writes.empty(),
                          "DBT ignora destino ímpar");
                    continue;
                }
                run(cpu, 60);
                const unsigned fc = sr ? 6 : 2;
                for (unsigned phase = 0; phase < 4; ++phase)
                {
                    const auto &pins = bus.trace.at(2 + phase);
                    check(pins.addressError && !pins.addressStrobe && !pins.active &&
                              pins.phase == phase && pins.functionCode == fc && pins.address == 0x102,
                          "tentativa de busca de branch sem AS");
                }
                check(cpu.atInstructionBoundary() && cpu.state().pc == 0x200 &&
                          cpu.state().data[7] == count,
                      "branch abortado preserva contador");
                check(bus.writes == std::vector<std::uint32_t>{0xffe, 0xffa, 0xffc, 0xff8, 0xff6, 0xff2, 0xff4},
                      "ordem de escrita do quadro de branch");
                check(bus.words.at(0xff2) == ((opcode & 0xffe0) | 0x10 | fc) &&
                          bus.words.at(0xff4) == 0 && bus.words.at(0xff6) == 0x103 &&
                          bus.words.at(0xff8) == opcode && bus.words.at(0xffa) == sr &&
                          bus.words.at(0xffc) == 0 && bus.words.at(0xffe) == (opcode == 0x51cf ? 0x104 : 0x102),
                      "quadro de erro de endereço de branch");
            }

    Bus readFault;
    setup(readFault, 0x0400, 0x3010);
    readFault.failingAddress = 0x0400;
    readFault.waits = 2;
    Moto68000 readCpu(readFault);
    readCpu.reset();
    run(readCpu, 48 + 2 + 3 + 49);
    check(!readCpu.halted() && readCpu.state().pc == 0x300, "vetor de erro de leitura");
    checkBusErrorFrame(readFault, 0x3010, 0x0400, 0x15);
    check(readCpu.lastException().serial == 1 && readCpu.lastException().vector == 2 &&
              readCpu.lastException().addressValid && readCpu.lastException().address == 0x0400,
          "diagnóstico preserva a origem do erro de barramento");

    Bus illegal;
    setup(illegal, 0x0400, 0x3010);
    illegal.words[0x100] = 0x4afc; // ILLEGAL.
    Moto68000 illegalCpu(illegal);
    illegalCpu.reset();
    for (unsigned cycle = 0; cycle < 60 && !illegalCpu.lastException().serial; ++cycle)
        illegalCpu.clock();
    check(illegalCpu.lastException().serial == 1 && illegalCpu.lastException().vector == 4 &&
              illegalCpu.lastException().pc == 0x100 && illegalCpu.lastException().opcode == 0x4afc &&
              !illegalCpu.lastException().addressValid,
          "diagnóstico preserva PC e opcode antes do tratador de instrução ilegal");
    illegalCpu.reset();
    check(illegalCpu.lastException().serial == 0, "reset limpa o diagnóstico anterior");

    for (const auto [opcode, vector] : {std::pair{0x4e74u, 4u}, std::pair{0x7100u, 4u},
                                        std::pair{0x1008u, 4u}, std::pair{0x1040u, 4u}, // MOVE.B com An.
                                        std::pair{0xa123u, 10u}, std::pair{0xf456u, 11u}})
    {
        Bus bus;
        bus.words[vector * 4] = 0;
        bus.words[vector * 4 + 2] = 0x200;
        bus.words[0x200] = 0x7412;
        bus.words[0x202] = 0x4e71;
        Moto68000 cpu(bus);
        Moto68000::State initial{};
        initial.pc = 0x100;
        initial.sr = 0x8004;
        initial.prefetch = {static_cast<std::uint16_t>(opcode), 0x4e71};
        cpu.restoreInstructionBoundary(initial, 0x1800, 0x1000);
        run(cpu, 34);
        check(cpu.atInstructionBoundary() && cpu.state().pc == 0x200 &&
                  cpu.state().prefetch[0] == 0x7412 && cpu.state().instructions == 0,
              "opcode reservado chega ao tratador em 34 ciclos");
        check(cpu.userStackPointer() == 0x1800 && cpu.supervisorStackPointer() == 0xffa &&
                  cpu.state().sr == 0x2004 && bus.words.at(0xffa) == 0x8004 &&
                  bus.words.at(0xffc) == 0 && bus.words.at(0xffe) == 0x100,
              "exceção de opcode preserva PC e SR na pilha de supervisor");
        check(bus.writes == std::vector<std::uint32_t>({0xffe, 0xffa, 0xffc}) &&
                  bus.reads == std::vector<std::uint32_t>({vector * 4, vector * 4 + 2, 0x200, 0x202}),
              "sequência de empilhamento, vetor e pré-busca para opcode reservado");
    }

    for (std::uint16_t opcode : {std::uint16_t(0xd2d8),  // ADDA.W (A0)+,A1.
                                 std::uint16_t(0x93d8),  // SUBA.L (A0)+,A1.
                                 std::uint16_t(0xb3d8)}) // CMPA.L (A0)+,A1.
    {
        Bus bus;
        bus.words[12] = 0;
        bus.words[14] = 0x200;
        Moto68000 cpu(bus);
        Moto68000::State initial{};
        initial.pc = 0x100;
        initial.sr = 0x2713;
        initial.address[0] = 0x401;
        initial.address[1] = 0x600;
        initial.prefetch = {opcode, 0x4e71};
        cpu.restoreInstructionBoundary(initial, 0x1800, 0x1000);
        run(cpu, 58);
        check(cpu.atInstructionBoundary() && cpu.state().pc == 0x200 &&
                  cpu.state().address[0] == (opcode == 0xd2d8 ? 0x403u : 0x401u) &&
                  cpu.state().address[1] == 0x600,
              "aritmética em An preserva o destino e só efetiva pós-incremento de palavra antes da falha");
        checkAddressErrorFrame(bus, opcode, 0x401, (opcode & 0xffe0) | 0x15, 0x102, initial.sr);
        for (unsigned phase = 0; phase < 4; ++phase)
        {
            const auto &pins = bus.trace.at(phase);
            check(pins.addressError && pins.phase == phase && pins.address == 0x400 &&
                      !pins.addressStrobe && !pins.write && pins.functionCode == 5,
                  "aritmética em An apresenta o endereço desalinhado antes do quadro de exceção");
        }
    }

    Bus writeFault;
    setup(writeFault, 0x0400, 0x3080); // MOVE.W D0,(A0)
    writeFault.failingAddress = 0x0400;
    writeFault.failingWrite = true;
    Moto68000 writeCpu(writeFault);
    writeCpu.reset();
    run(writeCpu, 48 + 3 + 49);
    check(!writeCpu.halted() && writeCpu.state().pc == 0x300, "vetor de erro de escrita");
    checkBusErrorFrame(writeFault, 0x3080, 0x0400, 0x05);

    Bus doubleFault;
    setup(doubleFault, 0x0101, 0x3010);
    doubleFault.failingAddress = 0xffe;
    doubleFault.failingWrite = true;
    Moto68000 doubleCpu(doubleFault);
    doubleCpu.reset();
    run(doubleCpu, 48 + 20);
    check(doubleCpu.halted() && doubleCpu.state().pc == 0x104,
          "falha durante a exceção interrompe a CPU");

    Bus badHandler;
    setup(badHandler, 0x0101, 0x3010);
    badHandler.words[14] = 0x0201; // Vetor de erro de endereço aponta para endereço ímpar.
    Moto68000 badHandlerCpu(badHandler);
    badHandlerCpu.reset();
    run(badHandlerCpu, 48 + 50);
    check(badHandlerCpu.halted(), "falha na busca do tratador interrompe a CPU");

    Bus badReset;
    setup(badReset, 0x0400, 0x3010);
    badReset.failingAddress = 0;
    Moto68000 badResetCpu(badReset);
    badResetCpu.reset();
    run(badResetCpu, 16 + 3);
    check(badResetCpu.halted() && !badResetCpu.resetComplete(),
          "falha na leitura do vetor de reset interrompe a CPU");

    Bus userFault;
    setup(userFault, 0x0101, 0x3010);
    userFault.words[0x100] = 0x4e73; // RTE carrega o SR de usuário.
    userFault.words[0x1000] = 0;
    userFault.words[0x1002] = 0;
    userFault.words[0x1004] = 0x0120;
    userFault.words[0x120] = 0x41f8;
    userFault.words[0x122] = 0x0101;
    userFault.words[0x124] = 0x3010;
    userFault.words[0x126] = 0x4e71;
    userFault.words[0x128] = 0x4e71;
    Moto68000 userFaultCpu(userFault);
    userFaultCpu.reset();
    run(userFaultCpu, 40 + 20 + 8 + 58);
    check(userFaultCpu.state().pc == 0x200 && userFaultCpu.state().sr == 0x2000 &&
              userFaultCpu.state().address[7] == 0xff8,
          "erro de usuário troca para o SSP");
    check(userFault.words.at(0x1000) == 0 && userFault.words.at(0x1004) == 0x126 &&
              userFault.words.at(0xffe) == 0x3010 && userFault.words.at(0xff8) == 0x3011,
          "quadro de erro conserva modo usuário e código de função 1");

    Bus unlink;
    setup(unlink, 0x0401, 0x4e5e);
    Moto68000::State unlinkState;
    unlinkState.pc = 0x104;
    unlinkState.prefetch = {0x4e5e, 0x4e71};
    unlinkState.address[6] = 0x0401;
    Moto68000 unlinkCpu(unlink);
    unlinkCpu.restoreInstructionBoundary(unlinkState, 0, 0x1000);
    run(unlinkCpu, 58);
    check(!unlinkCpu.halted() && unlinkCpu.state().pc == 0x200 &&
              unlinkCpu.supervisorStackPointer() == 0xff2 && unlinkCpu.state().address[6] == 0x0401,
          "UNLK desalinhado empilha no SSP original e preserva An");
    checkAddressErrorFrame(unlink, 0x4e5e, 0x0401, 0x4e55, 0x108);

    Bus exceptionFault;
    setup(exceptionFault, 0x0400, 0x3010);
    exceptionFault.words[0x100] = 0x4afc; // ILLEGAL usa o vetor 4.
    exceptionFault.failingAddress = 0x10; // Falha na leitura do vetor 4.
    Moto68000 exceptionFaultCpu(exceptionFault);
    exceptionFaultCpu.reset();
    run(exceptionFaultCpu, 40 + 21 + 49);
    check(!exceptionFaultCpu.halted() && exceptionFaultCpu.state().pc == 0x300 &&
              exceptionFaultCpu.state().address[7] == 0xfec,
          "erro de barramento durante exceção comum usa o vetor 2");
    check(exceptionFault.words.at(0xff0) == 0x0010 &&
              exceptionFault.words.at(0xff6) == 0x0010 &&
              exceptionFault.words.at(0xff8) == 0x1d,
          "quadro registra vetor e contexto de exceção");
}
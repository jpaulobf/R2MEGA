#include "Z80.h"
#include <stdexcept>
#include <string>

namespace R2MEGA::Core
{
    namespace
    {
        using Byte = std::uint8_t;
        using Word = std::uint16_t;
        // Combina os bytes sem depender da ordem nativa do processador hospedeiro.
        constexpr Word word(Byte high, Byte low) { return static_cast<Word>((high << 8) | low); }

        // Após M1, agenda apenas ciclos conhecidos sem efeitos intermediários.
        // DJNZ, por exemplo, tem um T-state interno antes do deslocamento.
        enum class Following : Byte
        {
            Decode,
            Immediate,
            Immediate16,
            Prefix,
            Complete,
            Relative,
            Port
        };
        constexpr auto following = []
        {
            std::array<Following, 256> table{};
            for (unsigned op = 0; op < table.size(); ++op)
            {
                // Instruções sem prefixo que terminam em M1. Exclui operandos (HL).
                const unsigned y = (op >> 3) & 7, z = op & 7;
                if (op == 0x00 || op == 0x08 || (op < 0x40 && z == 7) ||
                    (op < 0x40 && (z == 4 || z == 5) && y != 6) ||
                    (op >= 0x40 && op < 0x80 && y != 6 && z != 6) ||
                    (op >= 0x80 && op < 0xc0 && z != 6) ||
                    op == 0x76 || op == 0xd9 || op == 0xe9 || op == 0xeb || op == 0xf3 || op == 0xfb)
                    table[op] = Following::Complete;
                else if (op == 0xcb || op == 0xed || op == 0xdd || op == 0xfd)
                    table[op] = Following::Prefix;
                else if ((op & 0xcf) == 0x01 || (op & 0xe7) == 0x22 || // LD rr,nn e LD com (nn)
                         (op & 0xc7) == 0xc2 || op == 0xc3 ||          // JP
                         (op & 0xc7) == 0xc4 || op == 0xcd)            // CALL
                    table[op] = Following::Immediate16;
                else if ((op & 0xe7) == 0x20 || op == 0x18)
                    table[op] = Following::Relative;
                else if (op == 0xd3 || op == 0xdb)
                    table[op] = Following::Port;
                else if ((op & 0xc7) == 0x06 || (op & 0xc7) == 0xc6) // LD r,n e ALU n
                    table[op] = Following::Immediate;
            }
            return table;
        }();
    }

    Z80::CycleKind Z80::firstCycle() const
    {
        if (!s_.prefix && s_.nmiPending)
            return CycleKind::NMI;
        if (!s_.prefix && s_.irq && s_.iff1 && !s_.eiDelay)
            return CycleKind::Interrupt;
        return CycleKind::Fetch;
    }

    unsigned Z80::instruction()
    {
        unsigned duration;
        flagsChanged_ = false;
        const auto first = firstCycle();
        if (first == CycleKind::NMI)
        {
            s_.nmiPending = false;
            s_.halted = false;
            s_.iff1 = false;
            access(CycleKind::NMI, s_.pc, 5);
            refresh();
            push(s_.pc);
            s_.wz = s_.pc = 0x66;
            s_.q = 0;
            s_.p = false;
            duration = 11;
        }
        else if (first == CycleKind::Interrupt)
        {
            s_.halted = false;
            s_.iff1 = s_.iff2 = false;
            if (s_.p)
                s_.f &= ~PV;
            s_.p = false;
            const auto vector = access(CycleKind::Interrupt, s_.pc, s_.im == 0 ? 6 : 7);
            refresh();
            if (s_.im == 0)
            {
                duration = execute(vector) + 2;
                if (!s_.prefix && s_.eiDelay)
                    --s_.eiDelay;
            }
            else
            {
                push(s_.pc);
                s_.wz = s_.pc = s_.im == 1 ? 0x38 : read16(word(s_.i, vector));
                duration = s_.im == 1 ? 13 : 19;
            }
            s_.q = flagsChanged_ ? s_.f : 0;
        }
        else
        {
            s_.p = false;
            duration = execute(fetch());
            if (!s_.prefix)
                finishInstruction();
        }
        return duration;
    }

    void Z80::finishInstruction()
    {
        s_.q = flagsChanged_ ? s_.f : 0;
        if (s_.eiDelay)
            --s_.eiDelay;
    }

    Byte Z80::access(CycleKind kind, Word address, unsigned length, Byte value)
    {
        if (!length && kind != CycleKind::Reti)
            return 0;
        if (!active_)
            throw std::logic_error("Unexpected Z80 transfer after M1.");
        if (cursor_ < completedCount_)
        {
            const auto &done = completed_[cursor_++];
            if (done.kind != kind || done.address != address || done.length != length || done.data != value)
                throw std::logic_error("Z80 micro-operation replay diverged.");
            decoderPins_.address = kind == CycleKind::Fetch || kind == CycleKind::NMI || kind == CycleKind::Interrupt
                                       ? done.refreshAddress
                                       : address;
            return done.result;
        }
        cycle_ = {kind, address, word(s_.i, s_.r), value, 0, 0, length};
        // Retorna ao sequenciador sem criar uma exceção para cada transferência.
        // IMPORTANTE: entre este ponto e resume(), os temporários do decodificador devem
        // permanecer triviais, sem RAII/destrutores. Nenhum periférico é consultado aqui.
        std::longjmp(yieldPoint_, 1);
    }

    void Z80::idle(unsigned length) { access(CycleKind::Internal, decoderPins_.address, length); }
    void Z80::internalCycle(unsigned length) { access(CycleKind::InternalCycle, decoderPins_.address, length); }
    Byte Z80::read(Word address) { return access(CycleKind::Read, address, 3); }
    void Z80::write(Word address, Byte value) { access(CycleKind::Write, address, 3, value); }

    void Z80::resume()
    {
        const auto elapsed = s_.cycles;
        for (;;)
        {
            s_ = initial_;
            cursor_ = 0;
            decoderPins_ = {};
#if defined(__MINGW32__) && defined(__x86_64__)
            // MinGW x64: frame nulo usa a variante sem SEH, evitando unwind a cada micro-operação.
            // O trecho suspenso contém somente temporários triviais, conforme o contrato de access().
            if (_setjmp(yieldPoint_, nullptr) == 0)
#else
            if (setjmp(yieldPoint_) == 0)
#endif
            {
                const auto expected = instruction();
                unsigned actual = 0;
                for (unsigned i = 0; i < completedCount_; ++i)
                    actual += completed_[i].length;
                if (actual != expected)
                    throw std::logic_error("Z80 internal timing mismatch: " + std::to_string(actual) + " / " + std::to_string(expected));
                active_ = false;
            }
            else
            {
                if (cycle_.kind == CycleKind::Reti)
                {
                    if (completedCount_ == completed_.size())
                        throw std::logic_error("Z80 micro-operation capacity exceeded.");
                    bus_.reti();
                    completed_[completedCount_++] = cycle_;
                    continue;
                }
            }
            break;
        }
        // Os níveis recebidos durante a instrução pertencem à linha do tempo externa.
        s_.cycles = elapsed;
        s_.irq = irqLine_;
        s_.nmiLine = nmiLevel_;
        s_.nmiPending = nmiPending_;
        s_.wait = waitLine_;
        s_.busRequest = busRequestLine_;
    }

    bool Z80::continueFetch()
    {
        if (completedCount_ > 2 || completed_[0].kind != CycleKind::Fetch || initial_.prefix)
            return false;
        const Byte opcode = completed_[0].result;
        const auto next = following[opcode];
        if (next == Following::Decode)
            return false;
        if (completedCount_ == 2 && next != Following::Immediate16)
        {
            // O operando já foi lido. O decodificador continua responsável
            // por validar o histórico e aplicar os efeitos ao fim do ciclo.
            if (next == Following::Relative && (opcode == 0x18 || condition((opcode >> 3) & 3)))
                cycle_ = {CycleKind::InternalCycle, cycle_.address, word(s_.i, s_.r), 0, 0, 0, 5};
            else if (next == Following::Port)
            {
                const bool output = opcode == 0xd3;
                cycle_ = {output ? CycleKind::Output : CycleKind::Input, word(s_.a, cycle_.result),
                          word(s_.i, s_.r), output ? s_.a : Byte{0}, 0, 0, 4};
            }
            else
                return false;
            ++s_.pc;
            return true;
        }

        if (next == Following::Complete && (cycle_.length != 4 || cycle_.address != initial_.pc || cycle_.data))
            throw std::logic_error("Invalid Z80 M1 cycle.");

        // Avança como fetch()/immediate(), sem repetir a leitura do barramento.
        ++s_.pc;
        if (completedCount_ == 1)
            refresh();
        if (next == Following::Complete)
        {
            // O ciclo M1 já terminou. Só restam cálculos de registradores.
            // access() rejeita qualquer nova transferência fora do sequenciador.
            active_ = false;
            flagsChanged_ = false;
            if (base(opcode, 0) != 4)
                throw std::logic_error("Unexpected Z80 M1 duration.");
            finishInstruction();
        }
        else if (next == Following::Prefix)
        {
            if (opcode == 0xdd || opcode == 0xfd)
                s_.q = 0;
            cycle_ = {CycleKind::Fetch, s_.pc, word(s_.i, s_.r), 0, 0, 0, 4};
        }
        else
            cycle_ = {CycleKind::Read, s_.pc, word(s_.i, s_.r), 0, 0, 0, 3};
        return true;
    }

    bool Z80::tick()
    {
        // Durante BUSACK, nenhuma instrução ou interrupção nova pode começar.
        if (!active_ && busRequestLine_)
        {
            pins_ = {};
            pins_.signals = Z80Pins::BusAck;
            pins_.addressValid = false;
            ++s_.cycles;
            bus_.clock(pins_);
            return false;
        }
        if (!active_)
        {
            initial_ = s_;
            completedCount_ = 0;
            active_ = true;
            // Sem interrupção aceita, o primeiro ciclo é sempre M1, inclusive
            // em HALT. O barramento só lê o opcode na fase 2, como nos prefixos.
            const auto first = firstCycle();
            if (first == CycleKind::Fetch)
            {
                if (!s_.halted)
                    s_.p = false;
                cycle_ = {CycleKind::Fetch, s_.pc, word(s_.i, s_.r), 0, 0, 0, 4};
            }
            else
            {
                if (first == CycleKind::NMI)
                    nmiPending_ = false;
                resume();
            }
        }
        pins_ = {};
        pins_.address = cycle_.address;
        const auto kind = cycle_.kind;
        const auto phase = cycle_.phase;
        if (s_.busRequest && phase == 0 && kind != CycleKind::Internal)
        {
            pins_.signals = Z80Pins::BusAck;
            pins_.addressValid = false;
            ++s_.cycles;
            bus_.clock(pins_);
            return false;
        }
        switch (kind)
        {
        case CycleKind::Fetch:
        case CycleKind::NMI:
            if (phase < 2)
                pins_.signals = Z80Pins::M1;
            if (phase == 1)
                pins_.signals |= Z80Pins::Memory | Z80Pins::Read;
            if (phase >= 2)
            {
                pins_.address = cycle_.refreshAddress;
                if (phase < 4)
                    pins_.signals = Z80Pins::Refresh | Z80Pins::Memory;
                if (phase == 2)
                {
                    cycle_.result = bus_.readMemory(cycle_.address);
                    pins_.data = cycle_.result;
                    pins_.dataValid = true;
                }
            }
            break;
        case CycleKind::Read:
            if (phase == 1)
                pins_.signals = Z80Pins::Memory | Z80Pins::Read;
            if (phase == 2)
            {
                cycle_.result = bus_.readMemory(cycle_.address);
                pins_.data = cycle_.result;
                pins_.dataValid = true;
            }
            break;
        case CycleKind::Write:
            if (phase == 1)
            {
                pins_.signals = Z80Pins::Memory | Z80Pins::Write;
                pins_.data = cycle_.data;
                pins_.dataValid = true;
            }
            if (phase == 2)
                bus_.writeMemory(cycle_.address, cycle_.data);
            break;
        case CycleKind::Input:
        case CycleKind::Output:
            if (phase == 2)
            {
                pins_.signals = Z80Pins::IO | (kind == CycleKind::Input ? Z80Pins::Read : Z80Pins::Write);
                if (kind == CycleKind::Output)
                {
                    pins_.data = cycle_.data;
                    pins_.dataValid = true;
                }
            }
            if (phase == 3)
            {
                if (kind == CycleKind::Input)
                {
                    cycle_.result = bus_.input(cycle_.address);
                    pins_.data = cycle_.result;
                    pins_.dataValid = true;
                }
                else
                    bus_.output(cycle_.address, cycle_.data);
            }
            break;
        case CycleKind::Interrupt:
            if (phase < 4)
                pins_.signals = Z80Pins::M1;
            if (phase == 2 || phase == 3)
                pins_.signals |= Z80Pins::IO;
            if (phase >= 4)
            {
                pins_.address = cycle_.refreshAddress;
                if (phase < 6)
                    pins_.signals = Z80Pins::Refresh | Z80Pins::Memory;
                if (phase == 4)
                {
                    cycle_.result = bus_.interruptAcknowledge();
                    pins_.data = cycle_.result;
                    pins_.dataValid = true;
                }
            }
            break;
        case CycleKind::Internal:
        case CycleKind::InternalCycle:
        case CycleKind::Reti:
            break;
        }
        ++s_.cycles;
        bus_.clock(pins_);
        const unsigned waitPhase = kind == CycleKind::Input || kind == CycleKind::Output ? 2 : kind == CycleKind::Interrupt ? 3
                                                                                                                            : 1;
        const bool waitable = kind != CycleKind::Internal && kind != CycleKind::InternalCycle && kind != CycleKind::Reti;
        if (waitable && phase == waitPhase && waitLine_)
            return false;
        if (++cycle_.phase == cycle_.length)
        {
            if (completedCount_ == completed_.size())
                throw std::logic_error("Z80 micro-operation capacity exceeded.");
            completed_[completedCount_++] = cycle_;
            // Em HALT, M1 lê a memória e renova R, mas ignora o opcode e
            // mantém PC. Os sinais recebidos durante a busca ficam em s_.
            if (s_.halted && kind == CycleKind::Fetch && completedCount_ == 1)
            {
                refresh();
                s_.q = 0;
                s_.p = false;
                active_ = false;
            }
            else if (!continueFetch())
                resume();
        }
        return !active_;
    }

    unsigned Z80::step()
    {
        const auto start = s_.cycles;
        while (!tick())
        {
        }
        return static_cast<unsigned>(s_.cycles - start);
    }

    std::uint64_t Z80::runCycles(std::uint64_t budget)
    {
        for (std::uint64_t i = 0; i < budget; ++i)
            tick();
        return budget;
    }

    Z80::Snapshot Z80::snapshot() const
    {
        Snapshot result;
        result.state = s_;
        result.initial = initial_;
        result.pins = pins_;
        result.completed = completed_;
        result.cycle = cycle_;
        result.completedCount = completedCount_;
        result.active = active_;
        return result;
    }

    void Z80::restore(const Snapshot &saved)
    {
        const auto validState = [](const State &s)
        { return s.im <= 2 && s.eiDelay <= 2 &&
                 (s.prefix == 0 || s.prefix == 0xdd || s.prefix == 0xfd); };
        const auto validCycle = [](const Cycle &c)
        { return static_cast<unsigned>(c.kind) <= static_cast<unsigned>(CycleKind::Reti) &&
                 c.phase <= c.length && c.length <= 64; };
        if (!validState(saved.state) || !validState(saved.initial) || saved.completedCount > saved.completed.size() ||
            !validCycle(saved.cycle) ||
            (saved.active && (saved.cycle.kind == CycleKind::Reti || saved.cycle.length == 0 ||
                              saved.cycle.phase >= saved.cycle.length || saved.completedCount == saved.completed.size())))
            throw std::invalid_argument("Invalid Z80 snapshot.");
        for (unsigned i = 0; i < saved.completedCount; ++i)
            if (!validCycle(saved.completed[i]) ||
                (saved.completed[i].kind == CycleKind::Reti
                     ? saved.completed[i].length != 0 || saved.completed[i].phase != 0
                     : saved.completed[i].length == 0 || saved.completed[i].phase != saved.completed[i].length))
                throw std::invalid_argument("Invalid Z80 cycle snapshot.");
        // O snapshot é opaco: todos os campos foram produzidos pela própria CPU.
        active_ = false;
        installState(saved.state);
        initial_ = saved.initial;
        pins_ = saved.pins;
        completed_ = saved.completed;
        cycle_ = saved.cycle;
        completedCount_ = saved.completedCount;
        active_ = saved.active;
    }
}
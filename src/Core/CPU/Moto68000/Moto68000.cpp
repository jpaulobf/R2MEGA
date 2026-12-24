#include "Core/CPU/Moto68000/Moto68000.h"
#include "Core/State/StateArchive.h"
#include "Core/Bus/M68KBus.h"
#include <stdexcept>
#include <utility>

namespace R2MEGA::Core
{
    void Moto68000::archiveState(StateArchive &ar)
    {
        // O sequenciador salvo já contém tudo para retomar qualquer fase.
        if (ar.reading())
            transferLatch_.active = false;
        ar(state_.data, state_.address, state_.pc, state_.prefetch, state_.instructions, state_.sr,
           state_.cycles);
        ar(lastException_.serial, lastException_.vector, lastException_.pc, lastException_.opcode,
           lastException_.address, lastException_.addressValid);
        ar(pins_.address, pins_.data, pins_.phase, pins_.functionCode, pins_.active, pins_.addressStrobe,
           pins_.upperDataStrobe, pins_.lowerDataStrobe, pins_.waiting, pins_.dataValid, pins_.write,
           pins_.readModifyWrite, pins_.resetAsserted, pins_.addressError, pins_.interruptAcknowledge,
           pins_.interruptLevel);
        ar(interruptResponse_.kind, interruptResponse_.vector);
        ar(active_, resetRead_, startupCycles_, busPhase_, pendingWord_, branchActive_, branchIdle_,
           branchRead_, branchTarget_, branchReadsNeeded_, branchIdleNeeded_, branchTaken_, branchDbccExpired_,
           quickLongActive_, quickIdle_, controlOp_, controlStage_, controlIdle_, controlExtensionPending_,
           controlTarget_, controlReturn_, controlIr_, controlNextOpcode_, controlNextFollowing_,
           controlExtensions_, memoryOp_, memoryStage_, memoryPrefetch_, memoryValue_, memoryIdle_,
           pendingByte_, halted_, stopped_, exceptionActive_, exceptionLongFrame_, exceptionShortSequence_,
           exceptionAccurateAddress_, exceptionInstructionContext_, interruptException_,
           interruptAcknowledged_, acknowledgedLevel_, exceptionIdle_, exceptionStage_, exceptionVector_,
           exceptionPc_, exceptionAddress_, exceptionTarget_, exceptionSr_, exceptionIr_, exceptionStatus_,
           returnActive_, returnCcrOnly_, returnStage_, returnSr_, returnIr_, returnPc_, ssp_, usp_,
           interruptLevel_, level7EdgePending_, traceInstruction_, tracePending_, traceDeferred_);
        ar(scc_.phase, scc_.mode, scc_.reg, scc_.extensions, scc_.streamIndex, scc_.idle, scc_.extension,
           scc_.nextOpcode, scc_.nextFollowing, scc_.address, scc_.value);
        ar(combinedMove_.phase, combinedMove_.size, combinedMove_.sourceMode, combinedMove_.sourceReg,
           combinedMove_.targetMode, combinedMove_.targetReg, combinedMove_.sourceExtensions,
           combinedMove_.targetExtensions, combinedMove_.sourceFetchesLeft, combinedMove_.targetFetchesLeft,
           combinedMove_.streamIndex, combinedMove_.sourceReads, combinedMove_.targetWrites,
           combinedMove_.sourceIdle, combinedMove_.targetIdle, combinedMove_.immediate,
           combinedMove_.specialAbsoluteLong, combinedMove_.sourceAddressReady,
           combinedMove_.targetAddressReady, combinedMove_.sourceExtension, combinedMove_.targetExtension,
           combinedMove_.nextOpcode, combinedMove_.nextFollowing, combinedMove_.sourceAddress,
           combinedMove_.targetAddress, combinedMove_.value);
        ar(testClearCompare_.kind, testClearCompare_.phase, testClearCompare_.size, testClearCompare_.mode,
           testClearCompare_.reg, testClearCompare_.destination, testClearCompare_.extensions,
           testClearCompare_.fetchesLeft, testClearCompare_.streamIndex, testClearCompare_.leadingIdle,
           testClearCompare_.idle, testClearCompare_.finalIdle, testClearCompare_.reads,
           testClearCompare_.writes, testClearCompare_.addressReady, testClearCompare_.extension,
           testClearCompare_.nextOpcode, testClearCompare_.nextFollowing, testClearCompare_.address,
           testClearCompare_.value);
        ar(arithmetic_.phase, arithmetic_.logic, arithmetic_.unary, arithmetic_.subtract,
           arithmetic_.addressDestination, arithmetic_.memoryDestination, arithmetic_.immediateInstruction,
           arithmetic_.quickInstruction, arithmetic_.compareOnly, arithmetic_.checkBounds, arithmetic_.size,
           arithmetic_.mode, arithmetic_.reg, arithmetic_.dataReg, arithmetic_.quickCount,
           arithmetic_.extensions, arithmetic_.immediateWords, arithmetic_.fetchesLeft,
           arithmetic_.streamIndex, arithmetic_.leadingIdle, arithmetic_.idle, arithmetic_.finalIdle,
           arithmetic_.reads, arithmetic_.writes, arithmetic_.addressReady, arithmetic_.extension,
           arithmetic_.nextOpcode, arithmetic_.nextFollowing, arithmetic_.flags, arithmetic_.address,
           arithmetic_.operand, arithmetic_.result);
        ar(multiplyDivide_.phase, multiplyDivide_.divide, multiplyDivide_.signedOperation,
           multiplyDivide_.overflow, multiplyDivide_.mode, multiplyDivide_.reg, multiplyDivide_.destination,
           multiplyDivide_.extensions, multiplyDivide_.fetchesLeft, multiplyDivide_.streamIndex,
           multiplyDivide_.idle, multiplyDivide_.addressReady, multiplyDivide_.extension,
           multiplyDivide_.nextOpcode, multiplyDivide_.nextFollowing, multiplyDivide_.source,
           multiplyDivide_.address, multiplyDivide_.result);
        ar(extendedArithmetic_.phase, extendedArithmetic_.subtract, extendedArithmetic_.memory,
           extendedArithmetic_.compareMemory, extendedArithmetic_.decimal, extendedArithmetic_.size,
           extendedArithmetic_.sourceReg, extendedArithmetic_.targetReg, extendedArithmetic_.idle,
           extendedArithmetic_.sourceReads, extendedArithmetic_.targetReads, extendedArithmetic_.writes,
           extendedArithmetic_.sourceAddressReady, extendedArithmetic_.targetAddressReady,
           extendedArithmetic_.nextOpcode, extendedArithmetic_.nextFollowing, extendedArithmetic_.flags,
           extendedArithmetic_.sourceAddress, extendedArithmetic_.targetAddress, extendedArithmetic_.source,
           extendedArithmetic_.target, extendedArithmetic_.result);
        ar(statusImmediate_.phase, statusImmediate_.idle, statusImmediate_.opcode, statusImmediate_.immediate,
           statusImmediate_.nextOpcode, statusImmediate_.nextFollowing);
        ar(bitOperation_.phase, bitOperation_.kind, bitOperation_.mode, bitOperation_.reg,
           bitOperation_.bitReg, bitOperation_.extensions, bitOperation_.fetchesLeft,
           bitOperation_.streamIndex, bitOperation_.addressIdle, bitOperation_.finalIdle, bitOperation_.bit,
           bitOperation_.staticBit, bitOperation_.addressReady, bitOperation_.originalZero,
           bitOperation_.extension, bitOperation_.nextOpcode, bitOperation_.nextFollowing,
           bitOperation_.address, bitOperation_.value, bitOperation_.result);
        ar(registerOperation_.idle);
        ar(shiftRotate_.phase, shiftRotate_.memory, shiftRotate_.addressReady, shiftRotate_.idle,
           shiftRotate_.count, shiftRotate_.mode, shiftRotate_.reg, shiftRotate_.extensions,
           shiftRotate_.fetchesLeft, shiftRotate_.streamIndex, shiftRotate_.extension, shiftRotate_.nextOpcode,
           shiftRotate_.nextFollowing, shiftRotate_.result, shiftRotate_.flags, shiftRotate_.address);
        ar(movep_.phase, movep_.write, movep_.longSize, movep_.dataReg, movep_.addressReg, movep_.bytesDone,
           movep_.address, movep_.value, movep_.nextOpcode);
        ar(movem_.phase, movem_.mode, movem_.reg, movem_.size, movem_.extensions, movem_.extensionReads,
           movem_.idle, movem_.registerIndex, movem_.word, movem_.write, movem_.writeAddressReady, movem_.mask,
           movem_.extension, movem_.nextOpcode, movem_.address, movem_.value, movem_.baseValue);
        ar(statusMove_.phase, statusMove_.fromSr, statusMove_.toSr, statusMove_.addressReady, statusMove_.mode,
           statusMove_.reg, statusMove_.extensions, statusMove_.fetchesLeft, statusMove_.streamIndex,
           statusMove_.idle, statusMove_.addressIdle, statusMove_.extension, statusMove_.value,
           statusMove_.nextOpcode, statusMove_.nextFollowing, statusMove_.address);
        ar(frame_.unlink, frame_.reg, frame_.stage, frame_.base, frame_.value, frame_.nextOpcode);
    }

    namespace
    {
        int signedWord(std::uint16_t value)
        {
            return value & 0x8000 ? int(value) - 0x10000 : int(value);
        }

        int signedByte(std::uint8_t value)
        {
            return value & 0x80 ? int(value) - 0x100 : int(value);
        }

        std::uint8_t subtractDecimalByte(int target, int source, std::uint16_t sr,
                                         std::uint16_t &flags)
        {
            const int extend = (sr & 0x10) != 0;
            const int binary = target - source - extend;
            const int low = (target & 15) - (source & 15) - extend;
            const int adjusted = binary - (low < 0 ? 6 : 0);
            const auto result = static_cast<std::uint8_t>(adjusted - (binary < 0 ? 0x60 : 0));
            // Para dígitos fora de BCD, o empréstimo do ajuste baixo também afeta X e C.
            const bool overflow = (static_cast<std::uint8_t>(binary) & ~result & 0x80) != 0;
            flags = (adjusted < 0 ? 0x11 : 0) | (result & 0x80 ? 0x08 : 0) |
                    ((sr & 0x04) && result == 0 ? 0x04 : 0) | (overflow ? 0x02 : 0);
            return result;
        }

        struct ShiftResult
        {
            std::uint32_t value = 0;
            std::uint16_t flags = 0;
        };

        ShiftResult shifted(std::uint32_t value, unsigned bits, unsigned kind,
                            bool left, unsigned count, std::uint16_t sr)
        {
            const std::uint32_t mask = bits == 32 ? 0xffffffffu : (1u << bits) - 1;
            const std::uint32_t sign = 1u << (bits - 1);
            value &= mask;
            bool extend = (sr & 0x10) != 0;
            bool carry = kind == 2 && count == 0 ? extend : false;
            bool overflow = false;
            for (unsigned i = 0; i < count; ++i)
            {
                const bool outgoing = left ? (value & sign) != 0 : (value & 1) != 0;
                const bool incoming = kind == 2 ? extend : kind == 3 ? outgoing
                                                                     : false;
                const std::uint32_t previous = value;
                if (left)
                    value = ((value << 1) | (incoming ? 1u : 0u)) & mask;
                else
                    value = (value >> 1) |
                            (kind == 0 ? previous & sign : incoming ? sign
                                                                    : 0u);
                if (kind == 0 && left && ((previous ^ value) & sign))
                    overflow = true;
                carry = outgoing;
                if (kind != 3)
                    extend = outgoing;
            }
            return {value, static_cast<std::uint16_t>(
                               (extend ? 0x10 : 0) | (value & sign ? 0x08 : 0) |
                               (value == 0 ? 0x04 : 0) | (overflow ? 0x02 : 0) |
                               (carry ? 0x01 : 0))};
        }

        constexpr bool evaluateCondition(unsigned condition, std::uint16_t sr)
        {
            const bool n = (sr & 8) != 0, z = (sr & 4) != 0;
            const bool v = (sr & 2) != 0, c = (sr & 1) != 0;
            switch (condition)
            {
            case 0:
                return true; // BRA
            case 1:
                return false; // DBF
            case 2:
                return !c && !z; // HI
            case 3:
                return c || z; // LS
            case 4:
                return !c; // CC
            case 5:
                return c; // CS
            case 6:
                return !z; // NE
            case 7:
                return z; // EQ
            case 8:
                return !v; // VC
            case 9:
                return v; // VS
            case 10:
                return !n; // PL
            case 11:
                return n; // MI
            case 12:
                return n == v; // GE
            case 13:
                return n != v; // LT
            case 14:
                return !z && n == v; // GT
            case 15:
                return z || n != v; // LE
            default:
                throw std::logic_error("68000 branch condition not implemented");
            }
        }

        // Bcc, DBcc e Scc dependem apenas dos quatro bits NZVC.
        bool branchCondition(unsigned condition, std::uint16_t sr)
        {
            static constexpr auto conditions = []
            {
                std::array<std::array<bool, 16>, 16> table{};
                for (unsigned cc = 0; cc < 16; ++cc)
                    for (unsigned flags = 0; flags < 16; ++flags)
                        table[cc][flags] = evaluateCondition(cc, flags);
                return table;
            }();
            return conditions[condition][sr & 15];
        }

        constexpr bool validMoveOperands(std::uint16_t opcode)
        {
            const bool byte = (opcode >> 12) == 1;
            const unsigned sourceMode = (opcode >> 3) & 7, sourceReg = opcode & 7;
            const unsigned targetMode = (opcode >> 6) & 7, targetReg = (opcode >> 9) & 7;
            const bool registerSource = sourceMode == 0 ||
                                        (sourceMode == 1 && !byte);
            const bool memorySource = (sourceMode >= 2 && sourceMode <= 6) ||
                                      (sourceMode == 7 && sourceReg <= 3);
            const bool immediate = sourceMode == 7 && sourceReg == 4;
            const bool registerTarget = targetMode == 0 ||
                                        (targetMode == 1 && !byte);
            const bool memoryTarget = (targetMode >= 2 && targetMode <= 6) ||
                                      (targetMode == 7 && targetReg <= 1);
            return (registerSource || memorySource || immediate) &&
                   (registerTarget || memoryTarget);
        }

        enum class OpcodeGroup : std::uint8_t
        {
            Common,
            Move,
            System,
            ExceptionReturn,
            Trap,
            Rts,
            Link,
            Jump,
            ShortBranch,
            WordBranch,
            Bsr,
            Dbcc,
            Scc,
            QuickRegister,
            Quick,
            Chk,
            MultiplyDivide,
            Pea,
            Lea,
            Cmpm,
            Unary,
            TestByteAbsolute,
            TestClearCompare,
            Status,
            Movep,
            Movem,
            Bit,
            MoveUsp,
            Register,
            Shift,
            ImmediateStatus,
            ImmediateCompare,
            ImmediateLogic,
            Decimal,
            Logic,
            ImmediateArithmetic,
            ExtendedArithmetic,
            Arithmetic,
            Illegal,
        };

        // A primeira máscara correspondente tem prioridade sobre as mais gerais.
        constexpr OpcodeGroup decodeOpcode(std::uint16_t opcode)
        {
            if (opcode == 0x4a38)
                return OpcodeGroup::TestByteAbsolute;
            if (opcode == 0x4e71 || (opcode & 0xf100) == 0x7000)
                return OpcodeGroup::Common;
            const auto family = opcode >> 12;
            if (family >= 1 && family <= 3)
                return validMoveOperands(opcode) ? OpcodeGroup::Move : OpcodeGroup::Illegal;
            if (opcode == 0x4e70 || opcode == 0x4e72 || opcode == 0x4e76)
                return OpcodeGroup::System;
            if (opcode == 0x4e73 || opcode == 0x4e77)
                return OpcodeGroup::ExceptionReturn;
            if ((opcode & 0xfff0) == 0x4e40 ||
                opcode == 0x4afa || opcode == 0x4afb || opcode == 0x4afc ||
                (opcode & 0xf000) == 0xa000 || (opcode & 0xf000) == 0xf000)
                return OpcodeGroup::Trap;
            if (opcode == 0x4e75)
                return OpcodeGroup::Rts;
            if ((opcode & 0xfff8) == 0x4e50 || (opcode & 0xfff8) == 0x4e58)
                return OpcodeGroup::Link;
            if ((opcode & 0xffc0) == 0x4e80 || (opcode & 0xffc0) == 0x4ec0)
                return OpcodeGroup::Jump;
            if ((opcode & 0xff00) == 0x6100)
                return OpcodeGroup::Bsr;
            if ((opcode & 0xf000) == 0x6000)
                return (opcode & 0xff) ? OpcodeGroup::ShortBranch : OpcodeGroup::WordBranch;
            if ((opcode & 0xf0f8) == 0x50c8)
                return OpcodeGroup::Dbcc;
            if ((opcode & 0xf0c0) == 0x50c0)
                return OpcodeGroup::Scc;
            if ((opcode & 0xf000) == 0x5000 && (opcode & 0x0038) == 0 &&
                ((opcode >> 6) & 3) != 3)
                return OpcodeGroup::QuickRegister;
            if ((opcode & 0xf000) == 0x5000 && ((opcode >> 6) & 3) != 3)
                return OpcodeGroup::Quick;
            if ((opcode & 0xf1c0) == 0x4180)
                return OpcodeGroup::Chk;
            if ((opcode & 0xf1c0) == 0xc0c0 ||
                (opcode & 0xf1c0) == 0xc1c0 ||
                (opcode & 0xf1c0) == 0x80c0 ||
                (opcode & 0xf1c0) == 0x81c0)
                return OpcodeGroup::MultiplyDivide;
            if ((opcode & 0xffc0) == 0x4840 && ((opcode >> 3) & 7) != 0)
                return OpcodeGroup::Pea;
            if ((opcode & 0xf1c0) == 0x41c0)
                return OpcodeGroup::Lea;
            if ((opcode & 0xf138) == 0xb108 && ((opcode >> 6) & 3) != 3)
                return OpcodeGroup::Cmpm;
            if ((opcode & 0xffc0) == 0x4800 ||
                (((opcode & 0xff00) == 0x4000 ||
                  (opcode & 0xff00) == 0x4400 ||
                  (opcode & 0xff00) == 0x4600) &&
                 ((opcode >> 6) & 3) != 3))
                return OpcodeGroup::Unary;
            if (((opcode & 0xffc0) == 0x4ac0) ||
                ((((opcode & 0xff00) == 0x4a00 ||
                   (opcode & 0xff00) == 0x4200) &&
                  ((opcode >> 6) & 3) != 3) ||
                 ((opcode & 0xf000) == 0xb000 &&
                  (((opcode >> 6) & 7) <= 3 || ((opcode >> 6) & 7) == 7))))
                return OpcodeGroup::TestClearCompare;
            if ((opcode & 0xffc0) == 0x40c0 ||
                (opcode & 0xffc0) == 0x44c0 ||
                (opcode & 0xffc0) == 0x46c0 ||
                (opcode & 0xffc0) == 0x42c0)
                return OpcodeGroup::Status;
            if ((opcode & 0xf138) == 0x0108)
                return OpcodeGroup::Movep;
            if (((opcode & 0xff80) == 0x4c80 ||
                 (opcode & 0xff80) == 0x4880) &&
                ((opcode >> 3) & 7) >= 2)
                return OpcodeGroup::Movem;
            if ((opcode & 0xff00) == 0x0800 ||
                ((opcode & 0xf100) == 0x0100 &&
                 ((opcode >> 3) & 7) != 1))
                return OpcodeGroup::Bit;
            if ((opcode & 0xfff0) == 0x4e60)
                return OpcodeGroup::MoveUsp;
            if ((opcode & 0xfff8) == 0x4840 ||
                (opcode & 0xfff8) == 0x4880 ||
                (opcode & 0xfff8) == 0x48c0 ||
                (opcode & 0xf1f8) == 0xc140 ||
                (opcode & 0xf1f8) == 0xc148 ||
                (opcode & 0xf1f8) == 0xc188)
                return OpcodeGroup::Register;
            if ((opcode & 0xf000) == 0xe000)
                return OpcodeGroup::Shift;
            if (opcode == 0x003c || opcode == 0x007c ||
                opcode == 0x023c || opcode == 0x027c ||
                opcode == 0x0a3c || opcode == 0x0a7c)
                return OpcodeGroup::ImmediateStatus;
            if ((opcode & 0xff00) == 0x0c00 &&
                ((opcode >> 6) & 3) != 3)
                return OpcodeGroup::ImmediateCompare;
            if (((opcode & 0xff00) == 0x0000 ||
                 (opcode & 0xff00) == 0x0200 ||
                 (opcode & 0xff00) == 0x0a00) &&
                ((opcode >> 6) & 3) != 3 &&
                (opcode & 0x003f) != 0x003c)
                return OpcodeGroup::ImmediateLogic;
            if ((opcode & 0xf1f0) == 0xc100 || (opcode & 0xf1f0) == 0x8100)
                return OpcodeGroup::Decimal;
            if (((opcode & 0xf000) == 0x8000 ||
                 (opcode & 0xf000) == 0xc000 ||
                 (opcode & 0xf000) == 0xb000) &&
                (((opcode >> 6) & 7) <= 2 ||
                 (((opcode >> 6) & 7) >= 4 && ((opcode >> 6) & 7) <= 6)) &&
                ((opcode & 0xf000) != 0xb000 || ((opcode >> 6) & 7) >= 4) &&
                (((opcode >> 6) & 7) < 4 || (opcode & 0xf000) == 0xb000 ||
                 ((opcode >> 3) & 7) >= 2))
                return OpcodeGroup::Logic;
            if (((opcode & 0xff00) == 0x0600 ||
                 (opcode & 0xff00) == 0x0400) &&
                ((opcode >> 6) & 3) != 3)
                return OpcodeGroup::ImmediateArithmetic;
            if (((opcode & 0xf130) == 0xd100 ||
                 (opcode & 0xf130) == 0x9100) &&
                ((opcode >> 6) & 3) != 3)
                return OpcodeGroup::ExtendedArithmetic;
            if (((opcode & 0xf000) == 0xd000 ||
                 (opcode & 0xf000) == 0x9000) &&
                (((opcode >> 6) & 7) <= 3 || ((opcode >> 6) & 7) == 7 ||
                 (((opcode >> 6) & 7) >= 4 &&
                  ((opcode >> 3) & 7) >= 2)))
                return OpcodeGroup::Arithmetic;
            return OpcodeGroup::Illegal;
        }

        // Uma página por byte alto limita o trabalho de cada avaliação constexpr.
        template <std::size_t Page>
        constexpr auto decodePage()
        {
            std::array<OpcodeGroup, 256> page{};
            for (unsigned i = 0; i < page.size(); ++i)
                page[i] = decodeOpcode(static_cast<std::uint16_t>(Page * 256 + i));
            return page;
        }

        template <std::size_t Page>
        constexpr auto opcodePage = decodePage<Page>();

        template <std::size_t... Pages>
        constexpr auto makeOpcodeTable(std::index_sequence<Pages...>)
        {
            return std::array{opcodePage<Pages>...};
        }

        constexpr auto opcodeTable = makeOpcodeTable(std::make_index_sequence<256>{});
        static_assert(sizeof(opcodeTable) == 65536);

        // Máscaras sobrepostas precisam preservar a instrução mais específica.
        static_assert(opcodeTable[0x61][0xfe] == OpcodeGroup::Bsr);
        static_assert(opcodeTable[0x66][0x00] == OpcodeGroup::WordBranch);
        static_assert(opcodeTable[0x66][0xff] == OpcodeGroup::ShortBranch);
        static_assert(opcodeTable[0x50][0xc8] == OpcodeGroup::Dbcc);    // antes de Scc
        static_assert(opcodeTable[0x01][0x08] == OpcodeGroup::Movep);   // antes de Bit
        static_assert(opcodeTable[0x4a][0xfc] == OpcodeGroup::Trap);    // antes de TAS
        static_assert(opcodeTable[0x10][0x08] == OpcodeGroup::Illegal); // MOVE.B A0,D0

        unsigned moveExtensionWords(unsigned mode, unsigned reg, unsigned size)
        {
            if (mode == 5 || mode == 6)
                return 1;
            if (mode != 7)
                return 0;
            return reg == 1 || (reg == 4 && size == 4) ? 2 : 1;
        }

        std::uint16_t moveStatus(std::uint16_t sr, std::uint32_t value, unsigned size)
        {
            const auto sign = 1u << (size * 8 - 1);
            const auto mask = (sign - 1) | sign;
            return (sr & ~std::uint16_t(0x0f)) |
                   (value & sign ? 0x08 : 0) | ((value & mask) == 0 ? 0x04 : 0);
        }

        std::uint32_t moveMemoryAddress(unsigned mode, unsigned reg,
                                        const std::array<std::uint32_t, 8> &addresses,
                                        const std::array<std::uint32_t, 8> &data,
                                        std::uint16_t first, std::uint16_t second,
                                        std::uint32_t pcBase)
        {
            if (mode >= 2 && mode <= 4)
                return addresses[reg];
            if (mode == 5)
                return addresses[reg] + signedWord(first);
            // No 68000, os bits de escala da extensão indexada são ignorados.
            if (mode == 6 || (mode == 7 && reg == 3))
            {
                const unsigned indexReg = (first >> 12) & 7;
                std::uint32_t index = first & 0x8000 ? addresses[indexReg] : data[indexReg];
                if (!(first & 0x0800))
                    index = static_cast<std::uint32_t>(
                        signedWord(static_cast<std::uint16_t>(index)));
                const std::uint32_t base = mode == 6 ? addresses[reg] : pcBase;
                return base + index + signedByte(static_cast<std::uint8_t>(first));
            }
            if (mode == 7 && reg == 0)
                return static_cast<std::uint32_t>(signedWord(first));
            if (mode == 7 && reg == 1)
                return (std::uint32_t(first) << 16) | second;
            // O PC da origem aponta para a primeira palavra de extensão.
            if (mode == 7 && reg == 2)
                return pcBase + signedWord(first);
            throw std::logic_error("Modo de endereçamento de MOVE não implementado");
        }
    }

    Moto68000::Moto68000(M68KBus &bus) : bus_(bus) {}

    void Moto68000::setInterruptLevel(unsigned level)
    {
        if (level > 7)
            throw std::invalid_argument("Nível de interrupção do 68000 fora de 0..7");
        driveInterruptLevel(level);
    }

    template <bool wordRead>
    Moto68000::TransferResult Moto68000::transfer(std::uint32_t address, bool byte,
                                                  bool write, std::uint16_t value, unsigned functionCode,
                                                  bool clockAddressError)
    {
        if constexpr (wordRead)
        {
            byte = false;
            write = false;
        }
        const auto busAddress = address & 0x00ffffff;
        if (!byte && (busAddress & 1))
        {
            if (clockAddressError)
            {
                // A tentativa de acesso ocupa S0-S7 com AS desativado.
                pins_.address = busAddress & ~1u;
                pins_.functionCode = functionCode;
                pins_.write = write;
                pins_.phase = busPhase_;
                pins_.addressError = true;
            }
            bus_.observe(pins_);
            if (clockAddressError && ++busPhase_ < 4)
                return TransferResult::Waiting;
            if ((exceptionActive_ && exceptionLongFrame_) || !resetComplete())
                halted_ = true;
            else
            {
                beginFault(3, address, write, functionCode);
                if (clockAddressError)
                    exceptionIdle_ -= 3;
            }
            return TransferResult::Fault;
        }

        // Preserve o endereço lógico para BERR e o valor antes de selecionar
        // a via de dados. TAS tem temporização própria dos strobes.
        if (busPhase_ == 0 && !pins_.readModifyWrite)
            transferLatch_ = {address, value, byte, true};
        pins_.active = true;
        pins_.phase = busPhase_;
        pins_.address = busAddress;
        pins_.functionCode = functionCode;
        const bool rmwWrite = pins_.readModifyWrite && write;
        pins_.write = write && (!rmwWrite || busPhase_ >= 1);
        if (pins_.write)
        {
            pins_.data = byte && !(busAddress & 1) ? static_cast<std::uint16_t>((value & 0xff) << 8) : value;
            pins_.dataValid = busPhase_ >= 1;
        }
        pins_.addressStrobe = rmwWrite || busPhase_ >= 1;
        const bool dataStrobe = busPhase_ >= (rmwWrite ? 2u : 1u);
        pins_.upperDataStrobe = dataStrobe && (!byte || !(busAddress & 1));
        pins_.lowerDataStrobe = dataStrobe && (!byte || (busAddress & 1));

        if (busPhase_ == 2)
            return sampleTransfer(address, byte, write, value);
        if (busPhase_ != 3)
        {
            ++busPhase_;
            bus_.observe(pins_);
            return TransferResult::Waiting;
        }
        if (!write)
        {
            pins_.data = byte ? static_cast<std::uint16_t>((busAddress & 1) ? pendingByte_ : pendingByte_ << 8)
                              : pendingWord_;
            pins_.dataValid = true;
        }
        bus_.observe(pins_);
        busPhase_ = 0;
        return TransferResult::Complete;
    }

    // DTACK pode prolongar S4/S5, ou S16/S17 na escrita de TAS.
    template <bool observeWait>
    Moto68000::TransferResult Moto68000::sampleTransfer(std::uint32_t address, bool byte, bool write, std::uint16_t value)
    {
        const auto busAddress = pins_.address;
        try
        {
            const bool ready = write
                                   ? (byte ? bus_.tryWriteByte(busAddress, static_cast<std::uint8_t>(value))
                                           : bus_.tryWriteWord(busAddress, value))
                                   : (byte ? bus_.tryReadByte(busAddress, pendingByte_)
                                           : bus_.tryReadWord(busAddress, pendingWord_));
            if (ready)
            {
                transferLatch_.active = false;
                busPhase_ = 3;
            }
            else
                pins_.waiting = true;
        }
        catch (const M68KBusError &)
        {
            transferLatch_.active = false;
            bus_.observe(pins_);
            if ((exceptionActive_ && exceptionLongFrame_) || !resetComplete())
                halted_ = true;
            else
                beginFault(2, address, write, pins_.functionCode);
            return TransferResult::Fault;
        }
        if constexpr (observeWait)
            bus_.observe(pins_);
        return TransferResult::Waiting;
    }

    Moto68000::TransferResult Moto68000::readWordCycle(std::uint32_t address, unsigned functionCode,
                                                       bool clockAddressError)
    {
        // A pré-busca conhece as duas vias e a direção antes de iniciar a transferência.
        return transfer<true>(address, false, false, 0, functionCode, clockAddressError);
    }

    void Moto68000::beginException(unsigned vector, std::uint32_t savedPc,
                                   bool longFrame, bool instructionContext)
    {
        if (vector >= 2 && vector <= 4)
        {
            ++lastException_.serial;
            lastException_.vector = vector;
            lastException_.pc = state_.pc;
            lastException_.opcode = state_.prefetch[0];
            lastException_.address = 0;
            lastException_.addressValid = false;
        }
        exceptionActive_ = true;
        stopped_ = false;
        exceptionLongFrame_ = longFrame;
        const bool trap = instructionContext && vector >= 32 && vector <= 47;
        exceptionShortSequence_ = !longFrame &&
                                  (vector == 4 || vector == 6 || vector == 7 || vector == 8 ||
                                   vector == 10 || vector == 11 || trap);
        exceptionAccurateAddress_ = false;
        exceptionInstructionContext_ = instructionContext;
        interruptException_ = false;
        interruptAcknowledged_ = false;
        interruptResponse_ = {};
        exceptionIdle_ = exceptionShortSequence_ ? 3 : 5;
        exceptionStage_ = 0;
        exceptionVector_ = vector;
        exceptionPc_ = savedPc;
        exceptionTarget_ = 0;
        exceptionSr_ = state_.sr;
        exceptionIr_ = state_.prefetch[0];
        if (!(state_.sr & 0x2000))
        {
            usp_ = state_.address[7];
            state_.address[7] = ssp_;
        }
        // A exceção usa o SSP e limpa o bit de rastreamento.
        state_.sr = (state_.sr | 0x2000) & ~std::uint16_t(0x8000);
        branchActive_ = quickLongActive_ = returnActive_ = false;
        controlOp_ = ControlOp::None;
        memoryOp_ = MemoryOp::None;
        traceInstruction_ = tracePending_ = false;
        busPhase_ = 0;
    }

    void Moto68000::beginFault(unsigned vector, std::uint32_t address, bool write,
                               unsigned functionCode)
    {
        const bool moveFault = vector == 3 && memoryOp_ == MemoryOp::CombinedMove;
        const bool unlinkFault = vector == 3 && memoryOp_ == MemoryOp::Frame && frame_.unlink;
        const bool shiftFault = vector == 3 && memoryOp_ == MemoryOp::ShiftRotate && shiftRotate_.memory;
        const bool statusMoveFault = vector == 3 && memoryOp_ == MemoryOp::StatusMove && statusMove_.toSr;
        const bool returnFetchFault = vector == 3 && returnActive_ && returnStage_ == 3;
        const bool controlFetchFault = vector == 3 && (functionCode & 2) &&
                                       (controlOp_ == ControlOp::Bsr || controlOp_ == ControlOp::Jsr ||
                                        controlOp_ == ControlOp::Jmp || controlOp_ == ControlOp::Rts);
        const bool accurateAddress = vector == 3 &&
                                     (moveFault || unlinkFault || shiftFault || statusMoveFault ||
                                      returnFetchFault || controlFetchFault || branchActive_ ||
                                      memoryOp_ == MemoryOp::MultiplyDivide ||
                                      memoryOp_ == MemoryOp::Arithmetic ||
                                      memoryOp_ == MemoryOp::TestClearCompare ||
                                      memoryOp_ == MemoryOp::Movem ||
                                      (memoryOp_ == MemoryOp::ExtendedArithmetic &&
                                       (extendedArithmetic_.compareMemory ||
                                        (extendedArithmetic_.memory && extendedArithmetic_.size > 1))));
        const bool processingException = exceptionActive_ && !exceptionInstructionContext_;
        std::uint16_t faultIr = returnActive_ ? returnIr_ : controlOp_ != ControlOp::None ? controlIr_
                                                                                          : state_.prefetch[0];
        const unsigned writes = exceptionLongFrame_ ? 7 : 3;
        const unsigned mode = memoryOp_ == MemoryOp::MultiplyDivide     ? multiplyDivide_.mode
                              : memoryOp_ == MemoryOp::Arithmetic       ? arithmetic_.mode
                              : memoryOp_ == MemoryOp::TestClearCompare ? testClearCompare_.mode
                              : statusMoveFault                         ? statusMove_.mode
                              : shiftFault                              ? shiftRotate_.mode
                                                                        : 0;
        const unsigned reg = memoryOp_ == MemoryOp::MultiplyDivide     ? multiplyDivide_.reg
                             : memoryOp_ == MemoryOp::Arithmetic       ? arithmetic_.reg
                             : memoryOp_ == MemoryOp::TestClearCompare ? testClearCompare_.reg
                             : statusMoveFault                         ? statusMove_.reg
                             : shiftFault                              ? shiftRotate_.reg
                                                                       : 0;
        const unsigned immediatePc = memoryOp_ == MemoryOp::Arithmetic && arithmetic_.immediateInstruction
                                         ? arithmetic_.immediateWords * 2
                                         : 0;
        const bool longSource = (memoryOp_ == MemoryOp::Arithmetic &&
                                 arithmetic_.size == 4 && !arithmetic_.memoryDestination &&
                                 !arithmetic_.addressDestination) ||
                                (memoryOp_ == MemoryOp::TestClearCompare &&
                                 testClearCompare_.size == 4 &&
                                 testClearCompare_.kind == TestClearCompare::Kind::Test);
        const bool longPredecrement = (memoryOp_ == MemoryOp::Arithmetic && arithmetic_.size == 4) ||
                                      (memoryOp_ == MemoryOp::TestClearCompare && testClearCompare_.size == 4);
        std::uint32_t savedPc = state_.pc;
        if (exceptionActive_ && exceptionStage_ >= writes)
            savedPc = exceptionVector_ * 4;
        else if (accurateAddress)
        {
            if (branchActive_)
                // Bcc usa o PC após o opcode mesmo com deslocamento de 16 bits. DBcc consumiu a extensão.
                savedPc += (faultIr & 0xf000) == 0x5000 ? 4 : 2;
            else if (controlFetchFault)
                savedPc = controlOp_ == ControlOp::Bsr   ? controlTarget_
                          : controlOp_ == ControlOp::Jsr ? controlReturn_
                                                         : state_.pc + 2;
            else if (returnFetchFault)
                savedPc += 2;
            else if (memoryOp_ == MemoryOp::ExtendedArithmetic)
                savedPc += 4;
            else if (memoryOp_ == MemoryOp::Movem)
                savedPc += 6 + movem_.extensions * 2;
            else if (unlinkFault)
                savedPc += 4;
            else if (moveFault)
            {
                const auto &move = combinedMove_;
                if (write)
                {
                    const unsigned extensions = move.sourceExtensions                                     ? move.sourceExtensions
                                                : move.targetExtensions == 2 && !move.specialAbsoluteLong ? 1
                                                                                                          : 0;
                    savedPc += 4 + 2 * extensions;
                    if (move.size == 2 && move.targetMode == 4)
                        faultIr = move.nextOpcode;
                    const bool memorySource = move.sourceMode >= 2 && !move.immediate;
                    if (move.size == 2)
                        state_.sr = moveStatus(state_.sr, move.value, move.size);
                    else if (move.targetMode <= 3 || (move.specialAbsoluteLong && move.sourceMode == 3))
                    {
                        // Na transferência direta memória-memória, a última leitura foi a palavra baixa.
                        if (memorySource)
                            state_.sr = moveStatus(state_.sr, move.value, 2);
                    }
                    else
                    {
                        const bool preserveVC = !memorySource && (move.targetMode == 5 || move.targetMode == 6);
                        const auto vc = preserveVC ? state_.sr & 3 : 0;
                        state_.sr = moveStatus(state_.sr, move.value, 4) | vc;
                    }
                }
                else
                {
                    savedPc += 2;
                    if (move.sourceMode == 7 && move.sourceReg <= 1)
                        savedPc += 2 * move.sourceExtensions;
                    else if (move.sourceMode == 4 && move.size == 2)
                        savedPc += 2;
                }
            }
            else
            {
                const unsigned addressWords = mode == 4               ? (longPredecrement ? 2 : 4)
                                              : mode == 7 && reg == 0 ? 4
                                              : mode == 7 && reg == 1 ? 6
                                                                      : 2;
                savedPc += immediatePc + addressWords;
            }
        }
        // O PC salvo depende do estágio do cálculo do endereço efetivo.
        beginException(vector, savedPc, true);
        lastException_.opcode = faultIr;
        lastException_.address = address;
        lastException_.addressValid = true;
        exceptionAccurateAddress_ = accurateAddress;
        if (accurateAddress)
            exceptionIdle_ += longSource ? 4 : 6;
        traceDeferred_ = false;
        exceptionIr_ = faultIr;
        exceptionAddress_ = address;
        // I/N distingue processamento de instrução e processamento de exceção.
        // R/W ocupa o bit 4; I/N, o bit 3; o código de função, os bits 2..0.
        exceptionStatus_ = (accurateAddress ? faultIr & 0xffe0 : 0) |
                           (write ? 0 : 0x10) |
                           (processingException ? 0x08 : 0) |
                           static_cast<std::uint16_t>(functionCode);
    }

    void Moto68000::clockException()
    {
        if (exceptionIdle_)
        {
            --exceptionIdle_;
            bus_.observe(pins_);
            return;
        }
        const unsigned writes = exceptionLongFrame_ ? 7 : 3;
        if (interruptException_ && exceptionStage_ == 1 && !interruptAcknowledged_)
        {
            clockInterruptAcknowledge();
            return;
        }
        if (exceptionStage_ < writes)
        {
            // O quadro de endereço escreve palavras fora da ordem crescente da pilha.
            const std::uint16_t longWords[] = {
                static_cast<std::uint16_t>(exceptionPc_), exceptionSr_,
                static_cast<std::uint16_t>(exceptionPc_ >> 16), exceptionIr_,
                static_cast<std::uint16_t>(exceptionAddress_), exceptionStatus_,
                static_cast<std::uint16_t>(exceptionAddress_ >> 16)};
            const std::uint16_t legacyLongWords[] = {
                exceptionStatus_, static_cast<std::uint16_t>(exceptionAddress_),
                static_cast<std::uint16_t>(exceptionAddress_ >> 16), exceptionIr_,
                static_cast<std::uint16_t>(exceptionPc_),
                static_cast<std::uint16_t>(exceptionPc_ >> 16), exceptionSr_};
            const unsigned longOffsets[] = {2, 6, 4, 8, 10, 14, 12};
            const std::uint16_t legacyShortWords[] = {
                static_cast<std::uint16_t>(exceptionPc_),
                static_cast<std::uint16_t>(exceptionPc_ >> 16), exceptionSr_};
            const std::uint16_t shortWords[] = {
                static_cast<std::uint16_t>(exceptionPc_), exceptionSr_,
                static_cast<std::uint16_t>(exceptionPc_ >> 16)};
            const unsigned shortOffsets[] = {2, 4, 0};
            const auto stackAddress = exceptionAccurateAddress_
                                          ? state_.address[7] + exceptionStage_ * 2 - longOffsets[exceptionStage_]
                                          : state_.address[7] - (exceptionShortSequence_ ? shortOffsets[exceptionStage_] : 2);
            const auto result = transfer(stackAddress, false, true,
                                         exceptionLongFrame_ ? (exceptionAccurateAddress_ ? longWords[exceptionStage_]
                                                                                          : legacyLongWords[exceptionStage_])
                                                             : (exceptionShortSequence_ ? shortWords[exceptionStage_]
                                                                                        : legacyShortWords[exceptionStage_]),
                                         5);
            if (result == TransferResult::Complete)
            {
                state_.address[7] -= 2;
                ++exceptionStage_;
            }
            return;
        }
        const unsigned read = exceptionStage_ - writes;
        const std::uint32_t address = read < 2 ? exceptionVector_ * 4 + read * 2
                                               : exceptionTarget_ + (read - 2) * 2;
        const auto result = readWordCycle(address, read < 2 ? 5 : 6);
        if (result != TransferResult::Complete)
            return;
        if (read == 0)
            exceptionTarget_ = std::uint32_t(pendingWord_) << 16;
        else if (read == 1)
            exceptionTarget_ |= pendingWord_;
        else
            state_.prefetch[read - 2] = pendingWord_;
        if ((exceptionAccurateAddress_ || exceptionShortSequence_) && read == 2)
            exceptionIdle_ = 2;
        if (++exceptionStage_ == writes + 4)
        {
            state_.pc = exceptionTarget_;
            exceptionActive_ = false;
            if (traceDeferred_)
            {
                tracePending_ = true;
                traceDeferred_ = false;
            }
        }
    }

    void Moto68000::clockInterruptAcknowledge()
    {
        pins_.active = true;
        pins_.interruptAcknowledge = true;
        pins_.interruptLevel = acknowledgedLevel_;
        pins_.functionCode = 7;
        pins_.address = 0x00fffff1 | (acknowledgedLevel_ << 1);
        pins_.phase = busPhase_;
        pins_.addressStrobe = busPhase_ >= 1;
        pins_.upperDataStrobe = busPhase_ >= 1;
        pins_.lowerDataStrobe = busPhase_ >= 1;
        if (busPhase_ == 2)
        {
            try
            {
                if (!bus_.tryAcknowledgeInterrupt(acknowledgedLevel_, interruptResponse_))
                {
                    pins_.waiting = true;
                    bus_.observe(pins_);
                    return;
                }
            }
            catch (const M68KBusError &)
            {
                interruptResponse_.kind = M68KInterruptResponse::Kind::Spurious;
            }
        }
        if (busPhase_ != 3)
        {
            ++busPhase_;
            bus_.observe(pins_);
            return;
        }
        if (interruptResponse_.kind == M68KInterruptResponse::Kind::DeviceVector)
        {
            exceptionVector_ = interruptResponse_.vector;
            pins_.data = interruptResponse_.vector;
            pins_.dataValid = true;
        }
        else if (interruptResponse_.kind == M68KInterruptResponse::Kind::Spurious)
            exceptionVector_ = 24;
        else
            exceptionVector_ = 24 + acknowledgedLevel_;
        bus_.observe(pins_);
        busPhase_ = 0;
        interruptAcknowledged_ = true;
    }

    void Moto68000::writeStatusRegister(std::uint16_t value)
    {
        // T, S, I2–I0 e XNZVC são os bits implementados no MC68000.
        constexpr std::uint16_t implementedBits = 0xa71f;
        if ((state_.sr & 0x2000) && !(value & 0x2000))
        {
            ssp_ = state_.address[7];
            state_.address[7] = usp_;
        }
        state_.sr = value & implementedBits;
    }

    void Moto68000::clockReturn()
    {
        const std::uint32_t address = returnStage_ < 3
                                          ? state_.address[7] + returnStage_ * 2
                                          : returnPc_ + (returnStage_ - 3) * 2;
        const unsigned functionCode = returnStage_ < 3 ? (returnCcrOnly_ && !(state_.sr & 0x2000) ? 1u : 5u)
                                                       : (state_.sr & 0x2000 ? 6 : 2);
        if (readWordCycle(address, functionCode, returnStage_ == 3) != TransferResult::Complete)
            return;
        switch (returnStage_)
        {
        case 0:
            returnSr_ = pendingWord_;
            break;
        case 1:
            returnPc_ = std::uint32_t(pendingWord_) << 16;
            break;
        case 2:
            returnPc_ |= pendingWord_;
            state_.address[7] += 6;
            if (returnCcrOnly_)
                state_.sr = (state_.sr & ~std::uint16_t(0x001f)) | (returnSr_ & 0x001f);
            else
                writeStatusRegister(returnSr_);
            // A pré-busca ímpar ainda empilha o PC da instrução de retorno mais dois.
            if (!(returnPc_ & 1))
                state_.pc = returnPc_;
            break;
        default:
            state_.prefetch[returnStage_ - 3] = pendingWord_;
            break;
        }
        if (++returnStage_ == 5)
        {
            ++state_.instructions;
            returnActive_ = false;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        }
    }

    void Moto68000::clockControl()
    {
        if (controlOp_ == ControlOp::Reset || controlOp_ == ControlOp::Stop ||
            controlOp_ == ControlOp::TrapOverflow)
        {
            clockSystemInstruction();
            return;
        }
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        if (controlExtensionPending_)
        {
            if (readWordCycle(state_.pc + 4, programCode) == TransferResult::Complete)
            {
                controlTarget_ |= pendingWord_;
                controlExtensionPending_ = false;
            }
            return;
        }
        if (controlIdle_)
        {
            --controlIdle_;
            bus_.observe(pins_);
            return;
        }

        if (controlOp_ == ControlOp::Pea)
        {
            clockPea();
            return;
        }

        const bool jsr = controlOp_ == ControlOp::Jsr;
        const bool pushReturn = jsr || controlOp_ == ControlOp::Bsr;
        if (controlOp_ == ControlOp::Rts && controlStage_ < 2)
        {
            const auto result = readWordCycle(state_.address[7] + controlStage_ * 2, dataCode);
            if (result == TransferResult::Complete)
            {
                if (controlStage_ == 0)
                    controlTarget_ = std::uint32_t(pendingWord_) << 16;
                else
                {
                    controlTarget_ |= pendingWord_;
                    state_.address[7] += 4;
                }
                ++controlStage_;
            }
            return;
        }
        // JSR busca a primeira palavra do destino antes de empilhar o retorno.
        const unsigned firstPush = jsr ? 1 : 0;
        if (pushReturn && controlStage_ >= firstPush && controlStage_ < firstPush + 2)
        {
            if (pushLongWord(controlReturn_, controlStage_ != firstPush))
                ++controlStage_;
            return;
        }

        const unsigned read = jsr ? unsigned(controlStage_ != 0)
                                  : controlStage_ - (controlOp_ == ControlOp::Jmp ? 0u : 2u);
        const auto result = readWordCycle(controlTarget_ + read * 2, programCode, true);
        if (result != TransferResult::Complete)
            return;
        state_.prefetch[read] = pendingWord_;
        ++controlStage_;
        if (read == 1)
        {
            state_.pc = controlTarget_;
            ++state_.instructions;
            controlOp_ = ControlOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        }
    }

    bool Moto68000::pushLongWord(std::uint32_t value, bool lowWord)
    {
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const auto address = lowWord ? state_.address[7] + 2 : state_.address[7] - 4;
        const auto word = lowWord ? std::uint16_t(value) : std::uint16_t(value >> 16);
        if (transfer(address, false, true, word, dataCode) != TransferResult::Complete)
            return false;
        if (!lowWord)
            state_.address[7] = address;
        return true;
    }

    void Moto68000::clockPea()
    {
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned mode = (controlIr_ >> 3) & 7, reg = controlIr_ & 7;
        const bool absolute = mode == 7 && reg <= 1;
        const auto finish = [&]()
        {
            state_.prefetch = {controlNextOpcode_, controlNextFollowing_};
            state_.pc += 2 + controlExtensions_ * 2;
            ++state_.instructions;
            controlOp_ = ControlOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };
        if (controlStage_ == 0)
        {
            if (controlExtensions_)
            {
                if (readWordCycle(state_.pc + 2 + controlExtensions_ * 2, programCode) == TransferResult::Complete)
                {
                    controlNextOpcode_ = pendingWord_;
                    controlIdle_ = mode == 6 || (mode == 7 && reg == 3) ? 2 : 0;
                    ++controlStage_;
                }
                return;
            }
            controlNextOpcode_ = state_.prefetch[1];
            ++controlStage_;
        }
        // Nas formas absolutas, a segunda palavra da pré-busca vem depois da escrita.
        if (controlStage_ == 1 && absolute)
            ++controlStage_;
        if (controlStage_ == 1 || controlStage_ == 4)
        {
            if (readWordCycle(state_.pc + 4 + controlExtensions_ * 2, programCode) == TransferResult::Complete)
            {
                controlNextFollowing_ = pendingWord_;
                if (controlStage_++ == 4)
                    finish();
            }
            return;
        }
        if (pushLongWord(controlTarget_, controlStage_ == 3) && ++controlStage_ == 4 && !absolute)
            finish();
    }

    void Moto68000::clockSystemInstruction()
    {
        const bool stop = controlOp_ == ControlOp::Stop;
        if (controlIdle_)
        {
            pins_.resetAsserted = controlOp_ == ControlOp::Reset && controlIdle_ <= 124;
            bus_.observe(pins_);
            --controlIdle_;
            if (!stop || controlIdle_)
                return;

            writeStatusRegister(state_.prefetch[1]);
            state_.pc += 4;
            stopped_ = true;
        }
        else
        {
            const bool trap = controlOp_ == ControlOp::TrapOverflow && (state_.sr & 2);
            // A pré-busca de TRAPV tomado já usa o espaço de programa supervisor.
            const unsigned programCode = trap || (state_.sr & 0x2000) ? 6 : 2;
            if (readWordCycle(state_.pc + 4, programCode) != TransferResult::Complete)
                return;
            if (trap)
            {
                ++state_.instructions;
                const bool traced = traceInstruction_;
                beginException(7, state_.pc + 2, false, true);
                exceptionIdle_ = 0;
                traceDeferred_ = traced;
                return;
            }
            state_.prefetch = {state_.prefetch[1], pendingWord_};
            state_.pc += 2;
        }
        ++state_.instructions;
        controlOp_ = ControlOp::None;
        tracePending_ = traceInstruction_;
        traceInstruction_ = false;
    }

    void Moto68000::finishCombinedMove()
    {
        const auto &move = combinedMove_;
        const std::uint32_t mask = move.size == 1 ? 0xffu : move.size == 2 ? 0xffffu
                                                                           : 0xffffffffu;
        const std::uint32_t value = move.value & mask;
        if (move.targetMode == 0)
            state_.data[move.targetReg] =
                (state_.data[move.targetReg] & ~mask) | value;
        else if (move.targetMode == 1)
            state_.address[move.targetReg] = move.size == 2 ? static_cast<std::uint32_t>(signedWord(static_cast<std::uint16_t>(value))) : value;
        // MOVEA preserva todos os bits do SR; MOVE atualiza N/Z e limpa V/C.
        if (move.targetMode != 1)
            state_.sr = moveStatus(state_.sr, value, move.size);
        state_.prefetch = {move.nextOpcode, move.nextFollowing};
        state_.pc += 2 + 2 * (move.sourceExtensions + move.targetExtensions);
        ++state_.instructions;
        memoryOp_ = MemoryOp::None;
        tracePending_ = traceInstruction_;
        traceInstruction_ = false;
    }

    void Moto68000::clockCombinedMove()
    {
        auto &move = combinedMove_;
        const bool supervisor = (state_.sr & 0x2000) != 0;
        const unsigned dataCode = supervisor ? 5 : 1;
        const unsigned programCode = supervisor ? 6 : 2;
        const unsigned words = move.size == 4 ? 2 : 1;
        const unsigned step = move.size == 1 && move.sourceReg == 7 ? 2 : move.size;

        // Cada leitura do programa desloca uma posição da fila de extensões e pré-busca.
        const auto fetchProgram = [&]() -> bool
        {
            if (readWordCycle(state_.pc + move.streamIndex * 2, programCode) != TransferResult::Complete)
                return false;
            const unsigned index = move.streamIndex++;
            if (index <= move.sourceExtensions)
                move.sourceExtension[index - 1] = pendingWord_;
            else if (index <= move.sourceExtensions + move.targetExtensions)
                move.targetExtension[index - move.sourceExtensions - 1] = pendingWord_;
            else if (index == move.sourceExtensions + move.targetExtensions + 1)
                move.nextOpcode = pendingWord_;
            else
                move.nextFollowing = pendingWord_;
            return true;
        };

        for (;;)
        {
            switch (move.phase)
            {
            case CombinedMove::Phase::SourceExtensions:
                if (move.sourceIdle)
                {
                    --move.sourceIdle;
                    bus_.observe(pins_);
                    return;
                }
                if (move.sourceFetchesLeft)
                {
                    if (fetchProgram())
                        --move.sourceFetchesLeft;
                    return;
                }
                move.phase = CombinedMove::Phase::SourceRead;
                continue;

            case CombinedMove::Phase::SourceRead:
                if (move.immediate)
                {
                    move.value = move.size == 4 ? (std::uint32_t(move.sourceExtension[0]) << 16) | move.sourceExtension[1] : move.sourceExtension[0];
                    move.phase = CombinedMove::Phase::TargetExtensions;
                    continue;
                }
                if (move.sourceMode == 0 || move.sourceMode == 1)
                {
                    move.value = move.sourceMode == 0 ? state_.data[move.sourceReg] : state_.address[move.sourceReg];
                    move.phase = CombinedMove::Phase::TargetExtensions;
                    continue;
                }
                if (!move.sourceAddressReady)
                {
                    if (move.sourceMode == 4)
                        state_.address[move.sourceReg] -= step;
                    move.sourceAddress = moveMemoryAddress(move.sourceMode, move.sourceReg,
                                                           state_.address, state_.data, move.sourceExtension[0],
                                                           move.sourceExtension[1], state_.pc + 2);
                    if (move.sourceMode == 3 && move.size == 2)
                        state_.address[move.sourceReg] += step;
                    move.sourceAddressReady = true;
                }
                // Fontes relativas ao PC leem o espaço de programa.
                if (transfer(move.sourceAddress + (move.size == 4 ? move.sourceReads * 2 : 0),
                             move.size == 1, false, 0,
                             move.sourceMode == 7 &&
                                     (move.sourceReg == 2 || move.sourceReg == 3)
                                 ? programCode
                                 : dataCode,
                             true) == TransferResult::Complete)
                {
                    const std::uint32_t part = move.size == 1 ? pendingByte_ : pendingWord_;
                    move.value = move.size == 4 && move.sourceReads == 0 ? part << 16 : move.value | part;
                    if (++move.sourceReads == words)
                    {
                        if (move.sourceMode == 3 && move.size != 2)
                            state_.address[move.sourceReg] += step;
                        move.phase = CombinedMove::Phase::TargetExtensions;
                    }
                }
                return;

            case CombinedMove::Phase::TargetExtensions:
                if (move.targetIdle)
                {
                    --move.targetIdle;
                    bus_.observe(pins_);
                    return;
                }
                if (move.targetFetchesLeft)
                {
                    if (fetchProgram())
                        --move.targetFetchesLeft;
                    return;
                }
                move.phase = move.targetMode <= 1 ? CombinedMove::Phase::PrefetchAfterWrite : move.targetMode == 4 ? CombinedMove::Phase::PrefetchBeforeWrite
                                                                                                                   : CombinedMove::Phase::Write;
                continue;

            case CombinedMove::Phase::PrefetchBeforeWrite:
                if (fetchProgram())
                    move.phase = CombinedMove::Phase::Write;
                return;

            case CombinedMove::Phase::Write:
            {
                const bool reverse = move.targetMode == 4 && move.size == 4;
                if (!move.targetAddressReady)
                {
                    const unsigned targetStep = move.size == 1 && move.targetReg == 7 ? 2 : move.size;
                    if (move.targetMode == 4 && !reverse)
                        state_.address[move.targetReg] -= targetStep;
                    move.targetAddress = moveMemoryAddress(move.targetMode, move.targetReg,
                                                           state_.address, state_.data, move.targetExtension[0],
                                                           move.targetExtension[1], state_.pc + 2) -
                                         (reverse ? 4 : 0);
                    move.targetAddressReady = true;
                }
                const unsigned part = move.targetWrites;
                const std::uint32_t address = move.targetAddress +
                                              (move.size == 4 ? (reverse ? 1 - part : part) * 2 : 0);
                const std::uint16_t value = move.size == 4 ? static_cast<std::uint16_t>((part == 0) == !reverse ? move.value >> 16 : move.value) : static_cast<std::uint16_t>(move.value);
                if (transfer(address, move.size == 1, true, value, dataCode, true) == TransferResult::Complete)
                {
                    if (reverse)
                        state_.address[move.targetReg] -= 2;
                    if (++move.targetWrites == words)
                    {
                        if (move.targetMode == 3)
                            state_.address[move.targetReg] +=
                                move.size == 1 && move.targetReg == 7 ? 2 : move.size;
                        if (move.targetMode == 4)
                            finishCombinedMove();
                        else
                            move.phase = CombinedMove::Phase::PrefetchAfterWrite;
                    }
                }
                return;
            }

            case CombinedMove::Phase::PrefetchAfterWrite:
                if (fetchProgram() && move.streamIndex ==
                                          move.sourceExtensions + move.targetExtensions + 3)
                    finishCombinedMove();
                return;
            }
        }
    }

    // TST.B (xxx).W mantém as três transferências e o mesmo estado parcial
    // de TestClearCompare, inclusive ao restaurar entre duas fases.
    void Moto68000::clockTestByteAbsolute()
    {
        auto &op = testClearCompare_;
        const bool supervisor = (state_.sr & 0x2000) != 0;
        const unsigned programCode = supervisor ? 6 : 2;
        if (op.fetchesLeft)
        {
            if (readWordCycle(state_.pc + 4, programCode) == TransferResult::Complete)
            {
                op.nextOpcode = pendingWord_;
                ++op.streamIndex;
                op.fetchesLeft = 0;
            }
            return;
        }
        if (!op.reads)
        {
            op.phase = TestClearCompare::Phase::Read;
            op.address = static_cast<std::uint32_t>(signedWord(op.extension[0]));
            op.addressReady = true;
            if (transfer(op.address, true, false, 0, supervisor ? 5 : 1) == TransferResult::Complete)
            {
                op.value = pendingByte_;
                op.reads = 1;
                op.phase = TestClearCompare::Phase::Prefetch;
            }
            return;
        }
        if (readWordCycle(state_.pc + 6, programCode) != TransferResult::Complete)
            return;
        op.nextFollowing = pendingWord_;
        state_.sr = (state_.sr & ~std::uint16_t(0x0f)) |
                    (op.value & 0x80 ? 0x08 : 0) | (op.value == 0 ? 0x04 : 0);
        state_.prefetch = {op.nextOpcode, op.nextFollowing};
        state_.pc += 4;
        ++state_.instructions;
        memoryOp_ = MemoryOp::None;
        tracePending_ = traceInstruction_;
        traceInstruction_ = false;
    }

    void Moto68000::clockTestClearCompare()
    {
        auto &op = testClearCompare_;
        const bool supervisor = (state_.sr & 0x2000) != 0;
        const unsigned dataCode = supervisor ? 5 : 1;
        const unsigned programCode = supervisor ? 6 : 2;
        const unsigned words = op.size == 4 ? 2 : 1;
        const unsigned step = op.size == 1 && op.reg == 7 ? 2 : op.size;
        const bool clear = op.kind == TestClearCompare::Kind::Clear;
        const bool tasMemory = op.kind == TestClearCompare::Kind::TestSet && op.mode != 0;
        const bool compareAddress = op.kind == TestClearCompare::Kind::CompareAddress;
        const bool clockAddressError = compareAddress || clear ||
                                       (op.kind == TestClearCompare::Kind::Compare && op.size == 4);

        const auto finish = [&]()
        {
            const std::uint32_t mask = op.size == 1 ? 0xffu : op.size == 2 ? 0xffffu
                                                                           : 0xffffffffu;
            const std::uint32_t sign = op.size == 1 ? 0x80u : op.size == 2 ? 0x8000u
                                                                           : 0x80000000u;
            if (clear && op.mode == 0)
                state_.data[op.reg] &= ~mask;
            if (op.kind == TestClearCompare::Kind::TestSet && op.mode == 0)
                state_.data[op.reg] |= 0x80;

            if (clear)
                state_.sr = (state_.sr & ~std::uint16_t(0x0f)) | 0x04;
            else if (op.kind == TestClearCompare::Kind::Test ||
                     op.kind == TestClearCompare::Kind::TestSet)
            {
                const std::uint32_t value = op.value & mask;
                state_.sr = (state_.sr & ~std::uint16_t(0x0f)) |
                            (value & sign ? 0x08 : 0) | (value == 0 ? 0x04 : 0);
            }
            else
            {
                // CMPA.W estende o operando antes de subtrair os 32 bits de An.
                const std::uint32_t source = compareAddress && op.size == 2 ? static_cast<std::uint32_t>(signedWord(static_cast<std::uint16_t>(op.value))) : op.value & mask;
                const std::uint32_t destination = compareAddress ? state_.address[op.destination] : state_.data[op.destination];
                const std::uint32_t arithmeticMask = compareAddress ? 0xffffffffu : mask;
                const std::uint32_t arithmeticSign = compareAddress ? 0x80000000u : sign;
                const std::uint32_t lhs = destination & arithmeticMask;
                const std::uint32_t rhs = source & arithmeticMask;
                const std::uint32_t result = (lhs - rhs) & arithmeticMask;
                state_.sr = (state_.sr & ~std::uint16_t(0x0f)) |
                            (result & arithmeticSign ? 0x08 : 0) |
                            (result == 0 ? 0x04 : 0) |
                            (((lhs ^ rhs) & (lhs ^ result) & arithmeticSign) ? 0x02 : 0) |
                            (lhs < rhs ? 0x01 : 0);
            }
            state_.prefetch = {op.nextOpcode, op.nextFollowing};
            state_.pc += 2 + op.extensions * 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };

        for (;;)
        {
            switch (op.phase)
            {
            case TestClearCompare::Phase::Extensions:
                if (op.leadingIdle)
                {
                    --op.leadingIdle;
                    bus_.observe(pins_);
                    return;
                }
                if (op.fetchesLeft)
                {
                    if (readWordCycle(state_.pc + op.streamIndex * 2, programCode) == TransferResult::Complete)
                    {
                        const unsigned index = op.streamIndex++;
                        if (index <= op.extensions)
                            op.extension[index - 1] = pendingWord_;
                        else
                            op.nextOpcode = pendingWord_;
                        --op.fetchesLeft;
                    }
                    return;
                }
                op.phase = TestClearCompare::Phase::Idle;
                continue;

            case TestClearCompare::Phase::Idle:
                if (op.idle)
                {
                    --op.idle;
                    bus_.observe(pins_);
                    return;
                }
                op.phase = TestClearCompare::Phase::Read;
                continue;

            case TestClearCompare::Phase::Read:
                if (op.mode == 0 || op.mode == 1 ||
                    (op.mode == 7 && op.reg == 4))
                {
                    if (op.mode == 0)
                        op.value = state_.data[op.reg];
                    else if (op.mode == 1)
                        op.value = state_.address[op.reg];
                    else
                        op.value = op.size == 4 ? (std::uint32_t(op.extension[0]) << 16) | op.extension[1] : op.extension[0];
                    op.phase = TestClearCompare::Phase::Prefetch;
                    continue;
                }
                if (!op.addressReady)
                {
                    if (op.mode == 4)
                        state_.address[op.reg] -= step;
                    op.address = moveMemoryAddress(op.mode, op.reg, state_.address,
                                                   state_.data, op.extension[0], op.extension[1], state_.pc + 2);
                    if (op.mode == 3 && op.size == 2)
                        state_.address[op.reg] += step;
                    op.addressReady = true;
                }
                pins_.readModifyWrite = tasMemory;
                if (transfer(op.address + (op.size == 4 ? op.reads * 2 : 0),
                             op.size == 1, false, 0,
                             op.mode == 7 && (op.reg == 2 || op.reg == 3) ? programCode : dataCode,
                             clockAddressError) == TransferResult::Complete)
                {
                    const std::uint32_t part = op.size == 1 ? pendingByte_ : pendingWord_;
                    op.value = op.size == 4 && op.reads == 0 ? part << 16 : op.value | part;
                    if (++op.reads == words)
                    {
                        if (op.mode == 3 && op.size != 2)
                            state_.address[op.reg] += step;
                        op.phase = tasMemory
                                       ? TestClearCompare::Phase::Modify
                                       : TestClearCompare::Phase::Prefetch;
                        if (tasMemory)
                            op.idle = 2;
                    }
                }
                return;

            case TestClearCompare::Phase::Modify:
                pins_.active = pins_.addressStrobe = pins_.readModifyWrite = true;
                pins_.address = op.address & 0x00ffffff;
                pins_.functionCode = dataCode;
                if (--op.idle == 0)
                    op.phase = TestClearCompare::Phase::Write;
                bus_.observe(pins_);
                return;

            case TestClearCompare::Phase::Prefetch:
                if (readWordCycle(state_.pc + (op.extensions + 2) * 2, programCode) != TransferResult::Complete)
                    return;
                op.nextFollowing = pendingWord_;
                if (clear && op.mode != 0)
                    op.phase = TestClearCompare::Phase::Write;
                else if (op.finalIdle)
                    op.phase = TestClearCompare::Phase::FinalIdle;
                else
                    finish();
                return;

            case TestClearCompare::Phase::Write:
                pins_.readModifyWrite = tasMemory;
                if (transfer(op.address + (op.size == 4 ? (1 - op.writes) * 2 : 0),
                             op.size == 1, true,
                             tasMemory ? std::uint16_t(op.value | 0x80) : 0,
                             dataCode) == TransferResult::Complete &&
                    ++op.writes == words)
                {
                    if (tasMemory)
                        op.phase = TestClearCompare::Phase::Prefetch;
                    else
                        finish();
                }
                return;

            case TestClearCompare::Phase::FinalIdle:
                if (--op.finalIdle == 0)
                    finish();
                bus_.observe(pins_);
                return;
            }
        }
    }

    void Moto68000::clockArithmetic()
    {
        auto &op = arithmetic_;
        const bool supervisor = (state_.sr & 0x2000) != 0;
        const unsigned dataCode = supervisor ? 5 : 1;
        const unsigned programCode = supervisor ? 6 : 2;
        const unsigned words = op.size == 4 ? 2 : 1;
        const unsigned step = op.size == 1 && op.reg == 7 ? 2 : op.size;
        const bool clockAddressError = op.checkBounds || (op.addressDestination && !op.quickInstruction) ||
                                       (op.compareOnly && op.immediateInstruction && op.size == 4);

        const auto calculate = [&]()
        {
            const std::uint32_t mask = op.addressDestination || op.size == 4 ? 0xffffffffu : op.size == 2 ? 0xffffu
                                                                                                          : 0xffu;
            const std::uint32_t sign = op.addressDestination || op.size == 4 ? 0x80000000u : op.size == 2 ? 0x8000u
                                                                                                          : 0x80u;
            if (op.unary == Arithmetic::Unary::NegateDecimal)
            {
                op.result = subtractDecimalByte(0, op.operand & 0xff, state_.sr, op.flags);
                return;
            }
            if (op.unary != Arithmetic::Unary::None)
            {
                const std::uint32_t value = op.operand & mask;
                const bool extend = (state_.sr & 0x10) != 0;
                const bool complement = op.unary == Arithmetic::Unary::Complement;
                const bool withExtend = op.unary == Arithmetic::Unary::NegateExtend;
                op.result = complement ? (~value & mask) : (0u - value - (withExtend && extend ? 1u : 0u)) & mask;
                const bool carry = !complement && (value != 0 || (withExtend && extend));
                const bool overflow = !complement && value == sign &&
                                      !(withExtend && extend);
                const bool zero = withExtend ? (state_.sr & 0x04) && op.result == 0 : op.result == 0;
                op.flags = (complement ? state_.sr & 0x10 : carry ? 0x10
                                                                  : 0) |
                           (op.result & sign ? 0x08 : 0) | (zero ? 0x04 : 0) |
                           (overflow ? 0x02 : 0) | (carry ? 0x01 : 0);
                return;
            }
            const std::uint32_t source = op.quickInstruction ? op.quickCount : op.immediateInstruction             ? (op.size == 4 ? (std::uint32_t(op.extension[0]) << 16) | op.extension[1] : op.extension[0])
                                                                           : op.memoryDestination                  ? state_.data[op.dataReg]
                                                                           : op.addressDestination && op.size == 2 ? static_cast<std::uint32_t>(signedWord(static_cast<std::uint16_t>(op.operand)))
                                                                                                                   : op.operand;
            const std::uint32_t destination = op.memoryDestination ? op.operand : op.addressDestination ? state_.address[op.dataReg]
                                                                                                        : state_.data[op.dataReg];
            const std::uint32_t lhs = destination & mask, rhs = source & mask;
            if (op.logic != Arithmetic::Logic::None)
            {
                op.result = op.logic == Arithmetic::Logic::And ? lhs & rhs : op.logic == Arithmetic::Logic::Or ? lhs | rhs
                                                                                                               : lhs ^ rhs;
                op.flags = (state_.sr & 0x10) | (op.result & sign ? 0x08 : 0) |
                           (op.result == 0 ? 0x04 : 0);
                return;
            }
            op.result = op.subtract ? (lhs - rhs) & mask : (lhs + rhs) & mask;
            if (op.addressDestination)
                return;
            const bool carry = op.subtract ? lhs < rhs : std::uint64_t(lhs) + rhs > mask;
            const bool overflow = op.subtract ? ((lhs ^ rhs) & (lhs ^ op.result) & sign) != 0 : ((~(lhs ^ rhs)) & (lhs ^ op.result) & sign) != 0;
            op.flags = (carry ? 0x11 : 0) | (op.result & sign ? 0x08 : 0) |
                       (op.result == 0 ? 0x04 : 0) | (overflow ? 0x02 : 0);
        };

        const auto operandReady = [&]()
        {
            if (!op.checkBounds)
            {
                calculate();
                op.phase = Arithmetic::Phase::Prefetch;
                return;
            }
            const int value = signedWord(static_cast<std::uint16_t>(state_.data[op.dataReg]));
            const int bound = signedWord(static_cast<std::uint16_t>(op.operand));
            op.flags = (value < 0 ? 0x08 : 0) | (value == 0 ? 0x04 : 0);
            if (value > bound || value < 0)
            {
                state_.sr = (state_.sr & ~std::uint16_t(0x0f)) | op.flags;
                // O caminho que chega à comparação com zero usa dois ciclos adicionais.
                const bool checkNegative = value < 0 && value <= bound && value - bound >= -0x8000;
                ++state_.instructions;
                const bool traced = traceInstruction_;
                beginException(6, state_.pc + 2 + op.extensions * 2, false, true);
                exceptionIdle_ = checkNegative ? 10 : 8;
                traceDeferred_ = traced;
                return;
            }
            op.idle = 6;
            op.phase = Arithmetic::Phase::Internal;
        };

        const auto finish = [&]()
        {
            if (op.compareOnly)
                state_.sr = (state_.sr & ~std::uint16_t(0x0f)) | (op.flags & 0x0f);
            else if (op.addressDestination)
                state_.address[op.dataReg] = op.result;
            else
            {
                if (!op.memoryDestination || op.mode == 0)
                {
                    const std::uint32_t mask = op.size == 1 ? 0xffu : op.size == 2 ? 0xffffu
                                                                                   : 0xffffffffu;
                    const unsigned target = op.memoryDestination ? op.reg : op.dataReg;
                    state_.data[target] = (state_.data[target] & ~mask) | op.result;
                }
                state_.sr = (state_.sr & ~std::uint16_t(0x1f)) | op.flags;
            }
            state_.prefetch = {op.nextOpcode, op.nextFollowing};
            state_.pc += 2 + op.extensions * 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };

        for (;;)
        {
            switch (op.phase)
            {
            case Arithmetic::Phase::Extensions:
                // Em CMPI.L indexado, as palavras imediatas precedem o cálculo do índice.
                if (op.leadingIdle && op.streamIndex > op.immediateWords + 1)
                {
                    --op.leadingIdle;
                    bus_.observe(pins_);
                    return;
                }
                if (op.fetchesLeft)
                {
                    if (readWordCycle(state_.pc + op.streamIndex * 2, programCode) == TransferResult::Complete)
                    {
                        const unsigned index = op.streamIndex++;
                        if (index <= op.extensions)
                            op.extension[index - 1] = pendingWord_;
                        else
                            op.nextOpcode = pendingWord_;
                        --op.fetchesLeft;
                    }
                    return;
                }
                op.phase = Arithmetic::Phase::Idle;
                continue;

            case Arithmetic::Phase::Idle:
                if (op.idle)
                {
                    --op.idle;
                    bus_.observe(pins_);
                    return;
                }
                op.phase = Arithmetic::Phase::Read;
                continue;

            case Arithmetic::Phase::Read:
                if ((!op.memoryDestination &&
                     (op.mode <= 1 || (op.mode == 7 && op.reg == 4))) ||
                    (op.memoryDestination && op.mode == 0))
                {
                    op.operand = op.mode == 0 ? state_.data[op.reg] : op.mode == 1 ? state_.address[op.reg]
                                                                  : op.size == 4   ? (std::uint32_t(op.extension[0]) << 16) | op.extension[1]
                                                                                   : op.extension[0];
                    operandReady();
                    if (exceptionActive_)
                    {
                        clockException();
                        return;
                    }
                    continue;
                }
                if (!op.addressReady)
                {
                    if (op.mode == 4)
                        state_.address[op.reg] -= step;
                    op.address = moveMemoryAddress(op.mode, op.reg, state_.address,
                                                   state_.data, op.extension[op.immediateWords],
                                                   op.extension[op.immediateWords + 1], state_.pc + 2);
                    if (op.mode == 3 && op.size == 2)
                        state_.address[op.reg] += step;
                    op.addressReady = true;
                }
                if (transfer(op.address + (op.size == 4 ? op.reads * 2 : 0),
                             op.size == 1, false, 0,
                             !op.memoryDestination && op.mode == 7 &&
                                     (op.reg == 2 || op.reg == 3)
                                 ? programCode
                                 : dataCode,
                             clockAddressError) == TransferResult::Complete)
                {
                    const std::uint32_t part = op.size == 1 ? pendingByte_ : pendingWord_;
                    op.operand = op.size == 4 && op.reads == 0 ? part << 16 : op.operand | part;
                    if (++op.reads == words)
                    {
                        if (op.mode == 3 && op.size != 2)
                            state_.address[op.reg] += step;
                        operandReady();
                    }
                }
                return;

            case Arithmetic::Phase::Internal:
                if (--op.idle == 0)
                    op.phase = Arithmetic::Phase::Prefetch;
                bus_.observe(pins_);
                return;

            case Arithmetic::Phase::Prefetch:
                if (readWordCycle(state_.pc + (op.extensions + 2) * 2, programCode) != TransferResult::Complete)
                    return;
                op.nextFollowing = pendingWord_;
                if (op.memoryDestination && op.mode != 0 && !op.compareOnly)
                    op.phase = Arithmetic::Phase::Write;
                else if (op.finalIdle)
                {
                    op.phase = Arithmetic::Phase::FinalIdle;
                }
                else
                    finish();
                return;

            case Arithmetic::Phase::FinalIdle:
                if (--op.finalIdle == 0)
                    finish();
                bus_.observe(pins_);
                return;

            case Arithmetic::Phase::Write:
            {
                const unsigned word = op.size == 4 ? 1 - op.writes : 0;
                const std::uint16_t value = op.size == 4
                                                ? static_cast<std::uint16_t>(word == 0 ? op.result >> 16 : op.result)
                                                : static_cast<std::uint16_t>(op.result);
                if (transfer(op.address + word * 2,
                             op.size == 1, true, value, dataCode) == TransferResult::Complete &&
                    ++op.writes == words)
                    finish();
                return;
            }
            }
        }
    }

    void Moto68000::clockMultiplyDivide()
    {
        auto &op = multiplyDivide_;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;

        const auto calculate = [&]()
        {
            const std::uint32_t dividend = state_.data[op.destination];
            if (!op.divide)
            {
                if (op.signedOperation)
                    op.result = static_cast<std::uint32_t>(
                        signedWord(op.source) * signedWord(static_cast<std::uint16_t>(dividend)));
                else
                    op.result = std::uint32_t(op.source) * (dividend & 0xffffu);
                // MULS conta as 16 transições até o zero acrescentado no bit menos significativo.
                std::uint32_t bits = op.signedOperation
                                         ? (std::uint32_t(op.source) ^ (std::uint32_t(op.source) << 1)) & 0xffffu
                                         : op.source;
                unsigned additions = 0;
                while (bits)
                {
                    additions += bits & 1u;
                    bits >>= 1;
                }
                // 38 + 2n ciclos, incluindo a pré-busca final de quatro ciclos.
                op.idle += 34 + 2 * additions;
                return;
            }

            if (op.source == 0)
            {
                ++state_.instructions;
                const bool traced = traceInstruction_;
                beginException(5, state_.pc + 2 + op.extensions * 2, false, true);
                traceDeferred_ = traced;
                return;
            }

            if (!op.signedOperation)
            {
                const std::uint32_t divisor = op.source;
                op.overflow = dividend >> 16 >= divisor;
                if (op.overflow)
                    op.idle += 6; // Estouro detectado antes das iterações da divisão.
                else
                {
                    const std::uint32_t quotient = dividend / divisor;
                    op.result = ((dividend % divisor) << 16) | quotient;
                    unsigned microcycles = 38;
                    std::uint32_t partial = dividend;
                    const std::uint32_t shiftedDivisor = divisor << 16;
                    for (unsigned i = 0; i < 15; ++i)
                    {
                        const std::uint32_t previous = partial;
                        partial <<= 1;
                        if (previous & 0x80000000u)
                            partial -= shiftedDivisor;
                        else
                        {
                            microcycles += 2;
                            if (partial >= shiftedDivisor)
                            {
                                partial -= shiftedDivisor;
                                --microcycles;
                            }
                        }
                    }
                    op.idle += microcycles * 2 - 4;
                }
                return;
            }

            const std::int64_t signedDividend = static_cast<std::int32_t>(dividend);
            const std::int64_t signedDivisor = signedWord(op.source);
            const std::int64_t quotient = signedDividend / signedDivisor;
            const std::int64_t remainder = signedDividend % signedDivisor;
            op.overflow = quotient < -32768 || quotient > 32767;
            if (!op.overflow)
                op.result = (std::uint32_t(static_cast<std::uint16_t>(remainder)) << 16) |
                            static_cast<std::uint16_t>(quotient);

            const std::uint64_t absoluteDividend = signedDividend < 0 ? -signedDividend : signedDividend;
            const std::uint64_t absoluteDivisor = signedDivisor < 0 ? -signedDivisor : signedDivisor;
            unsigned microcycles = 6 + (signedDividend < 0 ? 1 : 0);
            if ((absoluteDividend >> 16) >= absoluteDivisor)
                microcycles += 2;
            else
            {
                microcycles += 55;
                if (signedDivisor >= 0)
                {
                    if (signedDividend < 0)
                        ++microcycles;
                    else
                        --microcycles;
                }
                std::uint16_t absoluteQuotient = static_cast<std::uint16_t>(absoluteDividend / absoluteDivisor);
                for (unsigned i = 0; i < 15; ++i)
                {
                    if (!(absoluteQuotient & 0x8000u))
                        ++microcycles;
                    absoluteQuotient <<= 1;
                }
            }
            op.idle += microcycles * 2 - 4;
        };

        const auto finish = [&]()
        {
            if (!op.overflow)
            {
                state_.data[op.destination] = op.result;
                const std::uint32_t flagsValue = op.divide ? op.result & 0xffffu : op.result;
                const bool negative = op.divide ? (flagsValue & 0x8000u) != 0
                                                : (flagsValue & 0x80000000u) != 0;
                state_.sr = (state_.sr & ~std::uint16_t(0x1f)) |
                            (state_.sr & 0x10) | (negative ? 0x08 : 0) |
                            (flagsValue == 0 ? 0x04 : 0);
            }
            else
                // No 68000, o estouro observado deixa N e V ativos e limpa Z e C.
                state_.sr = (state_.sr & ~std::uint16_t(0x1f)) |
                            (state_.sr & 0x10) | 0x0a;
            state_.prefetch = {op.nextOpcode, op.nextFollowing};
            state_.pc += 2 + op.extensions * 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };

        for (;;)
        {
            switch (op.phase)
            {
            case MultiplyDivide::Phase::Extensions:
                if (op.fetchesLeft)
                {
                    if (readWordCycle(state_.pc + op.streamIndex * 2, programCode) == TransferResult::Complete)
                    {
                        const unsigned index = op.streamIndex++;
                        if (index <= op.extensions)
                            op.extension[index - 1] = pendingWord_;
                        else
                            op.nextOpcode = pendingWord_;
                        --op.fetchesLeft;
                    }
                    return;
                }
                op.phase = MultiplyDivide::Phase::Read;
                continue;
            case MultiplyDivide::Phase::AddressIdle:
                if (op.idle)
                {
                    --op.idle;
                    bus_.observe(pins_);
                    return;
                }
                op.phase = op.fetchesLeft ? MultiplyDivide::Phase::Extensions : MultiplyDivide::Phase::Read;
                continue;
            case MultiplyDivide::Phase::Read:
            {
                const bool memorySource = op.mode != 0 && !(op.mode == 7 && op.reg == 4);
                if (op.mode == 0 || (op.mode == 7 && op.reg == 4))
                {
                    op.source = op.mode == 0 ? static_cast<std::uint16_t>(state_.data[op.reg])
                                             : op.extension[0];
                }
                else
                {
                    if (!op.addressReady)
                    {
                        if (op.mode == 4)
                            state_.address[op.reg] -= 2;
                        op.address = moveMemoryAddress(op.mode, op.reg, state_.address,
                                                       state_.data, op.extension[0],
                                                       op.extension[1], state_.pc + 2);
                        if (op.mode == 3)
                            state_.address[op.reg] += 2;
                        op.addressReady = true;
                    }
                    const bool pcRelative = op.mode == 7 && (op.reg == 2 || op.reg == 3);
                    if (readWordCycle(op.address, pcRelative ? programCode : dataCode, true) != TransferResult::Complete)
                        return;
                    op.source = pendingWord_;
                }
                calculate();
                if (memoryOp_ == MemoryOp::None)
                {
                    if (!memorySource)
                        bus_.observe(pins_);
                    return;
                }
                op.phase = op.divide ? MultiplyDivide::Phase::Internal
                                     : MultiplyDivide::Phase::Prefetch;
                if (memorySource)
                    return;
                continue;
            }
            case MultiplyDivide::Phase::Internal:
                if (op.idle)
                {
                    --op.idle;
                    if (!op.divide && op.idle == 0)
                        finish();
                    bus_.observe(pins_);
                    return;
                }
                if (op.divide)
                {
                    op.phase = MultiplyDivide::Phase::Prefetch;
                    continue;
                }
                finish();
                bus_.observe(pins_);
                return;
            case MultiplyDivide::Phase::Prefetch:
                if (readWordCycle(state_.pc + (op.extensions + 2) * 2, programCode) != TransferResult::Complete)
                    return;
                op.nextFollowing = pendingWord_;
                if (op.divide)
                    finish();
                else
                    op.phase = MultiplyDivide::Phase::Internal;
                return;
            }
        }
    }

    void Moto68000::clockExtendedArithmetic()
    {
        auto &op = extendedArithmetic_;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned words = op.size == 4 ? 2 : 1;
        const bool longPredecrement = op.memory && op.size == 4 && !op.compareMemory;
        const bool clockAddressError = op.size == 4 || (op.size == 2 && !op.compareMemory);

        const auto calculate = [&]()
        {
            const std::uint32_t mask = op.size == 1 ? 0xffu : op.size == 2 ? 0xffffu
                                                                           : 0xffffffffu;
            const std::uint32_t sign = op.size == 1 ? 0x80u : op.size == 2 ? 0x8000u
                                                                           : 0x80000000u;
            const std::uint32_t lhs = op.target & mask, rhs = op.source & mask;
            const std::uint32_t extend = !op.compareMemory && (state_.sr & 0x10) ? 1u : 0u;
            if (op.decimal)
            {
                if (op.subtract)
                {
                    op.result = subtractDecimalByte(lhs, rhs, state_.sr, op.flags);
                    return;
                }
                // O ajuste alto depende da soma binária, inclusive para dígitos fora de BCD.
                const unsigned binary = lhs + rhs + extend;
                const unsigned low = (lhs & 15) + (rhs & 15) + extend;
                const bool carry = binary > 0x99;
                op.result = (binary + (low > 9 ? 6 : 0) + (carry ? 0x60 : 0)) & 0xff;
                const bool overflow = (~binary & op.result & sign) != 0;
                op.flags = (carry ? 0x11 : 0) | (op.result & sign ? 0x08 : 0) |
                           (overflow ? 0x02 : 0) |
                           ((state_.sr & 0x04) && op.result == 0 ? 0x04 : 0);
                return;
            }
            op.result = op.subtract ? (lhs - rhs - extend) & mask : (lhs + rhs + extend) & mask;
            const bool carry = op.subtract ? std::uint64_t(lhs) < std::uint64_t(rhs) + extend : std::uint64_t(lhs) + rhs + extend > mask;
            const bool overflow = op.subtract ? ((lhs ^ rhs) & (lhs ^ op.result) & sign) != 0 : ((~(lhs ^ rhs)) & (lhs ^ op.result) & sign) != 0;
            // ADDX/SUBX acumulam Z; CMPM calcula Z para cada comparação.
            const bool zero = op.compareMemory ? op.result == 0 : (state_.sr & 0x04) && op.result == 0;
            const std::uint16_t extendFlag = op.compareMemory ? state_.sr & 0x10 : carry ? 0x10
                                                                                         : 0;
            op.flags = extendFlag | (carry ? 0x01 : 0) |
                       (op.result & sign ? 0x08 : 0) |
                       (zero ? 0x04 : 0) |
                       (overflow ? 0x02 : 0);
        };

        const auto finish = [&]()
        {
            if (!op.memory)
            {
                const std::uint32_t mask = op.size == 1 ? 0xffu : op.size == 2 ? 0xffffu
                                                                               : 0xffffffffu;
                state_.data[op.targetReg] =
                    (state_.data[op.targetReg] & ~mask) | op.result;
            }
            state_.sr = (state_.sr & ~std::uint16_t(0x1f)) | op.flags;
            state_.prefetch = {op.nextOpcode, op.nextFollowing};
            state_.pc += 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };

        for (;;)
        {
            switch (op.phase)
            {
            case ExtendedArithmetic::Phase::Idle:
                if (op.idle)
                {
                    --op.idle;
                    bus_.observe(pins_);
                    return;
                }
                op.phase = ExtendedArithmetic::Phase::SourceRead;
                continue;

            case ExtendedArithmetic::Phase::SourceRead:
            {
                if (!op.memory)
                {
                    op.source = state_.data[op.sourceReg];
                    op.target = state_.data[op.targetReg];
                    calculate();
                    op.phase = ExtendedArithmetic::Phase::Prefetch;
                    continue;
                }
                if (!op.sourceAddressReady)
                {
                    if (!op.compareMemory && !longPredecrement)
                        state_.address[op.sourceReg] -=
                            op.size == 1 && op.sourceReg == 7 ? 2 : op.size;
                    op.sourceAddress = state_.address[op.sourceReg] - (longPredecrement ? 4 : 0);
                    // Em CMPM.L, a primeira leitura ímpar aborta antes do pós-incremento.
                    if (op.compareMemory && (op.size != 4 || !(op.sourceAddress & 1)))
                        state_.address[op.sourceReg] +=
                            op.size == 1 && op.sourceReg == 7 ? 2 : op.size == 4 ? 2
                                                                                 : op.size;
                    op.sourceAddressReady = true;
                }
                const unsigned word = longPredecrement ? 1 - op.sourceReads : op.sourceReads;
                if (transfer(op.sourceAddress + word * 2,
                             op.size == 1, false, 0, dataCode, clockAddressError) == TransferResult::Complete)
                {
                    const std::uint32_t part = op.size == 1 ? pendingByte_ : pendingWord_;
                    op.source |= op.size == 4 && word == 0 ? part << 16 : part;
                    if (op.compareMemory && op.size == 4 && op.sourceReads == 0)
                        state_.address[op.sourceReg] += 2;
                    if (++op.sourceReads == words)
                    {
                        if (longPredecrement)
                            state_.address[op.sourceReg] = op.sourceAddress;
                        op.phase = ExtendedArithmetic::Phase::TargetRead;
                    }
                }
                return;
            }

            case ExtendedArithmetic::Phase::TargetRead:
            {
                if (!op.targetAddressReady)
                {
                    if (!op.compareMemory && !longPredecrement)
                        state_.address[op.targetReg] -=
                            op.size == 1 && op.targetReg == 7 ? 2 : op.size;
                    op.targetAddress = state_.address[op.targetReg] - (longPredecrement ? 4 : 0);
                    op.targetAddressReady = true;
                }
                const unsigned word = longPredecrement ? 1 - op.targetReads : op.targetReads;
                if (transfer(op.targetAddress + word * 2,
                             op.size == 1, false, 0, dataCode, clockAddressError) == TransferResult::Complete)
                {
                    const std::uint32_t part = op.size == 1 ? pendingByte_ : pendingWord_;
                    op.target |= op.size == 4 && word == 0 ? part << 16 : part;
                    if (++op.targetReads == words)
                    {
                        if (op.compareMemory)
                            state_.address[op.targetReg] +=
                                op.size == 1 && op.targetReg == 7 ? 2 : op.size;
                        else if (longPredecrement)
                            state_.address[op.targetReg] = op.targetAddress;
                        calculate();
                        op.phase = longPredecrement ? ExtendedArithmetic::Phase::Write
                                                    : ExtendedArithmetic::Phase::Prefetch;
                    }
                }
                return;
            }

            case ExtendedArithmetic::Phase::Prefetch:
                if (readWordCycle(state_.pc + 4, programCode) != TransferResult::Complete)
                    return;
                op.nextFollowing = pendingWord_;
                if (op.memory && !op.compareMemory)
                    op.phase = ExtendedArithmetic::Phase::Write;
                else if (!op.memory && (op.size == 4 || op.decimal))
                {
                    op.idle = op.size == 4 ? 4 : 2;
                    op.phase = ExtendedArithmetic::Phase::FinalIdle;
                }
                else
                    finish();
                return;

            case ExtendedArithmetic::Phase::FinalIdle:
                if (--op.idle == 0)
                    finish();
                bus_.observe(pins_);
                return;

            case ExtendedArithmetic::Phase::Write:
            {
                // Em long, a pré-busca ocorre entre a escrita da palavra baixa e a da alta.
                const bool lowWord = longPredecrement && op.writes == 0;
                const auto value = static_cast<std::uint16_t>(
                    longPredecrement && !lowWord ? op.result >> 16 : op.result);
                if (transfer(op.targetAddress + (lowWord ? 2 : 0),
                             op.size == 1, true, value, dataCode) == TransferResult::Complete)
                {
                    if (++op.writes == words)
                        finish();
                    else
                        op.phase = ExtendedArithmetic::Phase::Prefetch;
                }
                return;
            }
            }
        }
    }

    void Moto68000::clockStatusImmediate()
    {
        auto &op = statusImmediate_;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        switch (op.phase)
        {
        case StatusImmediate::Phase::FirstFetch:
            if (readWordCycle(state_.pc + 4, programCode) == TransferResult::Complete)
                op.phase = StatusImmediate::Phase::Idle;
            return;

        case StatusImmediate::Phase::Idle:
            --op.idle;
            if (op.idle == 0)
            {
                const std::uint16_t source = op.immediate;
                const std::uint16_t previous = state_.sr;
                const std::uint16_t result = (op.opcode & 0xff00) == 0x0000 ? previous | source : (op.opcode & 0xff00) == 0x0200 ? previous & source
                                                                                                                                 : previous ^ source;
                if (op.opcode & 0x0040)
                    writeStatusRegister(result);
                else
                    state_.sr = (previous & ~std::uint16_t(0x001f)) | (result & 0x001f);
                op.phase = StatusImmediate::Phase::OpcodeFetch;
            }
            bus_.observe(pins_);
            return;

        case StatusImmediate::Phase::OpcodeFetch:
            if (readWordCycle(state_.pc + 4, programCode) == TransferResult::Complete)
            {
                op.nextOpcode = pendingWord_;
                op.phase = StatusImmediate::Phase::FollowingFetch;
            }
            return;

        case StatusImmediate::Phase::FollowingFetch:
            if (readWordCycle(state_.pc + 6, programCode) == TransferResult::Complete)
            {
                op.nextFollowing = pendingWord_;
                state_.prefetch = {op.nextOpcode, op.nextFollowing};
                state_.pc += 4;
                ++state_.instructions;
                memoryOp_ = MemoryOp::None;
                tracePending_ = traceInstruction_;
                traceInstruction_ = false;
            }
            return;
        }
    }

    void Moto68000::clockBitOperation()
    {
        auto &op = bitOperation_;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const unsigned step = op.reg == 7 ? 2 : 1;
        const unsigned firstEaExtension = op.staticBit ? 1 : 0;

        const auto calculate = [&]()
        {
            op.bit = (op.staticBit ? op.extension[0] : state_.data[op.bitReg]) &
                     (op.mode == 0 ? 31u : 7u);
            const std::uint32_t bitMask = 1u << op.bit;
            op.originalZero = (op.value & bitMask) == 0;
            op.result = op.kind == 1 ? op.value ^ bitMask : op.kind == 2 ? op.value & ~bitMask
                                                        : op.kind == 3   ? op.value | bitMask
                                                                         : op.value;
        };
        const auto finish = [&]()
        {
            if (op.kind != 0 && op.mode == 0)
                state_.data[op.reg] = op.result;
            state_.sr = (state_.sr & ~std::uint16_t(0x04)) |
                        (op.originalZero ? 0x04 : 0);
            state_.prefetch = {op.nextOpcode, op.nextFollowing};
            state_.pc += 2 + op.extensions * 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };

        for (;;)
        {
            switch (op.phase)
            {
            case BitOperation::Phase::Extensions:
                if (op.addressIdle && op.streamIndex == 2 + firstEaExtension)
                {
                    --op.addressIdle;
                    bus_.observe(pins_);
                    return;
                }
                if (op.fetchesLeft)
                {
                    if (readWordCycle(state_.pc + op.streamIndex * 2, programCode) == TransferResult::Complete)
                    {
                        const unsigned index = op.streamIndex++;
                        if (index <= op.extensions)
                            op.extension[index - 1] = pendingWord_;
                        else
                            op.nextOpcode = pendingWord_;
                        --op.fetchesLeft;
                    }
                    return;
                }
                op.phase = BitOperation::Phase::Read;
                continue;

            case BitOperation::Phase::Read:
                if (op.mode == 0 || (op.mode == 7 && op.reg == 4))
                {
                    op.value = op.mode == 0 ? state_.data[op.reg] : op.extension[firstEaExtension] & 0xff;
                    calculate();
                    op.phase = BitOperation::Phase::Prefetch;
                    continue;
                }
                if (!op.addressReady)
                {
                    if (op.mode == 4)
                        state_.address[op.reg] -= step;
                    op.address = moveMemoryAddress(op.mode, op.reg,
                                                   state_.address, state_.data,
                                                   op.extension[firstEaExtension],
                                                   op.extension[firstEaExtension + 1],
                                                   state_.pc + 2 + firstEaExtension * 2);
                    op.addressReady = true;
                }
                if (transfer(op.address, true, false, 0,
                             op.mode == 7 && (op.reg == 2 || op.reg == 3) ? programCode : dataCode) == TransferResult::Complete)
                {
                    op.value = pendingByte_;
                    if (op.mode == 3)
                        state_.address[op.reg] += step;
                    calculate();
                    op.phase = BitOperation::Phase::Prefetch;
                }
                return;

            case BitOperation::Phase::Prefetch:
                if (readWordCycle(state_.pc + (op.extensions + 2) * 2, programCode) != TransferResult::Complete)
                    return;
                op.nextFollowing = pendingWord_;
                if (op.finalIdle)
                    op.phase = BitOperation::Phase::FinalIdle;
                else if (op.kind != 0)
                    op.phase = BitOperation::Phase::Write;
                else
                    finish();
                return;

            case BitOperation::Phase::Write:
                if (transfer(op.address, true, true,
                             static_cast<std::uint16_t>(op.result), dataCode) == TransferResult::Complete)
                    finish();
                return;

            case BitOperation::Phase::FinalIdle:
                bus_.observe(pins_);
                if (--op.finalIdle == 0)
                    finish();
                return;
            }
        }
    }

    void Moto68000::clockRegisterOperation()
    {
        const std::uint16_t opcode = state_.prefetch[0];
        const bool exchange = (opcode & 0xf000) == 0xc000;
        if (registerOperation_.idle)
        {
            bus_.observe(pins_);
            if (--registerOperation_.idle)
                return;
        }
        else
        {
            const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
            if (readWordCycle(state_.pc + 4, programCode) != TransferResult::Complete)
                return;
            if (exchange)
            {
                registerOperation_.idle = 2;
                return;
            }
        }

        const unsigned reg = opcode & 7;
        if ((opcode & 0xfff0) == 0x4e60)
        {
            if (opcode & 0x0008)
                state_.address[reg] = usp_;
            else
                usp_ = state_.address[reg];
        }
        else if (exchange)
        {
            const unsigned other = (opcode >> 9) & 7;
            const unsigned mode = (opcode >> 3) & 0x1f;
            std::uint32_t &first = mode == 9 ? state_.address[other] : state_.data[other];
            std::uint32_t &second = mode == 8 ? state_.data[reg] : state_.address[reg];
            const std::uint32_t previous = first;
            first = second;
            second = previous;
        }
        else
        {
            const std::uint32_t value = state_.data[reg];
            const bool swap = (opcode & 0xfff8) == 0x4840;
            const bool word = (opcode & 0xfff8) == 0x4880;
            const std::uint32_t result = swap ? (value << 16) | (value >> 16) : word ? (value & 0xffff0000u) | static_cast<std::uint16_t>(signedByte(value & 0xff))
                                                                                     : static_cast<std::uint32_t>(signedWord(value & 0xffff));
            const std::uint32_t mask = word ? 0xffffu : 0xffffffffu;
            const std::uint32_t sign = word ? 0x8000u : 0x80000000u;
            state_.data[reg] = result;
            state_.sr = (state_.sr & ~std::uint16_t(0x0f)) |
                        (result & sign ? 0x08 : 0) | ((result & mask) == 0 ? 0x04 : 0);
        }
        state_.prefetch = {state_.prefetch[1], pendingWord_};
        state_.pc += 2;
        ++state_.instructions;
        memoryOp_ = MemoryOp::None;
        tracePending_ = traceInstruction_;
        traceInstruction_ = false;
    }

    void Moto68000::clockShiftRotate()
    {
        auto &op = shiftRotate_;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const std::uint16_t opcode = state_.prefetch[0];
        const unsigned kind = op.memory ? (opcode >> 9) & 3 : (opcode >> 3) & 3;
        const bool left = (opcode & 0x0100) != 0;
        if (!op.memory)
        {
            if (op.phase == ShiftRotate::Phase::Prefetch)
            {
                if (readWordCycle(state_.pc + 4, programCode) == TransferResult::Complete)
                    op.phase = ShiftRotate::Phase::Idle;
                return;
            }
            bus_.observe(pins_);
            if (--op.idle)
                return;
            const unsigned sizeCode = (opcode >> 6) & 3;
            const unsigned bits = sizeCode == 0 ? 8 : sizeCode == 1 ? 16
                                                                    : 32;
            const std::uint32_t mask = bits == 32 ? 0xffffffffu : (1u << bits) - 1;
            const unsigned reg = opcode & 7;
            const ShiftResult result = shifted(state_.data[reg], bits,
                                               kind, left, op.count, state_.sr);
            state_.data[reg] = (state_.data[reg] & ~mask) | result.value;
            state_.sr = (state_.sr & ~std::uint16_t(0x1f)) | result.flags;
            state_.prefetch = {state_.prefetch[1], pendingWord_};
            state_.pc += 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
            return;
        }

        const auto finish = [&]()
        {
            state_.sr = (state_.sr & ~std::uint16_t(0x1f)) | op.flags;
            state_.prefetch = {op.nextOpcode, op.nextFollowing};
            state_.pc += 2 + op.extensions * 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };
        for (;;)
        {
            switch (op.phase)
            {
            case ShiftRotate::Phase::Idle:
                if (op.idle)
                {
                    --op.idle;
                    bus_.observe(pins_);
                    return;
                }
                op.phase = ShiftRotate::Phase::Extensions;
                continue;

            case ShiftRotate::Phase::Extensions:
                if (op.fetchesLeft)
                {
                    if (readWordCycle(state_.pc + op.streamIndex * 2, programCode) == TransferResult::Complete)
                    {
                        const unsigned index = op.streamIndex++;
                        if (index <= op.extensions)
                            op.extension[index - 1] = pendingWord_;
                        else
                            op.nextOpcode = pendingWord_;
                        --op.fetchesLeft;
                    }
                    return;
                }
                op.phase = ShiftRotate::Phase::Read;
                continue;

            case ShiftRotate::Phase::Read:
                if (!op.addressReady)
                {
                    if (op.mode == 4)
                        state_.address[op.reg] -= 2;
                    op.address = moveMemoryAddress(op.mode, op.reg,
                                                   state_.address, state_.data, op.extension[0],
                                                   op.extension[1], state_.pc + 2);
                    if (op.mode == 3)
                        state_.address[op.reg] += 2;
                    op.addressReady = true;
                }
                if (readWordCycle(op.address, dataCode, true) == TransferResult::Complete)
                {
                    const ShiftResult result = shifted(pendingWord_, 16,
                                                       kind, left, 1, state_.sr);
                    op.result = static_cast<std::uint16_t>(result.value);
                    op.flags = result.flags;
                    op.phase = ShiftRotate::Phase::Prefetch;
                }
                return;

            case ShiftRotate::Phase::Prefetch:
                if (readWordCycle(state_.pc + (op.extensions + 2) * 2, programCode) == TransferResult::Complete)
                {
                    op.nextFollowing = pendingWord_;
                    op.phase = ShiftRotate::Phase::Write;
                }
                return;

            case ShiftRotate::Phase::Write:
                if (transfer(op.address, false, true, op.result, dataCode) == TransferResult::Complete)
                    finish();
                return;
            }
        }
    }

    void Moto68000::clockMovep()
    {
        auto &op = movep_;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        switch (op.phase)
        {
        case Movep::Phase::NextOpcode:
            if (readWordCycle(state_.pc + 4, programCode) == TransferResult::Complete)
            {
                op.nextOpcode = pendingWord_;
                op.phase = Movep::Phase::Bytes;
            }
            return;

        case Movep::Phase::Bytes:
        {
            const unsigned shift = op.longSize ? 24 - op.bytesDone * 8 : 8 - op.bytesDone * 8;
            const std::uint16_t byte = op.write ? static_cast<std::uint16_t>((state_.data[op.dataReg] >> shift) & 0xff) : 0;
            if (transfer(op.address + op.bytesDone * 2, true, op.write,
                         byte, dataCode) == TransferResult::Complete)
            {
                if (!op.write)
                    op.value = (op.value << 8) | pendingByte_;
                if (++op.bytesDone == (op.longSize ? 4u : 2u))
                    op.phase = Movep::Phase::FollowingFetch;
            }
            return;
        }

        case Movep::Phase::FollowingFetch:
            if (readWordCycle(state_.pc + 6, programCode) == TransferResult::Complete)
            {
                if (!op.write)
                    state_.data[op.dataReg] = op.longSize ? op.value : (state_.data[op.dataReg] & 0xffff0000u) | op.value;
                state_.prefetch = {op.nextOpcode, pendingWord_};
                state_.pc += 4;
                ++state_.instructions;
                memoryOp_ = MemoryOp::None;
                tracePending_ = traceInstruction_;
                traceInstruction_ = false;
            }
            return;
        }
    }

    void Moto68000::clockMovem()
    {
        auto &op = movem_;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const unsigned operandCode = op.mode == 7 && (op.reg == 2 || op.reg == 3)
                                         ? programCode
                                         : dataCode;
        switch (op.phase)
        {
        case Movem::Phase::Extensions:
            if (op.extensionReads < op.extensions)
            {
                if (readWordCycle(state_.pc + 4 + op.extensionReads * 2, programCode) == TransferResult::Complete)
                    op.extension[op.extensionReads++] = pendingWord_;
                return;
            }
            op.phase = Movem::Phase::Idle;
            [[fallthrough]];

        case Movem::Phase::Idle:
            if (op.idle)
            {
                --op.idle;
                bus_.observe(pins_);
                return;
            }
            op.address = moveMemoryAddress(op.mode, op.reg, state_.address,
                                           state_.data, op.extension[0],
                                           op.extension[1], state_.pc + 4);
            op.phase = Movem::Phase::NextOpcode;
            [[fallthrough]];

        case Movem::Phase::NextOpcode:
            if (readWordCycle(state_.pc + 4 + op.extensions * 2, programCode) == TransferResult::Complete)
            {
                op.nextOpcode = pendingWord_;
                op.phase = !op.write ? Movem::Phase::Read
                           : op.mask ? Movem::Phase::Write
                                     : Movem::Phase::FollowingFetch;
            }
            return;

        case Movem::Phase::Read:
        {
            while (op.registerIndex < 16 && !(op.mask & (1u << op.registerIndex)))
                ++op.registerIndex;
            if (op.registerIndex == 16)
            {
                op.phase = Movem::Phase::TrailingRead;
                if (readWordCycle(op.address, operandCode, true) == TransferResult::Complete)
                    op.phase = Movem::Phase::FollowingFetch;
                return;
            }
            if (readWordCycle(op.address + op.word * 2, operandCode, true) != TransferResult::Complete)
                return;
            if (op.size == 4 && op.word == 0)
            {
                op.value = std::uint32_t(pendingWord_) << 16;
                op.word = 1;
                return;
            }
            const std::uint32_t value = op.size == 4
                                            ? op.value | pendingWord_
                                            : static_cast<std::uint32_t>(signedWord(pendingWord_));
            if (op.registerIndex < 8)
                state_.data[op.registerIndex] = value;
            else
                state_.address[op.registerIndex - 8] = value;
            op.address += op.size;
            if (op.mode == 3)
                state_.address[op.reg] = op.address;
            ++op.registerIndex;
            op.word = 0;
            return;
        }

        case Movem::Phase::Write:
        {
            while (op.registerIndex < 16 && !(op.mask & (1u << op.registerIndex)))
                ++op.registerIndex;
            const unsigned registerNumber = op.mode == 4 ? 15 - op.registerIndex
                                                         : op.registerIndex;
            if (!op.writeAddressReady)
            {
                op.value = registerNumber == op.reg + 8 && op.mode == 4
                               ? op.baseValue
                           : registerNumber < 8 ? state_.data[registerNumber]
                                                : state_.address[registerNumber - 8];
                op.writeAddressReady = true;
            }
            const bool lowWord = op.size == 4 && op.mode == 4 ? op.word == 0
                                 : op.size == 4               ? op.word == 1
                                                              : true;
            const std::uint16_t value = static_cast<std::uint16_t>(
                lowWord ? op.value : op.value >> 16);
            const std::uint32_t address = op.mode == 4 ? op.address - 2 : op.address;
            if (transfer(address, false, true, value, dataCode, true) != TransferResult::Complete)
                return;
            if (op.mode == 4)
            {
                op.address -= 2;
                state_.address[op.reg] = op.address;
            }
            else
                op.address += 2;
            if (op.size == 4 && op.word++ == 0)
                return;
            op.word = 0;
            op.writeAddressReady = false;
            ++op.registerIndex;
            while (op.registerIndex < 16 && !(op.mask & (1u << op.registerIndex)))
                ++op.registerIndex;
            if (op.registerIndex == 16)
                op.phase = Movem::Phase::FollowingFetch;
            return;
        }

        case Movem::Phase::TrailingRead:
            if (readWordCycle(op.address, operandCode, true) == TransferResult::Complete)
                op.phase = Movem::Phase::FollowingFetch;
            return;

        case Movem::Phase::FollowingFetch:
            if (readWordCycle(state_.pc + 6 + op.extensions * 2, programCode) == TransferResult::Complete)
            {
                state_.prefetch = {op.nextOpcode, pendingWord_};
                state_.pc += 4 + op.extensions * 2;
                ++state_.instructions;
                memoryOp_ = MemoryOp::None;
                tracePending_ = traceInstruction_;
                traceInstruction_ = false;
            }
            return;
        }
    }

    void Moto68000::clockStatusMove()
    {
        auto &op = statusMove_;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const auto finish = [&]()
        {
            if (op.fromSr && op.mode == 0)
                state_.data[op.reg] = (state_.data[op.reg] & 0xffff0000u) |
                                      op.value;
            state_.prefetch = {op.nextOpcode, op.nextFollowing};
            state_.pc += 2 + op.extensions * 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };

        for (;;)
        {
            switch (op.phase)
            {
            case StatusMove::Phase::Extensions:
                if (op.toSr && op.fetchesLeft && op.addressIdle)
                {
                    --op.addressIdle;
                    bus_.observe(pins_);
                    return;
                }
                if (op.fetchesLeft)
                {
                    if (readWordCycle(state_.pc + op.streamIndex * 2, programCode) == TransferResult::Complete)
                    {
                        const unsigned index = op.streamIndex++;
                        if (index <= op.extensions)
                            op.extension[index - 1] = pendingWord_;
                        else
                            op.nextOpcode = pendingWord_;
                        --op.fetchesLeft;
                    }
                    return;
                }
                op.phase = StatusMove::Phase::Read;
                continue;

            case StatusMove::Phase::Read:
                if (op.fromSr && op.mode == 0)
                {
                    op.value = state_.sr;
                    op.phase = StatusMove::Phase::FirstFetch;
                    continue;
                }
                if (!op.fromSr &&
                    (op.mode == 0 || (op.mode == 7 && op.reg == 4)))
                {
                    op.value = op.mode == 0 ? state_.data[op.reg] : op.extension[0];
                    op.phase = StatusMove::Phase::Idle;
                    continue;
                }
                if (op.addressIdle)
                {
                    --op.addressIdle;
                    bus_.observe(pins_);
                    return;
                }
                if (!op.addressReady)
                {
                    if (op.mode == 4)
                        state_.address[op.reg] -= 2;
                    op.address = moveMemoryAddress(op.mode, op.reg,
                                                   state_.address, state_.data, op.extension[0],
                                                   op.extension[1], state_.pc + 2);
                    op.addressReady = true;
                }
                if (readWordCycle(op.address, !op.fromSr && op.mode == 7 && (op.reg == 2 || op.reg == 3) ? programCode : dataCode, op.toSr) == TransferResult::Complete)
                {
                    if (op.mode == 3)
                        state_.address[op.reg] += 2;
                    op.value = op.fromSr ? state_.sr : pendingWord_;
                    op.phase = op.fromSr ? StatusMove::Phase::FirstFetch : StatusMove::Phase::Idle;
                }
                return;

            case StatusMove::Phase::Idle:
                if (op.idle)
                {
                    --op.idle;
                    if (op.idle == 0 && !op.fromSr)
                    {
                        if (op.toSr)
                            writeStatusRegister(op.value);
                        else
                            state_.sr = (state_.sr & ~std::uint16_t(0x1f)) |
                                        (op.value & 0x1f);
                    }
                    bus_.observe(pins_);
                    if (op.idle == 0 && op.fromSr)
                        finish();
                    return;
                }
                op.phase = StatusMove::Phase::FirstFetch;
                continue;

            case StatusMove::Phase::FirstFetch:
                if (readWordCycle(state_.pc + (op.extensions + (op.fromSr ? 2 : 1)) * 2, programCode) == TransferResult::Complete)
                {
                    if (op.fromSr)
                    {
                        op.nextFollowing = pendingWord_;
                        op.phase = op.mode == 0 ? StatusMove::Phase::Idle : StatusMove::Phase::Write;
                    }
                    else
                    {
                        op.nextOpcode = pendingWord_;
                        op.phase = StatusMove::Phase::FollowingFetch;
                    }
                }
                return;

            case StatusMove::Phase::FollowingFetch:
                if (readWordCycle(state_.pc + (op.extensions + 2) * 2, programCode) == TransferResult::Complete)
                {
                    op.nextFollowing = pendingWord_;
                    finish();
                }
                return;

            case StatusMove::Phase::Write:
                if (transfer(op.address, false, true, op.value, dataCode) == TransferResult::Complete)
                    finish();
                return;
            }
        }
    }

    void Moto68000::clockFrame()
    {
        auto &op = frame_;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        if (op.unlink)
        {
            if (op.stage < 2)
            {
                if (readWordCycle(op.base + op.stage * 2, dataCode, true) != TransferResult::Complete)
                    return;
                op.value = op.stage == 0 ? std::uint32_t(pendingWord_) << 16 : op.value | pendingWord_;
                if (++op.stage == 2)
                {
                    state_.address[op.reg] = op.value;
                    if (op.reg != 7)
                        state_.address[7] = op.base + 4;
                }
                return;
            }
            if (readWordCycle(state_.pc + 4, programCode) != TransferResult::Complete)
                return;
            state_.prefetch = {state_.prefetch[1], pendingWord_};
            state_.pc += 2;
        }
        else
        {
            if (op.stage == 0)
            {
                if (readWordCycle(state_.pc + 4, programCode) == TransferResult::Complete)
                {
                    op.nextOpcode = pendingWord_;
                    ++op.stage;
                }
                return;
            }
            if (op.stage < 3)
            {
                if (!pushLongWord(op.base, op.stage == 2))
                    return;
                if (++op.stage == 3)
                {
                    state_.address[op.reg] = state_.address[7];
                    state_.address[7] += signedWord(state_.prefetch[1]);
                }
                return;
            }
            if (readWordCycle(state_.pc + 6, programCode) != TransferResult::Complete)
                return;
            state_.prefetch = {op.nextOpcode, pendingWord_};
            state_.pc += 4;
        }
        ++state_.instructions;
        memoryOp_ = MemoryOp::None;
        tracePending_ = traceInstruction_;
        traceInstruction_ = false;
    }

    void Moto68000::clockScc()
    {
        auto &op = scc_;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        const unsigned dataCode = state_.sr & 0x2000 ? 5 : 1;
        const unsigned step = op.reg == 7 ? 2 : 1;
        const auto finish = [&]()
        {
            if (op.mode == 0)
                state_.data[op.reg] = (state_.data[op.reg] & 0xffffff00u) | op.value;
            state_.prefetch = {op.nextOpcode, op.nextFollowing};
            state_.pc += 2 + op.extensions * 2;
            ++state_.instructions;
            memoryOp_ = MemoryOp::None;
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        };

        for (;;)
        {
            switch (op.phase)
            {
            case Scc::Phase::AddressIdle:
                if (op.idle)
                {
                    --op.idle;
                    bus_.observe(pins_);
                    return;
                }
                op.phase = Scc::Phase::Extensions;
                continue;

            case Scc::Phase::Extensions:
                if (op.streamIndex <= op.extensions + 1)
                {
                    if (readWordCycle(state_.pc + op.streamIndex * 2, programCode) == TransferResult::Complete)
                    {
                        const unsigned index = op.streamIndex++;
                        if (index <= op.extensions)
                            op.extension[index - 1] = pendingWord_;
                        else
                            op.nextOpcode = pendingWord_;
                    }
                    return;
                }
                if (op.mode == 4)
                    state_.address[op.reg] -= step;
                op.address = moveMemoryAddress(op.mode, op.reg, state_.address, state_.data,
                                               op.extension[0], op.extension[1], state_.pc + 2);
                op.phase = Scc::Phase::Read;
                continue;

            case Scc::Phase::Read:
                if (transfer(op.address, true, false, 0, dataCode) == TransferResult::Complete)
                {
                    if (op.mode == 3)
                        state_.address[op.reg] += step;
                    op.phase = Scc::Phase::Prefetch;
                }
                return;

            case Scc::Phase::Prefetch:
                if (readWordCycle(state_.pc + (op.extensions + 2) * 2, programCode) != TransferResult::Complete)
                    return;
                op.nextFollowing = pendingWord_;
                if (op.mode != 0)
                    op.phase = Scc::Phase::Write;
                else if (op.value)
                {
                    op.idle = 2;
                    op.phase = Scc::Phase::FinalIdle;
                }
                else
                    finish();
                return;

            case Scc::Phase::Write:
                if (transfer(op.address, true, true, op.value, dataCode) == TransferResult::Complete)
                    finish();
                return;

            case Scc::Phase::FinalIdle:
                bus_.observe(pins_);
                if (--op.idle == 0)
                    finish();
                return;
            }
        }
    }

    void Moto68000::reset()
    {
        state_ = {};
        lastException_ = {};
        state_.sr = 0x2700;
        active_ = true;
        resetRead_ = 0;
        startupCycles_ = 0;
        busPhase_ = 0;
        transferLatch_.active = false;
        pendingWord_ = 0;
        pins_ = {};
        branchActive_ = false;
        branchIdle_ = branchRead_ = 0;
        branchTarget_ = 0;
        branchReadsNeeded_ = branchIdleNeeded_ = 2;
        branchTaken_ = true;
        branchDbccExpired_ = false;
        quickLongActive_ = false;
        quickIdle_ = 0;
        controlOp_ = ControlOp::None;
        controlStage_ = controlIdle_ = 0;
        controlExtensionPending_ = false;
        controlTarget_ = controlReturn_ = 0;
        controlIr_ = 0;
        controlNextOpcode_ = controlNextFollowing_ = 0;
        controlExtensions_ = 0;
        memoryOp_ = MemoryOp::None;
        memoryStage_ = 0;
        memoryPrefetch_ = 0;
        memoryValue_ = 0;
        memoryIdle_ = 0;
        scc_ = {};
        combinedMove_ = {};
        testClearCompare_ = {};
        arithmetic_ = {};
        multiplyDivide_ = {};
        extendedArithmetic_ = {};
        statusImmediate_ = {};
        bitOperation_ = {};
        registerOperation_ = {};
        shiftRotate_ = {};
        movep_ = {};
        movem_ = {};
        statusMove_ = {};
        frame_ = {};
        pendingByte_ = 0;
        halted_ = stopped_ = false;
        exceptionActive_ = false;
        exceptionLongFrame_ = exceptionShortSequence_ = false;
        exceptionAccurateAddress_ = false;
        exceptionInstructionContext_ = false;
        interruptException_ = interruptAcknowledged_ = false;
        acknowledgedLevel_ = 0;
        interruptResponse_ = {};
        exceptionIdle_ = exceptionStage_ = exceptionVector_ = 0;
        exceptionPc_ = exceptionAddress_ = exceptionTarget_ = 0;
        exceptionSr_ = exceptionIr_ = exceptionStatus_ = 0;
        returnActive_ = false;
        returnCcrOnly_ = false;
        returnStage_ = 0;
        returnSr_ = 0;
        returnIr_ = 0;
        returnPc_ = 0;
        ssp_ = usp_ = 0;
        interruptLevel_ = 0;
        level7EdgePending_ = false;
        traceInstruction_ = tracePending_ = traceDeferred_ = false;
    }

    void Moto68000::restoreInstructionBoundary(const State &state, std::uint32_t usp, std::uint32_t ssp)
    {
        reset();
        state_ = state;
        usp_ = usp;
        ssp_ = ssp;
        state_.address[7] = state_.sr & 0x2000 ? ssp : usp;
        resetRead_ = 6;
    }

    bool Moto68000::atInstructionBoundary() const
    {
        return resetComplete() && !halted_ && busPhase_ == 0 &&
               !exceptionActive_ && !returnActive_ &&
               !branchActive_ && !quickLongActive_ &&
               controlOp_ == ControlOp::None && memoryOp_ == MemoryOp::None;
    }

    template <bool observeWait>
    void Moto68000::clockCycle()
    {
        ++state_.cycles;
        // Endereço, direção e FC permanecem nos pinos até DTACK.
        // Na fase 3 a instrução volta a conduzir o ciclo.
        if (transferLatch_.active)
        {
            pins_.phase = busPhase_;
            if (busPhase_ == 1)
            {
                pins_.addressStrobe = true;
                pins_.dataValid = pins_.write;
                pins_.upperDataStrobe = !transferLatch_.byte || !(pins_.address & 1);
                pins_.lowerDataStrobe = !transferLatch_.byte || (pins_.address & 1);
                busPhase_ = 2;
                if constexpr (observeWait)
                    bus_.observe(pins_);
            }
            else
            {
                pins_.waiting = false;
                sampleTransfer<observeWait>(transferLatch_.address, transferLatch_.byte, pins_.write, transferLatch_.value);
            }
            return;
        }
        clockInstruction();
    }

    void Moto68000::clockBoard()
    {
        // Nas fases 1 e 2 de uma transferência comum, AS já está ativo,
        // a leitura ainda não entregou dados e RESET não muda. A Board
        // só precisa dos pinos atualizados, inclusive durante esperas.
        clockCycle<false>();
    }

    void Moto68000::clock()
    {
        clockCycle<true>();
    }

    void Moto68000::clockInstruction()
    {
        pins_ = {};
        if (halted_)
        {
            bus_.observe(pins_);
            return;
        }
        if (branchActive_)
        {
            clockBranch();
            return;
        }
        if (exceptionActive_)
        {
            clockException();
            return;
        }
        if (returnActive_)
        {
            clockReturn();
            return;
        }
        if (controlOp_ != ControlOp::None && memoryOp_ != MemoryOp::Scc)
        {
            clockControl();
            return;
        }
        switch (memoryOp_)
        {
        case MemoryOp::None:
        case MemoryOp::Lea:
            break;
        case MemoryOp::CombinedMove:
            clockCombinedMove();
            return;
        case MemoryOp::TestClearCompare:
            if (state_.prefetch[0] == 0x4a38)
                clockTestByteAbsolute();
            else
                clockTestClearCompare();
            return;
        case MemoryOp::Arithmetic:
            clockArithmetic();
            return;
        case MemoryOp::MultiplyDivide:
            clockMultiplyDivide();
            return;
        case MemoryOp::ExtendedArithmetic:
            clockExtendedArithmetic();
            return;
        case MemoryOp::StatusImmediate:
            clockStatusImmediate();
            return;
        case MemoryOp::BitOperation:
            clockBitOperation();
            return;
        case MemoryOp::RegisterOperation:
            clockRegisterOperation();
            return;
        case MemoryOp::ShiftRotate:
            clockShiftRotate();
            return;
        case MemoryOp::Movep:
            clockMovep();
            return;
        case MemoryOp::Movem:
            clockMovem();
            return;
        case MemoryOp::StatusMove:
            clockStatusMove();
            return;
        case MemoryOp::Frame:
            clockFrame();
            return;
        case MemoryOp::Scc:
            clockScc();
            return;
        }
        // A instrução já foi decodificada. A amostragem de trace e IPL
        // permanece no limite entre instruções, em clockPrefetch().
        if (busPhase_ || quickLongActive_ || memoryOp_ == MemoryOp::Lea)
            continuePrefetch();
        else
            clockPrefetch();
    }

    void Moto68000::clockPrefetch()
    {
        // Os 16 ciclos iniciais completam os 40 ciclos totais com seis leituras de quatro ciclos.
        if (!active_ || (!resetComplete() && startupCycles_ < 16))
        {
            if (active_)
                ++startupCycles_;
            bus_.observe(pins_);
            return;
        }

        // clock() já encaminhou os ciclos em andamento para continuePrefetch().
        const bool atBoundary = resetComplete();
        if (atBoundary)
        {
            if (tracePending_)
            {
                beginException(9, state_.pc, false);
                bus_.observe(pins_);
                return;
            }
            const unsigned mask = (state_.sr >> 8) & 7;
            if (level7EdgePending_ || interruptLevel_ > mask)
            {
                acknowledgedLevel_ = level7EdgePending_ ? 7 : interruptLevel_;
                if (acknowledgedLevel_ == 7)
                    level7EdgePending_ = false;
                beginException(0, state_.pc, false);
                interruptException_ = true;
                exceptionIdle_ = 11;
                state_.sr = (state_.sr & ~std::uint16_t(0x0700)) |
                            static_cast<std::uint16_t>(acknowledgedLevel_ << 8);
                bus_.observe(pins_);
                return;
            }
        }

        if (stopped_)
        {
            bus_.observe(pins_);
            return;
        }

        if (atBoundary)
        {
            traceInstruction_ = (state_.sr & 0x8000) != 0;
            const auto opcode = state_.prefetch[0];
            switch (opcodeTable[opcode >> 8][opcode & 0xff])
            {
            case OpcodeGroup::Common:
                // NOP e MOVEQ terminam na busca comum.
                break;
            case OpcodeGroup::Move:
            {
                const auto family = opcode >> 12;
                memoryOp_ = MemoryOp::CombinedMove;
                auto &move = combinedMove_;
                move = {};
                move.size = family == 1 ? 1 : family == 2 ? 4
                                                          : 2;
                move.sourceMode = (opcode >> 3) & 7;
                move.sourceReg = opcode & 7;
                move.targetMode = (opcode >> 6) & 7;
                move.targetReg = (opcode >> 9) & 7;
                move.immediate = move.sourceMode == 7 && move.sourceReg == 4;
                move.sourceExtensions = moveExtensionWords(
                    move.sourceMode, move.sourceReg, move.size);
                move.targetExtensions = moveExtensionWords(
                    move.targetMode, move.targetReg, move.size);
                move.sourceFetchesLeft = move.sourceExtensions;
                move.specialAbsoluteLong =
                    ((move.sourceMode >= 2 && move.sourceMode <= 6) ||
                     (move.sourceMode == 7 && move.sourceReg <= 3)) &&
                    move.targetMode == 7 && move.targetReg == 1;
                move.targetFetchesLeft = move.targetExtensions -
                                         (move.specialAbsoluteLong ? 1 : 0);
                // Pré-decremento e indexação consomem dois ciclos internos adicionais.
                move.sourceIdle = move.sourceMode == 4 || move.sourceMode == 6 ||
                                          (move.sourceMode == 7 && move.sourceReg == 3)
                                      ? 2
                                      : 0;
                move.targetIdle = move.targetMode == 6 ? 2 : 0;
                if (move.sourceExtensions)
                    move.sourceExtension[0] = state_.prefetch[1];
                else if (move.targetExtensions)
                    move.targetExtension[0] = state_.prefetch[1];
                else
                    move.nextOpcode = state_.prefetch[1];
                clockCombinedMove();
                return;
            }
            case OpcodeGroup::System:
            {
                if (opcode != 0x4e76 && !(state_.sr & 0x2000))
                {
                    beginException(8, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                controlOp_ = opcode == 0x4e70   ? ControlOp::Reset
                             : opcode == 0x4e72 ? ControlOp::Stop
                                                : ControlOp::TrapOverflow;
                controlIdle_ = opcode == 0x4e70 ? 128 : opcode == 0x4e72 ? 4
                                                                         : 0;
                controlIr_ = opcode;
                clockSystemInstruction();
                return;
            }
            case OpcodeGroup::ExceptionReturn:
            {
                if (opcode == 0x4e73 && !(state_.sr & 0x2000))
                {
                    beginException(8, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                returnActive_ = true;
                returnCcrOnly_ = opcode == 0x4e77;
                returnStage_ = 0;
                returnPc_ = 0;
                returnIr_ = opcode;
                clockReturn();
                return;
            }
            case OpcodeGroup::Trap:
            {
                const bool trap = (opcode & 0xfff0) == 0x4e40;
                const unsigned vector = trap ? 32 + (opcode & 15) : (opcode & 0xf000) == 0xa000 ? 10
                                                                : (opcode & 0xf000) == 0xf000   ? 11
                                                                                                : 4;
                if (trap)
                    ++state_.instructions;
                const bool tracedTrap = trap && traceInstruction_;
                beginException(vector, state_.pc + (trap ? 2 : 0), false, trap);
                traceDeferred_ = tracedTrap;
                bus_.observe(pins_);
                return;
            }
            case OpcodeGroup::Rts:
            {
                controlOp_ = ControlOp::Rts;
                controlStage_ = controlIdle_ = 0;
                controlExtensionPending_ = false;
                controlTarget_ = 0;
                controlIr_ = opcode;
                clockControl();
                return;
            }
            case OpcodeGroup::Link:
            {
                auto &op = frame_;
                op = {};
                op.unlink = (opcode & 8) != 0;
                op.reg = opcode & 7;
                op.base = state_.address[op.reg];
                memoryOp_ = MemoryOp::Frame;
                clockFrame();
                return;
            }
            case OpcodeGroup::Jump:
            {
                const unsigned mode = (opcode >> 3) & 7, reg = opcode & 7;
                if (mode != 2 && mode != 5 && mode != 6 &&
                    !(mode == 7 && reg <= 3))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                controlOp_ = (opcode & 0x0040) ? ControlOp::Jmp : ControlOp::Jsr;
                controlStage_ = 0;
                controlIdle_ = mode == 6 || (mode == 7 && reg == 3)   ? 6
                               : mode == 2 || (mode == 7 && reg == 1) ? 0
                                                                      : 2;
                controlExtensionPending_ = mode == 7 && reg == 1;
                controlIr_ = opcode;
                controlReturn_ = state_.pc + 2 + 2 * moveExtensionWords(mode, reg, 4);
                controlTarget_ = moveMemoryAddress(mode, reg, state_.address, state_.data,
                                                   state_.prefetch[1], 0, state_.pc + 2);
                clockControl();
                return;
            }
            case OpcodeGroup::ShortBranch:
                beginBranch((opcode >> 8) & 15, int(opcode & 0x7f) - int(opcode & 0x80), false);
                return;
            case OpcodeGroup::WordBranch:
                beginBranch((opcode >> 8) & 15, signedWord(state_.prefetch[1]), true);
                return;
            case OpcodeGroup::Bsr:
            {
                const bool wordDisplacement = (opcode & 0xff) == 0;
                const int displacement = wordDisplacement ? signedWord(state_.prefetch[1])
                                                          : int(opcode & 0x7f) - int(opcode & 0x80);
                controlOp_ = ControlOp::Bsr;
                controlStage_ = 0;
                controlIdle_ = 2;
                controlExtensionPending_ = false;
                controlTarget_ = state_.pc + 2 + displacement;
                controlReturn_ = state_.pc + (wordDisplacement ? 4 : 2);
                controlIr_ = opcode;
                clockControl();
                return;
            }
            case OpcodeGroup::Dbcc:
            {
                const unsigned condition = (opcode >> 8) & 15;
                const unsigned reg = opcode & 7;
                const bool satisfied = branchCondition(condition, state_.sr);
                std::uint16_t count = static_cast<std::uint16_t>(state_.data[reg]);
                if (!satisfied)
                {
                    count = std::uint16_t(count - 1);
                    // A primeira busca ocorre mesmo ao expirar. Um destino ímpar
                    // impede a gravação do contador (PC + 2 é sempre par).
                    if (!(state_.prefetch[1] & 1))
                        state_.data[reg] = (state_.data[reg] & 0xffff0000u) | count;
                }
                branchTaken_ = !satisfied && count != 0xffff;
                branchDbccExpired_ = !satisfied && !branchTaken_;
                branchTarget_ = branchTaken_ ? state_.pc + 2 + signedWord(state_.prefetch[1])
                                             : state_.pc + 4;
                branchReadsNeeded_ = branchDbccExpired_ ? 3 : 2;
                branchIdleNeeded_ = satisfied ? 4 : 2;
                branchActive_ = true;
                branchIdle_ = branchRead_ = 0;
                clockBranch();
                return;
            }
            case OpcodeGroup::Scc:
            {
                const unsigned mode = (opcode >> 3) & 7, reg = opcode & 7;
                if (mode == 1 || (mode == 7 && reg > 1))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Scc;
                auto &op = scc_;
                op = {};
                op.mode = mode;
                op.reg = reg;
                op.value = branchCondition((opcode >> 8) & 15, state_.sr) ? 0xff : 0;
                op.idle = mode == 4 || mode == 6 ? 2 : 0;
                op.extensions = moveExtensionWords(mode, reg, 1);
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                if (mode == 0)
                    op.phase = Scc::Phase::Prefetch;
                clockScc();
                return;
            }
            case OpcodeGroup::QuickRegister:
            {
                if (((opcode >> 6) & 3) == 2)
                {
                    quickLongActive_ = true;
                    quickIdle_ = 0;
                }
                break;
            }
            case OpcodeGroup::Quick:
            {
                auto &op = arithmetic_;
                op = {};
                const unsigned sizeCode = (opcode >> 6) & 3;
                op.quickInstruction = true;
                op.quickCount = (opcode >> 9) & 7;
                if (op.quickCount == 0)
                    op.quickCount = 8;
                op.subtract = (opcode & 0x0100) != 0;
                op.size = sizeCode == 0 ? 1 : sizeCode == 1 ? 2
                                                            : 4;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.dataReg = op.reg;
                op.addressDestination = op.mode == 1;
                op.memoryDestination = !op.addressDestination;
                if ((op.addressDestination && op.size == 1) ||
                    (op.mode == 7 && op.reg > 1))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Arithmetic;
                op.extensions = op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, op.size) : 0;
                op.fetchesLeft = op.extensions;
                // Em An a operação é sempre de 32 bits e consome oito ciclos.
                op.idle = op.addressDestination ? 4 : op.mode == 4 || op.mode == 6 ? 2
                                                                                   : 0;
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                clockArithmetic();
                return;
            }
            case OpcodeGroup::Chk:
            {
                auto &op = arithmetic_;
                op = {};
                op.checkBounds = op.compareOnly = true;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.dataReg = (opcode >> 9) & 7;
                if (op.mode == 1 || (op.mode == 7 && op.reg > 4))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                op.extensions = op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, 2) : 0;
                op.fetchesLeft = op.extensions;
                op.leadingIdle = op.mode == 6 || (op.mode == 7 && op.reg == 3) ? 2 : 0;
                op.idle = op.mode == 4 ? 2 : 0;
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                memoryOp_ = MemoryOp::Arithmetic;
                clockArithmetic();
                return;
            }
            case OpcodeGroup::MultiplyDivide:
            {
                auto &op = multiplyDivide_;
                op = {};
                op.divide = (opcode & 0xf000) == 0x8000;
                op.signedOperation = (opcode & 0x0100) != 0;
                op.destination = (opcode >> 9) & 7;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                if (op.mode == 1 || (op.mode == 7 && op.reg > 4))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::MultiplyDivide;
                op.extensions = op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, 2) : 0;
                op.fetchesLeft = op.extensions;
                op.idle = op.mode == 4 || op.mode == 6 ||
                                  (op.mode == 7 && op.reg == 3)
                              ? 2
                              : 0;
                if (op.idle)
                    op.phase = MultiplyDivide::Phase::AddressIdle;
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                clockMultiplyDivide();
                return;
            }
            case OpcodeGroup::Pea:
            {
                const unsigned mode = (opcode >> 3) & 7, reg = opcode & 7;
                if (mode != 2 && mode != 5 && mode != 6 &&
                    !(mode == 7 && reg <= 3))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                controlOp_ = ControlOp::Pea;
                controlStage_ = 0;
                controlIdle_ = mode == 6 || (mode == 7 && reg == 3) ? 2 : 0;
                controlExtensions_ = moveExtensionWords(mode, reg, 4);
                controlExtensionPending_ = mode == 7 && reg == 1;
                controlTarget_ = moveMemoryAddress(mode, reg, state_.address,
                                                   state_.data, state_.prefetch[1], 0,
                                                   state_.pc + 2);
                controlIr_ = opcode;
                clockControl();
                return;
            }
            case OpcodeGroup::Lea:
            {
                const unsigned mode = (opcode >> 3) & 7, reg = opcode & 7;
                if (mode != 2 && mode != 5 && mode != 6 && !(mode == 7 && reg <= 3))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Lea;
                memoryStage_ = 0;
                memoryValue_ = 0;
                memoryIdle_ = mode == 6 || (mode == 7 && reg == 3) ? 2 : 0;
                break;
            }
            case OpcodeGroup::Cmpm:
            {
                const unsigned sizeCode = (opcode >> 6) & 3;
                auto &op = extendedArithmetic_;
                op = {};
                op.compareMemory = op.subtract = op.memory = true;
                op.size = sizeCode == 0 ? 1 : sizeCode == 1 ? 2
                                                            : 4;
                op.sourceReg = opcode & 7;
                op.targetReg = (opcode >> 9) & 7;
                op.nextOpcode = state_.prefetch[1];
                memoryOp_ = MemoryOp::ExtendedArithmetic;
                clockExtendedArithmetic();
                return;
            }
            case OpcodeGroup::Unary:
            {
                auto &op = arithmetic_;
                op = {};
                op.unary = (opcode & 0xffc0) == 0x4800   ? Arithmetic::Unary::NegateDecimal
                           : (opcode & 0xff00) == 0x4000 ? Arithmetic::Unary::NegateExtend
                           : (opcode & 0xff00) == 0x4400 ? Arithmetic::Unary::Negate
                                                         : Arithmetic::Unary::Complement;
                const unsigned sizeCode = (opcode >> 6) & 3;
                op.size = sizeCode == 0 ? 1 : sizeCode == 1 ? 2
                                                            : 4;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.dataReg = op.reg;
                op.memoryDestination = op.mode != 0;
                if (op.mode == 1 || (op.mode == 7 && op.reg > 1))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Arithmetic;
                op.extensions = op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, op.size) : 0;
                op.fetchesLeft = op.extensions;
                op.idle = op.mode == 4 || op.mode == 6 ? 2 : 0;
                if (op.unary == Arithmetic::Unary::NegateDecimal)
                {
                    if (op.mode == 6)
                    {
                        op.leadingIdle = op.idle;
                        op.idle = 0;
                    }
                    if (op.mode == 0)
                        op.finalIdle = 2;
                }
                if (op.mode == 0 && op.size == 4)
                    op.idle += 2;
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                clockArithmetic();
                return;
            }
            case OpcodeGroup::TestByteAbsolute:
            {
                auto &op = testClearCompare_;
                op = {};
                op.size = 1;
                op.mode = 7;
                op.destination = (opcode >> 9) & 7;
                op.extensions = op.fetchesLeft = 1;
                op.extension[0] = state_.prefetch[1];
                memoryOp_ = MemoryOp::TestClearCompare;
                clockTestByteAbsolute();
                return;
            }
            case OpcodeGroup::TestClearCompare:
            {
                auto &op = testClearCompare_;
                op = {};
                const unsigned mode = (opcode >> 3) & 7, reg = opcode & 7;
                const bool compare = (opcode & 0xf000) == 0xb000;
                const bool testSet = (opcode & 0xffc0) == 0x4ac0;
                const unsigned sizeCode = (opcode >> 6) & 3;
                const unsigned compareCode = (opcode >> 6) & 7;
                const bool compareAddress = compare && (compareCode == 3 || compareCode == 7);
                op.kind = testSet                       ? TestClearCompare::Kind::TestSet
                          : compareAddress              ? TestClearCompare::Kind::CompareAddress
                          : compare                     ? TestClearCompare::Kind::Compare
                          : (opcode & 0xff00) == 0x4200 ? TestClearCompare::Kind::Clear
                                                        : TestClearCompare::Kind::Test;
                op.size = testSet         ? 1
                          : compare       ? (compareCode == 2 || compareCode == 7 ? 4 : compareCode == 0 ? 1
                                                                                                         : 2)
                          : sizeCode == 0 ? 1
                          : sizeCode == 1 ? 2
                                          : 4;
                const bool validMemory = mode >= 2 && mode <= 6;
                const bool validAbsolute = mode == 7 && reg <= 1;
                const bool validCompareSource = compare && mode == 7 && reg <= 4;
                const bool validAddressRegister = compare && mode == 1 && op.size != 1;
                if (!(mode == 0 || validAddressRegister || validMemory ||
                      validAbsolute || validCompareSource))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::TestClearCompare;
                op.mode = mode;
                op.reg = reg;
                op.destination = (opcode >> 9) & 7;
                op.extensions = mode >= 5 ? moveExtensionWords(mode, reg, op.size) : 0;
                op.fetchesLeft = op.extensions;
                const bool indexed = mode == 6 || (mode == 7 && reg == 3);
                op.idle = mode == 4 || indexed ? 2 : 0;
                const bool longCompare = compare && op.size == 4;
                if (indexed && (testSet || compareAddress || longCompare || op.kind == TestClearCompare::Kind::Clear))
                {
                    op.leadingIdle = op.idle;
                    op.idle = 0;
                }
                if (compareAddress || longCompare ||
                    (op.kind == TestClearCompare::Kind::Clear && mode == 0 && op.size == 4))
                    op.finalIdle = 2;
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                clockTestClearCompare();
                return;
            }
            case OpcodeGroup::Status:
            {
                const unsigned family = opcode & 0xffc0;
                const bool fromSr = family == 0x40c0;
                const unsigned mode = (opcode >> 3) & 7;
                const unsigned reg = opcode & 7;
                const bool valid = family != 0x42c0 && mode != 1 &&
                                   (mode <= 6 || (mode == 7 &&
                                                  reg <= (fromSr ? 1u : 4u)));
                if (!valid)
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                if (family == 0x46c0 && !(state_.sr & 0x2000))
                {
                    beginException(8, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                auto &op = statusMove_;
                op = {};
                op.fromSr = fromSr;
                op.toSr = family == 0x46c0;
                op.mode = mode;
                op.reg = reg;
                op.extensions = mode >= 5 ? moveExtensionWords(mode, reg, 2) : 0;
                op.fetchesLeft = op.extensions;
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                op.idle = fromSr ? (mode == 0 ? 2 : 0) : 4;
                op.addressIdle = mode == 4 || mode == 6 ||
                                         (mode == 7 && reg == 3)
                                     ? 2
                                     : 0;
                memoryOp_ = MemoryOp::StatusMove;
                clockStatusMove();
                return;
            }
            case OpcodeGroup::Movep:
            {
                auto &op = movep_;
                op = {};
                op.dataReg = (opcode >> 9) & 7;
                op.addressReg = opcode & 7;
                op.write = (opcode & 0x0080) != 0;
                op.longSize = (opcode & 0x0040) != 0;
                op.address = state_.address[op.addressReg] +
                             signedWord(state_.prefetch[1]);
                memoryOp_ = MemoryOp::Movep;
                clockMovep();
                return;
            }
            case OpcodeGroup::Movem:
            {
                auto &op = movem_;
                op = {};
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.size = opcode & 0x40 ? 4 : 2;
                op.write = (opcode & 0x0400) == 0;
                const bool valid = op.write
                                       ? (op.mode == 2 || op.mode == 4 || op.mode == 5 ||
                                          op.mode == 6 || (op.mode == 7 && op.reg <= 1))
                                       : (op.mode == 2 || op.mode == 3 || op.mode == 5 ||
                                          op.mode == 6 || (op.mode == 7 && op.reg <= 3));
                if (!valid)
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                op.mask = state_.prefetch[1];
                op.baseValue = state_.address[op.reg];
                op.extensions = op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, op.size) : 0;
                op.idle = op.mode == 6 || (op.mode == 7 && op.reg == 3) ? 2 : 0;
                memoryOp_ = MemoryOp::Movem;
                clockMovem();
                return;
            }
            case OpcodeGroup::Bit:
            {
                auto &op = bitOperation_;
                op = {};
                op.staticBit = (opcode & 0x0100) == 0;
                op.kind = (opcode >> 6) & 3;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.bitReg = (opcode >> 9) & 7;
                const bool memory = op.mode >= 2 && op.mode <= 6;
                const bool absolute = op.mode == 7 && op.reg <= 1;
                const bool readOnly = op.kind == 0 && op.mode == 7 &&
                                      op.reg <= (op.staticBit ? 3u : 4u);
                if (!(op.mode == 0 || memory || absolute || readOnly))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::BitOperation;
                op.extensions = (op.staticBit ? 1 : 0) +
                                (op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, 1) : 0);
                op.fetchesLeft = op.extensions;
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                if (op.mode == 0)
                {
                    const unsigned bit = (op.staticBit ? op.extension[0] : state_.data[op.bitReg]) & 31u;
                    op.finalIdle = (op.kind == 2 ? 4 : 2) +
                                   (op.kind != 0 && bit >= 16 ? 2 : 0);
                }
                else if (op.mode == 7 && op.reg == 4)
                    op.finalIdle = 2;
                else
                    op.addressIdle = op.mode == 4 || op.mode == 6 || (op.mode == 7 && op.reg == 3) ? 2 : 0;
                clockBitOperation();
                return;
            }
            case OpcodeGroup::MoveUsp:
            {
                if (!(state_.sr & 0x2000))
                {
                    beginException(8, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::RegisterOperation;
                registerOperation_.idle = 0;
                clockRegisterOperation();
                return;
            }
            case OpcodeGroup::Register:
            {
                memoryOp_ = MemoryOp::RegisterOperation;
                registerOperation_ = {};
                clockRegisterOperation();
                return;
            }
            case OpcodeGroup::Shift:
            {
                auto &op = shiftRotate_;
                op = {};
                op.memory = ((opcode >> 6) & 3) == 3;
                if (op.memory)
                {
                    op.mode = (opcode >> 3) & 7;
                    op.reg = opcode & 7;
                    const bool valid = (opcode & 0xf8c0) == 0xe0c0 &&
                                       ((op.mode >= 2 && op.mode <= 6) ||
                                        (op.mode == 7 && op.reg <= 1));
                    if (!valid)
                    {
                        beginException(4, state_.pc, false);
                        bus_.observe(pins_);
                        return;
                    }
                    op.extensions = op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, 2) : 0;
                    op.fetchesLeft = op.extensions;
                    if (op.extensions)
                        op.extension[0] = state_.prefetch[1];
                    else
                        op.nextOpcode = state_.prefetch[1];
                    op.idle = op.mode == 4 || op.mode == 6 ? 2 : 0;
                }
                else
                {
                    const unsigned countField = (opcode >> 9) & 7;
                    op.phase = ShiftRotate::Phase::Prefetch;
                    op.count = opcode & 0x20 ? state_.data[countField] & 63u : countField ? countField
                                                                                          : 8u;
                    op.idle = (((opcode >> 6) & 3) == 2 ? 4u : 2u) +
                              2u * op.count;
                }
                memoryOp_ = MemoryOp::ShiftRotate;
                clockShiftRotate();
                return;
            }
            case OpcodeGroup::ImmediateStatus:
            {
                if ((opcode & 0x0040) && !(state_.sr & 0x2000))
                {
                    beginException(8, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::StatusImmediate;
                statusImmediate_ = {};
                statusImmediate_.opcode = opcode;
                statusImmediate_.immediate = state_.prefetch[1];
                clockStatusImmediate();
                return;
            }
            case OpcodeGroup::ImmediateCompare:
            {
                auto &op = arithmetic_;
                op = {};
                op.compareOnly = op.subtract = op.immediateInstruction = true;
                const unsigned sizeCode = (opcode >> 6) & 3;
                op.size = sizeCode == 0 ? 1 : sizeCode == 1 ? 2
                                                            : 4;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.dataReg = op.reg;
                op.memoryDestination = op.mode != 0;
                if (op.mode == 1 || (op.mode == 7 && op.reg > 1))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Arithmetic;
                op.immediateWords = op.size == 4 ? 2 : 1;
                op.extensions = op.immediateWords +
                                (op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, op.size) : 0);
                op.fetchesLeft = op.extensions;
                op.extension[0] = state_.prefetch[1];
                op.idle = op.mode == 4 || op.mode == 6 ? 2 : 0;
                if (op.size == 4)
                {
                    if (op.mode == 6)
                    {
                        op.leadingIdle = op.idle;
                        op.idle = 0;
                    }
                    if (!op.memoryDestination)
                        op.finalIdle = 2;
                }
                clockArithmetic();
                return;
            }
            case OpcodeGroup::ImmediateLogic:
            {
                auto &op = arithmetic_;
                op = {};
                op.logic = (opcode & 0xff00) == 0x0000 ? Arithmetic::Logic::Or : (opcode & 0xff00) == 0x0200 ? Arithmetic::Logic::And
                                                                                                             : Arithmetic::Logic::Xor;
                op.immediateInstruction = true;
                const unsigned sizeCode = (opcode >> 6) & 3;
                op.size = sizeCode == 0 ? 1 : sizeCode == 1 ? 2
                                                            : 4;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.dataReg = op.reg;
                op.memoryDestination = op.mode != 0;
                if (op.mode == 1 || (op.mode == 7 && op.reg > 1))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Arithmetic;
                op.immediateWords = op.size == 4 ? 2 : 1;
                op.extensions = op.immediateWords +
                                (op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, op.size) : 0);
                op.fetchesLeft = op.extensions;
                op.extension[0] = state_.prefetch[1];
                op.idle = op.mode == 4 || op.mode == 6 ? 2 : 0;
                if (!op.memoryDestination && op.size == 4)
                    op.idle += 4;
                clockArithmetic();
                return;
            }
            case OpcodeGroup::Decimal:
            {
                auto &op = extendedArithmetic_;
                op = {};
                op.decimal = true;
                op.subtract = (opcode & 0xf000) == 0x8000;
                op.memory = (opcode & 8) != 0;
                op.size = 1;
                op.sourceReg = opcode & 7;
                op.targetReg = (opcode >> 9) & 7;
                op.idle = op.memory ? 2 : 0;
                op.nextOpcode = state_.prefetch[1];
                memoryOp_ = MemoryOp::ExtendedArithmetic;
                clockExtendedArithmetic();
                return;
            }
            case OpcodeGroup::Logic:
            {
                auto &op = arithmetic_;
                op = {};
                const unsigned family = opcode & 0xf000;
                const unsigned opmode = (opcode >> 6) & 7;
                op.logic = family == 0x8000 ? Arithmetic::Logic::Or : family == 0xc000 ? Arithmetic::Logic::And
                                                                                       : Arithmetic::Logic::Xor;
                op.memoryDestination = opmode >= 4;
                op.size = opmode == 2 || opmode == 6 ? 4 : opmode == 0 || opmode == 4 ? 1
                                                                                      : 2;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.dataReg = (opcode >> 9) & 7;
                const bool memory = op.mode >= 2 && op.mode <= 6;
                const bool absolute = op.mode == 7 && op.reg <= 1;
                const bool valid = op.memoryDestination ? (memory || absolute || (family == 0xb000 && op.mode == 0)) : (op.mode == 0 || memory || (op.mode == 7 && op.reg <= 4));
                if (!valid)
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Arithmetic;
                op.extensions = op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, op.size) : 0;
                op.fetchesLeft = op.extensions;
                op.idle = op.mode == 4 || op.mode == 6 ||
                                  (op.mode == 7 && op.reg == 3)
                              ? 2
                              : 0;
                if (op.size == 4)
                {
                    if (op.memoryDestination && op.mode == 0)
                        op.idle += 4;
                    else if (!op.memoryDestination)
                        op.idle += op.mode == 0 ||
                                           (op.mode == 7 && op.reg == 4)
                                       ? 4
                                       : 2;
                }
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                clockArithmetic();
                return;
            }
            case OpcodeGroup::ImmediateArithmetic:
            {
                auto &op = arithmetic_;
                op = {};
                const unsigned sizeCode = (opcode >> 6) & 3;
                op.subtract = (opcode & 0xff00) == 0x0400;
                op.immediateInstruction = true;
                op.size = sizeCode == 0 ? 1 : sizeCode == 1 ? 2
                                                            : 4;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.dataReg = op.reg;
                op.memoryDestination = op.mode != 0;
                if (op.mode == 1 || (op.mode == 7 && op.reg > 1))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Arithmetic;
                op.immediateWords = op.size == 4 ? 2 : 1;
                op.extensions = op.immediateWords +
                                (op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, op.size) : 0);
                op.fetchesLeft = op.extensions;
                op.extension[0] = state_.prefetch[1];
                op.idle = op.mode == 4 || op.mode == 6 ? 2 : 0;
                if (!op.memoryDestination && op.size == 4)
                    op.idle += 4;
                clockArithmetic();
                return;
            }
            case OpcodeGroup::ExtendedArithmetic:
            {
                auto &op = extendedArithmetic_;
                op = {};
                const unsigned sizeCode = (opcode >> 6) & 3;
                op.subtract = (opcode & 0xf000) == 0x9000;
                op.memory = (opcode & 0x0008) != 0;
                op.size = sizeCode == 0 ? 1 : sizeCode == 1 ? 2
                                                            : 4;
                op.sourceReg = opcode & 7;
                op.targetReg = (opcode >> 9) & 7;
                op.idle = op.memory ? 2 : 0;
                op.nextOpcode = state_.prefetch[1];
                memoryOp_ = MemoryOp::ExtendedArithmetic;
                clockExtendedArithmetic();
                return;
            }
            case OpcodeGroup::Arithmetic:
            {
                auto &op = arithmetic_;
                op = {};
                const unsigned opmode = (opcode >> 6) & 7;
                op.subtract = (opcode & 0xf000) == 0x9000;
                op.addressDestination = opmode == 3 || opmode == 7;
                op.memoryDestination = opmode >= 4 && opmode <= 6;
                op.size = opmode == 2 || opmode == 6 || opmode == 7 ? 4 : opmode == 0 || opmode == 4 ? 1
                                                                                                     : 2;
                op.mode = (opcode >> 3) & 7;
                op.reg = opcode & 7;
                op.dataReg = (opcode >> 9) & 7;
                const bool memory = op.mode >= 2 && op.mode <= 6;
                const bool absolute = op.mode == 7 && op.reg <= 1;
                const bool source = op.mode == 0 ||
                                    (op.mode == 1 && op.size != 1) || memory ||
                                    (op.mode == 7 && op.reg <= 4);
                if (!(op.memoryDestination ? (memory || absolute) : source))
                {
                    beginException(4, state_.pc, false);
                    bus_.observe(pins_);
                    return;
                }
                memoryOp_ = MemoryOp::Arithmetic;
                op.extensions = op.mode >= 5 ? moveExtensionWords(op.mode, op.reg, op.size) : 0;
                op.fetchesLeft = op.extensions;
                op.idle = op.mode == 4 || op.mode == 6 ||
                                  (op.mode == 7 && op.reg == 3)
                              ? 2
                              : 0;
                if (!op.memoryDestination)
                {
                    const bool registerOrImmediate = op.mode <= 1 ||
                                                     (op.mode == 7 && op.reg == 4);
                    if (op.addressDestination)
                    {
                        op.finalIdle = op.size == 2 || registerOrImmediate ? 4 : 2;
                        if (op.mode == 6 || (op.mode == 7 && op.reg == 3))
                        {
                            op.leadingIdle = op.idle;
                            op.idle = 0;
                        }
                    }
                    else if (op.size == 4)
                        op.idle += registerOrImmediate ? 4 : 2;
                }
                if (op.extensions)
                    op.extension[0] = state_.prefetch[1];
                else
                    op.nextOpcode = state_.prefetch[1];
                clockArithmetic();
                return;
            }
            case OpcodeGroup::Illegal:
            {
                beginException(4, state_.pc, false);
                bus_.observe(pins_);
                return;
            }
            }
        }
        continuePrefetch();
    }

    void Moto68000::beginBranch(unsigned condition, int displacement, bool wordDisplacement)
    {
        branchTaken_ = branchCondition(condition, state_.sr);
        branchTarget_ = branchTaken_ ? state_.pc + 2 + displacement
                                     : state_.pc + (wordDisplacement ? 4 : 2);
        branchReadsNeeded_ = branchTaken_ || wordDisplacement ? 2 : 1;
        branchIdleNeeded_ = branchTaken_ ? 2 : 4;
        branchActive_ = true;
        branchDbccExpired_ = false;
        branchRead_ = 0;
        branchIdle_ = 1; // A decodificação já ocupa o primeiro ciclo interno.
        bus_.observe(pins_);
    }

    void Moto68000::clockBranch()
    {
        if (branchIdle_ < branchIdleNeeded_)
        {
            ++branchIdle_;
            bus_.observe(pins_);
            return;
        }

        // Bcc curto não tomado conserva a palavra já presente na fila.
        // DBcc expirado descarta a primeira leitura, mas ela pode falhar.
        const bool sequential = branchReadsNeeded_ == 1;
        std::uint32_t address = sequential ? state_.pc + 4 : branchTarget_ + branchRead_ * 2;
        if (branchDbccExpired_)
            address = branchRead_ == 0 ? state_.pc + 2 + signedWord(state_.prefetch[1])
                                       : branchTarget_ + (branchRead_ - 1) * 2;
        if (readWordCycle(address, state_.sr & 0x2000 ? 6 : 2, true) != TransferResult::Complete)
            return;
        if (sequential)
            state_.prefetch = {state_.prefetch[1], pendingWord_};
        else if (!branchDbccExpired_)
            state_.prefetch[branchRead_] = pendingWord_;
        else if (branchRead_ != 0)
            state_.prefetch[branchRead_ - 1] = pendingWord_;
        if (++branchRead_ != branchReadsNeeded_)
            return;
        state_.pc = branchTarget_;
        ++state_.instructions;
        branchActive_ = false;
        tracePending_ = traceInstruction_;
        traceInstruction_ = false;
    }

    void Moto68000::continuePrefetch()
    {
        const auto instructionsBefore = state_.instructions;
        if (quickLongActive_ && quickIdle_ < 4)
        {
            ++quickIdle_;
            bus_.observe(pins_);
            return;
        }
        if (memoryIdle_)
        {
            --memoryIdle_;
            bus_.observe(pins_);
            return;
        }

        const std::uint32_t address = !resetComplete()             ? (resetRead_ < 4 ? resetRead_ * 2 : state_.pc + (resetRead_ - 4) * 2)
                                      : memoryOp_ == MemoryOp::Lea ? state_.pc + 4 + memoryStage_ * 2
                                                                   : state_.pc + 4;
        const unsigned programCode = state_.sr & 0x2000 ? 6 : 2;
        if (readWordCycle(address, programCode) != TransferResult::Complete)
            return;

        if (resetRead_ < 4)
        {
            switch (resetRead_)
            {
            case 0:
                state_.address[7] = std::uint32_t(pendingWord_) << 16;
                break;
            case 1:
                state_.address[7] |= pendingWord_;
                ssp_ = state_.address[7];
                break;
            case 2:
                state_.pc = std::uint32_t(pendingWord_) << 16;
                break;
            case 3:
                state_.pc |= pendingWord_;
                break;
            }
        }
        else if (!resetComplete())
            state_.prefetch[resetRead_ - 4] = pendingWord_;
        else if (memoryOp_ == MemoryOp::Lea)
        {
            const auto opcode = state_.prefetch[0];
            const unsigned mode = (opcode >> 3) & 7, source = opcode & 7;
            const unsigned extensions = moveExtensionWords(mode, source, 4);
            const unsigned stage = memoryStage_++;
            if (extensions == 2 && stage == 0)
                memoryValue_ = pendingWord_; // Segunda palavra do endereço absoluto longo.
            else if (stage < extensions)
            {
                memoryPrefetch_ = pendingWord_;
                if (mode == 6 || (mode == 7 && source == 3))
                    memoryIdle_ = 2;
            }
            else
            {
                const unsigned reg = (opcode >> 9) & 7;
                state_.address[reg] = moveMemoryAddress(mode, source,
                                                        state_.address, state_.data,
                                                        state_.prefetch[1], memoryValue_,
                                                        state_.pc + 2);
                state_.prefetch = {extensions ? memoryPrefetch_ : state_.prefetch[1], pendingWord_};
                state_.pc += 2 + extensions * 2;
                ++state_.instructions;
                memoryOp_ = MemoryOp::None;
            }
        }
        else
        {
            const auto opcode = state_.prefetch[0];
            if ((opcode & 0xf100) == 0x7000)
            {
                int value = opcode & 0xff;
                if (value & 0x80)
                    value -= 0x100;
                state_.data[(opcode >> 9) & 7] = static_cast<std::uint32_t>(value);
                // MOVEQ preserva X e atualiza N/Z; V e C são limpos.
                state_.sr = (state_.sr & ~std::uint16_t(0x0f)) |
                            (value < 0 ? 0x08 : 0) | (value == 0 ? 0x04 : 0);
            }
            else if ((opcode & 0xf000) == 0x5000)
            {
                const unsigned size = (opcode >> 6) & 3;
                const std::uint32_t mask = size == 0 ? 0xffu : size == 1 ? 0xffffu
                                                                         : 0xffffffffu;
                const std::uint32_t sign = size == 0 ? 0x80u : size == 1 ? 0x8000u
                                                                         : 0x80000000u;
                const unsigned reg = opcode & 7;
                const unsigned encodedCount = (opcode >> 9) & 7;
                const unsigned count = encodedCount ? encodedCount : 8;
                const bool subtract = (opcode & 0x0100) != 0;
                const std::uint32_t original = state_.data[reg];
                const std::uint32_t left = original & mask;
                const std::uint32_t result = (subtract ? left - count : left + count) & mask;
                const bool carry = subtract ? left < count
                                            : std::uint64_t(left) + count > mask;
                const bool overflow = subtract
                                          ? ((left ^ count) & (left ^ result) & sign) != 0
                                          : ((~(left ^ count)) & (left ^ result) & sign) != 0;
                state_.data[reg] = (original & ~mask) | result;
                state_.sr = (state_.sr & ~std::uint16_t(0x1f)) |
                            (carry ? 0x11 : 0) | (result & sign ? 0x08 : 0) |
                            (result == 0 ? 0x04 : 0) | (overflow ? 0x02 : 0);
                quickLongActive_ = false;
            }
            state_.prefetch[0] = state_.prefetch[1];
            state_.prefetch[1] = pendingWord_;
            state_.pc += 2;
            ++state_.instructions;
        }
        if (!resetComplete())
            ++resetRead_;
        if (resetComplete() && state_.instructions != instructionsBefore)
        {
            tracePending_ = traceInstruction_;
            traceInstruction_ = false;
        }
    }
}
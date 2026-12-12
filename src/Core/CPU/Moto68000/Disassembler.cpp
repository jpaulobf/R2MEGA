#include "Disassembler.h"
#include <cstdio>

namespace R2MEGA::Core
{
    namespace
    {
        constexpr unsigned addressMask = 0xffffff;
        constexpr const char *sizes[] = {".B", ".W", ".L"};
        constexpr const char *conditions[] = {
            "T", "F", "HI", "LS", "CC", "CS", "NE", "EQ",
            "VC", "VS", "PL", "MI", "GE", "LT", "GT", "LE"};

        std::string hex(unsigned value, int digits)
        {
            char buffer[10];
            std::snprintf(buffer, sizeof buffer, "%0*X", digits, value);
            return buffer;
        }

        std::string reg(char kind, unsigned number)
        {
            return {kind, static_cast<char>('0' + number)};
        }

        int signedByte(unsigned value)
        {
            return static_cast<int>(value & 0x7f) - static_cast<int>(value & 0x80);
        }

        int signedWord(unsigned value)
        {
            return static_cast<int>(value & 0x7fff) - static_cast<int>(value & 0x8000);
        }

        struct AddressMode
        {
            unsigned mode, number;
            bool dataAlterable() const { return mode == 0 || memoryAlterable(); }
            bool memoryAlterable() const { return mode >= 2 && (mode < 7 || number < 2); }
            bool control() const { return mode == 2 || mode == 5 || mode == 6 || (mode == 7 && number < 4); }
            bool data() const { return mode != 1 && (mode != 7 || number <= 4); }
            bool source(unsigned size) const { return data() || (mode == 1 && size != 0); }
        };

        struct Decoder
        {
            const InstructionReader &read;
            unsigned start, next;
            std::string words;
            bool readable = true;

            unsigned word()
            {
                const auto value = read(next);
                next = (next + 2) & addressMask;
                if (!words.empty())
                    words += ' ';
                words += value ? hex(*value, 4) : "????";
                readable &= value.has_value();
                return value.value_or(0);
            }

            std::string immediate(unsigned size)
            {
                const auto high = word();
                if (size == 2)
                    return "#$" + hex((high << 16) | word(), 8);
                return "#$" + hex(size == 0 ? high & 0xff : high, size == 0 ? 2 : 4);
            }

            std::string indexed(const std::string &base)
            {
                const auto ext = word();
                return std::to_string(signedByte(ext)) + "(" + base + "," +
                       reg(ext & 0x8000 ? 'A' : 'D', (ext >> 12) & 7) + (ext & 0x0800 ? ".L)" : ".W)");
            }

            std::string ea(AddressMode operand, unsigned size)
            {
                const auto base = reg('A', operand.number);
                switch (operand.mode)
                {
                case 0:
                    return reg('D', operand.number);
                case 1:
                    return base;
                case 2:
                    return "(" + base + ")";
                case 3:
                    return "(" + base + ")+";
                case 4:
                    return "-(" + base + ")";
                case 5:
                    return std::to_string(signedWord(word())) + "(" + base + ")";
                case 6:
                    return indexed(base);
                }
                switch (operand.number)
                {
                case 0:
                    return "$" + hex(word(), 4) + ".W";
                case 1:
                {
                    const auto high = word();
                    return "$" + hex((high << 16) | word(), 8) + ".L";
                }
                case 2:
                    return std::to_string(signedWord(word())) + "(PC)";
                case 3:
                    return indexed("PC");
                default:
                    return immediate(size);
                }
            }

            std::string branch(int displacement) const
            {
                return "$" + hex((start + 2 + displacement) & addressMask, 6);
            }

            std::string decodeImmediate(unsigned op, AddressMode operand, unsigned size, unsigned rx)
            {
                if ((op & 0xf138) == 0x0108)
                {
                    const bool toMemory = op & 0x0080;
                    const auto memory = ea({5, operand.number}, 1);
                    return std::string("MOVEP") + sizes[op & 0x0040 ? 2 : 1] + " " +
                           (toMemory ? reg('D', rx) + "," + memory : memory + "," + reg('D', rx));
                }
                const bool registerBit = op & 0x0100;
                if (registerBit || (op & 0xff00) == 0x0800)
                {
                    if (!(size == 0 ? (operand.data() && (registerBit || operand.mode != 7 || operand.number != 4))
                                    : operand.dataAlterable()))
                        return {};
                    constexpr const char *names[] = {"BTST", "BCHG", "BCLR", "BSET"};
                    const auto bit = registerBit ? reg('D', rx) : immediate(0);
                    return std::string(names[size]) + " " + bit + "," + ea(operand, operand.mode == 0 ? 2 : 0);
                }
                constexpr const char *names[] = {"ORI", "ANDI", "SUBI", "ADDI", "", "EORI", "CMPI", ""};
                const auto *name = names[rx];
                if (!*name || size == 3)
                    return {};
                if (operand.mode == 7 && operand.number == 4 && size < 2 && (rx == 0 || rx == 1 || rx == 5))
                    return std::string(name) + " " + immediate(size) + (size == 0 ? ",CCR" : ",SR");
                if (!operand.dataAlterable())
                    return {};
                const auto value = immediate(size);
                return std::string(name) + sizes[size] + " " + value + "," + ea(operand, size);
            }

            std::string decodeMisc(unsigned op, AddressMode operand, unsigned size, unsigned rx)
            {
                switch (op)
                {
                case 0x4afc:
                    return "ILLEGAL";
                case 0x4e70:
                    return "RESET";
                case 0x4e71:
                    return "NOP";
                case 0x4e72:
                    return "STOP " + immediate(1);
                case 0x4e73:
                    return "RTE";
                case 0x4e75:
                    return "RTS";
                case 0x4e76:
                    return "TRAPV";
                case 0x4e77:
                    return "RTR";
                }
                const auto a = reg('A', operand.number);
                switch (op & 0xfff8)
                {
                case 0x4840:
                    return "SWAP " + reg('D', operand.number);
                case 0x4880:
                    return "EXT.W " + reg('D', operand.number);
                case 0x48c0:
                    return "EXT.L " + reg('D', operand.number);
                case 0x4e50:
                    return "LINK " + a + "," + immediate(1);
                case 0x4e58:
                    return "UNLK " + a;
                case 0x4e60:
                    return "MOVE " + a + ",USP";
                case 0x4e68:
                    return "MOVE USP," + a;
                }
                if ((op & 0xfff0) == 0x4e40)
                    return "TRAP #" + std::to_string(op & 15);
                if ((op & 0xf1c0) == 0x41c0 && operand.control())
                    return "LEA " + ea(operand, 2) + "," + reg('A', rx);
                if ((op & 0xf1c0) == 0x4180 && operand.data())
                    return "CHK.W " + ea(operand, 1) + "," + reg('D', rx);
                if ((op & 0xfb80) == 0x4880)
                {
                    const bool fromMemory = op & 0x0400;
                    const bool reversed = operand.mode == 4;
                    if (fromMemory ? (!(operand.control() || operand.mode == 3))
                                   : (!(operand.control() && operand.memoryAlterable()) && !reversed))
                        return {};
                    const auto mask = word();
                    std::string registers;
                    for (unsigned index = 0; index < 16; ++index)
                    {
                        if (!(mask & (1u << (reversed ? 15 - index : index))))
                            continue;
                        if (!registers.empty())
                            registers += '/';
                        registers += reg(index < 8 ? 'D' : 'A', index & 7);
                    }
                    if (registers.empty())
                        registers = "#$0000";
                    const unsigned transferSize = op & 0x0040 ? 2 : 1;
                    const auto memory = ea(operand, transferSize);
                    return std::string("MOVEM") + sizes[transferSize] + " " +
                           (fromMemory ? memory + "," + registers : registers + "," + memory);
                }
                switch (op & 0xffc0)
                {
                case 0x40c0:
                    return operand.dataAlterable() ? "MOVE SR," + ea(operand, 1) : "";
                case 0x44c0:
                    return operand.data() ? "MOVE " + ea(operand, 1) + ",CCR" : "";
                case 0x46c0:
                    return operand.data() ? "MOVE " + ea(operand, 1) + ",SR" : "";
                case 0x4800:
                    return operand.dataAlterable() ? "NBCD " + ea(operand, 0) : "";
                case 0x4840:
                    return operand.control() ? "PEA " + ea(operand, 2) : "";
                case 0x4ac0:
                    return operand.dataAlterable() ? "TAS " + ea(operand, 0) : "";
                case 0x4e80:
                    return operand.control() ? "JSR " + ea(operand, 2) : "";
                case 0x4ec0:
                    return operand.control() ? "JMP " + ea(operand, 2) : "";
                }
                constexpr const char *names[] = {"NEGX", "CLR", "NEG", "NOT", "", "TST", "", ""};
                const auto *name = names[rx];
                if (!(op & 0x0100) && *name && size < 3 && operand.dataAlterable())
                    return std::string(name) + sizes[size] + " " + ea(operand, size);
                return {};
            }

            std::string decodeAlu(unsigned op, AddressMode operand, unsigned size, unsigned rx)
            {
                const auto family = op >> 12;
                const bool direction = op & 0x0100;
                const auto d = reg('D', rx);
                if (size == 3)
                {
                    if (family == 8 || family == 12)
                    {
                        if (!operand.data())
                            return {};
                        const auto *name = family == 8 ? (direction ? "DIVS.W" : "DIVU.W")
                                                       : (direction ? "MULS.W" : "MULU.W");
                        return std::string(name) + " " + ea(operand, 1) + "," + d;
                    }
                    const auto *name = family == 9 ? "SUBA" : family == 11 ? "CMPA"
                                                                           : "ADDA";
                    const unsigned width = direction ? 2 : 1;
                    if (operand.source(width))
                        return std::string(name) + sizes[width] + " " + ea(operand, width) + "," + reg('A', rx);
                    return {};
                }
                if (family == 12 && direction)
                {
                    switch (op & 0xf1f8)
                    {
                    case 0xc140:
                        return "EXG " + d + "," + reg('D', operand.number);
                    case 0xc148:
                        return "EXG " + reg('A', rx) + "," + reg('A', operand.number);
                    case 0xc188:
                        return "EXG " + d + "," + reg('A', operand.number);
                    }
                }
                if (direction && operand.mode < 2)
                {
                    if (size == 0 && (family == 8 || family == 12))
                        return std::string(family == 8 ? "SBCD " : "ABCD ") +
                               ea({operand.mode ? 4u : 0u, operand.number}, 0) + "," + ea({operand.mode ? 4u : 0u, rx}, 0);
                    if (family == 9 || family == 13)
                    {
                        const unsigned mode = operand.mode ? 4 : 0;
                        return std::string(family == 9 ? "SUBX" : "ADDX") + sizes[size] + " " +
                               ea({mode, operand.number}, size) + "," + ea({mode, rx}, size);
                    }
                    if (family == 11 && operand.mode == 1)
                        return std::string("CMPM") + sizes[size] + " " + ea({3, operand.number}, size) + "," + ea({3, rx}, size);
                }
                const auto *name = family == 8 ? "OR" : family == 9 ? "SUB"
                                                    : family == 11  ? (direction ? "EOR" : "CMP")
                                                    : family == 12  ? "AND"
                                                                    : "ADD";
                if (direction ? !(family == 11 ? operand.dataAlterable() : operand.memoryAlterable())
                              : !((family == 8 || family == 12) ? operand.data() : operand.source(size)))
                    return {};
                const auto other = ea(operand, size);
                return std::string(name) + sizes[size] + " " + (direction ? d + "," + other : other + "," + d);
            }

            std::string decode(unsigned op)
            {
                const AddressMode operand{(op >> 3) & 7, op & 7};
                const unsigned rx = (op >> 9) & 7, size = (op >> 6) & 3, family = op >> 12;
                const unsigned count = rx ? rx : 8;
                const unsigned condition = (op >> 8) & 15;
                switch (family)
                {
                case 0:
                    return decodeImmediate(op, operand, size, rx);
                case 1:
                case 2:
                case 3:
                {
                    const unsigned width = family == 1 ? 0 : family == 2 ? 2
                                                                         : 1;
                    const AddressMode target{(op >> 6) & 7, rx};
                    const bool moveAddress = target.mode == 1 && width != 0;
                    if (!operand.source(width) || !(moveAddress || target.dataAlterable()))
                        return {};
                    const auto source = ea(operand, width);
                    return std::string(moveAddress ? "MOVEA" : "MOVE") + sizes[width] + " " + source + "," + ea(target, width);
                }
                case 4:
                    return decodeMisc(op, operand, size, rx);
                case 5:
                    if (size < 3)
                    {
                        if (!operand.dataAlterable() && !(operand.mode == 1 && size != 0))
                            return {};
                        return std::string(op & 0x0100 ? "SUBQ" : "ADDQ") + sizes[size] + " #" +
                               std::to_string(count) + "," + ea(operand, size);
                    }
                    if (operand.mode == 1)
                        return std::string("DB") + conditions[condition] + " " + reg('D', operand.number) +
                               "," + branch(signedWord(word()));
                    return operand.dataAlterable() ? std::string("S") + conditions[condition] + " " + ea(operand, 0) : "";
                case 6:
                {
                    const std::string name = condition == 0 ? "BRA" : condition == 1 ? "BSR"
                                                                                     : std::string("B") + conditions[condition];
                    const auto shortOffset = op & 0xff;
                    return name + (shortOffset ? ".S " : ".W ") + branch(shortOffset ? signedByte(shortOffset) : signedWord(word()));
                }
                case 7:
                    return op & 0x0100 ? "" : "MOVEQ #" + std::to_string(signedByte(op)) + "," + reg('D', rx);
                case 8:
                case 9:
                case 11:
                case 12:
                case 13:
                    return decodeAlu(op, operand, size, rx);
                case 14:
                {
                    constexpr const char *names[] = {"AS", "LS", "ROX", "RO"};
                    const auto *direction = op & 0x0100 ? "L" : "R";
                    if (size == 3)
                        return !(op & 0x0800) && operand.memoryAlterable()
                                   ? std::string(names[(op >> 9) & 3]) + direction + ".W " + ea(operand, 1)
                                   : "";
                    const auto amount = op & 0x0020 ? reg('D', rx) : "#" + std::to_string(count);
                    return std::string(names[(op >> 3) & 3]) + direction + sizes[size] + " " + amount + "," + reg('D', operand.number);
                }
                default:
                    return {};
                }
            }
        };
    }

    DisassembledInstruction disassemble68000(std::uint32_t address, const InstructionReader &read)
    {
        Decoder decoder{read, address & addressMask, address & addressMask, {}};
        const auto opcode = decoder.word();
        if (!decoder.readable)
            return {decoder.next, decoder.words, "<unmapped>"};
        auto text = decoder.decode(opcode);
        if (text.empty())
            text = "DC.W $" + hex(opcode, 4);
        if (!decoder.readable)
            text = "<unreadable instruction>";
        return {decoder.next, decoder.words, text};
    }
}
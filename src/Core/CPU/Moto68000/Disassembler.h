#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

namespace R2MEGA::Core
{
    using InstructionReader = std::function<std::optional<std::uint16_t>(std::uint32_t)>;

    struct DisassembledInstruction
    {
        std::uint32_t next;
        std::string words;
        std::string text;
    };

    DisassembledInstruction disassemble68000(std::uint32_t address, const InstructionReader &read);
}
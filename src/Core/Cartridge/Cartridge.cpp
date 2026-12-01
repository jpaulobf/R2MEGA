#include "Core/Cartridge/Cartridge.h"
#include "Common/RomFile.h"
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <utility>

namespace R2MEGA::Core
{
    namespace
    {
        constexpr std::uint32_t controlStart = 0xa130f0;
        constexpr std::uint32_t controlEnd = 0xa130ff;
        constexpr std::uint32_t romBankSize = 0x80000;
    }

    Cartridge Cartridge::load(const std::filesystem::path &path)
    {
        Cartridge result;
        result.path_ = std::filesystem::absolute(path).lexically_normal();
        result.rom_ = Common::readRomFile(result.path_, &result.romName_);
        auto extension = std::filesystem::u8path(result.romName_).extension().u8string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c)
                       { return static_cast<char>(std::tolower(c)); });
        if (extension != ".md" && extension != ".gen" && extension != ".bin" && extension != ".smd")
            throw std::runtime_error("Unsupported ROM extension.");
        if (extension == ".smd")
        {
            // Remove o cabeçalho SMD e desfaz o entrelaçamento de cada bloco de 16 KiB.
            constexpr std::size_t headerSize = 512, blockSize = 16384, half = blockSize / 2;
            if (result.rom_.size() <= headerSize || (result.rom_.size() - headerSize) % blockSize != 0)
                throw std::runtime_error("Invalid SMD ROM: expected a 512-byte header and complete 16 KiB blocks.");
            std::vector<std::uint8_t> decoded(result.rom_.size() - headerSize);
            for (std::size_t block = 0; block < decoded.size(); block += blockSize)
                for (std::size_t i = 0; i < half; ++i)
                {
                    decoded[block + 2 * i] = result.rom_[headerSize + block + half + i];
                    decoded[block + 2 * i + 1] = result.rom_[headerSize + block + i];
                }
            result.rom_ = std::move(decoded);
        }

        // Linhas de endereço sem conexão repetem o próximo espaço de endereçamento da ROM.
        while (result.romMask_ < windowEnd && result.romMask_ + 1 < result.rom_.size())
            result.romMask_ = (result.romMask_ << 1) | 1;

        const auto header = result.header();
        result.ssf2Mapper_ = header && result.rom_.size() == 10 * romBankSize &&
                             header->productCode.rfind("GM T-12056 ", 0) == 0;
        if (header && result.rom_.size() == saveRamBase)
        {
            // O Sonic 3 seleciona a FRAM de 512 bytes no byte baixo da janela $200000-$2003FF.
            if (header->productCode == "GM MK-1079 -00")
            {
                result.saveRam_ = CartridgeSRAM(0x200, 0xff);
                result.saveRamControl_ = SaveRamControl::EnableOnly;
            }
            // A placa do FIFA '97 tem SRAM de 8 KiB e o cabeçalho omite o campo RA.
            else if (header->productCode == "GM T-172156-01")
                result.saveRam_ = CartridgeSRAM(0x2000, 0xff);
        }
        if (header && result.saveRam_.size() == 0 && result.rom_[0x1b0] == 'R' && result.rom_[0x1b1] == 'A' &&
            result.rom_[0x1b2] == 0xf8 && result.rom_[0x1b3] == 0x20)
        {
            // $F820 indica SRAM de 8 bits ligada aos endereços ímpares. O 68000 usa 24 bits de endereço.
            const auto readAddress = [&result](std::size_t offset)
            {
                const auto *bytes = result.rom_.data() + offset;
                return (std::uint32_t(bytes[1]) << 16) | (std::uint32_t(bytes[2]) << 8) | bytes[3];
            };
            const auto start = readAddress(0x1b4) | 1u;
            const auto end = readAddress(0x1b8);
            if (start >= saveRamBase && start <= end && end <= windowEnd)
            {
                result.saveRamStart_ = start - 1;
                result.saveRam_ = CartridgeSRAM((end - start) / 2 + 1, 0xff);
                result.saveRamControl_ = SaveRamControl::EnableAndProtect;
            }
        }
        result.resetMapper();
        return result;
    }

    bool Cartridge::writeControl(std::uint32_t address, std::uint8_t value)
    {
        if (address < controlStart || address > controlEnd)
            return false;

        const auto slot = (address - controlStart) / 2;
        // O SSF2 mantém a primeira janela fixa e usa o byte baixo nas demais.
        if (slot == 0)
        {
            if (saveRamControl_ != SaveRamControl::Fixed && (address & 1))
            {
                saveRamEnabled_ = (value & 1) != 0;
                saveRamWriteProtected_ = saveRamControl_ == SaveRamControl::EnableAndProtect && (value & 2) != 0;
            }
        }
        // Sem o mapeador SSF2, as escritas nas outras janelas não têm efeito.
        else if (ssf2Mapper_ && (address & 1))
            romBanks_[slot] = value & 0x0f;
        return true;
    }

    void Cartridge::resetMapper()
    {
        saveRamEnabled_ = saveRamControl_ != SaveRamControl::EnableOnly && saveRamStart_ >= rom_.size();
        saveRamWriteProtected_ = false;
        for (unsigned slot = 0; slot < romBanks_.size(); ++slot)
            romBanks_[slot] = static_cast<std::uint8_t>(slot);
    }

    bool Cartridge::selectsSaveRam(std::uint32_t address) const
    {
        return saveRamEnabled_ && address >= saveRamStart_ &&
               (address - saveRamStart_) / 2 < saveRam_.size();
    }

    std::uint8_t Cartridge::readByte(std::uint32_t address) const
    {
        if (selectsSaveRam(address))
            return address & 1 ? saveRam_.read((address - saveRamStart_) / 2) : 0xff;
        auto offset = address & romMask_;
        if (ssf2Mapper_)
            offset = romBanks_[offset / romBankSize] * romBankSize + offset % romBankSize;
        return offset < rom_.size() ? rom_[offset] : 0xff;
    }

    void Cartridge::writeByte(std::uint32_t address, std::uint8_t value)
    {
        if (!saveRamWriteProtected_ && (address & 1) && selectsSaveRam(address))
            saveRam_.write((address - saveRamStart_) / 2, value);
    }

    std::optional<Cartridge::Header> Cartridge::header() const
    {
        constexpr std::size_t headerSize = 0x100;
        if (rom_.size() < Header::offset + headerSize ||
            !std::equal(rom_.begin() + Header::offset, rom_.begin() + Header::offset + 4, "SEGA"))
            return std::nullopt;

        const auto text = [this](std::size_t offset, std::size_t length)
        {
            const auto *first = rom_.data() + offset;
            std::string field(first, std::find(first, first + length, std::uint8_t(0)));
            for (auto &character : field)
                if (character < ' ' || character > '~')
                    character = '?';
            const auto start = field.find_first_not_of(' ');
            if (start == std::string::npos)
                return std::string{};
            return field.substr(start, field.find_last_not_of(' ') - start + 1);
        };

        return Header{text(0x100, 16), text(0x120, 48), text(0x150, 48),
                      text(0x180, 14), text(0x1f0, 16),
                      std::uint16_t((std::uint16_t(rom_[0x18e]) << 8) | rom_[0x18f])};
    }
}
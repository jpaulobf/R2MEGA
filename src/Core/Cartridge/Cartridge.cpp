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
        constexpr std::uint32_t realtecBootOffset = 0x7e000;
        constexpr std::uint32_t realtecBootMask = 0x1fff;

        constexpr bool acclaimEepromWindow(std::uint32_t address)
        {
            return address >= 0x200000 && address < 0x300000;
        }

        constexpr bool segaEepromWindow(std::uint32_t address)
        {
            return address >= 0x200000 && address <= Cartridge::windowEnd;
        }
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
        result.realtecMapper_ = result.rom_.size() == romBankSize &&
                                std::equal(result.rom_.begin() + realtecBootOffset + Header::offset,
                                           result.rom_.begin() + realtecBootOffset + Header::offset + 4, "SEGA");
        result.ssf2Mapper_ = header && result.rom_.size() == 10 * romBankSize &&
                             header->productCode.rfind("GM T-12056 ", 0) == 0;
        if (header && result.rom_.size() == 0x400000)
        {
            if (header->productCode.rfind("GM T-81406 ", 0) == 0)
                result.eeprom_.emplace(EEPROM24Cxx::Model::C04);
            else if (header->productCode.rfind("GM T-81576 ", 0) == 0 ||
                     header->productCode.rfind("GM T-81476 ", 0) == 0)
                result.eeprom_.emplace(EEPROM24Cxx::Model::C65);
        }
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
            // Madden NFL 98 também omite RA e testa 32 KiB nos endereços ímpares de $200001 a $20FFFF.
            else if (header->productCode == "GM T-172196-00")
                result.saveRam_ = CartridgeSRAM(0x8000, 0xff);
            else if (header->productCode == "GM MK-1228 -00")
            {
                result.eeprom_.emplace(EEPROM24Cxx::Model::X24C01);
                result.segaEeprom_ = true;
            }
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
        // Buck Rogers omite a SRAM de 8 KiB em $200001-$203FFF no cabeçalho.
        if (header && result.saveRam_.size() == 0 && result.rom_.size() == 0x100000 &&
            header->productCode == "GM T-50286 -00")
            result.saveRam_ = CartridgeSRAM(0x2000, 0xff);
        result.resetMapper();
        return result;
    }

    bool Cartridge::writeControl(std::uint32_t address, std::uint8_t value)
    {
        if (address < controlStart || address > controlEnd)
            return realtecMapper_ && writeRealtecControl(address, value);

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
            mapperRegisters_[slot] = value & 0x0f;
        return true;
    }

    bool Cartridge::writeControlWord(std::uint32_t address, std::uint16_t value)
    {
        return (realtecMapper_ && writeRealtecControl(address, std::uint8_t(value >> 8))) ||
               writeControl(address + 1, std::uint8_t(value));
    }

    bool Cartridge::writeRealtecControl(std::uint32_t address, std::uint8_t value)
    {
        const auto reg = address & ~1u;
        if (reg != 0x400000 && reg != 0x402000 && reg != 0x404000)
            return false;
        // A configuração é travada quando o código de boot habilita a ROM do jogo.
        if (!(address & 1) && mapperRegisters_[realtecMode] == realtecBoot)
        {
            if (reg == 0x402000)
                mapperRegisters_[realtecBankMask] = value & 3;
            else if (reg == 0x404000)
                mapperRegisters_[realtecBankSelect] = value & 3;
            else if (value & 1)
                mapperRegisters_[realtecMode] = realtecGame;
        }
        return true;
    }

    void Cartridge::resetMapper()
    {
        acclaimEepromSelected_ = false;
        if (eeprom_)
            eeprom_->resetBus();
        saveRamEnabled_ = saveRamControl_ != SaveRamControl::EnableOnly && saveRamStart_ >= rom_.size();
        saveRamWriteProtected_ = false;
        for (unsigned slot = 0; slot < mapperRegisters_.size(); ++slot)
            mapperRegisters_[slot] = static_cast<std::uint8_t>(slot);
        if (realtecMapper_)
        {
            mapperRegisters_.fill(0);
            mapperRegisters_[realtecMode] = realtecBoot;
        }
    }

    bool Cartridge::selectsSaveRam(std::uint32_t address) const
    {
        return saveRamEnabled_ && address >= saveRamStart_ &&
               (address - saveRamStart_) / 2 < saveRam_.size();
    }

    std::uint8_t Cartridge::readByte(std::uint32_t address, std::uint8_t openBus) const
    {
        if ((segaEeprom_ && segaEepromWindow(address)) ||
            (acclaimEepromSelected_ && acclaimEepromWindow(address)))
            return (address & 1) ? eeprom_->data() : openBus;
        if (selectsSaveRam(address))
            return address & 1 ? saveRam_.read((address - saveRamStart_) / 2) : 0xff;
        const auto offset = romOffset(address);
        return offset < rom_.size() ? rom_[offset] : 0xff;
    }

    std::uint32_t Cartridge::romOffset(std::uint32_t address) const
    {
        auto offset = address & romMask_;
        if (ssf2Mapper_)
            offset = mapperRegisters_[offset / romBankSize] * romBankSize + offset % romBankSize;
        else if (realtecMapper_)
        {
            if (mapperRegisters_[realtecMode] == realtecBoot)
                offset = realtecBootOffset | (address & realtecBootMask);
            else if (mapperRegisters_[realtecMode] == realtecGame)
            {
                const auto mask = std::uint32_t(mapperRegisters_[realtecBankMask]) << 17;
                const auto bank = std::uint32_t(mapperRegisters_[realtecBankSelect]) << 17;
                offset = (offset & ~mask) | (bank & mask);
            }
        }
        return offset;
    }

    const std::uint8_t *Cartridge::readPage(unsigned page) const
    {
        constexpr unsigned size = 0x10000;
        const auto start = page * size;
        // Reserve páginas com dispositivos mesmo quando o software seleciona ROM.
        // Assim a troca de SRAM/EEPROM nunca deixa um ponteiro direto obsoleto.
        if ((eeprom_ && (segaEeprom_ ? segaEepromWindow(start) : acclaimEepromWindow(start))) ||
            (saveRam_.size() && start < saveRamStart_ + 2 * saveRam_.size() && start + size > saveRamStart_))
            return nullptr;

        // Os mapeadores preservam os 16 bits baixos, exceto o boot Realtec
        // e os espelhos de ROMs menores que uma página.
        if (romMask_ < size - 1 || (realtecMapper_ && mapperRegisters_[realtecMode] == realtecBoot))
            return nullptr;
        const auto offset = romOffset(start);
        return offset + size <= rom_.size() ? rom_.data() + offset : nullptr;
    }

    std::uint16_t Cartridge::readWord(std::uint32_t address) const
    {
        // Em uma ROM linear, ambas as vias de uma palavra alinhada usam o mesmo espelho.
        if (!(address & 1) && !ssf2Mapper_ && !realtecMapper_ && !segaEeprom_ &&
            !acclaimEepromSelected_ && (!saveRamEnabled_ || address + 1 < saveRamStart_))
        {
            const auto offset = address & romMask_;
            if (offset + 1 < rom_.size())
                return (std::uint16_t(rom_[offset]) << 8) | rom_[offset + 1];
        }
        return (std::uint16_t(readByte(address)) << 8) | readByte(address + 1);
    }

    void Cartridge::writeByte(std::uint32_t address, std::uint8_t value)
    {
        if (segaEeprom_ && segaEepromWindow(address))
        {
            // A via baixa controla SDA em D0 e SCL em D1.
            if (address & 1)
                eeprom_->setLines(value & 2, value & 1);
            return;
        }
        if (eeprom_ && !segaEeprom_ && acclaimEepromWindow(address))
        {
            if (address & 1)
                eeprom_->setData(value & 1);
            else
                eeprom_->setClock(value & 1);
            return;
        }
        if (!saveRamWriteProtected_ && (address & 1) && selectsSaveRam(address))
            saveRam_.write((address - saveRamStart_) / 2, value);
    }

    void Cartridge::writeWord(std::uint32_t address, std::uint16_t value)
    {
        // Na placa Acclaim de 32 Mbit, a escrita com ambas as vias seleciona a fonte das leituras.
        if (eeprom_ && !segaEeprom_ && acclaimEepromWindow(address))
        {
            acclaimEepromSelected_ = (value & 1) == 0;
            return;
        }
        writeByte(address, std::uint8_t(value >> 8));
        writeByte(address + 1, std::uint8_t(value));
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
                      std::uint16_t((std::uint16_t(rom_[0x18e]) << 8) | rom_[0x18f]),
                      text(0x190, 16)};
    }
}
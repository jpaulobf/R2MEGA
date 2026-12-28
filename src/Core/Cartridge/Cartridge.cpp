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

        constexpr bool acclaim32EepromWindow(std::uint32_t address)
        {
            return address >= 0x200000 && address < 0x300000;
        }

        constexpr bool directEepromWindow(std::uint32_t address)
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

        // Algumas imagens armazenam cada palavra de 16 bits com os bytes invertidos.
        // Normalize antes de interpretar os vetores, o cabeçalho e o mapa do cartucho.
        if (result.rom_.size() >= 0x200 && result.rom_.size() % 2 == 0 &&
            std::equal(result.rom_.begin() + Header::offset, result.rom_.begin() + Header::offset + 4, "ESAG"))
        {
            for (std::size_t i = 0; i < result.rom_.size(); i += 2)
                std::swap(result.rom_[i], result.rom_[i + 1]);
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
        if (header && (result.rom_.size() == 0x300000 || result.rom_.size() == 0x400000) &&
            (header->productCode.rfind("GM T-172026-", 0) == 0 || header->productCode.rfind("GM T-172116-", 0) == 0))
        {
            // Triple Play 96 e Gold: a SRAM ocupa $200000-$2FFFFF. Algumas imagens
            // concatenam os chips de ROM e completam o último MiB com $FF.
            const bool packed = std::all_of(result.rom_.begin() + 0x300000, result.rom_.end(),
                                            [](std::uint8_t byte)
                                            { return byte == 0xff; });
            result.triplePlayUpper_ = packed ? 0x200000 : 0x300000;
            result.saveRam_ = CartridgeSRAM(0x8000, 0xff);
        }
        if (header && result.rom_.size() == 0x400000)
        {
            if (header->productCode.rfind("GM T-81406 ", 0) == 0)
                result.eeprom_.emplace(EEPROM24Cxx::Model::C04);
            else if (header->productCode == "GM T-081586-00")
                result.eeprom_.emplace(EEPROM24Cxx::Model::C16);
            else if (header->productCode.rfind("GM T-81576 ", 0) == 0 ||
                     header->productCode.rfind("GM T-81476 ", 0) == 0)
                result.eeprom_.emplace(EEPROM24Cxx::Model::C65);
        }
        if (header && result.rom_.size() == saveRamBase)
        {
            if (header->productCode == "SF-004")
            {
                result.sf004Mapper_ = true;
                result.saveRam_ = CartridgeSRAM(0x8000, 0xff);
            }
            // O Sonic 3 seleciona a FRAM de 512 bytes no byte baixo da janela $200000-$2003FF.
            else if (header->productCode == "GM MK-1079 -00")
            {
                result.saveRam_ = CartridgeSRAM(0x200, 0xff);
                result.saveRamControl_ = SaveRamControl::EnableOnly;
            }
            // FIFA '97 e NBA Live '98 usam SRAM de 8 KiB sem declarar o campo RA.
            else if (header->productCode == "GM T-172156-01" || header->productCode == "GM T-172186-00")
                result.saveRam_ = CartridgeSRAM(0x2000, 0xff);
            // Madden NFL 98 também omite RA e testa 32 KiB nos endereços ímpares de $200001 a $20FFFF.
            else if (header->productCode == "GM T-172196-00")
                result.saveRam_ = CartridgeSRAM(0x8000, 0xff);
            // NBA Jam, revisões 00 e 01.
            else if (header->productCode.rfind("GM T-081326 ", 0) == 0)
            {
                result.eeprom_.emplace(EEPROM24Cxx::Model::X24C02);
                result.eepromWiring_ = EepromWiring::Acclaim16;
            }
            else if (header->productCode == "GM MK-1228 -00")
            {
                result.eeprom_.emplace(EEPROM24Cxx::Model::X24C01);
                result.eepromWiring_ = EepromWiring::Sega;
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
        if (sf004Mapper_ && address < 0x10000)
        {
            // D controla a SRAM, E o modo e a trava, F o primeiro banco de 256 KiB.
            if (mapperRegisters_[sf004Mode] & 0x80)
            {
                switch ((address >> 8) & 0xf)
                {
                case 0xd:
                    saveRamEnabled_ = (value & 0x80) != 0;
                    break;
                case 0xe:
                    mapperRegisters_[sf004Mode] = value & 0xe0;
                    break;
                case 0xf:
                    mapperRegisters_[sf004Bank] = value & 0x70;
                    break;
                }
            }
            return true;
        }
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
        saveRamEnabled_ = triplePlayUpper_ || (saveRamControl_ != SaveRamControl::EnableOnly && saveRamStart_ >= rom_.size());
        saveRamWriteProtected_ = false;
        for (unsigned slot = 0; slot < mapperRegisters_.size(); ++slot)
            mapperRegisters_[slot] = static_cast<std::uint8_t>(slot);
        if (sf004Mapper_)
        {
            mapperRegisters_.fill(0);
            mapperRegisters_[sf004Mode] = 0x80;
            saveRamEnabled_ = false;
        }
        if (realtecMapper_)
        {
            mapperRegisters_.fill(0);
            mapperRegisters_[realtecMode] = realtecBoot;
        }
    }

    std::uint32_t Cartridge::saveRamAddress(std::uint32_t address) const
    {
        if ((triplePlayUpper_ || sf004Mapper_) && address >= saveRamBase && address < 0x300000)
            return saveRamBase | (address & 0xffff);
        return address;
    }

    bool Cartridge::selectsSaveRam(std::uint32_t address) const
    {
        return saveRamEnabled_ && address >= saveRamStart_ &&
               (address - saveRamStart_) / 2 < saveRam_.size();
    }

    std::uint8_t Cartridge::readByte(std::uint32_t address, std::uint8_t openBus) const
    {
        if ((eepromWiring_ != EepromWiring::Acclaim32 && directEepromWindow(address)) ||
            (acclaimEepromSelected_ && acclaim32EepromWindow(address)))
        {
            if (!(address & 1))
                return openBus;
            // A placa Acclaim de 16 Mbit devolve SDA em D1.
            return std::uint8_t(eeprom_->data() << (eepromWiring_ == EepromWiring::Acclaim16));
        }
        address = saveRamAddress(address);
        if (selectsSaveRam(address))
            return address & 1 ? saveRam_.read((address - saveRamStart_) / 2) : 0xff;
        const auto offset = romOffset(address);
        return offset < rom_.size() ? rom_[offset] : (sf004Mapper_ ? openBus : 0xff);
    }

    std::uint32_t Cartridge::romOffset(std::uint32_t address) const
    {
        if (triplePlayUpper_ && address >= 0x300000 && address <= windowEnd)
            return triplePlayUpper_ + (address & 0xfffff);
        if (sf004Mapper_)
        {
            const auto mode = mapperRegisters_[sf004Mode];
            // Espelho de um banco ou cinco bancos consecutivos com retorno ao banco zero.
            const bool linear = (mode & 0x40) != 0;
            if ((mode & 0x20) || address >= (linear ? 0x140000u : saveRamBase))
                return windowEnd + 1;
            const auto base = std::uint32_t(mapperRegisters_[sf004Bank]) << 14;
            return (base + (linear ? address : address & 0x3ffff)) & romMask_;
        }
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
        const auto start = saveRamAddress(page * size);
        // Reserve páginas com dispositivos mesmo quando o software seleciona ROM.
        // Assim a troca de SRAM/EEPROM nunca deixa um ponteiro direto obsoleto.
        if ((eeprom_ && (eepromWiring_ != EepromWiring::Acclaim32 ? directEepromWindow(start) : acclaim32EepromWindow(start))) ||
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
        if (!(address & 1) && !ssf2Mapper_ && !sf004Mapper_ && !realtecMapper_ && eepromWiring_ == EepromWiring::Acclaim32 &&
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
        if (eepromWiring_ != EepromWiring::Acclaim32 && directEepromWindow(address))
        {
            // SDA em D0 e SCL em D1. A Acclaim de 16 Mbit aceita ambas as vias.
            if ((address & 1) || eepromWiring_ == EepromWiring::Acclaim16)
                eeprom_->setLines(value & 2, value & 1);
            return;
        }
        if (eeprom_ && eepromWiring_ == EepromWiring::Acclaim32 && acclaim32EepromWindow(address))
        {
            if (address & 1)
                eeprom_->setData(value & 1);
            else
                eeprom_->setClock(value & 1);
            return;
        }
        address = saveRamAddress(address);
        if (!saveRamWriteProtected_ && (address & 1) && selectsSaveRam(address))
            saveRam_.write((address - saveRamStart_) / 2, value);
    }

    void Cartridge::writeWord(std::uint32_t address, std::uint16_t value)
    {
        // Uma palavra gera apenas uma transição de SCL/SDA.
        if (eepromWiring_ == EepromWiring::Acclaim16 && directEepromWindow(address))
        {
            eeprom_->setLines(value & 2, value & 1);
            return;
        }
        // Na placa Acclaim de 32 Mbit, a escrita com ambas as vias seleciona a fonte das leituras.
        if (eeprom_ && eepromWiring_ == EepromWiring::Acclaim32 && acclaim32EepromWindow(address))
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
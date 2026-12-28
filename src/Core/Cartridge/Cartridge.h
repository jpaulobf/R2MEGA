#pragma once
#include "Core/Cartridge/EEPROM24Cxx.h"
#include "Core/Memory/CartridgeSRAM.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace R2MEGA::Core
{
    class StateArchive;

    // Armazena a imagem normalizada da ROM, sua origem e o mapa do cartucho.
    class Cartridge
    {
    public:
        static constexpr std::uint32_t windowEnd = 0x3fffff;

        struct Header
        {
            static constexpr std::size_t offset = 0x100;
            std::string console;
            std::string domesticTitle;
            std::string overseasTitle;
            std::string productCode;
            std::string region;
            std::uint16_t checksum = 0;
            std::string ioSupport;
        };

        Cartridge() = default;
        // Carrega a ROM e converte imagens SMD para a ordem normal de bytes; lança em caso de falha.
        static Cartridge load(const std::filesystem::path &path);
        // Caminho do arquivo de origem e nome da ROM, inclusive quando está em um ZIP.
        const std::filesystem::path &path() const { return path_; }
        const std::string &romName() const { return romName_; }
        // Lê o cabeçalho opcional da imagem já normalizada.
        std::optional<Header> header() const;
        // A referência permanece válida enquanto o cartucho e sua imagem existirem.
        const std::vector<std::uint8_t> &rom() const { return rom_; }

        std::uint8_t readByte(std::uint32_t address, std::uint8_t openBus = 0) const;
        std::uint16_t readWord(std::uint32_t address) const;
        void writeByte(std::uint32_t address, std::uint8_t value);
        void writeWord(std::uint32_t address, std::uint16_t value);
        // Retorna verdadeiro para escritas no bloco de controle, inclusive em registradores ausentes.
        bool writeControl(std::uint32_t address, std::uint8_t value);
        bool writeControlWord(std::uint32_t address, std::uint16_t value);
        void resetMapper();

    private:
        friend class Board;
        void archiveState(StateArchive &ar);

        static constexpr std::uint32_t saveRamBase = 0x200000;
        std::uint32_t romOffset(std::uint32_t address) const;
        const std::uint8_t *readPage(unsigned page) const;
        std::uint32_t saveRamAddress(std::uint32_t address) const;
        bool selectsSaveRam(std::uint32_t address) const;
        bool writeRealtecControl(std::uint32_t address, std::uint8_t value);
        std::filesystem::path path_;
        std::string romName_;
        std::vector<std::uint8_t> rom_;
        std::uint32_t romMask_ = 0;
        // Offset do último MiB de ROM do Triple Play. Zero indica mapeamento normal.
        std::uint32_t triplePlayUpper_ = 0;
        bool ssf2Mapper_ = false;
        bool sf004Mapper_ = false;
        enum Sf004Register
        {
            sf004Mode,
            sf004Bank
        };
        bool realtecMapper_ = false;
        enum RealtecRegister
        {
            realtecMode,
            realtecBankMask,
            realtecBankSelect
        };
        enum RealtecMode : std::uint8_t
        {
            realtecLinear,
            realtecBoot,
            realtecGame
        };
        std::array<std::uint8_t, 8> mapperRegisters_{};
        std::optional<EEPROM24Cxx> eeprom_;
        enum class EepromWiring
        {
            Acclaim32,
            Acclaim16,
            Sega
        };
        EepromWiring eepromWiring_ = EepromWiring::Acclaim32;
        bool acclaimEepromSelected_ = false;
        CartridgeSRAM saveRam_;
        std::uint32_t saveRamStart_ = saveRamBase;
        enum class SaveRamControl
        {
            Fixed,
            EnableOnly,
            EnableAndProtect
        };
        SaveRamControl saveRamControl_ = SaveRamControl::Fixed;
        bool saveRamEnabled_ = true;
        bool saveRamWriteProtected_ = false;
    };
}
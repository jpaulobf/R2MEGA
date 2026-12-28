#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace R2MEGA::Core
{
    class StateArchive;

    class EEPROM24Cxx
    {
    public:
        enum class Model
        {
            C04,
            C16,
            C65,
            X24C01,
            X24C02
        };

        explicit EEPROM24Cxx(Model model);
        void resetBus();
        void setClock(bool high);
        void setData(bool high);
        void setLines(bool clock, bool data);
        bool data() const { return masterData_ && !pullDataLow_; }

    private:
        friend class Cartridge;
        void archiveState(StateArchive &ar);

        enum class Phase
        {
            Idle,
            Control,
            AddressHigh,
            AddressLow,
            Write,
            Ack,
            Read,
            ReadAck
        };

        void receiveByte();
        void clockRising();
        void clockFalling();
        void driveReadBit();
        void bufferWrite();
        unsigned writeBufferSize() const;

        Model model_;
        std::vector<std::uint8_t> bytes_;
        std::array<std::uint8_t, 64> pendingPage_{};
        unsigned writeBase_ = 0;
        unsigned writeOffset_ = 0;
        bool pageDirty_ = false;
        bool clock_ = true;
        bool masterData_ = true;
        bool pullDataLow_ = false;
        Phase phase_ = Phase::Idle;
        Phase afterAck_ = Phase::Idle;
        unsigned address_ = 0;
        unsigned bits_ = 0;
        std::uint8_t input_ = 0;
    };
}
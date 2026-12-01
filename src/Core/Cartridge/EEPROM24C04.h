#pragma once

#include <array>
#include <cstdint>

namespace R2MEGA::Core
{
    class EEPROM24C04
    {
    public:
        EEPROM24C04();
        void resetBus();
        void setClock(bool high);
        void setData(bool high);
        bool data() const { return masterData_ && !pullDataLow_; }

    private:
        enum class Phase
        {
            Idle,
            Control,
            Address,
            Write,
            Ack,
            Read,
            ReadAck
        };

        void receiveByte();
        void clockRising();
        void clockFalling();
        void driveReadBit();

        static constexpr unsigned pageSize = 16;
        std::array<std::uint8_t, 512> bytes_;
        std::array<std::uint8_t, pageSize> pendingPage_{};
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
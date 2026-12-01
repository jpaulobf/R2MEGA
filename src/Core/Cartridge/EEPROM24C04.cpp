#include "Core/Cartridge/EEPROM24C04.h"

#include <algorithm>

namespace R2MEGA::Core
{
    EEPROM24C04::EEPROM24C04()
    {
        bytes_.fill(0xff);
    }

    void EEPROM24C04::resetBus()
    {
        phase_ = Phase::Idle;
        clock_ = masterData_ = true;
        pullDataLow_ = pageDirty_ = false;
        address_ = bits_ = input_ = 0;
    }

    void EEPROM24C04::setData(bool high)
    {
        const bool previous = data();
        masterData_ = high;
        if (!clock_ || previous == data())
            return;

        if (high && pageDirty_)
            std::copy(pendingPage_.begin(), pendingPage_.end(), bytes_.begin() + (address_ & ~(pageSize - 1)));
        pageDirty_ = false;
        phase_ = high ? Phase::Idle : Phase::Control;
        bits_ = input_ = 0;
    }

    void EEPROM24C04::setClock(bool high)
    {
        if (clock_ == high)
            return;
        clock_ = high;
        if (high)
            clockRising();
        else
            clockFalling();
    }

    void EEPROM24C04::clockRising()
    {
        switch (phase_)
        {
        case Phase::Control:
        case Phase::Address:
        case Phase::Write:
            input_ = std::uint8_t((input_ << 1) | data());
            if (++bits_ == 8)
                receiveByte();
            break;
        case Phase::ReadAck:
            afterAck_ = data() ? Phase::Idle : Phase::Read;
            break;
        case Phase::Ack:
        case Phase::Read:
            ++bits_;
            break;
        case Phase::Idle:
            break;
        }
    }

    void EEPROM24C04::receiveByte()
    {
        if (phase_ == Phase::Control)
        {
            if ((input_ & 0xf0) != 0xa0)
            {
                phase_ = Phase::Idle;
                return;
            }
            address_ = (address_ & 0xff) | ((input_ & 2) << 7);
            afterAck_ = (input_ & 1) ? Phase::Read : Phase::Address;
        }
        else if (phase_ == Phase::Address)
        {
            address_ = (address_ & 0x100) | input_;
            afterAck_ = Phase::Write;
        }
        else
        {
            const auto pageStart = address_ & ~(pageSize - 1);
            if (!pageDirty_)
                std::copy_n(bytes_.begin() + pageStart, pageSize, pendingPage_.begin());
            pageDirty_ = true;
            pendingPage_[address_ % pageSize] = input_;
            address_ = pageStart | ((address_ + 1) % pageSize);
            afterAck_ = Phase::Write;
        }
        phase_ = Phase::Ack;
        bits_ = input_ = 0;
    }

    void EEPROM24C04::clockFalling()
    {
        switch (phase_)
        {
        case Phase::Ack:
            // O chip ocupa SDA entre a descida do oitavo pulso e a do nono.
            if (bits_ == 0)
            {
                pullDataLow_ = true;
                break;
            }
            pullDataLow_ = false;
            [[fallthrough]];
        case Phase::ReadAck:
            phase_ = afterAck_;
            bits_ = 0;
            if (phase_ == Phase::Read)
                driveReadBit();
            break;
        case Phase::Read:
            if (bits_ < 8)
                driveReadBit();
            else
            {
                pullDataLow_ = false;
                phase_ = Phase::ReadAck;
                address_ = (address_ + 1) % bytes_.size();
            }
            break;
        default:
            break;
        }
    }

    void EEPROM24C04::driveReadBit()
    {
        pullDataLow_ = (bytes_[address_] & (0x80 >> bits_)) == 0;
    }
}
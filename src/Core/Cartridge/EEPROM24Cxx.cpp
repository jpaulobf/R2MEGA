#include "Core/Cartridge/EEPROM24Cxx.h"

namespace R2MEGA::Core
{
    EEPROM24Cxx::EEPROM24Cxx(Model model)
        : model_(model), bytes_(model == Model::X24C01 ? 128 : model == Model::X24C02 ? 256
                                                           : model == Model::C04      ? 512
                                                           : model == Model::C16      ? 2048
                                                                                      : 8192,
                                0xff) {}

    unsigned EEPROM24Cxx::writeBufferSize() const
    {
        if (model_ == Model::X24C01 || model_ == Model::X24C02)
            return 4;
        return model_ == Model::C65 ? 64 : 16;
    }

    void EEPROM24Cxx::resetBus()
    {
        phase_ = Phase::Idle;
        clock_ = masterData_ = true;
        pullDataLow_ = pageDirty_ = false;
        address_ = bits_ = input_ = 0;
    }

    void EEPROM24Cxx::setData(bool high)
    {
        const bool previous = data();
        masterData_ = high;
        if (!clock_ || previous == data())
            return;

        if (high && pageDirty_)
        {
            const auto writeSize = writeBufferSize();
            for (unsigned i = 0; i < writeSize; ++i)
                bytes_[(writeBase_ + i) % bytes_.size()] = pendingPage_[i];
        }
        pageDirty_ = false;
        phase_ = high ? Phase::Idle : Phase::Control;
        bits_ = input_ = 0;
    }

    void EEPROM24Cxx::setClock(bool high)
    {
        if (clock_ == high)
            return;
        clock_ = high;
        if (high)
            clockRising();
        else
            clockFalling();
    }

    void EEPROM24Cxx::setLines(bool clock, bool data)
    {
        // Uma escrita nas placas Sega e Acclaim de 16 Mbit altera SCL e SDA juntas.
        // Com uma borda de SCL, SDA muda durante a fase baixa.
        if (!clock)
            setClock(false);
        setData(data);
        if (clock)
            setClock(true);
    }

    void EEPROM24Cxx::clockRising()
    {
        switch (phase_)
        {
        case Phase::Control:
        case Phase::AddressHigh:
        case Phase::AddressLow:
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

    void EEPROM24Cxx::receiveByte()
    {
        if (phase_ == Phase::Control && model_ == Model::X24C01)
        {
            // O primeiro byte contém o endereço de sete bits e o bit R/W.
            address_ = input_ >> 1;
            afterAck_ = (input_ & 1) ? Phase::Read : Phase::Write;
        }
        else if (phase_ == Phase::Control)
        {
            const bool longAddress = model_ == Model::C65;
            if ((input_ & (longAddress ? 0xfe : 0xf0)) != 0xa0)
            {
                phase_ = Phase::Idle;
                return;
            }
            if (!longAddress && model_ != Model::X24C02)
            {
                // O controle fornece A8 na 24C04 e A10-A8 na 24C16.
                const unsigned block = input_ & (model_ == Model::C16 ? 0x0e : 0x02);
                address_ = (address_ & 0xff) | (block << 7);
            }
            afterAck_ = (input_ & 1) ? Phase::Read : longAddress ? Phase::AddressHigh
                                                                 : Phase::AddressLow;
        }
        else if (phase_ == Phase::AddressHigh)
        {
            address_ = (input_ & 0x1f) << 8;
            afterAck_ = Phase::AddressLow;
        }
        else if (phase_ == Phase::AddressLow)
        {
            address_ = (address_ & ~0xffu) | input_;
            afterAck_ = Phase::Write;
        }
        else
        {
            bufferWrite();
            afterAck_ = Phase::Write;
        }
        phase_ = Phase::Ack;
        bits_ = input_ = 0;
    }

    void EEPROM24Cxx::bufferWrite()
    {
        const auto writeSize = writeBufferSize();
        if (!pageDirty_)
        {
            // O 24C65 associa até oito páginas consecutivas de oito bytes à cache.
            const unsigned pageSize = model_ == Model::C65 ? 8 : writeSize;
            writeOffset_ = address_ % pageSize;
            writeBase_ = address_ - writeOffset_;
            for (unsigned i = 0; i < writeSize; ++i)
                pendingPage_[i] = bytes_[(writeBase_ + i) % bytes_.size()];
            pageDirty_ = true;
        }
        pendingPage_[writeOffset_] = input_;
        writeOffset_ = (writeOffset_ + 1) % writeSize;
        address_ = (writeBase_ + writeOffset_) % bytes_.size();
    }

    void EEPROM24Cxx::clockFalling()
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

    void EEPROM24Cxx::driveReadBit()
    {
        pullDataLow_ = (bytes_[address_] & (0x80 >> bits_)) == 0;
    }
}
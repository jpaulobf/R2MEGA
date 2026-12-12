#pragma once

#include <array>
#include <bitset>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace R2MEGA::Core
{
    // Serializa campos em little-endian, sem padding, ponteiros ou callbacks.
    class StateArchive
    {
    public:
        explicit StateArchive(std::vector<std::uint8_t> &output) : output_(&output) {}
        StateArchive(const std::vector<std::uint8_t> &input, std::size_t size)
            : input_(input.data()), inputSize_(size)
        {
            if (size > input.size())
                throw std::runtime_error("Truncated save state.");
        }

        bool reading() const { return output_ == nullptr; }

        void skip(std::size_t size)
        {
            if (!reading() || size > inputSize_ - position_)
                throw std::runtime_error("Cannot skip bytes in save state.");
            position_ += size;
        }

        void finish() const
        {
            if (position_ != inputSize_)
                throw std::runtime_error("Unexpected data in save state.");
        }

        template <class... T>
        void operator()(T &...values) { (value(values), ...); }

    private:
        void bytes(std::uint8_t *data, std::size_t size)
        {
            if (size == 0)
                return;
            if (reading())
            {
                if (size > inputSize_ - position_)
                    throw std::runtime_error("Truncated save state.");
                std::memcpy(data, input_ + position_, size);
                position_ += size;
            }
            else
                output_->insert(output_->end(), data, data + size);
        }

        template <class T>
        void value(T &item)
        {
            if constexpr (std::is_same_v<T, bool>)
            {
                std::uint8_t byte = item;
                value(byte);
                if (reading())
                {
                    if (byte > 1)
                        throw std::runtime_error("Invalid save state boolean.");
                    item = byte != 0;
                }
            }
            else if constexpr (std::is_same_v<T, double>)
            {
                std::uint64_t bits = 0;
                static_assert(sizeof(item) == sizeof(bits));
                if (!reading())
                    std::memcpy(&bits, &item, sizeof(bits));
                value(bits);
                if (reading())
                    std::memcpy(&item, &bits, sizeof(bits));
            }
            else if constexpr (std::is_enum_v<T>)
            {
                auto number = static_cast<std::uint32_t>(item);
                value(number);
                if (reading())
                    item = static_cast<T>(number);
            }
            else
            {
                using U = std::make_unsigned_t<T>;
                std::array<std::uint8_t, sizeof(T)> data{};
                if (!reading())
                    for (std::size_t i = 0; i < data.size(); ++i)
                        data[i] = static_cast<std::uint8_t>(static_cast<U>(item) >> (8 * i));
                bytes(data.data(), data.size());
                if (reading())
                {
                    U number = 0;
                    for (std::size_t i = 0; i < data.size(); ++i)
                        number |= static_cast<U>(data[i]) << (8 * i);
                    item = static_cast<T>(number);
                }
            }
        }

        template <class T, std::size_t N>
        void value(std::array<T, N> &items)
        {
            if constexpr (std::is_same_v<T, std::uint8_t>)
                bytes(items.data(), items.size());
            else
                for (auto &item : items)
                    value(item);
        }

        template <class T, std::size_t N>
        void value(T (&items)[N])
        {
            for (auto &item : items)
                value(item);
        }

        template <std::size_t N>
        void value(std::bitset<N> &bits)
        {
            static_assert(N % 8 == 0);
            std::array<std::uint8_t, N / 8> data{};
            if (!reading())
                for (std::size_t i = 0; i < N; ++i)
                    data[i / 8] |= static_cast<std::uint8_t>(bits[i] << (i % 8));
            value(data);
            if (reading())
                for (std::size_t i = 0; i < N; ++i)
                    bits[i] = (data[i / 8] >> (i % 8)) & 1;
        }

        // O dispositivo fornece o tamanho da memória no momento da leitura.
        void value(std::vector<std::uint8_t> &items) { bytes(items.data(), items.size()); }

        std::vector<std::uint8_t> *output_ = nullptr;
        const std::uint8_t *input_ = nullptr;
        std::size_t position_ = 0;
        std::size_t inputSize_ = 0;
    };
}
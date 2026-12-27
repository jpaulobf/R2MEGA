#pragma once
#include <array>
#include <vector>
#include <cstdint>
#include <cstddef>

namespace R2MEGA::Core
{
    // Each pair holds two fetched tiles. VDPGPU packs the visible part for megadrive.hlsl.
    struct VideoRaster
    {
        static constexpr unsigned Width = 320, Height = 224;
        struct Pair
        {
            std::array<std::uint32_t, 2> pattern{};
            std::array<std::uint16_t, 2> attribute{};
            std::uint16_t sourceY = 0;
            bool window = false;
            std::uint8_t reserved = 0;
        };
        using Pairs = std::array<std::array<Pair, 21>, 2>;
        using Scroll = std::array<std::uint16_t, 2>;
        using Palette = std::array<std::uint32_t, 64>;
        struct Line
        {
            Palette palette{};
            Pairs pairs{};
            Scroll scroll{};
            // The first count dots use the GPU. Their common flags contain the
            // backdrop (8..13), shadow/highlight (14) and layer enables (15..18).
            unsigned count = 0, flags = 0;
            // Sprite color (0..5), sprite priority (6), display enabled (7).
            std::array<std::uint8_t, Width> dots{};
        };
        std::array<Line, Height> lines{};
        // CPU suffix metadata matches the decode stage in filters.hlsl.
        struct FilterSample
        {
            std::uint32_t background, flags, geometry[2], colors[2], sprite, backdrop;
        };
        static_assert(sizeof(FilterSample) == 32);
        std::vector<FilterSample> suffix;
        bool transparencyReady = false;
        bool spriteTransparencyReady = false;
        // Sprite list position, next opaque dot (index + priority) and its CRAM word.
        struct SpriteOverlap
        {
            std::uint8_t order = 0, behind = 0;
            std::uint16_t cram = 0;
        };
        static_assert(sizeof(SpriteOverlap) == 4);
        // Each descriptor holds start and end in 8-dot units, then the offset
        // into overlaps. Rows with no sprites have an empty interval.
        std::array<std::uint32_t, Height> overlapRows{};
        std::vector<SpriteOverlap> overlaps;
        // Only the CPU suffix of each line is valid. Keep it out of Line so that
        // committing a fully captured line never copies the fallback pixels.
        std::array<std::array<std::uint32_t, Width>, Height> fallback{};
    };
    static_assert(sizeof(VideoRaster::Pair) == 16 && offsetof(VideoRaster::Pair, window) == 14);
}
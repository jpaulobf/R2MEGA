// packFrame writes six words per row: palette, A, B and dot offsets,
// then shared flags with prefix length in bits 19..27, and packed scrolls.
ByteAddressBuffer raster : register(t0, space0);
#ifndef WORK_PASS
RWTexture2D<float4> image : register(u0, space1);
#endif
cbuffer Display : register(b0, space2) { uint brightness, visible, effects, writeGradient; };

uint wordAt(uint offset) { return raster.Load(offset * 4); }

uint planePixel(uint base, uint x, uint plane, bool window, uint scrolls)
{
    uint scroll = window ? 0 : (scrolls >> (16 * plane)) & 1023;
    uint sx = x - scroll;
    uint group = (x + 16 - (scroll & 15)) >> 4;
    uint pair = base + group * 4;
    if (!plane && !window && (wordAt(pair + 3) & 65536))
        pair += 4;
    uint cell = (sx >> 3) & 1;
    uint attr = wordAt(pair + 2) >> (16 * cell);
    uint index = (wordAt(pair + cell) >> ((~sx & 7) * 4)) & 15;
    // Priority also affects shadow intensity when the texel is transparent.
    return ((wordAt(pair + 3) & 2047) << 18) | ((sx & 1023) << 8) | (window ? 0 : 128) |
           ((attr >> 9) & 64) | (index ? ((attr >> 9) & 48) | index : 0);
}

uint dim(uint c) { return (c & 0xfefefe) >> 1; }

uint compose(uint4 offsets, uint scrolls, uint x, uint d)
{
    uint bg = wordAt(offsets.x + ((d >> 8) & 63));
    bool window = (wordAt(offsets.y + 4 * (1 + (x >> 4)) + 3) & 65536) != 0;
    uint a = (d & (window ? 262144 : 65536)) ? planePixel(offsets.y, x, 0, window, scrolls) : 0;
    uint b = (d & 131072) ? planePixel(offsets.z, x, 1, false, scrolls) : 0;
    uint top = (a & 63) && ((a & 64) || !(b & 63) || !(b & 64)) ? a : b;
    if (top & 63)
        bg = wordAt(offsets.x + (top & 63));
    bool sh = (d & 16384) != 0;
    bool shadow = sh && !((a | b) & 64);
    if (shadow)
        bg = dim(bg);
    uint sprite = d & 63;
    if ((d & 32768) && sprite && !((top & 63) && (top & 64) && !(d & 64)))
    {
        if (sh && sprite == 63)
            bg = shadow ? bg : dim(bg);
        else if (sh && sprite == 62)
            bg = shadow ? bg * 2 : dim(bg) + 0x7e7e7e;
        else
        {
            uint c = wordAt(offsets.x + sprite);
            bg = shadow && !(d & 64) && (sprite & 15) != 14 ? dim(c) : c;
        }
    }
    return bg;
}

#ifndef WORK_PASS
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    uint4 offsets = raster.Load4(id.y * 24);
    uint2 state = raster.Load2(id.y * 24 + 16);
    uint count = state.x >> 19;
    uint c;
    if (id.x < count)
    {
        uint packed = wordAt(offsets.w + (id.x >> 2));
        uint d = state.x | ((packed >> (8 * (id.x & 3))) & 255);
        c = d & 128 ? compose(offsets, state.y, id.x, d) : wordAt(offsets.x + ((d >> 8) & 63));
    }
    else
        c = wordAt(offsets.w + ((count + 3) >> 2) + id.x - count);
    uint3 rgb = uint3(c >> 16, c >> 8, c) & 255;
    if (id.y & 1)
        rgb = rgb * brightness / 100;
    image[id.xy] = float4(rgb, 255) / 255.0;
}
#endif

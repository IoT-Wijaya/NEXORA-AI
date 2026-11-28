#include "counter_codec.h"

namespace CounterCodec
{
    namespace
    {
        void putU32(uint8_t *p, uint32_t v)
        {
            p[0] = (uint8_t)(v);
            p[1] = (uint8_t)(v >> 8);
            p[2] = (uint8_t)(v >> 16);
            p[3] = (uint8_t)(v >> 24);
        }

        uint32_t getU32(const uint8_t *p)
        {
            return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        }
    } // namespace

    uint32_t crc32(const uint8_t *data, size_t length)
    {
        uint32_t crc = 0xFFFFFFFFu;
        for (size_t i = 0; i < length; ++i)
        {
            crc ^= data[i];
            for (int bit = 0; bit < 8; ++bit)
                crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
        return ~crc;
    }

    void encode(uint32_t hasil, uint32_t modal, uint8_t out[SIZE])
    {
        out[0] = 'C';
        out[1] = '1';
        putU32(out + 2, hasil);
        putU32(out + 6, modal);
        putU32(out + 10, crc32(out, 10));
    }

    bool decode(const uint8_t in[SIZE], uint32_t &hasil, uint32_t &modal)
    {
        if (in[0] != 'C' || in[1] != '1')
            return false;
        if (getU32(in + 10) != crc32(in, 10))
            return false;
        hasil = getU32(in + 2);
        modal = getU32(in + 6);
        return true;
    }
} // namespace CounterCodec
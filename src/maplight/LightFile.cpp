// SPDX-License-Identifier: GPL-3.0-or-later
// The light file's chunks read (see LightFile.hpp).

#include "maplight/LightFile.hpp"

#include <cstring>

namespace scene::maplight
{
    namespace
    {
        constexpr uint32_t Tag(const char (&s)[5])
        {
            // The files keep a tag's bytes reversed: "MPL3" is read as the bytes '3' 'L' 'P' 'M'.
            return static_cast<uint32_t>(static_cast<uint8_t>(s[3])) | static_cast<uint32_t>(static_cast<uint8_t>(s[2])) << 8 |
                   static_cast<uint32_t>(static_cast<uint8_t>(s[1])) << 16 | static_cast<uint32_t>(static_cast<uint8_t>(s[0])) << 24;
        }

        template <class T>
        T Read(const uint8_t* p)
        {
            T v;
            std::memcpy(&v, p, sizeof(T));
            return v;
        }

        // The fields MPL2, MPL3 and MSLT share at the same offsets: id, colour, position, start, end, intensity.
        Record Common(const uint8_t* p, bool spot)
        {
            Record r;
            r.id = Read<uint32_t>(p + 0x00);
            r.b = p[0x04];
            r.g = p[0x05];
            r.r = p[0x06];
            r.a = p[0x07];
            r.position = {Read<float>(p + 0x08), Read<float>(p + 0x0C), Read<float>(p + 0x10)};
            r.attenuationStart = Read<float>(p + 0x14);
            r.attenuationEnd = Read<float>(p + 0x18);
            r.intensity = Read<float>(p + 0x1C);
            r.spot = spot;
            return r;
        }

        void Points(std::span<const uint8_t> data, uint32_t stride, File& out)
        {
            out.pointStride = stride;
            for (size_t at = 0; at + stride <= data.size(); at += stride)
            {
                const uint8_t* p = data.data() + at;
                Record r = Common(p, false);
                r.tileX = Read<uint16_t>(p + 0x2C);
                r.tileY = Read<uint16_t>(p + 0x2E);
                r.animation = Read<int16_t>(p + 0x30);
                out.points.push_back(r);
            }
        }

        // MSLT: spotlightRadius, innerAngle, outerAngle at 0x2C to 0x34, tiles at 0x38, the MLTA index at 0x3C.
        void Spots(std::span<const uint8_t> data, File& out)
        {
            constexpr size_t kStride = 0x40;
            for (size_t at = 0; at + kStride <= data.size(); at += kStride)
            {
                const uint8_t* p = data.data() + at;
                Record r = Common(p, true);
                r.rotation = {Read<float>(p + 0x20), Read<float>(p + 0x24), Read<float>(p + 0x28)};
                r.spotRadius = Read<float>(p + 0x2C);
                r.innerAngle = Read<float>(p + 0x30);
                r.outerAngle = Read<float>(p + 0x34);
                r.tileX = Read<uint16_t>(p + 0x38);
                r.tileY = Read<uint16_t>(p + 0x3A);
                r.animation = Read<int16_t>(p + 0x3C);
                out.spots.push_back(r);
            }
        }
    }

    File Parse(std::span<const uint8_t> bytes)
    {
        File out;
        size_t at = 0;
        bool sized = true;
        while (at + 8 <= bytes.size())
        {
            const uint32_t tag = Read<uint32_t>(bytes.data() + at);
            const uint32_t size = Read<uint32_t>(bytes.data() + at + 4);
            if (size > bytes.size() - at - 8)
            {
                sized = false;
                break;
            }
            const std::span<const uint8_t> data = bytes.subspan(at + 8, size);
            if (tag == Tag("MVER") && size >= 4)
                out.version = Read<uint32_t>(data.data());
            else if (tag == Tag("MPL3"))
                Points(data, 0x38, out);
            else if (tag == Tag("MPL2") && out.pointStride != 0x38)
                Points(data, 0x34, out);
            else if (tag == Tag("MSLT"))
                Spots(data, out);
            else if (tag == Tag("MLTA"))
            {
                for (size_t a = 0; a + 12 <= data.size(); a += 12)
                    out.animations.push_back({Read<float>(data.data() + a), Read<float>(data.data() + a + 4),
                                              Read<int32_t>(data.data() + a + 8)});
            }
            else
                ++out.otherChunks;
            at += 8 + size;
        }
        out.ok = sized && at == bytes.size() && out.version != 0;
        return out;
    }
}

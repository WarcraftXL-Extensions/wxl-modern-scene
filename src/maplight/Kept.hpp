// SPDX-License-Identifier: GPL-3.0-or-later
// Answers kept from one frame to the next by what they were asked for (MapLightChoiceKeep, MapLightTerrainKeep): a draw's
// sphere or a chunk's square, four floats compared bit for bit, with a stamp of everything else the answer depends on (the
// map's lights made, their scale). An answer is given back only for the very same four floats under the very same stamp,
// so what is given is what would be worked out again. No client code: linked by the DLL and the tests.

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

namespace scene::maplight
{
    /// A table of 2^BucketBits buckets of four answers: a key finds its bucket by its bits' hash, a new answer takes the
    /// place of the same key, else of an answer of another stamp (stale), else of the one used longest ago. Its memory is
    /// taken at the first answer kept.
    template <class Value, unsigned BucketBits>
    class KeptTable
    {
    public:
        static constexpr size_t kWays = 4;
        static constexpr size_t kBuckets = size_t(1) << BucketBits;

        /// The answer kept for `key` under `stamp` (never 0), marked used at `frame`; null when none.
        Value* Find(const float (&key)[4], uint32_t stamp, uint32_t frame)
        {
            if (!m_entries)
                return nullptr;
            uint32_t bits[4];
            std::memcpy(bits, key, sizeof bits);
            Entry* bucket = &m_entries[Bucket(bits) * kWays];
            for (size_t w = 0; w < kWays; ++w)
            {
                Entry& e = bucket[w];
                if (e.stamp == stamp && e.key[0] == bits[0] && e.key[1] == bits[1] && e.key[2] == bits[2] && e.key[3] == bits[3])
                {
                    e.used = frame;
                    return &e.value;
                }
            }
            return nullptr;
        }

        /// The place to write the answer of `key` under `stamp` (never 0), its value as the place's last answer left it.
        Value& Store(const float (&key)[4], uint32_t stamp, uint32_t frame)
        {
            if (!m_entries)
                m_entries = std::make_unique<Entry[]>(kBuckets * kWays);
            uint32_t bits[4];
            std::memcpy(bits, key, sizeof bits);
            Entry* bucket = &m_entries[Bucket(bits) * kWays];
            Entry* place = nullptr;
            for (size_t w = 0; w < kWays && !place; ++w)
            {
                Entry& e = bucket[w];
                if (e.stamp != 0 && e.key[0] == bits[0] && e.key[1] == bits[1] && e.key[2] == bits[2] && e.key[3] == bits[3])
                    place = &e;
            }
            for (size_t w = 0; w < kWays && !place; ++w)
                if (bucket[w].stamp != stamp)
                    place = &bucket[w];
            if (!place)
            {
                place = &bucket[0];
                // The frames' count may wrap: the age is the difference.
                for (size_t w = 1; w < kWays; ++w)
                    if (frame - bucket[w].used > frame - place->used)
                        place = &bucket[w];
                ++m_replaced;
            }
            std::memcpy(place->key, bits, sizeof bits);
            place->stamp = stamp;
            place->used = frame;
            return place->value;
        }

        /// Every answer forgotten (the memory kept).
        void Clear()
        {
            if (m_entries)
                for (size_t i = 0; i < kBuckets * kWays; ++i)
                    m_entries[i].stamp = 0;
        }

        /// Answers that took the place of a live one of the same stamp since the last call (a bucket of four too small).
        uint64_t TakeReplaced()
        {
            const uint64_t n = m_replaced;
            m_replaced = 0;
            return n;
        }

        /// The memory the table holds once used, in bytes.
        static constexpr size_t Bytes() { return kBuckets * kWays * sizeof(Entry); }

    private:
        struct Entry
        {
            uint32_t key[4] = {};
            uint32_t stamp = 0; ///< 0: empty
            uint32_t used = 0;
            Value value{};
        };

        /// A 32-bit multiplicative mix over the key's four words.
        static size_t Bucket(const uint32_t (&k)[4])
        {
            uint32_t h = 0x9747B28Cu;
            for (uint32_t w : k)
            {
                w *= 0xCC9E2D51u;
                w = (w << 15) | (w >> 17);
                w *= 0x1B873593u;
                h ^= w;
                h = (h << 13) | (h >> 19);
                h = h * 5u + 0xE6546B64u;
            }
            h ^= 16u;
            h ^= h >> 16;
            h *= 0x85EBCA6Bu;
            h ^= h >> 13;
            h *= 0xC2B2AE35u;
            h ^= h >> 16;
            return static_cast<size_t>(h) & (kBuckets - 1);
        }

        std::unique_ptr<Entry[]> m_entries;
        uint64_t m_replaced = 0;
    };

    /// MapLightChoiceKeep: the map lights chosen for a draw's sphere (the draw's lighting places) when no
    /// light of the client's was left in it: their indices among the map's lights, best first, their squared distances to
    /// the sphere's centre, and how many were offered.
    struct KeptChoice
    {
        float distance2[4] = {};
        uint16_t light[4] = {};
        uint16_t offered = 0;
        uint8_t count = 0;

        bool operator==(const KeptChoice& o) const
        {
            if (count != o.count || offered != o.offered)
                return false;
            for (uint8_t i = 0; i < count; ++i)
                if (light[i] != o.light[i] || std::memcmp(&distance2[i], &o.distance2[i], sizeof(float)) != 0)
                    return false;
            return true;
        }
    };

    /// The lights a kept chunk holds at most (the terrain's program's, kTerrainMaxLights).
    inline constexpr uint32_t kKeptGroundLights = 48;

    /// MapLightTerrainKeep: a render chunk's ground (the least and greatest of its heights, its square the key) and the map
    /// lights reaching its box, in the order found, when no more than the program reads reach it.
    struct KeptGround
    {
        float low = 0.0f, high = 0.0f;
        uint16_t count = 0;
        uint16_t light[kKeptGroundLights] = {};

        bool operator==(const KeptGround& o) const
        {
            return count == o.count && std::memcmp(&low, &o.low, sizeof(float)) == 0 && std::memcmp(&high, &o.high, sizeof(float)) == 0 &&
                   std::memcmp(light, o.light, count * sizeof(uint16_t)) == 0;
        }
    };

    /// A draw's spheres: some 1000 a frame in a city, 16384 places (0.8 MB).
    using ChoiceTable = KeptTable<KeptChoice, 12>;
    /// The chunks drawn: some 100 a frame, 2048 places (0.3 MB).
    using GroundTable = KeptTable<KeptGround, 9>;
}

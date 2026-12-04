// SPDX-License-Identifier: GPL-3.0-or-later
// DayNight::LoadLightingBands, the zone light path and the light tables as the 12340 client image has them: addresses,
// cdecl stack arguments, the caller's cleanup, and every CurrentLight, LightRec and LightParamsRec offset the feed relies on
// (the bytes read in the stock image). The feed writes the same fields from the same stack arguments. Skipped (77) without
// the client image (the path in WXL_WOW_EXE, or the first argument).

#include "StockImage.hpp"

#include "light/CurrentLight.hpp"
#include "light/LightBands.hpp"
#include "light/LightOrigin.hpp"
#include "light/ZoneLights.hpp"

#include <wxl/offsets/DayNight.hpp>
#include <wxl/offsets/free/G.hpp>
#include <wxl/offsets/free/S.hpp>
#include <wxl/offsets/free/T.hpp>

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

namespace
{
    using wxl::stock::Check;
    using scene::light::CurrentLight;
    using scene::light::LightParamsRec;
    using scene::light::LightRec;

    namespace off = wxl::offsets;

    bool Bytes(uintptr_t at, const std::vector<uint8_t>& want)
    {
        return std::memcmp(reinterpret_cast<const void*>(at), want.data(), want.size()) == 0;
    }

    /// An instruction's opcode bytes followed by a 32-bit absolute address, little endian.
    std::vector<uint8_t> WithAddress(std::initializer_list<uint8_t> opcode, uintptr_t address)
    {
        std::vector<uint8_t> out(opcode);
        for (int i = 0; i < 4; ++i)
            out.push_back(static_cast<uint8_t>(address >> (8 * i)));
        return out;
    }

    bool AtAddress(uintptr_t at, std::initializer_list<uint8_t> opcode, uintptr_t address)
    {
        return Bytes(at, WithAddress(opcode, address));
    }

    void Conventions()
    {
        // The entry: push ebp; mov ebp, esp; sub esp, 8; push ebx; then the three stack arguments: time at [ebp+8] (ebx), light
        // at [ebp+0xC] (esi), params at [ebp+0x10] (edi). It ends `pop ebp; ret`: cdecl.
        const uintptr_t bands = off::DayNight::LoadLightingBands;
        Check(Bytes(bands, {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08, 0x53, 0x8B, 0x5D, 0x08}) && Bytes(bands + 0x0C, {0x8B, 0x7D, 0x10}) &&
                  Bytes(bands + 0x1E, {0x8B, 0x75, 0x0C}) && Bytes(bands + 0x22C, {0x5D, 0xC3}),
              "DayNight::LoadLightingBands: cdecl (time, light, params), plain ret");
        // Its one caller, CalcColors: time in ecx, light in esi, params in eax, pushed as (time, light, params); it cleans 12 bytes.
        Check(Bytes(off::DayNight::CalcColors, {0x50, 0x56, 0x51, 0xE8}) && Bytes(off::DayNight::CalcColors + 0x11, {0x83, 0xC4, 0x0C}),
              "CalcColors pushes params, light, time and cleans 12 bytes after the call");
        // The two samplers (18 colour bands, 6 float bands) are what the feed replaces: they read LightIntBand and LightFloatBand.
        Check(AtAddress(0x007EBF5D, {0xB9}, off::g_lightIntBandDB) && AtAddress(0x007EBFBD, {0xB9}, off::g_lightFloatBandDB),
              "the samplers read g_lightIntBandDB and g_lightFloatBandDB");
        // The record id and the band id: set * 18 - 17 + band (colours), set * 6 - 5 + band (floats) from [params].
        Check(Bytes(0x007EBF52, {0x8D, 0x14, 0xC0}) && Bytes(0x007EBF58, {0x8D, 0x4C, 0x50, 0xEF}) && Bytes(0x007EBFB5, {0x8D, 0x14, 0x40}) &&
                  Bytes(0x007EBFB8, {0x8D, 0x44, 0x56, 0xFB}),
              "band ids: id * 18 - 17 + band and id * 6 - 5 + band");
    }

    void Zones()
    {
        // FindAndAddZoneLight: cdecl, one argument (the position) at [ebp+8], called by DayNight::Update with `push edi`.
        const uintptr_t zone = off::DayNight::FindAndAddZoneLight;
        Check(Bytes(zone, {0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x0C, 0x53, 0xE8}) && Bytes(zone + 0x16, {0x8B, 0x45, 0x08}) &&
                  Bytes(zone + 0xA7, {0xE8}) && Bytes(0x00781750, {0xE8, 0x7B, 0xD7, 0xFF, 0xFF}) && Bytes(0x00781755, {0x83, 0xC4, 0x04}),
              "DayNight::FindAndAddZoneLight: cdecl (position), its caller cleans 4 bytes");
        // Its map test and the 50 yards: the map id the feed reads, the distance less 50.
        Check(AtAddress(zone + 0x4D, {0x3B, 0x05}, off::s_mapId) && Bytes(zone + 0xB8, {0xD8, 0x25, 0xEC, 0x22, 0x9F, 0x00}) &&
                  *reinterpret_cast<const float*>(0x009F22EC) == 50.0f,
              "the zone test reads the map id and shifts the distance by 50 yards");
        // DNInfo::AddZoneLight: thiscall, the count at [info+0x1E4], the light at +0x1EC, the blend at +0x200; ret 8.
        const uintptr_t add = off::DayNight::DNInfo::AddZoneLight;
        Check(Bytes(add + 4, {0x8B, 0xB1, 0xE4, 0x01, 0x00, 0x00}) && Bytes(add + 0x36, {0x89, 0x84, 0xB1, 0xEC, 0x01, 0x00, 0x00}) &&
                  Bytes(add + 0x43, {0xD9, 0x9C, 0x81, 0x00, 0x02, 0x00, 0x00}) && Bytes(add + 0x53, {0xC2, 0x08, 0x00}) &&
                  Bytes(add + 0x0A, {0x83, 0xFE, 0x05}),
              "AddZoneLight: thiscall (info; id, blend), at most 5, ret 8");
        // The light record by id: min id at +0x10, max id at +0xC, by-id array at +0x20 of the Light table.
        Check(AtAddress(add + 0x12, {0x8B, 0x15}, off::g_lightDB + 0x10) && AtAddress(add + 0x1C, {0x3B, 0x05}, off::g_lightDB + 0x0C) &&
                  AtAddress(add + 0x26, {0x8B, 0x15}, off::g_lightDB + 0x20),
              "the light table: min id at +0x10, max id at +0xC, by-id array at +0x20");
        // DoAreaLights: zone lights on (0x00AF4A68 = 1), area lights on (0x00AF4A6C = 1), a sphere's falloff end at +0x18
        // under 3.0 skipped while zone lights are on; the map's lights count and array.
        const uintptr_t areas = off::DayNight::DoAreaLights;
        Check(*reinterpret_cast<const int*>(0x00AF4A68) == 1 && *reinterpret_cast<const int*>(0x00AF4A6C) == 1 &&
                  Bytes(areas + 0xC0, {0x83, 0x3D, 0x68, 0x4A, 0xAF, 0x00, 0x00}) && Bytes(areas + 0xDA, {0xD8, 0x58, 0x18}) &&
                  *reinterpret_cast<const float*>(0x009EBBC4) == 3.0f && AtAddress(areas + 0xC7, {0x8B, 0x15}, off::DayNight::g_areaLightData) &&
                  AtAddress(areas + 0xAD, {0x39, 0x1D}, off::DayNight::g_areaLightCount),
              "DoAreaLights: zone lights on, spheres of falloff end under 3 yards skipped, the map's lights count and array");
        Check(offsetof(LightRec, m_gameFalloff) + sizeof(float) == 0x18 && offsetof(LightRec, m_gameFalloff) == 0x14 &&
                  offsetof(LightRec, m_gameCoords) == 0x08 && offsetof(LightRec, m_lightParamsID) == 0x1C,
              "LightRec keeps the client's offsets");
    }

    void FogConstants()
    {
        // The fog constants and the far clip and mode the feed reads (FogModel.hpp): CalcFogRate's 700, 200, 1.5, 5.5, CalcColors'
        // 27.777779 threshold, the far clip at g_dnInfo + 0x40 and the fog mode, which CalcColors tests for 1.
        Check(*reinterpret_cast<const float*>(0x00A41B1C) == 700.0f && *reinterpret_cast<const float*>(0x00A40538) == 200.0f &&
                  *reinterpret_cast<const float*>(0x00A41B18) == 1.5f && *reinterpret_cast<const float*>(0x009EDC60) == 5.5f &&
                  *reinterpret_cast<const float*>(0x00A41B20) == 27.777779f,
              "CalcFogRate's constants (700, 200, 1.5, 5.5) and CalcColors' 27.777779");
        const uintptr_t farClip = off::DayNight::g_dnInfo + off::DayNight::DNInfo::fields::m_farClip;
        Check(AtAddress(off::DayNight::CalcFogRate + 0x2A, {0xD9, 0x05}, farClip) &&
                  AtAddress(off::DayNight::SetFogMode + 0x0B, {0xA3}, off::s_fogMode_D38ACC) &&
                  AtAddress(off::DayNight::CalcColors + 0x22, {0x83, 0x3D}, off::s_fogMode_D38ACC) && Bytes(off::DayNight::CalcColors + 0x28, {0x01}),
              "CalcFogRate reads the far clip at g_dnInfo + 0x40; SetFogMode writes the fog mode and CalcColors tests it for 1");
    }

    void Tables()
    {
        // ClientDBInitialize ends with InitLights(1) (push 1; call), a jump to TransformLights: cdecl (transform), a plain
        // prologue, the light count at +8 of the Light table, the records at +0x1C (one block), 0x3C bytes a record.
        Check(Bytes(0x00634E4D, {0x6A, 0x01, 0xE8, 0x0C, 0x62, 0x1B, 0x00}) && Bytes(0x007EB060, {0x55, 0x8B, 0xEC, 0x5D, 0xE9, 0xA7, 0xFF, 0xFF, 0xFF}),
              "ClientDBInitialize calls InitLights(1) 0x007EB060, which jumps to TransformLights");
        const uintptr_t transform = off::TransformLights;
        Check(AtAddress(transform, {0x55, 0x8B, 0xEC, 0xA1}, off::g_lightDB + 8) && Bytes(transform + 0x10, {0x8B, 0x5D, 0x08}) &&
                  AtAddress(transform + 0x1E, {0xA1}, off::g_lightDB + 0x1C) && Bytes(transform + 0x3B, {0x83, 0xC7, 0x3C}) &&
                  Bytes(transform + 0x46, {0xC3}) && sizeof(LightRec) == 0x3C,
              "TransformLights: cdecl (transform), the count +8 and the records +0x1C of the Light table, 0x3C a record");
        // GetLightParams: the light's set at [light + 0x1C + slot * 4], then LightParams by id: min id +0x10, max id +0xC, by id +0x20.
        const uintptr_t params = off::DayNight::GetLightParams;
        Check(Bytes(params + 9, {0x8B, 0x44, 0x81, 0x1C}) && AtAddress(params + 0x0D, {0x8B, 0x0D}, off::g_lightParamsDB + 0x10) &&
                  AtAddress(params + 0x17, {0x3B, 0x05}, off::g_lightParamsDB + 0x0C) &&
                  AtAddress(params + 0x1F, {0x8B, 0x15}, off::g_lightParamsDB + 0x20),
              "GetLightParams: the light's sets at +0x1C, LightParams by id (+0x10 min, +0xC max, +0x20 by id)");
        // SetColors, the override's skybox: the set's skybox id at +8, LightSkybox by id (min +0x10, max +0xC, by id +0x20), the
        // record's name at +4 and flags at +8 to GetOverrideSky.
        Check(AtAddress(0x007F3511, {0x8B, 0x0D}, off::g_lightSkyboxDB + 0x10) && Bytes(0x007F3522, {0x8B, 0x47, 0x08}) &&
                  AtAddress(0x007F352D, {0x3B, 0x05}, off::g_lightSkyboxDB + 0x0C) &&
                  AtAddress(0x007F353B, {0x8B, 0x0D}, off::g_lightSkyboxDB + 0x20) &&
                  Bytes(0x007F354C, {0x8B, 0x50, 0x08, 0x8B, 0x78, 0x04, 0x52, 0xE8}),
              "SetColors: LightSkybox by id (+0x10, +0xC, +0x20), its name +4 and flags +8 to GetOverrideSky");
    }

    void Offsets()
    {
        // Stores into the light (esi): diffuse +4 and ambient +0 (the first two colour bands, swapped), the fog and floats.
        Check(Bytes(0x007EC019, {0x89, 0x4E, 0x04}) && Bytes(0x007EC02B, {0x89, 0x06}) && offsetof(CurrentLight, m_diffuse) == 0x04 &&
                  offsetof(CurrentLight, m_ambient) == 0x00,
              "band 0 (diffuse) to +4, band 1 (ambient) to +0");
        Check(Bytes(0x007EC132, {0x89, 0x4E, 0x3C}) && Bytes(0x007EC144, {0x89, 0x46, 0x40}) && Bytes(0x007EC152, {0x89, 0x56, 0x44}) &&
                  offsetof(CurrentLight, m_waterColors) == 0x38,
              "bands 15 to 17 to +0x3C, +0x40, +0x44 (water colours from +0x38)");
        Check(Bytes(0x007EC15A, {0xD9, 0x5E, 0x48}) && Bytes(0x007EC166, {0xD9, 0x56, 0x4C}) && Bytes(0x007EC194, {0x6A, 0x02, 0xD9, 0x5E, 0x50}) &&
                  offsetof(CurrentLight, m_fogEnd) == 0x48 && offsetof(CurrentLight, m_fogStartMul) == 0x4C &&
                  offsetof(CurrentLight, m_fogRate) == 0x50,
              "float band 0 to +0x48 (fog end), band 1 to +0x4C (fog start fraction), +0x50 the fog rate 1.0");
        Check(Bytes(0x007EC1A0, {0xD9, 0x5E, 0x5C}) && Bytes(0x007EC1AC, {0xD9, 0x5E, 0x60}) && Bytes(0x007EC1B8, {0xD9, 0x5E, 0x64}) &&
                  Bytes(0x007EC1C4, {0xD9, 0x5E, 0x68}) && offsetof(CurrentLight, m_floatBand2) == 0x5C &&
                  offsetof(CurrentLight, m_cloudDensity) == 0x60 && offsetof(CurrentLight, m_floatBand5) == 0x68,
              "float bands 2 to 5 to +0x5C, +0x60 (cloud density), +0x64, +0x68");
        // From the params record (edi): +4 highlight (an int, converted), +0x10 glow, +0x14..+0x20 the four alphas, +8 skybox, +0xC cloud type.
        Check(Bytes(0x007EC1C7, {0xDB, 0x47, 0x04}) && Bytes(0x007EC1D0, {0xD9, 0x47, 0x10}) && Bytes(0x007EC1D6, {0xD9, 0x47, 0x14}) &&
                  Bytes(0x007EC1DC, {0xD9, 0x47, 0x18}) && Bytes(0x007EC1E2, {0xD9, 0x47, 0x1C}) && Bytes(0x007EC1E8, {0xD9, 0x47, 0x20}) &&
                  Bytes(0x007EC1EE, {0x8B, 0x47, 0x08}) && Bytes(0x007EC208, {0x8B, 0x7F, 0x0C}),
              "LightParamsRec: +4 highlight (int), +8 skybox, +0xC cloud type, +0x10 glow, +0x14..+0x20 the four alphas");
        Check(offsetof(LightParamsRec, m_highlightSky) == 0x04 && offsetof(LightParamsRec, m_lightSkyboxID) == 0x08 &&
                  offsetof(LightParamsRec, m_cloudTypeID) == 0x0C && offsetof(LightParamsRec, m_glow) == 0x10 &&
                  offsetof(LightParamsRec, m_oceanDeepAlpha) == 0x20 && sizeof(CurrentLight) == 0x9C,
              "LightParamsRec and CurrentLight keep the client's offsets");
        Check(Bytes(0x007EC1F3, {0x89, 0x46, 0x7C}) && Bytes(0x007EC202, {0x89, 0x86, 0x80, 0x00, 0x00, 0x00}) &&
                  Bytes(0x007EC20B, {0x89, 0xBE, 0x94, 0x00, 0x00, 0x00}) && Bytes(0x007EC212, {0x89, 0x8E, 0x98, 0x00, 0x00, 0x00}) &&
                  offsetof(CurrentLight, m_skyboxes) == 0x7C && offsetof(CurrentLight, m_cloudTypeId) == 0x94 &&
                  offsetof(CurrentLight, m_cloudWeight) == 0x98,
              "skybox id +0x7C and weight +0x80 (1.0), cloud type +0x94 and weight +0x98 (1.0)");
    }
}

int main(int argc, char** argv)
{
    const char* exe = wxl::stock::ExePath(argc, argv);
    if (!exe)
    {
        std::printf("no client image (argument or WXL_WOW_EXE): skipped\n");
        return wxl::stock::kSkipped;
    }
    std::string why;
    if (!wxl::stock::Map(exe, why))
    {
        std::printf("cannot lay %s: %s\n", exe, why.c_str());
        return 1;
    }
    Conventions();
    Offsets();
    Tables();
    Zones();
    FogConstants();
    return wxl::stock::Result();
}

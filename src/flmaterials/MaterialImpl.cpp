// The game materials of flmaterials.dll: parameter tables, initialization from the descriptor,
// bind, submit and teardown through the fixed-function pipeline for each material class declared
// in flmaterials.h.
//
// Retail: flmaterials.dll, Src\FLMaterials\FLMaterials.cpp and g_WireMaterial2.cpp.

#include "flmaterials.h"
#include "bit_cast.h"
#include "engine/engbase.h" // IEngine
#include "readfile.h"
#include "render/shading.h" // ITextureLibrary2, IMaterialLibrary, IMatAnimLibrary, IImaInstance
#include "x86math.h"        // CI3DMathEngine

#include <cctype>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

namespace
{
    // FUN_066f14c0: legacy bounded formatter, result is the supplied buffer.
    char* FlmFormatMessage(char* buffer, const char* format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        _vsnprintf(buffer, 0x2000, format, arguments);
        va_end(arguments);
        return buffer;
    }

    const char* const g_ImplFile = "E:\\FL\\Scratch\\libs\\include\\IMaterialImpl.h";
    const char* const g_Wire2File = "E:\\FL\\Scratch\\Source\\FLMaterials\\WireMaterial2.cpp";

    // RS/TSS table: start state/type in [0].
    const unsigned long g_GlassTss0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    const unsigned long g_GlassTss1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long g_GlassRs[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0};

    const unsigned long g_HUDIconRsOpaque[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0};
    const unsigned long g_HUDIconRsBlend[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    // HUDAnim DAT_067030fc has the same values as Glass stage 1.
    const unsigned long g_HUDAnimTss1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    const unsigned long g_NomadRs[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long g_NomadTss0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    const unsigned long g_NomadTssTail[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    const unsigned long g_WireRsBlend[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long g_WireRsPlain[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0};
    const unsigned long g_WireTss0[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    const unsigned long g_Wire2Rs[] = {
        D3DRS_LIGHTING, FALSE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long g_Wire2Tss0[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    const unsigned long g_CloakTss[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long g_CloakRsBlend[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long g_CloakRsPlain[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0};

    const unsigned long g_EngineGlowTss[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long g_EngineGlowRs[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0};

    const unsigned long g_ExclusionTss0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    const unsigned long g_ExclusionTss1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long g_ExclusionRs[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};

    const unsigned long g_PlanetTss0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_DIFFUSE, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE, 0};
    const unsigned long g_PlanetTss1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long g_PlanetRsBlend[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};
    const unsigned long g_PlanetRsPlain[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, FALSE, 0};

    unsigned char g_EnvMapGlassGuard = 0;
    unsigned long g_EnvMapGlassCRC = 0;
    void FlmDestroyEnvMapGlassCRC() {} // 066f6320: RET, registered at first CRC use.

    const unsigned long g_EnvMapTss0[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE2X, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};
    const unsigned long g_EnvMapTss1[] = {
        D3DTSS_COLOROP, D3DTOP_DISABLE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_DISABLE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    const unsigned long g_ShadowTss1[] = {
        D3DTSS_COLOROP, D3DTOP_MODULATE, D3DTSS_COLORARG1, D3DTA_TEXTURE,
        D3DTSS_COLORARG2, D3DTA_CURRENT, D3DTSS_ALPHAOP, D3DTOP_MODULATE,
        D3DTSS_ALPHAARG1, D3DTA_TEXTURE, D3DTSS_ALPHAARG2, D3DTA_CURRENT, 0};

    // DAT_0670402C = 0x3F4CCCCD; DAT_067016D8 = double 1.0; DAT_06702818 ≈ 0.99.
    // Raw PE DAT_06704098 (22 D3D/FourCC IDs), DAT_067040f0 (15 records).
    const unsigned long g_FlmPixelFormatIDs[22] = {
        D3DFMT_UNKNOWN, D3DFMT_P8, D3DFMT_R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A4R4G4B4,
        D3DFMT_A1R5G5B5, D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, D3DFMT_UNKNOWN, D3DFMT_DXT1, D3DFMT_DXT2,
        D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5, 0x504f4144ul, 0x544f4144ul, 0x41414144ul,
        0x4c414144ul, 0x31414144ul, 0x34414144ul, 0x38414144ul};
    const unsigned long g_FlmPixelFormatDescriptors[15][19] = {
        {0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul},
        {0x1ul, 0x8ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul},
        {0x2ul, 0x18ul, 0x8ul, 0xff0000ul, 0x10ul, 0x0ul, 0x8ul, 0xff00ul, 0x8ul, 0x0ul, 0x8ul, 0xfful, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul},
        {0x3ul, 0x10ul, 0x5ul, 0xf800ul, 0xbul, 0x3ul, 0x6ul, 0x7e0ul, 0x5ul, 0x2ul, 0x5ul, 0x1ful, 0x0ul, 0x3ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul},
        {0x4ul, 0x10ul, 0x5ul, 0x7c00ul, 0xaul, 0x3ul, 0x5ul, 0x3e0ul, 0x5ul, 0x3ul, 0x5ul, 0x1ful, 0x0ul, 0x3ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul},
        {0x5ul, 0x10ul, 0x4ul, 0xf00ul, 0x8ul, 0x4ul, 0x4ul, 0xf0ul, 0x4ul, 0x4ul, 0x4ul, 0xful, 0x0ul, 0x4ul, 0x4ul, 0xf000ul, 0xcul, 0x4ul, 0x1ul},
        {0x6ul, 0x10ul, 0x5ul, 0x7c00ul, 0xaul, 0x3ul, 0x5ul, 0x3e0ul, 0x5ul, 0x3ul, 0x5ul, 0x1ful, 0x0ul, 0x3ul, 0x1ul, 0x8000ul, 0xful, 0x7ul, 0x1ul},
        {0x7ul, 0x20ul, 0x8ul, 0xff0000ul, 0x10ul, 0x0ul, 0x8ul, 0xff00ul, 0x8ul, 0x0ul, 0x8ul, 0xfful, 0x0ul, 0x0ul, 0x8ul, 0xff000000ul, 0x18ul, 0x0ul, 0x1ul},
        {0x8ul, 0x20ul, 0x8ul, 0xff0000ul, 0x10ul, 0x0ul, 0x8ul, 0xff00ul, 0x8ul, 0x0ul, 0x8ul, 0xfful, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul},
        {0x9ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul},
        {0xaul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x1ul, 0x0ul, 0x0ul, 0x0ul, 0x1ul},
        {0xbul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x1ul},
        {0xcul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x1ul},
        {0xdul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x1ul},
        {0xeul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x0ul, 0x1ul},
    };

    // FUN_06700680: return the format-ID array, not an EH table.
    const unsigned long* FlmPixelFormatIDs()
    {
        return g_FlmPixelFormatIDs;
    }

    // FUN_06700690: first matching ID among 22 words; absence returns index 0.
    int FlmFindPixelFormatIndex(unsigned long format)
    {
        const unsigned long* ids = FlmPixelFormatIDs();
        for (int index = 0; index < 22; ++index)
        {
            if (ids[index] == format)
                return index;
        }
        return 0;
    }

    // FUN_067006b0: signed Index>14 returns descriptor 0; else stride 0x4c.
    const unsigned long* FlmPixelFormatDescriptor(int index)
    {
        return g_FlmPixelFormatDescriptors[index > TEXTURE_FORMAT_DXT5 ? 0 : index];
    }

    const float GLASS_RAISE_THRESHOLD = 0.8f;
    const double CLOAK_COLORIZE_THRESHOLD = 1.0;
    const double WIRE_BLEND_THRESHOLD = 0.99;

    // DAT_06702810 is double 255. Retail (066fb320..066fb32c) multiplies under
    // the caller's rounding mode, then MSVCRT _ftol truncates to 64 bits; the
    // low byte is kept, with no clamp.
    const double FLM_WIRE_COLOR_SCALE = 255.0;
    unsigned char FlmWireColorByte(float component)
    {
        return (unsigned char)(long long)(component * FLM_WIRE_COLOR_SCALE);
    }


    // Size of one declared property descriptor.
    const int FLM_PARAM_DESC_SIZE = 0x4C;

    // Size of one per-instance texture verification record.
    const unsigned long FLM_TEXTURE_VERIFY_ENTRY_SIZE = 0x2C;

    // DAT_067013ec raw PE bits 0x34000000: 2^-23, kept unspilled in x87 bounds.
    const double FLM_VERIFY_EPSILON = 0x1p-23;

    // Colorize declared property descriptor; some fields are type-dependent.
    struct FlmMaterialParamDesc
    {
        unsigned long path; // EntryFlags for the U/V address-mode entries, else 0
        const char* shortTag;
        const char* name;
        const char* metadata; // "" (067016d4), or "flcopt" for Colorize Options
        unsigned long type0;
        unsigned long value0[4];
        unsigned long type1;
        unsigned long value1[4];
        unsigned long type2;
        unsigned long value2[4];
    };

    static_assert(sizeof(FlmMaterialParamDesc) == sizeof(ShadingPropertyRecord), "shared property descriptor size");
    static_assert(offsetof(FlmMaterialParamDesc, type0) == offsetof(ShadingPropertyRecord, current), "current value boundary");
    static_assert(offsetof(FlmMaterialParamDesc, type1) == offsetof(ShadingPropertyRecord, minimum), "minimum value boundary");
    static_assert(offsetof(FlmMaterialParamDesc, type2) == offsetof(ShadingPropertyRecord, maximum), "maximum value boundary");

    void FlmSetDescriptorEntry(FlmMaterialParamDesc* entry, int type,
                                unsigned long flags, const char* tag, const char* name,
                                const char* metadata, const void* value0,
                                const void* value1, const void* value2);
    void FlmResetDescriptorEntry(unsigned long* entry);

    // Native descriptor objects keep the three typed resources alive until
    // module teardown. An array gives reverse destruction and EH cleanup.
    struct FlmOwnedDescriptor
    {
        FlmMaterialParamDesc entry = {};
        ~FlmOwnedDescriptor() noexcept(false)
        {
            FlmResetDescriptorEntry((unsigned long*)(&entry));
        }
    };

    template<unsigned long count>
    struct FlmOwnedParameterTable
    {
        FlmOwnedDescriptor m_Descriptors[count];
        // Slot27 constructs/registers destruction before filling defaults.
        // The published first tag independently controls every later rebuild.
        void InitializeDefaults(const FlmMaterialParamDesc* seeds)
        {
            if (m_Descriptors[0].entry.type0 != 0)
                return;
            for (unsigned long index = 0; index < count; ++index)
            {
                const FlmMaterialParamDesc& seed = seeds[index];
                const bool vector = seed.type0 >= MATERIAL_PARAM_FLOAT && seed.type0 <= MATERIAL_PARAM_VECTOR4;
                const void* value0 = vector ? seed.value0 : (const void*)(seed.value0[0]);
                const void* value1 = vector ? seed.value1 : (const void*)(seed.value1[0]);
                const void* value2 = vector ? seed.value2 : (const void*)(seed.value2[0]);
                FlmSetDescriptorEntry(&m_Descriptors[index].entry, (int)(seed.type0),
                                      seed.path, seed.shortTag, seed.name, seed.metadata,
                                      value0, value1, value2);
            }
        }
    };
    static_assert(sizeof(FlmOwnedDescriptor) == FLM_PARAM_DESC_SIZE, "Descriptor stride");


    void FlmReleaseTypedValue(unsigned long* slot);
    void FlmSetDescriptorSubBlockValue(unsigned long* subBlock, int newType, const void* valuePtr);

    struct FlmWireParameterState
    {
        FlmMaterialParamDesc entry;
        bool constructed;
    };
    FlmWireParameterState g_FlmWireParameters = {};
    FlmWireParameterState g_FlmWire2Parameters = {};

    // LAB_066f3ca0: only the first payload word of each typed block is cleared.
    FlmMaterialParamDesc* FlmConstructWireDescriptor(FlmMaterialParamDesc* entry)
    {
        entry->type0 = 0;
        entry->value0[0] = 0;
        entry->type1 = 0;
        entry->value1[0] = 0;
        entry->type2 = 0;
        entry->value2[0] = 0;
        entry->path = 0;
        entry->shortTag = nullptr;
        entry->name = nullptr;
        entry->metadata = nullptr;
        return entry;
    }

    // FUN_066fba30 / FUN_066fc7f0: each callback owns its separate one-entry table.
    void FlmDestroyWireParameters()
    {
        FlmResetDescriptorEntry((unsigned long*)(&g_FlmWireParameters.entry));
    }

    void FlmDestroyWire2Parameters()
    {
        FlmResetDescriptorEntry((unsigned long*)(&g_FlmWire2Parameters.entry));
    }

    // LAB_066fb090 / LAB_066fbd20: construction guard precedes construction;
    // type0 independently gates the mutable defaults on every invocation.
    void* FlmWireColorDescBase(bool wire2)
    {
        FlmWireParameterState& state = wire2 ? g_FlmWire2Parameters : g_FlmWireParameters;
        if (!state.constructed)
        {
            state.constructed = true;
            FlmConstructWireDescriptor(&state.entry);
            std::atexit(wire2 ? FlmDestroyWire2Parameters : FlmDestroyWireParameters);
        }
        FlmMaterialParamDesc& entry = state.entry;
        if (entry.type0 != 0)
            return &entry;

        // Raw PE: 067016bc=Dc, 06702808=Color, 067016d4=empty;
        // Wire 067026cc / Wire2 06702868 both contain four 1.0f words.
        const unsigned long white[4] = {0x3f800000ul, 0x3f800000ul, 0x3f800000ul, 0x3f800000ul};
        entry.path = 0;
        entry.shortTag = "Dc";
        entry.name = "Color";
        entry.metadata = "";
        FlmReleaseTypedValue(&entry.type0);
        entry.value0[3] = white[3];
        entry.value0[0] = white[0];
        const bool releaseSecond = entry.type1 != MATERIAL_PARAM_VECTOR4;
        entry.type0 = MATERIAL_PARAM_VECTOR4;
        entry.value0[2] = white[2];
        entry.value0[1] = white[1];
        if (releaseSecond)
            FlmReleaseTypedValue(&entry.type1);
        // Wire 067026bc / Wire2 06702858: four zero words.
        entry.value1[3] = 0;
        entry.value1[0] = 0;
        entry.type1 = MATERIAL_PARAM_VECTOR4;
        entry.value1[2] = 0;
        entry.value1[1] = 0;
        FlmSetDescriptorSubBlockValue(&entry.type2, MATERIAL_PARAM_VECTOR4, white);
        return &entry;
    }

    const void* FlmColorizeParamsBase(bool cloak)
    {
        const unsigned long F0 = 0x00000000; // 0.0f
        const unsigned long F1 = 0x3f800000; // 1.0f
        // Address-mode entries carry their U / V flag in Path.
        // Entries 9 and 10 are built by
        // FUN_066f3de0.
        static const FlmMaterialParamDesc PARAMS[11] = {
            {0, "Ac", "Ambient Color", "",
             MATERIAL_PARAM_VECTOR4, {F1, F1, F1, F1},
             MATERIAL_PARAM_VECTOR4, {F0, F0, F0, F0},
             MATERIAL_PARAM_VECTOR4, {F1, F1, F1, F1}},
            {0, "Dc", "Diffuse Color", "",
             MATERIAL_PARAM_VECTOR3, {F1, F1, F1, 0},
             MATERIAL_PARAM_VECTOR3, {F0, F0, F0, 0},
             MATERIAL_PARAM_VECTOR3, {F1, F1, F1, 0}},
            {0, "Ec", "Emissive Color", "",
             MATERIAL_PARAM_VECTOR3, {F0, F0, F0, 0},
             MATERIAL_PARAM_VECTOR3, {F0, F0, F0, 0},
             MATERIAL_PARAM_VECTOR3, {F1, F1, F1, 0}},
            {0, "Sc", "Specular Color", "",
             MATERIAL_PARAM_VECTOR3, {F0, F0, F0, 0},
             MATERIAL_PARAM_VECTOR3, {F0, F0, F0, 0},
             MATERIAL_PARAM_VECTOR3, {F1, F1, F1, 0}},
            {0, "Sp", "Specular Power", "",
             MATERIAL_PARAM_FLOAT, {F0, 0, 0, 0},
             MATERIAL_PARAM_FLOAT, {F0, 0, 0, 0},
             MATERIAL_PARAM_FLOAT, {F1, 0, 0, 0}},
            {0, "Oc", "Opacity ", "",
             MATERIAL_PARAM_FLOAT, {F1, 0, 0, 0},
             MATERIAL_PARAM_FLOAT, {F0, 0, 0, 0},
             MATERIAL_PARAM_FLOAT, {F1, 0, 0, 0}},
            {0, "Dt_name", "Texture Name", "",
             MATERIAL_PARAM_TEXTURE_NAME, {(unsigned long)("(None)"), 0, 0, 0},
             MATERIAL_PARAM_TEXTURE_NAME, {0, 0, 0, 0}, MATERIAL_PARAM_TEXTURE_NAME, {0, 0, 0, 0}},
            {0, "Dt_flags", "Texture Wrap Mode", "",
             MATERIAL_PARAM_WRAP_MODE, {4, 0, 0, 0},
             MATERIAL_PARAM_WRAP_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_WRAP_MODE, {0, 0, 0, 0}},
            {MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode", "",
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0}},
            {MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode", "",
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0}},
            // No +4 tag; "flcopt" sits at +0xC.
            {0, nullptr, "Colorize Options", "flcopt",
             MATERIAL_PARAM_INTEGER, {0, 0, 0, 0},
             MATERIAL_PARAM_INTEGER, {0, 0, 0, 0},
             MATERIAL_PARAM_INTEGER, {0, 0, 0, 0}},
        };
        static_assert(sizeof(FlmMaterialParamDesc) == FLM_PARAM_DESC_SIZE,
                      "FFlmMaterialParamDesc must match the confirmed 0x4C stride");
        if (cloak)
        {
            static FlmOwnedParameterTable<10> cloakTable;
            cloakTable.InitializeDefaults(PARAMS);
            return &cloakTable.m_Descriptors[0].entry;
        }
        static FlmOwnedParameterTable<11> table;
        table.InitializeDefaults(PARAMS);
        return &table.m_Descriptors[0].entry;
    }

    // Each material family owns its contiguous declared-property schema.
    template <class OwnerType>
    const void* FlmGenericParamsBase()
    {
        const unsigned long ZERO = 0;
        const unsigned long ONE = 0x3f800000;
        static const FlmMaterialParamDesc PARAMS[10] = {
            {0, "Ac", "Ambient Color", "",
             MATERIAL_PARAM_VECTOR3, {ONE, ONE, ONE, 0}, MATERIAL_PARAM_VECTOR3, {ZERO, ZERO, ZERO, 0},
             MATERIAL_PARAM_VECTOR3, {ONE, ONE, ONE, 0}},
            {0, "Dc", "Diffuse Color", "",
             MATERIAL_PARAM_VECTOR3, {ONE, ONE, ONE, 0}, MATERIAL_PARAM_VECTOR3, {ZERO, ZERO, ZERO, 0},
             MATERIAL_PARAM_VECTOR3, {ONE, ONE, ONE, 0}},
            {0, "Ec", "Emissive Color", "",
             MATERIAL_PARAM_VECTOR3, {ZERO, ZERO, ZERO, 0}, MATERIAL_PARAM_VECTOR3, {ZERO, ZERO, ZERO, 0},
             MATERIAL_PARAM_VECTOR3, {ONE, ONE, ONE, 0}},
            {0, "Sc", "Specular Color", "",
             MATERIAL_PARAM_VECTOR3, {ZERO, ZERO, ZERO, 0}, MATERIAL_PARAM_VECTOR3, {ZERO, ZERO, ZERO, 0},
             MATERIAL_PARAM_VECTOR3, {ONE, ONE, ONE, 0}},
            {0, "Sp", "Specular Power", "",
             MATERIAL_PARAM_FLOAT, {ZERO, 0, 0, 0}, MATERIAL_PARAM_FLOAT, {ZERO, 0, 0, 0},
             MATERIAL_PARAM_FLOAT, {ONE, 0, 0, 0}},
            {0, "Oc", "Opacity ", "",
             MATERIAL_PARAM_FLOAT, {ONE, 0, 0, 0}, MATERIAL_PARAM_FLOAT, {ZERO, 0, 0, 0},
             MATERIAL_PARAM_FLOAT, {ONE, 0, 0, 0}},
            {0, "Dt_name", "Texture Name", "",
             MATERIAL_PARAM_TEXTURE_NAME, {(unsigned long)("(None)"), 0, 0, 0},
             MATERIAL_PARAM_TEXTURE_NAME, {0, 0, 0, 0}, MATERIAL_PARAM_TEXTURE_NAME, {0, 0, 0, 0}},
            {0, "Dt_flags", "Texture Wrap Mode", "",
             MATERIAL_PARAM_WRAP_MODE, {4, 0, 0, 0},
             MATERIAL_PARAM_WRAP_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_WRAP_MODE, {0, 0, 0, 0}},
            {MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Texture U Address Mode", "",
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0}},
            {MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Texture V Address Mode", "",
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0}},
        };
        // One table per material class, as in retail: EngineGlow 066f5370, Exclusion 066f66e0,
        // Glass 066f7190 (/ 06705300), HUDIcon 066f7c10, PlanetWater 066f9890, HUDAnim 066ffb70.
        static FlmOwnedParameterTable<10> table;
        table.InitializeDefaults(PARAMS);
        return &table.m_Descriptors[0].entry;
    }

    const void* FlmNomadParamsBase()
    {
        const unsigned long ZERO = 0;
        const unsigned long ONE = 0x3f800000;
        static const FlmMaterialParamDesc PARAMS[9] = {
            {0, "Dc", "Diffuse Color", "",
             MATERIAL_PARAM_VECTOR3, {ONE, ONE, ONE, 0}, MATERIAL_PARAM_VECTOR3, {ZERO, ZERO, ZERO, 0},
             MATERIAL_PARAM_VECTOR3, {ONE, ONE, ONE, 0}},
            {0, "Dt_name", "Diffuse Name", "",
             MATERIAL_PARAM_TEXTURE_NAME, {(unsigned long)("(None)"), 0, 0, 0},
             MATERIAL_PARAM_TEXTURE_NAME, {0, 0, 0, 0}, MATERIAL_PARAM_TEXTURE_NAME, {0, 0, 0, 0}},
            {0, "Dt_flags", "Diffuse Wrap Mode", "",
             MATERIAL_PARAM_WRAP_MODE, {4, 0, 0, 0},
             MATERIAL_PARAM_WRAP_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_WRAP_MODE, {0, 0, 0, 0}},
            {MATERIAL_PARAM_FLAG_ADDRESS_U, "Dt_flags", "Diffuse U Address Mode", "",
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0}},
            {MATERIAL_PARAM_FLAG_ADDRESS_V, "Dt_flags", "Diffuse V Address Mode", "",
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0}},
            {0, "nt_name", "NomadTexture Name", "",
             MATERIAL_PARAM_TEXTURE_NAME, {(unsigned long)("NomadRGB1_NomadAlpha1"), 0, 0, 0},
             MATERIAL_PARAM_TEXTURE_NAME, {0, 0, 0, 0}, MATERIAL_PARAM_TEXTURE_NAME, {0, 0, 0, 0}},
            {0, "nt_flags", "NomadTexture Wrap Mode", "",
             MATERIAL_PARAM_WRAP_MODE, {5, 0, 0, 0},
             MATERIAL_PARAM_WRAP_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_WRAP_MODE, {0, 0, 0, 0}},
            {MATERIAL_PARAM_FLAG_ADDRESS_U, "nt_flags", "NomadTexture U Address Mode", "",
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0}},
            {MATERIAL_PARAM_FLAG_ADDRESS_V, "nt_flags", "NomadTexture V Address Mode", "",
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0},
             MATERIAL_PARAM_ADDRESS_MODE, {0, 0, 0, 0}},
        };
        static FlmOwnedParameterTable<9> table;
        table.InitializeDefaults(PARAMS);
        return &table.m_Descriptors[0].entry;
    }

    // Typed property values own strings and interfaces according to their current type.

    // Release the value resource for its current type, then clear the payload.
    void FlmReleaseTypedValue(unsigned long* slot)
    {
        const unsigned long oldType = slot[0];
        if (oldType == MATERIAL_PARAM_STRING || oldType == MATERIAL_PARAM_TEXTURE_NAME)
        {
            if (slot[1] != 0)
            {
                HeapFree(GetProcessHeap(), 0, (void*)(slot[1]));
                slot[1] = 0;
            }
            return;
        }
        if (oldType == MATERIAL_PARAM_COMPONENT)
        {
            IDAComponent* old = reinterpret_cast<IDAComponent*>((slot[1]));
            slot[1] = 0;
            if (old != nullptr)
                old->Release();
            slot[1] = 0; // Retail repeats the clear after the Release callback.
            return;
        }
        slot[1] = 0;
    }

    // Typed strings use the process heap because their values cross material boundaries.
    void FlmAssignString(unsigned long* slot, const char* newStr)
    {
        if (slot[1] != 0)
        {
            HeapFree(GetProcessHeap(), 0, (void*)(slot[1]));
            slot[1] = 0;
        }
        if (newStr == nullptr)
            return;

        const size_t len = std::strlen(newStr) + 1;
        void* copy = HeapAlloc(GetProcessHeap(), 0, len);
        slot[1] = (unsigned long)(copy);
        std::memcpy(copy, newStr, len);
    }

    // FUN_066f1b80: owned-interface-pointer swap -- AddRef the new pointer before
    // Release-ing the old one.
    void FlmAssignInterface(unsigned long* slot, IDAComponent* newIface)
    {
        IDAComponent* old = reinterpret_cast<IDAComponent*>((slot[1]));
        slot[1] = (unsigned long)(newIface);
        if (newIface != nullptr)
            newIface->AddRef();
        if (old != nullptr)
            old->Release();
    }

    // Raw property storage needs its own assignment path, distinct from typed values.
    void FlmAssignStringRaw(void** slot, const unsigned long* value)
    {
        if (*slot != nullptr)
        {
            std::free(*slot);
            *slot = nullptr;
        }
        const char* source = (const char*)(value[1]);
        if (source == nullptr)
            return;

        const size_t len = std::strlen(source) + 1;
        void* copy = std::malloc(len);
        if (copy == nullptr)
            throw std::bad_alloc();
        *slot = copy;
        // All four retail bodies reload Value[1] after publishing the
        // allocation. Preserve that order even when Value aliases Slot.
        source = (const char*)(value[1]);
        char* dest = (char*)(copy);
        char character;
        do
        {
            character = *source++;
            *dest++ = character;
        } while (character != '\0');
    }

    void FlmAssignInterfaceRaw(void** slot, IDAComponent* newIface)
    {
        IDAComponent* old = static_cast<IDAComponent*>((*slot));
        *slot = newIface;
        if (newIface != nullptr)
            newIface->AddRef();
        if (old != nullptr)
            old->Release();
    }

    // Release the old payload when its type changes, then copy by the new type.
    ShadingPropertyValue* FlmAssignTypedValue(ShadingPropertyValue* dest, const ShadingPropertyValue* src)
    {
        // Ownership helpers also accept raw tagged DWORD storage.
        const unsigned long newType = src->m_Type;
        if (dest->m_Type != newType)
            FlmReleaseTypedValue((unsigned long*)dest);
        dest->m_Type = newType;
        switch (newType)
        {
        case MATERIAL_PARAM_VECTOR3:
            dest->m_Payload2 = src->m_Payload2;
            dest->m_Payload1 = src->m_Payload1;
            dest->m_Payload0 = src->m_Payload0;
            break;
        case MATERIAL_PARAM_VECTOR4:
            dest->m_Payload3 = src->m_Payload3;
            dest->m_Payload2 = src->m_Payload2;
            dest->m_Payload1 = src->m_Payload1;
            dest->m_Payload0 = src->m_Payload0;
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            dest->m_Payload0 = src->m_Payload0;
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignString((unsigned long*)dest, (const char*)src->m_Payload0);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterface((unsigned long*)dest, reinterpret_cast<IDAComponent*>(src->m_Payload0));
            break;
        default:
            break;
        }
        return dest;
    }

    // Type-nine properties use descriptor-owned sub-blocks.

    // Sub-block setters take the new type and a pointer to the untagged payload.
    void FlmSetDescriptorSubBlockValue(unsigned long* subBlock, int newType, const void* valuePtr)
    {
        const int oldType = (int)(subBlock[0]);
        if (oldType != newType)
            FlmReleaseTypedValue(subBlock);
        subBlock[0] = (unsigned long)(newType);
        const int* values = (const int*)(valuePtr);
        switch (newType)
        {
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            subBlock[1] = (unsigned long)(valuePtr);
            break;
        case MATERIAL_PARAM_FLOAT:
            subBlock[1] = (unsigned long)(values[0]);
            break;
        case MATERIAL_PARAM_VECTOR3:
            subBlock[3] = (unsigned long)(values[2]);
            subBlock[2] = (unsigned long)(values[1]);
            subBlock[1] = (unsigned long)(values[0]);
            break;
        case MATERIAL_PARAM_VECTOR4:
            subBlock[4] = (unsigned long)(values[3]);
            subBlock[3] = (unsigned long)(values[2]);
            subBlock[2] = (unsigned long)(values[1]);
            subBlock[1] = (unsigned long)(values[0]);
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignString(subBlock, (const char*)(valuePtr));
            break;
        case MATERIAL_PARAM_COMPONENT:
            // COM ownership requires a mutable face from this const payload parameter.
            FlmAssignInterface(subBlock,
                              reinterpret_cast<IDAComponent*>(const_cast<void*>(valuePtr)));
            break;
        default:
            break;
        }
    }

    // FUN_066f3de0, including fragments LAB_066f3e5e/066f3f09:
    // header stores precede three ordered type-dependent assignments.
    void FlmSetDescriptorEntry(FlmMaterialParamDesc* entry, int type,
                                unsigned long flags, const char* tag, const char* name,
                                const char* metadata, const void* value0,
                                const void* value1, const void* value2)
    {
        entry->path = flags;
        entry->shortTag = tag;
        entry->name = name;
        entry->metadata = metadata;
        FlmSetDescriptorSubBlockValue(&entry->type0, type, value0);
        FlmSetDescriptorSubBlockValue(&entry->type1, type, value1);
        FlmSetDescriptorSubBlockValue(&entry->type2, type, value2);
    }

    // FUN_066f3cd0: borrowed header clear, then typed resource cleanup in
    // reverse order. RAII keeps earlier subblocks on the retail EH path.
    void FlmResetDescriptorEntry(unsigned long* entry)
    {
        entry[0] = 0;
        entry[1] = 0;
        entry[2] = 0;
        entry[3] = 0;
        struct ReleaseSubBlock
        {
            unsigned long* value;
            ~ReleaseSubBlock() noexcept(false) { FlmReleaseTypedValue(value); }
        };
        ReleaseSubBlock first{entry + 0x10 / 4};
        ReleaseSubBlock second{entry + 0x24 / 4};
        ReleaseSubBlock third{entry + 0x38 / 4};
    }


    FileSystemDesc* FlmBuildFileSystemDesc(FileSystemDesc* desc, const char* path,
                                const char* componentName = "FileSystem")
    {
        std::memset(desc, 0, sizeof(*desc));
        desc->m_Size = offsetof(FileSystemDesc, m_MemBuffer);
        desc->m_ComponentName = componentName;
        desc->m_Path = path;
        desc->m_Access = GENERIC_READ;
        desc->m_ShareMode = FILE_SHARE_READ;
        desc->m_Creation = OPEN_EXISTING;
        desc->m_Flags = FILE_FLAG_SEQUENTIAL_SCAN | FILE_ATTRIBUTE_NORMAL;
        desc->m_FindHandle = 0xFFFFFFFF;
        return desc;
    }

    unsigned long FsOpen(IFileSystem* fileSystem, const char* path)
    {
        FileSystemDesc desc;
        FlmBuildFileSystemDesc(&desc, path);
        return (unsigned long)(fileSystem
            ->OpenByDesc(&desc)); // +0x7C
    }

    bool FsRead(IFileSystem* fileSystem, unsigned long handle, void* buffer, unsigned long size)
    {
        unsigned long bytesRead = 0;
        const int result = fileSystem
                               ->Read(handle, buffer, size, &bytesRead, 0); // +0x14
        return result != 0 && bytesRead == size;
    }

    void FsClose(IFileSystem* fileSystem, unsigned long handle)
    {
        fileSystem->CloseFile(handle); // +0x10
    }

    // FUN_066f30a0: required filesystem; only a successful four-byte read
    // publishes the caller output. The property decoder is a separate function.
    Genresult FlmReadPackedWord(IFileSystem* fileSystem, const char* path,
                                unsigned long* outValue)
    {
        FileSystemDesc desc;
        FlmBuildFileSystemDesc(&desc, path);
        const unsigned long handle = fileSystem->OpenByDesc(&desc);
        if (handle == (unsigned long)(-1))
            return GR_GENERIC;
        unsigned long rawValue;
        unsigned long bytesRead = 0;
        const int readResult = fileSystem->Read(handle, &rawValue, 4, &bytesRead, 0);
        const bool read = readResult != 0 && bytesRead == 4;
        if (read)
            *outValue = rawValue;
        fileSystem->CloseFile(handle);
        return read ? GR_OK : GR_GENERIC;
    }

    unsigned long FlmUnpackTwoBitField(unsigned long value, int fieldIndex)
    {
        // FUN_066f2470: unknown field indices return zero.
        if (fieldIndex == 0)
            return value & 3ul;
        if (fieldIndex == 1)
            return (value >> 2) & 3ul;
        return 0;
    }

    // FUN_066f29b0: field0 deliberately falls through to field1.
    void FlmPackTwoBitField(unsigned long* inOutWord, unsigned long value, int fieldIndex)
    {
        if (fieldIndex == 0)
        {
            const unsigned long orig = *inOutWord;
            *inOutWord = orig ^ ((orig ^ value) & 3ul);
        }
        if (fieldIndex == 0 || fieldIndex == 1)
        {
            const unsigned long orig = *inOutWord;
            const unsigned long shifted = value << 2;
            *inOutWord = orig ^ ((orig ^ shifted) & 0xCul);
        }
    }


    // FUN_066f24a0 write descriptors and FUN_066f3160: UTF create/write.
    void FlmBuildFileSystemDescForWrite(FileSystemDesc* desc, const char* path)
    {
        std::memset(desc, 0, sizeof(*desc));
        desc->m_Size = offsetof(FileSystemDesc, m_MemBuffer);
        desc->m_ComponentName = "FileSystem";
        desc->m_Path = path;
        desc->m_Implementation = "UTF";
        desc->m_Access = GENERIC_READ | GENERIC_WRITE;
        desc->m_ShareMode = FILE_SHARE_READ;
        desc->m_Creation = CREATE_ALWAYS;
        desc->m_Flags = FILE_FLAG_SEQUENTIAL_SCAN | FILE_ATTRIBUTE_NORMAL;
        desc->m_FindHandle = 0xFFFFFFFF;
    }

    unsigned long FsOpenForWrite(IFileSystem* fileSystem, const char* path)
    {
        FileSystemDesc desc;
        FlmBuildFileSystemDescForWrite(&desc, path);
        return (unsigned long)(fileSystem
            ->OpenByDesc(&desc)); // +0x7C
    }

    bool FsWrite(IFileSystem* fileSystem, unsigned long handle, const void* buffer, unsigned long size)
    {
        unsigned long bytesWritten = 0;
        // +0x18: typed source, byte-count output, optional position override.
        const int result = fileSystem
                               ->Write(handle, buffer, size, &bytesWritten, nullptr);
        return result != 0 && bytesWritten == size;
    }

    // FUN_066f3160: UTF create/write descriptor; the third argument is
    // the caller's four-byte buffer, passed unchanged through Write.
    unsigned long FlmWriteSmallConfigValue(IFileSystem* fileSystem, const char* path,
                                            const unsigned long* value)
    {
        const unsigned long handle = FsOpenForWrite(fileSystem, path);
        if (handle == (unsigned long)(-1))
            return 0x80004005;
        const bool ok = FsWrite(fileSystem, handle, value, 4);
        FsClose(fileSystem, handle);
        return ok ? 0ul : 0x80004005ul;
    }

    // Keep the copied property value alive through serialization and unwind cleanup.
    struct FlmScopedTypedValue
    {
        unsigned long words[5] = {};
        ~FlmScopedTypedValue() noexcept(false) { FlmReleaseTypedValue(words); }
    };

    // FUN_066f1fc0: typed load result is committed through Slot26 only
    // after successful I/O. Type6/default cases still commit their zero value.
    bool FlmLoadDeclaredParameter(CMaterialImpl* material, IFileSystem* fileSystem,
                                  unsigned char* entry, unsigned long index)
    {
        FlmScopedTypedValue value;
        const unsigned long type = *(const unsigned long*)(entry + 0x10);
        value.words[0] = type;
        if (type == MATERIAL_PARAM_ADDRESS_MODE)
        {
            const char* path = *(const char* const*)(entry + 4);
            unsigned long rawValue;
            if (FlmReadPackedWord(fileSystem, path, &rawValue) < 0)
                return false;
            const unsigned long flags = *(const unsigned long*)entry;
            const int fieldIndex = (flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 && (flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0 ? 1 : 0;
            value.words[1] = FlmUnpackTwoBitField(rawValue, fieldIndex);
            material->StoreParameterValue(index, entry, value.words);
            return true;
        }
        if (type >= MATERIAL_PARAM_INTEGER && type <= MATERIAL_PARAM_WRAP_MODE && type != MATERIAL_PARAM_COMPONENT)
        {
            const char* path = *(const char* const*)(entry + 4);
            FileSystemDesc desc;
            FlmBuildFileSystemDesc(&desc, path);
            IFileSystem* fs = fileSystem;
            const unsigned long handle = fs->OpenByDesc(&desc);
            if (handle == (unsigned long)-1)
                return false;
            if (type == MATERIAL_PARAM_STRING || type == MATERIAL_PARAM_TEXTURE_NAME)
            {
                const unsigned long size = fs->GetSize(handle, 0);
                char* buffer = new (std::nothrow) char[size];
                if (buffer == nullptr)
                {
                    fs->CloseFile(handle);
                    return false;
                }
                const bool ok = FsRead(fs, handle, buffer, size);
                fs->CloseFile(handle);
                if (!ok)
                    return false; // Retail 066f2272 branches before buffer delete.
                FlmAssignString(value.words, buffer);
                delete[] buffer;
            }
            else
            {
                const unsigned long size = type == MATERIAL_PARAM_VECTOR3 ? 12ul : type == MATERIAL_PARAM_VECTOR4 ? 16ul : 4ul;
                const bool ok = FsRead(fs, handle, value.words + 1, size);
                fs->CloseFile(handle);
                if (!ok)
                    return false;
                if (type == MATERIAL_PARAM_WRAP_MODE)
                    value.words[1] = (value.words[1] >> 4) & 0xful;
            }
        }
        material->StoreParameterValue(index, entry, value.words);
        return true;
    }

    bool FlmSaveParameterToFileSystem(CMaterialImpl* material, IFileSystem* fileSystem,
                                      const unsigned char* entry, unsigned long index)
    {
        FlmScopedTypedValue value;
        const unsigned long type = *(const unsigned long*)(entry + 0x10);
        value.words[0] = type;
        const unsigned long* raw = (const unsigned long*)(material->GetParameterAddress(index));
        if (raw == nullptr)
            return false;
        switch (type)
        {
        case MATERIAL_PARAM_VECTOR4: value.words[4] = raw[3]; [[fallthrough]];
        case MATERIAL_PARAM_VECTOR3:
            value.words[3] = raw[2];
            value.words[2] = raw[1];
            [[fallthrough]];
        case MATERIAL_PARAM_INTEGER: case MATERIAL_PARAM_FLOAT: case MATERIAL_PARAM_WRAP_MODE: case MATERIAL_PARAM_ADDRESS_MODE: case 10:
            value.words[1] = raw[0];
            break;
        case MATERIAL_PARAM_STRING: case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignString(value.words, (const char*)(raw[0]));
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterface(value.words, reinterpret_cast<IDAComponent*>((raw[0])));
            break;
        default:
            break;
        }
        const char* path = *(const char* const*)(entry + 4);
        if (type == MATERIAL_PARAM_COMPONENT || type == 0 || type > MATERIAL_PARAM_ADDRESS_MODE)
            return true;
        if (type == MATERIAL_PARAM_WRAP_MODE)
        {
            unsigned long packed = 0;
            const unsigned long handle = FsOpen(fileSystem, path);
            if (handle != (unsigned long)(-1))
            {
                unsigned long readValue;
                if (FsRead(fileSystem, handle, &readValue, 4))
                    packed = readValue;
                FsClose(fileSystem, handle);
            }
            packed ^= (packed ^ (value.words[1] << 4)) & 0xf0ul;
            // 066f28cb / 066f2924 reread the path after filesystem callbacks.
            const char* writePath = *(const char* const*)(entry + 4);
            return (long)(FlmWriteSmallConfigValue(fileSystem, writePath, &packed)) >= 0;
        }
        if (type == MATERIAL_PARAM_ADDRESS_MODE)
        {
            unsigned long packed = 0;
            FlmReadPackedWord(fileSystem, path, &packed);
            const unsigned long flags = *(const unsigned long*)(entry);
            const int fieldIndex = (flags & MATERIAL_PARAM_FLAG_ADDRESS_U) == 0 && (flags & MATERIAL_PARAM_FLAG_ADDRESS_V) != 0 ? 1 : 0;
            FlmPackTwoBitField(&packed, value.words[1], fieldIndex);
            // 066f28cb / 066f2924 reread the path after filesystem callbacks.
            const char* writePath = *(const char* const*)(entry + 4);
            return (long)(FlmWriteSmallConfigValue(fileSystem, writePath, &packed)) >= 0;
        }
        const void* buffer = value.words + 1;
        unsigned long size = 4;
        if (type == MATERIAL_PARAM_VECTOR3)
            size = 12;
        else if (type == MATERIAL_PARAM_VECTOR4)
            size = 16;
        else if (type == MATERIAL_PARAM_STRING || type == MATERIAL_PARAM_TEXTURE_NAME)
        {
            buffer = (const char*)(value.words[1]);
            size = (unsigned long)(std::strlen((const char*)(buffer))) + 1;
        }
        const unsigned long handle = FsOpenForWrite(fileSystem, path);
        if (handle == (unsigned long)(-1))
            return false;
        const bool ok = FsWrite(fileSystem, handle, buffer, size);
        FsClose(fileSystem, handle);
        return ok;
    }

    // The retail material binds hold the QI reference in an EH-unwound smart
    // pointer. Own the out-param before QI so an exception also releases it.
    struct ScopedComponentReference
    {
        void* object = nullptr;
        ~ScopedComponentReference() noexcept(false)
        {
            if (object != nullptr)
            {
                (static_cast<IDAComponent*>(object))->Release();
                object = nullptr;
            }
        }
    };

    // DAT_06704060 / 067022C4 / 067022C8 / 06701394 — FUN_066F8C50.
    const float NOMAD_PERIOD = 5.0f;
    const float NOMAD_COLOR_SCALE = 255.0f;
    const double NOMAD_HALF = 0.5; // double DAT_067022c8
    const unsigned long NOMAD_COLOR_LO = 0x000AEAF5;
    const unsigned long NOMAD_COLOR_HI = 0x000AFFE6;
    CI3DMathEngine* g_NomadMath = nullptr;

    int FvfXyzSize(unsigned long fvf)
    {
        if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
            return 0x1C;
        if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
            return 0x10;
        if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
            return 0xC;
        return 0;
    }

    int FvfColorSize(unsigned long fvf)
    {
        int size = 0;
        if ((fvf & D3DFVF_DIFFUSE) != 0)
            size += 4;
        if ((fvf & D3DFVF_SPECULAR) != 0)
            size += 4;
        return size;
    }

    int FvfNormalSize(unsigned long fvf)
    {
        return ((fvf & D3DFVF_NORMAL) != 0) ? 0xC : 0;
    }

    int FvfTexSize(unsigned long fvf)
    {
        int size = 0;
        unsigned long count = (fvf >> 8) & 0xF;
        unsigned long shift = 16;
        while (count != 0)
        {
            const unsigned long lane = (fvf >> (shift & 31)) & 3;
            if (lane == D3DFVF_TEXTUREFORMAT2)
                size += 8;
            else if (lane == D3DFVF_TEXTUREFORMAT3)
                size += 0xC;
            else if (lane == D3DFVF_TEXTUREFORMAT4)
                size += 0x10;
            else
                size += 4;
            shift += 2;
            count -= 1;
        }
        return size;
    }

    int FvfStride(unsigned long fvf)
    {
        return FvfXyzSize(fvf) + FvfNormalSize(fvf) + FvfColorSize(fvf) + FvfTexSize(fvf);
    }

    unsigned long NomadLockFvf(unsigned long stage)
    {
        if ((long)(stage) > 1)
            return D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX2;
        if ((long)(stage) > 0)
            return D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
        return D3DFVF_XYZ | D3DFVF_DIFFUSE;
    }

    double NomadFadeFromValue(float value)
    {
        // Retail stores a float but keeps the original subtraction on the FPU stack.
        const double wideDelta = 1.0 - (double)(value);
        const float delta = (float)(wideDelta);
        double curve;
        // Unordered skips the zero branch and takes the polynomial.
        if (wideDelta < 0.0)
            curve = 0.0;
        else if (delta >= 1.0f)
            curve = 1.0;
        else
            curve = ((3.0 - 2.0 * (double)(delta)) * delta) * delta;
        return 1.0 - curve;
    }

    char* NomadLockDest(const VertexMemoryLock* lockOut)
    {
        return (char*)(lockOut->vertices);
    }

    Genresult RpDrawIndexed(IRPDraw* rpDraw, unsigned long prim, unsigned long start, unsigned long count,
                            const void* indices, unsigned long indexSpan)
    {
        return rpDraw->DrawIndexedPrimitive(
            prim, (unsigned int)(start), (unsigned int)(count),
            (unsigned int)((unsigned long)(indices)),
            (unsigned int)(indexSpan));
    }

    void NomadComposeViewWorld(const Transform* world, const Transform* view, Transform* out) // FUN_066f9500
    {
        if (g_NomadMath == nullptr)
            g_NomadMath = FlmCreateMathEngine();
        Transform combined;
        g_NomadMath->MulTransform(combined, *view, *world);
        *out = combined;
    }

    void NomadInverseLight(const Transform* world, const Transform* view, Vector* outLight)
    {
        float combined[12];
        NomadComposeViewWorld(world, view, reinterpret_cast<Transform*>(combined));
        // Retail re-reads the cache after MulTransform, independently of its helper.
        if (g_NomadMath == nullptr)
            g_NomadMath = FlmCreateMathEngine();
        const Vector minusZ = {0.0f, 0.0f, -1.0f};
        g_NomadMath->InverseRotate(*outLight, *reinterpret_cast<const Transform*>(combined), minusZ);
    }

    // LAB_066f95b0 / FUN_066f95c0. The two default texture cursors start with stride 8.
    struct NomadCursor
    {
        char* pointer;
        unsigned long stride;

        NomadCursor() : pointer(nullptr), stride(8) {}
        NomadCursor(char* inPointer, unsigned long inStride)
            : pointer(inPointer), stride(inStride) {}
        ~NomadCursor()
        {
            pointer = nullptr;
            stride = 0;
        }
    };

    void NomadWriteVert(NomadCursor& positionOut, NomadCursor& colorOut,
                        NomadCursor* textureOut, unsigned long index,
                        const unsigned long& stage, unsigned long color, float phase,
                        const float* position, const float* normal, const Vector* light,
                        const unsigned char* uvBase, const unsigned long* uvIndex, unsigned long uvStride, bool indexed)
    {
        // DWORD copies preserve all position/UV bit patterns; neither path copies normals.
        const unsigned long* positionWords = (const unsigned long*)(position);
        unsigned long* destPosition = (unsigned long*)(positionOut.pointer);
        destPosition[0] = positionWords[0];
        destPosition[1] = positionWords[1];
        destPosition[2] = positionWords[2];
        const float normalX = normal[0];
        const float normalY = normal[1];
        const float normalZ = normal[2];
        *(unsigned long*)(colorOut.pointer) = color;
        // Summation order Z, Y, then X, on the x87 stack.
        const double zy = (double)(light->z) * normalZ +
                          (double)(light->y) * normalY;
        const double lit = ((zy + (double)(light->x) * normalX) + 1.0) * NOMAD_HALF;
        if ((long)(stage) > 1)
        {
            const unsigned long uvOffset = indexed ? uvIndex[index] * uvStride : index * uvStride;
            const unsigned long* sourceUV = (const unsigned long*)(uvBase + uvOffset);
            unsigned long* destUV = (unsigned long*)(textureOut[0].pointer + index * textureOut[0].stride);
            destUV[0] = sourceUV[0];
            destUV[1] = sourceUV[1];
        }
        // Re-read the owner's field as in both loops; generated coordinates occupy the last lane.
        const long generatedStage = (long)(stage);
        if (generatedStage > 0)
        {
            NomadCursor& generated = textureOut[generatedStage - 1];
            float* uv = (float*)(generated.pointer + index * generated.stride);
            uv[0] = (float)(lit);
            uv[1] = phase;
        }
        positionOut.pointer += positionOut.stride;
        colorOut.pointer += colorOut.stride;
    }

    void NomadCopyMesh(const RpVertexSrcDesc* mesh, unsigned long start, unsigned long count,
                       NomadCursor& positionOut, NomadCursor& colorOut, NomadCursor* textureOut,
                       const unsigned long& stage, unsigned long color, float phase, const Vector* light)
    {
        if ((mesh->flags & RP_VERTEX_SRC_INDEXED) != 0)
        {
            const unsigned long posStride = mesh->position.stride;
            const unsigned char* posBase = mesh->position.base;
            const unsigned long nrmStride = mesh->normal.stride;
            const unsigned char* nrmBase = mesh->normal.base;
            const unsigned long* posIndex = mesh->position.indexArray + start;
            const unsigned long* nrmIndex = mesh->normal.indexArray + start;
            const unsigned long* uvIndex = mesh->tex[0].indexArray + start;
            const unsigned long uvStride = mesh->tex[0].stride;
            const unsigned char* uvBase = mesh->tex[0].base;
            for (unsigned long index = 0; index < count; ++index)
            {
                const float* position = (const float*)(posBase + posIndex[index] * posStride);
                const float* normal = (const float*)(nrmBase + nrmIndex[index] * nrmStride);
                NomadWriteVert(positionOut, colorOut, textureOut, index, stage, color, phase,
                               position, normal, light, uvBase, uvIndex, uvStride, true);
            }
            return;
        }

        const unsigned long srcFvf = mesh->srcFvf;
        const unsigned long srcStride = (unsigned long)(FvfStride(srcFvf));
        const unsigned long offset = start * srcStride;
        const unsigned char* posBase = mesh->position.base + offset;
        const unsigned char* nrmBase = mesh->normal.base + offset;
        const unsigned char* uvBase = mesh->tex[0].base + offset;
        for (unsigned long index = 0; index < count; ++index)
        {
            const float* position = (const float*)(posBase + index * srcStride);
            const float* normal = (const float*)(nrmBase + index * srcStride);
            NomadWriteVert(positionOut, colorOut, textureOut, index, stage, color, phase,
                           position, normal, light, uvBase, nullptr, srcStride, false);
        }
    }

    // FUN_066f3080: restore the saved value through the stored pipeline.
    // Active marks the retail EH lifetime, not whether GetRenderState succeeded; each
    // state becomes armed after its Set call (retail unwind states 3 and 4 in Nomad).
    struct FlmRenderStateRestore
    {
        IRenderPipeline* m_Pipeline;
        D3DRENDERSTATETYPE m_State;
        int m_SavedValue;
        bool m_Active;

        FlmRenderStateRestore(IRenderPipeline* inPipeline, D3DRENDERSTATETYPE inState)
            : m_Pipeline(inPipeline), m_State(inState), m_Active(false)
        {
            m_Pipeline->GetRenderState(m_State, &m_SavedValue);
        }
        void Restore()
        {
            m_Active = false;
            m_Pipeline->SetRenderState(m_State, m_SavedValue);
        }
        ~FlmRenderStateRestore() noexcept(false)
        {
            if (m_Active)
                Restore();
        }
    };

    // Resolve the root instance before looking up its fade value.
    float FlmRootInstanceValue(MaterialSubmitContext* context, float defaultValue)
    {
        if (context == nullptr)
            return defaultValue;

        const int instanceID =
            (int)((intptr_t)(*(void**)(context)));
        int rootID = instanceID;
        if (g_FlmEngineOuter != nullptr)
        {
            InstanceIndex root = g_FlmEngineOuter->GetInstanceRoot(
                (intptr_t)(instanceID));
            rootID = (int)((intptr_t)(root));
        }

        void* found = nullptr;
        if (!FlmLookupIDValue(rootID, &found))
            return defaultValue;

        return BitCast<float>((unsigned long)((intptr_t)(found)));
    }

    // 066f8c84: the engine is captured before the root lookup; a non-null Context always
    // calls slot 49 (GetInstanceRelative), result unused.
    float NomadFadeLookup(MaterialSubmitContext* context)
    {
        IEngine* engine = g_FlmEngineOuter;
        const float value = FlmRootInstanceValue(context, 1.0f);
        if (context != nullptr)
        {
            MaterialSubmitContext* raw = context;
            engine->GetInstanceRelative(raw->inst);
        }
        return value;
    }

    Genresult SubmitNomadGeometry(const unsigned char& secondTexture, const float& elapsed,
                          const unsigned long& stage, IVertexBufferManager* const& vbMgr,
                          IRenderPipeline* const& pipeline, MaterialSubmitContext* context,
                          unsigned long prim, unsigned long start, unsigned long count,
                          unsigned long ibStart, unsigned long indexSpan)
    {
        const double fade = NomadFadeFromValue(NomadFadeLookup(context));
        MaterialSubmitContext* submit = context;
        unsigned long color;
        float phase;
        if (secondTexture == 0)
        {
            const int byte = (int)((fade * NOMAD_HALF) * NOMAD_COLOR_SCALE);
            color = ((unsigned long)(byte) << 24) |
                    ((long)(stage) > 0 ? NOMAD_COLOR_HI : NOMAD_COLOR_LO);
            phase = 1.0f;
        }
        else
        {
            const int byte = (int)(fade * NOMAD_COLOR_SCALE);
            color = ((unsigned long)(byte) << 24) | 0x00ffffff;
            // _CIfmod receives ST1=Elapsed, ST0=period; division stays wide until FSTP.
            phase = (float)(1.0 - std::fmod((double)(elapsed),
                (double)(NOMAD_PERIOD)) / NOMAD_PERIOD);
        }

        VertexMemoryLock lockOut;
        if (vbMgr->LockVertexMemory(
                NomadLockFvf(stage), count, &lockOut) < 0)
            return (Genresult)(-1);

        const unsigned long fvf = lockOut.listing.fvf;
        const unsigned long stride = (unsigned long)(FvfStride(fvf));
        const unsigned long colorOffset = (unsigned long)(FvfXyzSize(fvf) + FvfNormalSize(fvf));
        const unsigned long textureOffset = colorOffset + (unsigned long)(FvfColorSize(fvf));
        char* vertices = NomadLockDest(&lockOut);
        NomadCursor positionOut(vertices, stride);
        NomadCursor colorOut(vertices + colorOffset, stride);
        NomadCursor textureOut[2];
        textureOut[0].pointer = vertices + textureOffset;
        textureOut[0].stride = stride;
        textureOut[1].pointer = vertices + textureOffset + 8;
        textureOut[1].stride = stride;
        Vector light;
        NomadInverseLight(submit->world, submit->view, &light);
        NomadCopyMesh(submit->sourceVertices, start, count, positionOut, colorOut, textureOut, stage, color, phase, &light);
        vbMgr->UnlockVertexMemory(&lockOut);

        FlmRenderStateRestore depthWrite(pipeline, D3DRS_ZWRITEENABLE);
        depthWrite.m_Pipeline->SetRenderState(depthWrite.m_State, FALSE);
        depthWrite.m_Active = true;
        FlmRenderStateRestore cullMode(pipeline, D3DRS_CULLMODE);
        cullMode.m_Pipeline->SetRenderState(cullMode.m_State, D3DCULL_NONE);
        cullMode.m_Active = true;
        pipeline->DrawIndexedPrimitiveVB(prim, lockOut.listing.vertexBuffer, lockOut.listing.baseVertex,
                                        count, submit->indices + ibStart, indexSpan, 0);
        cullMode.Restore();
        depthWrite.Restore();
        return GR_OK;
    }

    // Lock, copy through the vertex manager, unlock, then draw with the granted buffer offset.
    Genresult FlmFillMeshAndDraw(IRenderPipeline* pipeline, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                                unsigned long prim, unsigned long start, unsigned long count,
                                unsigned long ibStart, unsigned long indexSpan, unsigned long /*Flags*/)
    {
        // 066f60d0: all pointers required, and lock/draw results pass through.
        MaterialSubmitContext* submit = context;
        IVertexBufferManager* manager = vbMgr;
        const unsigned long requestedFvf =
            submit->sourceVertices->srcFvf;
        VertexMemoryLock lockOut;
        const Genresult result = manager->LockVertexMemory(requestedFvf, count, &lockOut);
        if (result < 0)
            return result;

        const unsigned long grantedFvf = lockOut.listing.fvf;
        unsigned long textureBytes = 0;
        unsigned long textureCount = (grantedFvf >> 8) & 0xf;
        unsigned long shift = 16;
        while (textureCount != 0)
        {
            // x86 masks the shift count to five bits.
            const unsigned long lane = (grantedFvf >> (shift & 31)) & 3;
            if (lane == D3DFVF_TEXTUREFORMAT2)
                textureBytes += 8;
            else if (lane == D3DFVF_TEXTUREFORMAT3)
                textureBytes += 12;
            else if (lane == D3DFVF_TEXTUREFORMAT4)
                textureBytes += 16;
            else
                textureBytes += 4;
            shift += 2;
            --textureCount;
        }
        const unsigned long stride = (unsigned long)(FvfXyzSize(grantedFvf) +
            FvfNormalSize(grantedFvf) + FvfColorSize(grantedFvf)) + textureBytes;
        void* destBase = (void*)((uintptr_t)(lockOut.vertices) -
            stride * start);
        manager->CopyVertexData(destBase, grantedFvf, submit->sourceVertices,
            start, count);
        manager->UnlockVertexMemory(&lockOut);
        void* indices = (void*)((uintptr_t)(submit->indices) +
            ibStart * 2);
        return pipeline->DrawIndexedPrimitiveVB(prim, lockOut.listing.vertexBuffer, lockOut.listing.baseVertex,
            count, indices, indexSpan, 0);
    }

    // Try the direct draw and existing vertex listing before copying vertices.
    Genresult FlmMeshDrawPass(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                              unsigned long prim, unsigned long start, unsigned long count,
                              unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
    {
        MaterialSubmitContext* submit = context;
        if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
        {
            const uintptr_t ibBase = submit->ibScratch->bias;
            const Genresult result = RpDrawIndexed(rpDraw, prim, start, count,
                (const void*)(ibBase + ibStart), indexSpan);
            if (result >= 0)
                return result;
        }

        // Every listing explicitly discards a failed RpDraw result here.
        Genresult result = (Genresult)(-1);
        if (submit->vbListing != nullptr)
        {
            const VBListing* listing = submit->vbListing;
            result = pipeline->DrawIndexedPrimitiveVB(prim, listing->vertexBuffer,
                listing->baseVertex + start, count,
                (void*)((uintptr_t)(submit->indices) + ibStart * 2),
                indexSpan, 0);
        }
        if (result >= 0 || submit->sourceVertices == nullptr || count == 0 || indexSpan == 0)
            return result;
        return FlmFillMeshAndDraw(pipeline, vbMgr, context, prim, start, count, ibStart,
                                 indexSpan, flags);
    }

    // Restore the shared material render-state table after the draw.
    const unsigned long g_EnvGlassDrawTailRs[] = {
        D3DRS_LIGHTING, TRUE, D3DRS_SPECULARENABLE, FALSE, D3DRS_ALPHABLENDENABLE, TRUE,
        D3DRS_SRCBLEND, D3DBLEND_SRCALPHA, D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA, 0};

    // FUN_066f9ea0: normal and EH paths restore 0x17 before 0x0e.
    Genresult SubmitPlanetWaterGeometry(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                                unsigned long prim, unsigned long start, unsigned long count,
                                unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
    {
        FlmRenderStateRestore depthWrite(pipeline, D3DRS_ZWRITEENABLE);
        pipeline->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        depthWrite.m_Active = true;
        FlmRenderStateRestore depthFunction(pipeline, D3DRS_ZFUNC);
        pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        depthFunction.m_Active = true;
        const Genresult result = FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start,
                                                count, ibStart, indexSpan, flags);
        depthFunction.Restore();
        depthWrite.Restore();
        return result;
    }

    // LAB_066f3370: same draw core, with inline granted-FVF fill in retail.
    // FlmFillMeshAndDraw preserves that complete calculation and call sequence.
    Genresult SubmitRpDrawGeometry(IRPDraw* rpDraw, IRenderPipeline* pipeline, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                                 unsigned long prim, unsigned long start, unsigned long count,
                                 unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
    {
        return FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start, count, ibStart,
                              indexSpan, flags);
    }

    // LAB_06700260: both initial gates return zero before reading Context.
    // Enabled HUDAnim then uses the complete shared granted-FVF draw sequence.
    Genresult SubmitHUDAnimatedGeometry(unsigned long hudAnimFlag, IRPDraw* rpDraw, IRenderPipeline* pipeline,
                            IVertexBufferManager* vbMgr, MaterialSubmitContext* context, unsigned long prim, unsigned long start,
                            unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                            unsigned long flags)
    {
        if (hudAnimFlag == 0 || (flags & MATERIAL_SUBMIT_USE_BUFFERS) == 0)
            return GR_OK;
        return FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start, count, ibStart,
                              indexSpan, flags);
    }

    // Wire drawing queries the shared IMesh and IVMeshWire interfaces.

    // Reject near-degenerate edges; Wire2 offsets duplicate points by the half-width.
    const double WIRE_EDGE_DEGENERATE_THRESHOLD = 0.1;
    const float WIRE_EDGE_QUAD_HALF_OFFSET = 0.005f;

    // Stat counters of the two IMesh edge-draw paths (DAT_067045c8/cc Wire, DAT_067045d4/d8
    // Wire2). No reader in this DLL.
    unsigned long g_WireLockFailCount = 0;
    unsigned long g_WireDrawAttemptCount = 0;
    unsigned long g_Wire2LockFailCount = 0;
    unsigned long g_Wire2DrawAttemptCount = 0;

    // Both listings: select current group, retry zero on any nonzero result.
    // The caller owns the QI pointer before the call, including negative QI outputs.
    bool MeshSelectAndAdvanceCursor(IMesh* mesh, unsigned long* cursor)
    {
        if (mesh->OpenFaceGroup((int)(*cursor), MESH_OPEN_READ) != 0)
        {
            *cursor = 0;
            if (mesh->OpenFaceGroup(0, MESH_OPEN_READ) < 0)
                return false;
        }
        ++*cursor;
        return true;
    }

    struct MeshEdgeArrays
    {
        float* values;
        unsigned short* valueIndices;
        float* positions;
        unsigned short* positionIndices;
        unsigned long indexCount;
    };

    // Fetch color/value and position channel arrays and their independent indices.
    void MeshFetchEdgeArrays(IMesh* mesh, MeshEdgeArrays& arrays)
    {
        void* unusedB;
        void* unusedC;
        void* unusedD;
        void* unusedCount;
        void* indexCount;
        mesh->GetFaceGroupData(MESH_CHANNEL_EDGE_ANGLES, (void**)(&arrays.values),
            &unusedB, &unusedC, &unusedD);
        mesh->GetFaceGroupIndices(MESH_CHANNEL_EDGE_ANGLES, (void**)(&arrays.valueIndices), &unusedCount);
        mesh->GetFaceGroupData(MESH_CHANNEL_EDGE_INDICES, (void**)(&arrays.positions),
            &unusedB, &unusedC, &unusedD);
        mesh->GetFaceGroupIndices(MESH_CHANNEL_EDGE_INDICES, (void**)(&arrays.positionIndices), &indexCount);
        arrays.indexCount = (unsigned long)((uintptr_t)(indexCount));
    }

    void MeshFinalizeIteration(IMesh* mesh)
    {
        mesh->UnlockFaceGroupChannels();
        mesh->CloseFaceGroupChannels();
        mesh->CloseFaceGroup();
    }

    // Slot18 is a status, only -8 has a special branch. Count comes from Slot24(80).
    // Each accepted edge emits two vertices in 066fb540, twelve in 066fc150.
    Genresult WireDrawEdges(IRenderPipeline* pipeline, IVertexBufferManager* vertexBufferManager,
                           IMesh* mesh, const unsigned long& color0, const unsigned long& color1, bool wire2)
    {
        if (mesh->OpenFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES | MESH_CHANNEL_EDGE_ANGLES) == -8)
        {
            mesh->CloseFaceGroup();
            return GR_OK;
        }
        mesh->LockFaceGroupChannels(MESH_CHANNEL_EDGE_INDICES | MESH_CHANNEL_EDGE_ANGLES);
        MeshEdgeArrays arrays;
        MeshFetchEdgeArrays(mesh, arrays);
        VertexMemoryLock lockOut;
        IVertexBufferManager* manager = vertexBufferManager;
        const unsigned long reservationCount = wire2 ? arrays.indexCount * 6 : arrays.indexCount;
        if (manager->LockVertexMemory(D3DFVF_XYZ | D3DFVF_DIFFUSE, reservationCount, &lockOut) >= 0)
        {
            const unsigned long stride = (unsigned long)(FvfStride(lockOut.listing.fvf));
            const unsigned long colorOffset = (unsigned long)(
                FvfXyzSize(lockOut.listing.fvf) + FvfNormalSize(lockOut.listing.fvf));
            unsigned char* dest = (unsigned char*)(lockOut.vertices);
            unsigned long validVertexCount = 0;
            for (unsigned long edge = 0; edge < (arrays.indexCount >> 1); ++edge)
            {
                // Exits for less/equal; unordered falls through and draws.
                if ((double)(arrays.values[arrays.valueIndices[edge]]) <=
                    WIRE_EDGE_DEGENERATE_THRESHOLD)
                    break;
                if (!wire2)
                {
                    for (unsigned long endpoint = 0; endpoint < 2; ++endpoint)
                    {
                        const unsigned short index = arrays.positionIndices[edge * 2 + endpoint];
                        std::memcpy(dest, arrays.positions + (unsigned long)(index) * 3,
                            3 * sizeof(float));
                        *(unsigned long*)(dest + colorOffset) = color0;
                        dest += stride;
                        ++validVertexCount;
                    }
                }
                else
                {
                    // Emit four triangles from original and offset endpoints.
                    const unsigned long endpoints[12] = {0, 1, 1, 0, 0, 1, 0, 1, 1, 0, 0, 1};
                    const unsigned char colorSelectors[12] = {0, 0, 1, 0, 1, 1, 0, 0, 1, 0, 1, 1};
                    const signed char offsets[12] = {0, 0, -1, 0, -1, -1, 0, 0, 1, 0, 1, 1};
                    for (unsigned long slot = 0; slot < 12; ++slot)
                    {
                        const unsigned short index = arrays.positionIndices[edge * 2 + endpoints[slot]];
                        std::memcpy(dest, arrays.positions + (unsigned long)(index) * 3,
                            3 * sizeof(float));
                        *(unsigned long*)(dest + colorOffset) =
                            colorSelectors[slot] == 0 ? color0 : color1;
                        if (offsets[slot] != 0)
                        {
                            float* position = (float*)(dest);
                            const double offset = (double)(WIRE_EDGE_QUAD_HALF_OFFSET);
                            if (offsets[slot] < 0)
                            {
                                position[0] = (float)((double)(position[0]) - offset);
                                position[1] = (float)((double)(position[1]) - offset);
                            }
                            else
                            {
                                position[0] = (float)((double)(position[0]) + offset);
                                position[1] = (float)((double)(position[1]) + offset);
                            }
                        }
                        dest += stride;
                        ++validVertexCount;
                    }
                }
            }
            manager->UnlockVertexMemory(&lockOut);
            if (validVertexCount > 0)
                PipelineDrawPrimitiveVB(pipeline, wire2 ? D3DPT_TRIANGLELIST : D3DPT_LINELIST, lockOut.listing.vertexBuffer,
                    lockOut.listing.baseVertex, validVertexCount, nullptr);
            if (wire2)
                ++g_Wire2DrawAttemptCount;
            else
                ++g_WireDrawAttemptCount;
        }
        else if (wire2)
        {
            ++g_Wire2LockFailCount;
        }
        else
        {
            ++g_WireLockFailCount;
        }
        MeshFinalizeIteration(mesh);
        return GR_OK;
    }

    struct ScopedWireRenderState
    {
        IRenderPipeline* pipeline;
        D3DRENDERSTATETYPE state;
        unsigned long value;
        ScopedWireRenderState(IRenderPipeline* inPipeline, D3DRENDERSTATETYPE inState, unsigned long inValue)
            : pipeline(inPipeline), state(inState)
        {
            PipelineGetRenderState(pipeline, state, &value);
            PipelineSetRenderState(pipeline, state, inValue);
        }
        ~ScopedWireRenderState() noexcept(false)
        {
            PipelineSetRenderState(pipeline, state, value);
        }
    };

    // 066fb540: mandatory Context, optional mesh/count/engine gates.
    // QI owners and state savers unwind in reverse construction order.
    Genresult SubmitWireGeometry(const unsigned long& wireColor, IRenderPipeline* pipeline, IVertexBufferManager* vertexBufferManager,
                        unsigned long* groupCursor, MaterialSubmitContext* context, unsigned long startArg,
                        unsigned long countArg, unsigned long indexSpanArg)
    {
        MaterialSubmitContext* submit = context;
        if (submit->sourceVertices == nullptr || countArg == 0 || indexSpanArg == 0 || g_FlmEngineOuter == nullptr)
            return (Genresult)(-1);
        ScopedComponentReference wireReference;
        IEngine* engine = g_FlmEngineOuter;
        if (engine->QueryInstance(submit->inst, Iids::g_VMeshWire, &wireReference.object) >= 0)
        {
            if (startArg == 0)
            {
                ScopedWireRenderState lighting(pipeline, D3DRS_LIGHTING, TRUE);
                ScopedWireRenderState color(pipeline, D3DRS_AMBIENT, wireColor);
                (static_cast<IVMeshWire*>(wireReference.object))->Draw();
            }
            return GR_OK;
        }
        ScopedComponentReference meshReference;
        if (engine->QueryInstance(submit->inst, Iids::g_Mesh, &meshReference.object) < 0)
            return (Genresult)(-1);
        IMesh* mesh = static_cast<IMesh*>(meshReference.object);
        if (!MeshSelectAndAdvanceCursor(mesh, groupCursor))
            return GR_OK;
        return WireDrawEdges(pipeline, vertexBufferManager, mesh, wireColor, 0, false);
    }

    // 066fc150: only IMesh QI, same status/cursor cleanup, twelve output vertices per edge.
    Genresult SubmitWire2Geometry(const unsigned long& colorFromP0, const unsigned long& colorFromP1, IRenderPipeline* pipeline,
                         IVertexBufferManager* vertexBufferManager, unsigned long* groupCursor, MaterialSubmitContext* context,
                         unsigned long countArg, unsigned long indexSpanArg)
    {
        MaterialSubmitContext* submit = context;
        if (submit->sourceVertices == nullptr || countArg == 0 || indexSpanArg == 0 || g_FlmEngineOuter == nullptr)
            return (Genresult)(-1);
        ScopedComponentReference meshReference;
        IEngine* engine = g_FlmEngineOuter;
        if (engine->QueryInstance(submit->inst, Iids::g_Mesh, &meshReference.object) < 0)
            return (Genresult)(-1);
        IMesh* mesh = static_cast<IMesh*>(meshReference.object);
        if (!MeshSelectAndAdvanceCursor(mesh, groupCursor))
            return GR_OK;
        return WireDrawEdges(pipeline, vertexBufferManager, mesh, colorFromP0, colorFromP1, true);
    }

    // LAB_066f5dc0: Candidate forwarding or two passes. The resolved handle
    // is borrowed by reference because retail reloads it after draw/query calls.
    Genresult SubmitEnvMapGeometry(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr,
                              unsigned long envMapFlag, const unsigned long& envMapResolvedHandle,
                              MaterialSubmitContext* context, unsigned long prim, unsigned long start, unsigned long count,
                              unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
    {
        MaterialSubmitContext* submit = context;
        // 066f5dc7: Context is mandatory; Candidate has the actual null branch.
        if (submit->replacedMaterial == nullptr)
            return (Genresult)(-1);
        if (envMapFlag == 0)
            return submit->replacedMaterial->Submit(context, prim, start, count,
                                                                      ibStart, indexSpan, flags);

        pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
        const Genresult pass1 = FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start,
                                               count, ibStart, indexSpan, flags);
        pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_CW);
        // The retail common tail returns Count even on a failed first pass.
        if (pass1 < 0)
            return (Genresult)(count);

        if (envMapResolvedHandle != 0)
        {
            unsigned long stage = 0;
            int probe = 1;
            pipeline->GetTextureStageState(0, 1, &probe);
            if (probe != 1)
            {
                stage = 1;
                pipeline->GetTextureStageState(1, 1, &probe);
            }
            // HRESULT is ignored, and a failed query can retain Probe's seed.
            if (probe == 1)
            {
                PipelineApplyTssTable(pipeline, stage, g_EnvMapTss0);
                PipelineApplyTssTable(pipeline, stage + 1, g_EnvMapTss1);
                pipeline->SetTextureStageTexture((int)(stage), (void*)(envMapResolvedHandle));
                pipeline->SetTextureStageState((int)(stage), D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR);
                pipeline->SetRenderState(D3DRS_LOCALVIEWER, TRUE);
                pipeline->SetRenderState(D3DRS_NORMALIZENORMALS, TRUE);
            }
        }
        PipelineApplyRsTable(pipeline, g_EnvGlassDrawTailRs);
        FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start, count, ibStart, indexSpan,
                        flags);
        return (Genresult)(count);
    }

    // 066f6b40: engine/userdata may be null, Context and material are mandatory.
    Genresult SubmitExclusionGeometry(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                                 unsigned long primArg, unsigned long startArg, unsigned long countArg,
                                 unsigned long ibStartArg, unsigned long indexSpanArg, unsigned long flagsArg,
                                 float* materialBlock)
    {
        const unsigned long prim = primArg;
        const unsigned long start = startArg;
        const unsigned long count = countArg;
        const unsigned long ibStart = ibStartArg;
        const unsigned long indexSpan = indexSpanArg;
        const unsigned long flags = flagsArg;

        unsigned long old8B = 0;
        PipelineGetRenderState(pipeline, D3DRS_AMBIENT, &old8B);
        PipelineSetRenderState(pipeline, D3DRS_AMBIENT, (unsigned long)(-1));

        if (g_FlmEngineOuter != nullptr)
        {
            MaterialSubmitContext* submit = context;
            void* result = g_FlmEngineOuter->GetInstanceUserData(submit->inst);
            if (result != nullptr)
            {
                const unsigned char* bytes = (const unsigned char*)(result);
                std::memcpy(&materialBlock[3], bytes + 0x10, sizeof(float));
                std::memcpy(&materialBlock[4], bytes, 3 * sizeof(float));
            }
        }

        SetMaterialBlock(pipeline, materialBlock);

        FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start, count, ibStart, indexSpan,
                        flags);

        PipelineSetRenderState(pipeline, D3DRS_AMBIENT, old8B);
        return GR_OK;
    }

    // Glass-family draw path shares the same argument contract.
    Genresult SubmitGlassGeometry(IRenderPipeline* pipeline, IRPDraw* rpDraw, IVertexBufferManager* vbMgr, MaterialSubmitContext* context,
                             unsigned long primArg, unsigned long startArg, unsigned long countArg, unsigned long ibStartArg,
                             unsigned long indexSpanArg, unsigned long flagsArg)
    {
        const unsigned long prim = primArg;
        const unsigned long start = startArg;
        const unsigned long count = countArg;
        const unsigned long ibStart = ibStartArg;
        const unsigned long indexSpan = indexSpanArg;
        const unsigned long flags = flagsArg;

        PipelineSetRenderState(pipeline, D3DRS_CULLMODE, D3DCULL_CCW);
        const Genresult pass1 = FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start,
                                                count, ibStart, indexSpan, flags);
        PipelineSetRenderState(pipeline, D3DRS_CULLMODE, D3DCULL_CW);
        if (pass1 < 0)
            return pass1;

        PipelineApplyRsTable(pipeline, g_EnvGlassDrawTailRs);

        return FlmMeshDrawPass(pipeline, rpDraw, vbMgr, context, prim, start, count, ibStart,
                              indexSpan, flags);
    }
}

CMaterialImpl::CMaterialImpl()
    : m_Pipeline(nullptr),
      m_TextureLibrary(nullptr),
      m_VertexBufferManager(nullptr),
      m_RpDraw(nullptr),
      m_InstanceName(nullptr),
      m_TextureBlock(nullptr),
      m_TextureVerifyCount(0),
      m_AlphaBlend(0),
      m_OneBitAlpha(0)
{
    for (int index = 0; index < 17; ++index)
        m_MaterialBlock[index] = 0.0f;
    m_MaterialBlock[0] = 1.0f;
    m_MaterialBlock[5] = 1.0f;
    m_MaterialBlock[10] = 1.0f;
}

// The Colorize (066f45bd), Wire (066fafc1), Wire2 (066fbc51), Shadow, EngineGlow (066f529b) and
// HUDAnim (066ffa98) factories clear all 17 words, then seed only Diffuse and Ambient RGBA to
// white.
void CMaterialImpl::SeedWhiteMaterialBlock()
{
    for (int index = 0; index < 17; ++index)
        m_MaterialBlock[index] = index < 8 ? 1.0f : 0.0f;
}

CBackdropMaterial::CBackdropMaterial() : m_Backdrop(0), m_BackdropNameMatchCopy(0) {}

CColorizeMaterial::CColorizeMaterial() : m_ColorizeExtraW(0.0f), m_ColorizeOptionsFlags(0)
{
    SeedWhiteMaterialBlock();
}

CEngineGlowMaterial::CEngineGlowMaterial() : m_Unread68(0), Pad6C_(0)
{
    SeedWhiteMaterialBlock();
}

CEnvMapMaterial::CEnvMapMaterial()
    : m_EnvMapTextureRecord(0), m_EnvMapFlag(0), m_EnvMapResolvedHandle(0), m_EnvMapTexNameCRC(0)
{
}

CExclusionZoneMaterial::CExclusionZoneMaterial() : m_Unread68(0) {}

CNomadMaterial::CNomadMaterial()
    : m_NomadBendElapsed(0.0f),
      m_NomadElapsed(0.0f),
      Pad70_(0),
      m_NomadRegular(0),
      m_SecondTexture(0),
      m_StageCounter(0)
{
    for (int index = 0; index < 3; ++index)
        m_NomadDiffuseColor[index] = 0.0f;
}

CPlanetWaterMaterial::CPlanetWaterMaterial() : m_MatAnim(nullptr) {}

CShadowMaterial::CShadowMaterial()
    : m_ShadowLayerCount(0),
      m_ShadowTextureLibrary(nullptr),
      m_ShadowResolvedHandle(0),
      m_ShadowTextureRecord(nullptr),
      m_ShadowTextureInitialized(false)
{
    SeedWhiteMaterialBlock();
}

CWireMaterial::CWireMaterial()
    : m_WireColorR(0.0f), m_WireColorG(0.0f), m_WireColorB(0.0f), m_WireColorA(0.0f), m_WireColorARGB(0),
      m_WireGroupIndex(0)
{
    SeedWhiteMaterialBlock();
}

CWire2Material::CWire2Material()
    : m_WireColorR(0.0f), m_WireColorG(0.0f), m_WireColorB(0.0f), m_WireColorA(0.0f), m_WireColorARGB(0),
      m_WireColorRGB555(0), m_WireGroupIndex(0)
{
    SeedWhiteMaterialBlock();
}

CHUDAnimMaterial::CHUDAnimMaterial() : m_MatAnim(nullptr), m_HUDAnimFlag(0), m_MaterialLibrary(nullptr)
{
    SeedWhiteMaterialBlock();
}

// The base part is destroyed after the class's own destructor, also when that one throws
// (retail's unwind funclets 06700c30 / 06700d30 / 06700eb0 call 066f6ec0 for the same reason).
CMaterialImpl::~CMaterialImpl() noexcept(false)
{
    ReleaseMaterialResources();
}

CShadowMaterial::~CShadowMaterial() noexcept(false)
{
    // 066faad0.
    if (m_ShadowTextureRecord != nullptr)
    {
        m_ShadowTextureLibrary->ReleaseTextureRecord(m_ShadowTextureRecord);
        m_ShadowResolvedHandle = 0;
        m_ShadowTextureRecord = nullptr;
    }
}

CPlanetWaterMaterial::~CPlanetWaterMaterial() noexcept(false)
{
    // 066fa160.
    if (m_MatAnim != nullptr)
    {
        m_MatAnim->Release();
        m_MatAnim = nullptr;
    }
}

CEnvMapMaterial::~CEnvMapMaterial() noexcept(false)
{
    // FUN_066f6450: the separately retained texture is released before the base teardown.
    if (m_TextureLibrary != nullptr && m_EnvMapTextureRecord != 0)
    {
        m_TextureLibrary->ReleaseTextureRecord(
            (void*)(m_EnvMapTextureRecord));
    }
    m_EnvMapTextureRecord = 0;
    m_EnvMapTexNameCRC = 0;
}

CHUDAnimMaterial::~CHUDAnimMaterial() noexcept(false)
{
    // 06700590.
    if (m_MatAnim != nullptr)
    {
        m_MatAnim->Release();
        m_MatAnim = nullptr;
    }
}

void CMaterialImpl::ReleaseMaterialResources()
{
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                               index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
        int* playbackGroupID = (int*)(entry + 4);
        if (*playbackGroupID != -1)
        {
            m_TextureLibrary->DecRefByID(*playbackGroupID);
            *playbackGroupID = -1;
        }
    }
    // 06700643 -> 0670071b: all groups are released before reverse element teardown.
    if (m_TextureBlock != nullptr)
    {
        for (unsigned long remaining = m_TextureVerifyCount; remaining != 0; --remaining)
        {
            unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                                   (remaining - 1) * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
            std::free(*(void**)(entry));
            *(void**)(entry) = nullptr;
        }
    }
    delete[] m_TextureBlock;
    m_TextureBlock = nullptr;
    m_TextureVerifyCount = 0;
    m_TextureLibrary = nullptr;
    m_Pipeline = nullptr;
    m_VertexBufferManager = nullptr;
    std::free(m_InstanceName); // 06700661: owned name, after texture-array destruction.
    m_InstanceName = nullptr;
}

Genresult DACOM_API CMaterialImpl::CInner::QueryInterface(const char* iid, void** out)
{
    // LAB_066f5830, map 06701980: one IMaterial face at offset zero, then null.
    if (std::strcmp(iid, Iids::g_Material) == 0)
    {
        IMaterial* face = m_Owner;
        face->AddRef(); // AddRef precedes publishing the output, and may call the outer.
        *out = face;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CMaterialImpl::CInner::AddRef()
{
    return ++m_RefCount;
}

unsigned long DACOM_API CMaterialImpl::CInner::Release()
{
    // LAB_066f5190: saturating decrement, reset before callback into owner teardown.
    if (m_RefCount != 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        if (m_Owner != nullptr)
            m_Owner->ScalarDeletingDestructor(1);
    }
    return remaining;
}

Genresult DACOM_API CMaterialImpl::Initialize(IDAComponent* outer)
{
    // FUN_066F1210 — QI then Release (container holds the objects).
    if (outer == nullptr)
        return GR_GENERIC;

    Genresult result = outer->QueryInterface(Iids::g_TextureLibraryA, (void**)(&m_TextureLibrary));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, g_ImplFile, 0xAD, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_ITextureLibrary\n");
        return GR_GENERIC;
    }
    m_TextureLibrary->Release();

    result = outer->QueryInterface(Iids::g_RenderPipeline8B, (void**)(&m_Pipeline));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, g_ImplFile, 0xB3, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IRenderPipeline\n");
        return GR_GENERIC;
    }
    m_Pipeline->Release();

    result = outer->QueryInterface(Iids::g_RPDraw, (void**)(&m_RpDraw));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, g_ImplFile, 0xB9, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IRPDraw\n");
        return GR_GENERIC;
    }
    m_RpDraw->Release();

    result = outer->QueryInterface(Iids::g_VertexBufferManager,
                                   (void**)(&m_VertexBufferManager));
    if (result < 0)
    {
        FlmFdump(FDUMP_TRACE1, g_ImplFile, 0xBF, "TRACE_1",
                 "IMaterialImpl: intitialize: this material requires IID_IVertexBufferManager\n");
        return GR_GENERIC;
    }
    m_VertexBufferManager->Release();

    void* paramBase = nullptr;
    const unsigned long paramCount = GetParameterTable(&paramBase);
    unsigned char* descriptors = (unsigned char*)(paramBase);
    m_TextureVerifyCount = 0;
    for (unsigned long index = 0; index < paramCount; ++index)
    {
        const unsigned char* entry = descriptors + index * FLM_PARAM_DESC_SIZE;
        if (*(const unsigned long*)(entry + 0x10) == 7)
            ++m_TextureVerifyCount;
    }
    if (m_TextureVerifyCount != 0)
    {
        const size_t wordCount = (size_t)(m_TextureVerifyCount) *
                                 (FLM_TEXTURE_VERIFY_ENTRY_SIZE / sizeof(unsigned long));
        m_TextureBlock = new unsigned long[wordCount];
        for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
        {
            unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                                   index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
            *(void**)(entry) = nullptr;
            *(int*)(entry + 4) = -1;
            *(unsigned long*)(entry + 8) = 0;
            *(unsigned long*)(entry + 0x1C) = 4;
            *(unsigned long*)(entry + 0x20) = 0;
            *(unsigned long*)(entry + 0x24) = 0;
            entry[0x28] = 0;
        }
    }
    for (unsigned long index = 0; index < paramCount; ++index)
    {
        unsigned char* entry = descriptors +
                               index * FLM_PARAM_DESC_SIZE;
        StoreParameterValue(index, entry, entry + 0x10);
    }

    return GR_OK;
}

Genresult DACOM_API CHUDAnimMaterial::Initialize(IDAComponent* outer)
{
    // LAB_066ffee0: common success, then QI/Release; its HRESULT is ignored.
    const Genresult result = CMaterialImpl::Initialize(outer);
    if (result != GR_OK)
        return result;
    outer->QueryInterface(Iids::g_MaterialLibrary, (void**)(&m_MaterialLibrary));
    m_MaterialLibrary->Release(); // The outer container owns the object.
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::LoadFromFileSystem(IFileSystem* fileSystem)
{
    // LAB_066f13e0: bit0 skips loading; failed mandatory (bit2) entries
    // report a diagnostic, while the loop and final success continue.
    void* base = nullptr;
    const unsigned long count = GetParameterTable(&base);
    for (unsigned long index = 0; index < count; ++index)
    {
        unsigned char* entry = (unsigned char*)(base) + index * FLM_PARAM_DESC_SIZE;
        if ((*entry & 1) != 0)
            continue;
        if (FlmLoadDeclaredParameter(this, fileSystem, entry, index) ||
            (*(const unsigned long*)(entry) & 4) == 0)
            continue;

        const char* instance = m_InstanceName != nullptr ? m_InstanceName : "(Unnamed)";
        const char* classObject = ClassName();
        const char* description = *(const char* const*)(entry + 8);
        char message[0x2000];
        FlmFormatMessage(message, "Unable to load parameter '%s' for '%s' (%s)\n",
                  description, instance, classObject);
        g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", g_ImplFile, 0xfd, message);
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::SaveProperties(IFileSystem* fileSystem)
{
    // LAB_066f14f0: save each descriptor with bit 0 clear. A failed write is
    // reported, but the loop continues and returns -1 after the last entry.
    void* base = nullptr;
    const unsigned long count = GetParameterTable(&base);

    Genresult result = GR_OK;
    for (unsigned long index = 0; index < count; ++index)
    {
        unsigned char* entry = (unsigned char*)(base) + index * FLM_PARAM_DESC_SIZE;
        if ((*entry & 1) != 0)
            continue;
        if (FlmSaveParameterToFileSystem(this, fileSystem, entry, index))
            continue;

        const char* instance = m_InstanceName != nullptr ? m_InstanceName : "(Unnamed)";
        const char* classObject = ClassName();
        const char* description = *(const char* const*)(entry + 8);
        char message[0x2000];
        FlmFormatMessage(message, "Unable to save parameter '%s' for '%s' (%s)\n",
                  description, instance, classObject);
        g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", g_ImplFile, 0x119, message);
        result = (Genresult)(-1);
    }
    return result;
}

Genresult DACOM_API CMaterialImpl::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // 066f15d0.
    Setup();
    Bind(nullptr);
    const Genresult verify = PipelineVerifyState(m_Pipeline);
    Teardown(nullptr);
    return verify;
}

Genresult DACOM_API CCloakMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    return GR_OK;
}

Genresult DACOM_API CColorizeMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    return GR_OK;
}

Genresult DACOM_API CWire2Material::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    ApplyInitialRenderStates(nullptr);
    PipelineVerifyState(m_Pipeline);
    const Genresult verify = PipelineVerifyState(m_Pipeline);
    if (verify != GR_OK)
    {
        char message[0x2000];
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_Wire2File, 0x78,
            FlmFormatMessage(message, "failed to verify material %s", m_InstanceName));
    }
    return verify;
}

Genresult DACOM_API CPlanetWaterMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    struct AnimationLibraryReference
    {
        IMatAnimLibrary* object = nullptr;
        ~AnimationLibraryReference() noexcept(false)
        {
            if (object != nullptr)
            {
                object->Release();
                object = nullptr;
            }
        }
    } animLib;
    if (m_Pipeline->QueryInterface(Iids::g_MatAnimLibrary, (void**)&animLib.object) >= 0)
    {
        struct AnimationNameQuery { const char* name; unsigned long crc; };
        AnimationNameQuery query = {m_InstanceName, DACOM_CRC::GetCRC32(m_InstanceName)};
        if (m_MatAnim != nullptr)
        {
            m_MatAnim->Release();
            m_MatAnim = nullptr;
        }
        animLib.object->CreateAnimationInstance(-1, &query, &m_MatAnim);
    }
    Setup();
    Bind(nullptr);
    const Genresult verify = PipelineVerifyState(m_Pipeline);
    Teardown(nullptr);
    return verify;
}

Genresult DACOM_API CNomadMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // 066f8c02: enable the second texture before the first bind.
    Setup();
    m_SecondTexture = 1;
    Genresult bindResult = Bind(nullptr);
    Genresult verifyResult = bindResult;
    bool failed = (long)(bindResult) < 0;
    if (!failed)
    {
        verifyResult = PipelineVerifyState(m_Pipeline);
        failed = (long)(verifyResult) < 0;
    }
    m_SecondTexture = failed ? 0 : 1;
    if (failed)
    {
        Bind(nullptr);
        verifyResult = PipelineVerifyState(m_Pipeline);
    }
    Teardown(nullptr);
    return verifyResult;
}

Genresult DACOM_API CEngineGlowMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    // Reset the material block before EnvMap setup.
    for (int index = 0; index < 17; ++index)
        m_MaterialBlock[index] = 0.0f;
    m_MaterialBlock[3] = 1.0f;
    m_MaterialBlock[12] = 0.75f;
    m_MaterialBlock[13] = 0.7f;
    m_MaterialBlock[14] = 0.7f;
    m_MaterialBlock[15] = 1.0f;

    Setup();
    Bind(nullptr);
    const Genresult verify = PipelineVerifyState(m_Pipeline);
    Teardown(nullptr);
    return verify;
}

Genresult DACOM_API CNomadMaterial::ResolveTextures(float delta)
{
    if (m_NomadRegular != 0)
        m_NomadBendElapsed = (float)((double)(delta) + m_NomadBendElapsed);
    m_NomadElapsed = (float)((double)(delta) + m_NomadElapsed);
    return CMaterialImpl::ResolveTextures(delta);
}

Genresult DACOM_API CHUDAnimMaterial::ResolveTextures(float /*Delta*/)
{
    // LAB_066fff20 resolves texture records before its HUD animation tail.
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                               index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
        const int playbackGroupID = *(const int*)(entry + 4);
        unsigned long* handle = (unsigned long*)(entry + 8);
        if (playbackGroupID == -1)
            *handle = 0;
        else if (entry[0x28] == 0)
            m_TextureLibrary->GetFrame(playbackGroupID, -1, handle);
    }

    if (m_MaterialLibrary != nullptr)
    {
        unsigned long outValue = 0;
        const Genresult got =
            m_MaterialLibrary->GetGlobalRecordValue(4, &outValue);
        if (got >= 0)
            m_HUDAnimFlag = (outValue >= 1) ? 1 : 0;
    }

    // FUN_066FFF80: the pipeline (+4) is QI'd with no null test.
    ScopedComponentReference animLib;
    if (m_Pipeline->QueryInterface(Iids::g_MatAnimLibrary, &animLib.object) < 0)
        return GR_OK;

    if (m_HUDAnimFlag != 0)
    {
        // Only while +0x68 is still empty; the inner release is dead code in retail too.
        if (m_MatAnim == nullptr)
        {
            const char* name = m_InstanceName;
            unsigned long crcStruct[2];
            crcStruct[0] = (unsigned long)(name);
            crcStruct[1] = DACOM_CRC::GetCRC32(name);
            if (m_MatAnim != nullptr)
            {
                m_MatAnim->Release();
                m_MatAnim = nullptr;
            }
            (static_cast<IMatAnimLibrary*>(animLib.object))->CreateAnimationInstance(-1, crcStruct, &m_MatAnim);
        }
    }
    else if (m_MatAnim != nullptr)
    {
        m_MatAnim->Release();
        m_MatAnim = nullptr;
    }
    // Held library is released on normal and EH exit (06700e90).
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::ResolveTextures(float /*Delta*/)
{
    // LAB_066f1610: mandatory storage/library, unsigned count re-read each iteration.
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                               index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
        const int playbackGroupID = *(const int*)(entry + 4);
        unsigned long* handle = (unsigned long*)(entry + 8);
        if (playbackGroupID == -1)
            *handle = 0;
        else if (entry[0x28] == 0)
            m_TextureLibrary->GetFrame(playbackGroupID, -1, handle);
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::Teardown(MaterialSubmitContext* context)
{
    // 066f3330: per-vertex colour is reset only when the context enabled it. The pipeline (+0x4)
    // is never null-tested in flmaterials.dll: a failed QI in Initialize fails the creation.
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

Genresult DACOM_API CBackdropMaterial::Teardown(MaterialSubmitContext* context)
{
    return TeardownBackdrop(context);
}

Genresult DACOM_API CShadowMaterial::Teardown(MaterialSubmitContext* context)
{
    return ShadowCandidateDispatch(context);
}

Genresult DACOM_API CCloakMaterial::Teardown(MaterialSubmitContext* context)
{
    // LAB_066f42e0.
    TeardownCandidateIgnoringResult(context);
    return GR_OK;
}

Genresult DACOM_API CColorizeMaterial::Teardown(MaterialSubmitContext* context)
{
    // LAB_066f5010.
    TeardownCandidateIgnoringResult(context);
    return GR_OK;
}

Genresult DACOM_API CEnvMapMaterial::Teardown(MaterialSubmitContext* context)
{
    // EnvMap restores its dynamic stage state using the retained texture handle.
    if (m_EnvMapTextureRecord != 0)
    {
        PipelineSetRenderState(m_Pipeline, D3DRS_NORMALIZENORMALS, FALSE);
        PipelineSetRenderState(m_Pipeline, D3DRS_LOCALVIEWER, FALSE);
        PipelineSetTextureStageState(m_Pipeline, 0, D3DTSS_TEXCOORDINDEX, 0);
        PipelineSetTextureStageState(m_Pipeline, 1, D3DTSS_TEXCOORDINDEX, 1);
    }
    TeardownCandidateIgnoringResult(context);
    return GR_OK;
}

Genresult DACOM_API CNomadMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    // 066f8bd0: unconditional.
    PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

Genresult DACOM_API CPlanetWaterMaterial::Teardown(MaterialSubmitContext* context)
{
    // 066f9e50.
    if (m_MatAnim != nullptr)
        PipelineSetTextureStageState(m_Pipeline, 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    return CMaterialImpl::Teardown(context);
}

Genresult DACOM_API CHUDAnimMaterial::Teardown(MaterialSubmitContext* context)
{
    // 06700200: nothing is reset unless the animated bind ran.
    if (m_HUDAnimFlag == 0)
        return GR_OK;

    if (m_MatAnim != nullptr)
        PipelineSetTextureStageState(m_Pipeline, 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

Genresult DACOM_API CVisibleCounterMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                          unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                          unsigned long flags)
{
    // LAB_066f3370: the shared draw of Colorize, EngineGlow and HUDIcon.
    return SubmitRpDrawGeometry(m_RpDraw, m_Pipeline, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CVisibleCounterMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                    unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                    unsigned long flags)
{
    // LAB_066FADC0: counters at +0xB4 / +0xB8 / +0xBC.
    g_VisibleCounterA += 1;
    g_VisibleCounterB += indexSpan;
    g_VisibleCounterC += count;
    return GR_OK;
}

Genresult DACOM_API CShadowMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                            unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                            unsigned long flags)
{
    return DrawShadow(context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CNomadMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                           unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                           unsigned long flags)
{
    return SubmitNomadGeometry(m_SecondTexture, m_NomadElapsed, m_StageCounter, m_VertexBufferManager,
                       m_Pipeline, context, primType, start, count, ibStart, indexSpan);
}

Genresult DACOM_API CHUDAnimMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                             unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                             unsigned long flags)
{
    // LAB_06700260.
    return SubmitHUDAnimatedGeometry(m_HUDAnimFlag, m_RpDraw, m_Pipeline, m_VertexBufferManager, context, primType, start, count,
                         ibStart, indexSpan, flags);
}

Genresult DACOM_API CPlanetWaterMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                 unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                 unsigned long flags)
{
    // FUN_066f9ea0.
    return SubmitPlanetWaterGeometry(m_Pipeline, m_RpDraw, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CWireMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                          unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                          unsigned long flags)
{
    return SubmitWireGeometry(m_WireColorARGB, m_Pipeline, m_VertexBufferManager, &m_WireGroupIndex, context, start,
                      count, indexSpan);
}

Genresult DACOM_API CWire2Material::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                           unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                           unsigned long flags)
{
    // 066fc150: Color0 for original points, Color1 for shifted duplicates.
    return SubmitWire2Geometry(m_WireColorARGB, m_WireColorRGB555, m_Pipeline, m_VertexBufferManager,
                       &m_WireGroupIndex, context, count, indexSpan);
}

Genresult DACOM_API CBackdropMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                              unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                              unsigned long flags)
{
    return DrawBackdrop(context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CCloakMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                           unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                           unsigned long flags)
{
    // 066f4258 reads the material's +64 flag, not the context.
    if (context == nullptr || context->replacedMaterial == nullptr)
        return GR_OK;
    unsigned long forwardFlags = flags;
    if (m_AlphaBlend != 0)
        forwardFlags |= MATERIAL_SUBMIT_NO_ALPHA_TEST;
    return SubmitCandidateGeometry(context, primType, start, count, ibStart, indexSpan,
                                  forwardFlags);
}

Genresult DACOM_API CEnvMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                            unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                            unsigned long flags)
{
    return SubmitEnvMapGeometry(m_Pipeline, m_RpDraw, m_VertexBufferManager, m_EnvMapFlag,
                           m_EnvMapResolvedHandle, context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CExclusionZoneMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                   unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                   unsigned long flags)
{
    return SubmitExclusionGeometry(m_Pipeline, m_RpDraw, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags,
                              m_MaterialBlock);
}

Genresult DACOM_API CGlassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                           unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                           unsigned long flags)
{
    return SubmitGlassGeometry(m_Pipeline, m_RpDraw, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CMaterialImpl::SetName(const char* name)
{
    // LAB_066f1670: at most 64 bytes, lowercased.
    std::free(m_InstanceName);
    m_InstanceName = nullptr;
    if (name == nullptr)
        return GR_OK;

    size_t nameBytes = std::strlen(name) + 1;
    if (nameBytes > 64)
        nameBytes = 64;
    m_InstanceName = (char*)(std::malloc(nameBytes));
    if (m_InstanceName == nullptr)
        throw std::bad_alloc(); // Same allocation failure as retail operator new.
    std::strncpy(m_InstanceName, name, nameBytes);
    m_InstanceName[nameBytes - 1] = '\0';
    _strlwr(m_InstanceName);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetName(char* out, unsigned long size)
{
    // LAB_066f16e0: the only early return is an unset name.
    if (m_InstanceName == nullptr)
        return GR_GENERIC;
    std::strncpy(out, m_InstanceName, size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::CopyClassName(char* out, unsigned long size)
{
    // FUN_066f1720: two virtual class-name reads; mandatory output and size.
    if (ClassName() == nullptr)
        return GR_GENERIC;
    std::strncpy(out, ClassName(), size);
    out[size - 1] = '\0';
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetPassCount(int* out)
{
    if (out != nullptr)
        *out = 1;
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetRenderFlags(unsigned long* out)
{
    *out = 8; // 066f2d80: Backdrop / Starsphere, Glass, PlanetWater and Shadow; no alpha bit
    return GR_OK;
}

Genresult DACOM_API CColorizeMaterial::GetRenderFlags(unsigned long* out)
{
    // 066f4a90: >= 1.0 and unordered skip the extra bit.
    unsigned long mask = 8;
    if (m_AlphaBlend != 0 || (double)(m_ColorizeExtraW) < 1.0)
        mask |= MATERIAL_RENDER_TRANSLUCENT;
    *out = mask;
    return GR_OK;
}

Genresult DACOM_API CCloakMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x2a; // 066f3ff0
    return GR_OK;
}

Genresult DACOM_API CWireMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0xa0; // 066fb1e0
    return GR_OK;
}

Genresult DACOM_API CWire2Material::GetRenderFlags(unsigned long* out)
{
    *out = 0xa0; // 066fb1e0
    return GR_OK;
}

Genresult DACOM_API CNomadMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0xa2; // 066f8930
    return GR_OK;
}

Genresult DACOM_API CExclusionZoneMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x2a : 0x28; // 066f8010
    return GR_OK;
}

Genresult DACOM_API CHUDIconMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x2a : 0x28; // 066f8010
    return GR_OK;
}

Genresult DACOM_API CEngineGlowMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x0a : 0x08; // 066f56e0
    return GR_OK;
}

Genresult DACOM_API CEnvMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x0a : 0x08; // 066f56e0
    return GR_OK;
}

Genresult DACOM_API CVisibleCounterMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x0a : 0x08; // 066f56e0
    return GR_OK;
}

Genresult DACOM_API CHUDAnimMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x0a : 0x08; // 066f56e0
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetParameterCount(unsigned long* outCount)
{
    // 066f1770: virtual Slot27(null), then mandatory output publication.
    *outCount = GetParameterTable(nullptr);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    // Copy the indexed declared-property descriptor including its owned typed values.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return (Genresult)-1;

    const ShadingPropertyRecord* entry = static_cast<const ShadingPropertyRecord*>(base) + index;
    ShadingPropertyRecord* out = static_cast<ShadingPropertyRecord*>(outDesc);
    // Preserve the four ordered stores even when the output aliases the source.
    out->flags = entry->flags;
    out->name = entry->name;
    out->description = entry->description;
    out->callback = entry->callback;

    FlmAssignTypedValue(&out->current, &entry->current);
    FlmAssignTypedValue(&out->minimum, &entry->minimum);
    FlmAssignTypedValue(&out->maximum, &entry->maximum);
    return GR_OK;
}

Genresult DACOM_API CMaterialImpl::GetParameterValue(unsigned long index, void* inOutDesc)
{
    // Read the live property into the caller's typed value with ownership preserved.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return (Genresult)-1;

    const ShadingPropertyRecord* entry = static_cast<const ShadingPropertyRecord*>(base) + index;
    const unsigned long realType = entry->current.m_Type;

    ShadingPropertyValue* result = static_cast<ShadingPropertyValue*>(inOutDesc);
    if (result->m_Type != realType)
        FlmReleaseTypedValue((unsigned long*)result);
    result->m_Type = realType;

    void* raw = GetParameterAddress(index);
    if (raw == nullptr)
        return (Genresult)-1;
    const unsigned long* rawWords = (const unsigned long*)raw;

    // 066f1c29 reloads the output type after virtual Slot28 returns.
    switch (result->m_Type)
    {
    case MATERIAL_PARAM_VECTOR3:
        result->m_Payload2 = rawWords[2];
        result->m_Payload1 = rawWords[1];
        result->m_Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_VECTOR4:
        result->m_Payload3 = rawWords[3];
        result->m_Payload2 = rawWords[2];
        result->m_Payload1 = rawWords[1];
        result->m_Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_INTEGER:
    case MATERIAL_PARAM_FLOAT:
    case MATERIAL_PARAM_WRAP_MODE:
    case MATERIAL_PARAM_ADDRESS_MODE:
    case 10:
        result->m_Payload0 = rawWords[0];
        return GR_OK;
    case MATERIAL_PARAM_STRING:
    case MATERIAL_PARAM_TEXTURE_NAME:
        FlmAssignString((unsigned long*)result, (const char*)rawWords[0]);
        return GR_OK;
    case MATERIAL_PARAM_COMPONENT:
        FlmAssignInterface((unsigned long*)result, reinterpret_cast<IDAComponent*>(rawWords[0]));
        return GR_OK;
    default:
        return GR_OK;
    }
}

Genresult DACOM_API CMaterialImpl::SetParameterValue(unsigned long index, void* value)
{
    // Validate before storing the indexed property.
    void* base;
    const unsigned long count = GetParameterTable(&base);
    if (count <= index)
        return (Genresult)-1;

    ShadingPropertyRecord* entry = static_cast<ShadingPropertyRecord*>(base) + index;
    if (!ValueWithinDeclaredRange(index, entry, value))
        return (Genresult)-1;
    StoreParameterValue(index, entry, value);
    return GR_OK; // Independent of Slot26's result, as in retail.
}

// Slot 20. The Glass and Nomad classes answer one name for all of their factory names.
const char* __thiscall CBackdropMaterial::ClassName()
{
    return (m_Backdrop != 0) ? g_NameBackdropMaterial : g_NameStarsphereMaterial;
}
const char* __thiscall CCloakMaterial::ClassName() { return g_NameCloakMaterial; }
const char* __thiscall CColorizeMaterial::ClassName() { return g_NameColorizeMaterial; }
const char* __thiscall CEngineGlowMaterial::ClassName() { return g_NameEngineGlowMaterial; }
const char* __thiscall CEnvMapMaterial::ClassName() { return g_NameEnvMapMaterial; }
const char* __thiscall CExclusionZoneMaterial::ClassName() { return g_NameExclusionZoneMaterial; }
const char* __thiscall CGlassMaterial::ClassName() { return g_NameGlassMaterial; }
const char* __thiscall CHUDIconMaterial::ClassName() { return g_NameHUDIconMaterial; }
const char* __thiscall CNomadMaterial::ClassName() { return g_NameNomadMaterial; }
const char* __thiscall CPlanetWaterMaterial::ClassName() { return g_NamePlanetWaterMaterial; }
const char* __thiscall CShadowMaterial::ClassName() { return g_NameShadowMaterial; }
const char* __thiscall CVisibleCounterMaterial::ClassName() { return g_NameVisibleCounterMaterial; }
const char* __thiscall CWireMaterial::ClassName() { return g_NameWireMaterial; }
const char* __thiscall CWire2Material::ClassName() { return g_NameWireMaterial2; }
const char* __thiscall CHUDAnimMaterial::ClassName() { return g_NameHUDAnimMaterial; }

Genresult __thiscall CMaterialImpl::InitializeFromDescriptor(void* /*Arg*/)
{
    return GR_OK;
}

Genresult __thiscall CNomadMaterial::InitializeFromDescriptor(void* arg)
{
    // Both accumulators are reset before the required name lookup.
    m_NomadElapsed = 0.0f;
    m_NomadBendElapsed = 0.0f;
    const MaterialAggregateDesc* agg = static_cast<const MaterialAggregateDesc*>(arg);
    m_NomadRegular = std::strcmp(agg->nameAt4, g_NameNomadNoBendy) == 0 ? 0 : 1;
    m_SecondTexture = 1;
    return GR_OK;
}

Genresult __thiscall CBackdropMaterial::InitializeFromDescriptor(void* arg)
{
    const MaterialAggregateDesc* agg = static_cast<const MaterialAggregateDesc*>(arg);
    m_Backdrop = std::strcmp(agg->nameAt4, g_NameBackdropMaterial) == 0 ? 1 : 0;
    m_BackdropNameMatchCopy = m_Backdrop; // Retail stores the same predicate twice.
    return GR_OK;
}

Genresult __thiscall CWireMaterial::InitializeFromDescriptor(void* /*Arg*/)
{
    // 066fb1b0: the colour starts white.
    m_WireColorR = 1.0f;
    m_WireColorG = 1.0f;
    m_WireColorB = 1.0f;
    m_WireColorA = 1.0f;
    m_WireColorARGB = 0xFFFFFFFF;
    return GR_OK;
}

Genresult __thiscall CWire2Material::InitializeFromDescriptor(void* /*Arg*/)
{
    // 066fbe60: the colour starts white.
    m_WireColorR = 1.0f;
    m_WireColorG = 1.0f;
    m_WireColorB = 1.0f;
    m_WireColorA = 1.0f;
    m_WireColorARGB = 0xFFFFFFFF;
    m_WireColorRGB555 = 0xFFFFFFFF;
    return GR_OK;
}

Genresult __thiscall CExclusionZoneMaterial::InitializeFromDescriptor(void* /*Arg*/)
{
    // 066f6a40.
    m_Unread68 = 0;
    return GR_OK;
}

Genresult __thiscall CEngineGlowMaterial::InitializeFromDescriptor(void* /*Arg*/)
{
    // 066f6a40.
    m_Unread68 = 0;
    return GR_OK;
}

Genresult __thiscall CMaterialImpl::ApplyInitialRenderStates(void* /*Arg*/)
{
    return GR_OK;
}

Genresult __thiscall CWire2Material::ApplyInitialRenderStates(void* /*Arg*/)
{
    // 066fc060.
    PipelineApplyRsTable(m_Pipeline, g_Wire2Rs);
    PipelineSetTextureStageTexture(m_Pipeline, 0, 0);
    PipelineApplyTssTable(m_Pipeline, 0, g_Wire2Tss0);
    return GR_OK;
}

Genresult __thiscall CMaterialImpl::Setup()
{
    // LAB_066f1da0: resolve new groups before dropping old IDs.
    void* resolvedRecord; // Retail does not preclear the Slot12 output scratch.
    for (unsigned long index = 0; index < m_TextureVerifyCount; ++index)
    {
        unsigned char* entry = (unsigned char*)(m_TextureBlock) +
                               index * FLM_TEXTURE_VERIFY_ENTRY_SIZE;
        ITextureLibrary2* library = m_TextureLibrary;
        const int oldPlaybackGroupID = *(int*)(entry + 4);
        int* playbackGroupID = (int*)(entry + 4);
        unsigned long* resolvedHandle = (unsigned long*)(entry + 8);
        const char* name = *(const char* const*)(entry);
        unsigned char* singleFrameFlag = entry + 0x28;
        *resolvedHandle = 0;
        *playbackGroupID = -1;
        *singleFrameFlag = 1;
        bool verified = true;
        if (name != nullptr)
        {
            struct TexLibQuery
            {
                const char* name;
                unsigned long crc;
            } query = {name, DACOM_CRC::GetCRC32(name)};
            if (library->FindTextureByCRC(&query, &resolvedRecord) >= 0)
            {
                int frameCount;
                library->GetFrameCount(resolvedRecord, &frameCount);
                *singleFrameFlag = frameCount == 1 ? 1 : 0;
                if (library->CreatePlaybackGroup(resolvedRecord, playbackGroupID) >= 0 &&
                    *singleFrameFlag != 0)
                    library->GetFrame(*playbackGroupID, 0, resolvedHandle);
                library->ReleaseTextureRecord(resolvedRecord);
            }
            else
            {
                name = *(const char* const*)(entry);
                verified = std::strcmp(name, "(None)") == 0;
            }
        }
        if (oldPlaybackGroupID != -1)
            library->DecRefByID(oldPlaybackGroupID);
        if (verified)
            continue;

        char message[0x2000];
        name = *(const char* const*)(
            (const unsigned char*)(m_TextureBlock) +
            index * FLM_TEXTURE_VERIFY_ENTRY_SIZE);
        FlmFormatMessage(message, "texture verify failed: %s: %s",
                     m_InstanceName, name);
        FlmFdump(FDUMP_NOTICE, g_ImplFile, 0x23F, "NOTICE", message);
    }
    // The zero-count branch also reaches this tail; it uses threshold 1.0.
    RecomputeOpacityFlags();
    return GR_OK;
}

bool __thiscall CMaterialImpl::ValueWithinDeclaredRange(unsigned long index, void* entry, void* value)
{
    // Require the declared type, then check the type-specific range.
    const ShadingPropertyRecord* record = static_cast<const ShadingPropertyRecord*>(entry);
    const ShadingPropertyValue* typed = static_cast<const ShadingPropertyValue*>(value);
    const unsigned long entryType = record->current.m_Type; // +0x10
    if (entryType != typed->m_Type)
        return false;

    unsigned long componentCount = 0;
    if (entryType == MATERIAL_PARAM_FLOAT)
        componentCount = 1;
    else if (entryType == MATERIAL_PARAM_VECTOR3)
        componentCount = 3;
    else if (entryType == MATERIAL_PARAM_VECTOR4)
        componentCount = 4;
    else
        return true; // non-range types: retail always accepts

    const float* lo = (const float*)(&record->minimum.m_Payload0); // +0x28
    const float* hi = (const float*)(&record->maximum.m_Payload0); // +0x3C
    const float* val = (const float*)(&typed->m_Payload0);         // Value+4

    for (unsigned long component = 0; component < componentCount; ++component)
    {
        // Unordered passes both tests.
        if ((double)(val[component]) >=
            (double)(hi[component]) + FLM_VERIFY_EPSILON)
            return false;
        if ((double)(val[component]) <=
            (double)(lo[component]) - FLM_VERIFY_EPSILON)
            return false;
    }
    return true;
}

Genresult __thiscall CWireMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    // 066fb1f0: the packed colour is updated after the RGBA store.
    void* raw = GetParameterAddress(index);
    if (raw != nullptr)
    {
        const unsigned long* srcWords = (const unsigned long*)(value);
        unsigned long* destWords = (unsigned long*)(raw);
        switch (srcWords[0])
        {
        case MATERIAL_PARAM_VECTOR3:
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_VECTOR4:
            destWords[3] = srcWords[4];
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignStringRaw((void**)(raw), srcWords);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterfaceRaw((void**)(raw),
                                  reinterpret_cast<IDAComponent*>((srcWords[1])));
            break;
        default:
            break;
        }
    }

    const char* shortTag = *(const char* const*)(
        (const unsigned char*)(entry) + 4);
    if (shortTag[0] == 'D' && shortTag[1] == 'c' && shortTag[2] == '\0')
    {
        m_MaterialBlock[4] = m_MaterialBlock[0];
        m_MaterialBlock[5] = m_MaterialBlock[1];
        m_MaterialBlock[6] = m_MaterialBlock[2];
        m_MaterialBlock[7] = m_MaterialBlock[3];
    }
    else if (shortTag[0] == 'O' && shortTag[1] == 'c' && shortTag[2] == '\0')
        RecomputeOpacityFlags(); // FUN_066fb3e0, called before color writeback

    if (index != 0)
        return GR_OK;

    const float* components = (const float*)(
        (const unsigned long*)(value) + 1);
    unsigned long red;
    unsigned long green;
    unsigned long blue;
    unsigned long alpha;
    // 066fb30e: Wire overwrites RGBA for every type.
    m_WireColorR = components[0];
    m_WireColorG = components[1];
    m_WireColorB = components[2];
    m_WireColorA = components[3];
    alpha = FlmWireColorByte(m_WireColorA);
    red = FlmWireColorByte(m_WireColorR);
    green = FlmWireColorByte(m_WireColorG);
    blue = FlmWireColorByte(m_WireColorB);
    m_WireColorARGB = (alpha << 24) | (red << 16) | (green << 8) | blue;
    m_MaterialBlock[4] = m_WireColorR;
    m_MaterialBlock[5] = m_WireColorG;
    m_MaterialBlock[6] = m_WireColorB;
    m_MaterialBlock[3] = m_WireColorA;
    m_WireGroupIndex = 0;
    return GR_OK;
}

Genresult __thiscall CWire2Material::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    // 066fbe90: the packed colours are updated after the RGBA store.
    void* raw = GetParameterAddress(index);
    if (raw != nullptr)
    {
        const unsigned long* srcWords = (const unsigned long*)(value);
        unsigned long* destWords = (unsigned long*)(raw);
        switch (srcWords[0])
        {
        case MATERIAL_PARAM_VECTOR3:
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_VECTOR4:
            destWords[3] = srcWords[4];
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignStringRaw((void**)(raw), srcWords);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterfaceRaw((void**)(raw),
                                  reinterpret_cast<IDAComponent*>((srcWords[1])));
            break;
        default:
            break;
        }
    }

    const char* shortTag = *(const char* const*)(
        (const unsigned char*)(entry) + 4);
    if (shortTag[0] == 'D' && shortTag[1] == 'c' && shortTag[2] == '\0')
    {
        m_MaterialBlock[4] = m_MaterialBlock[0];
        m_MaterialBlock[5] = m_MaterialBlock[1];
        m_MaterialBlock[6] = m_MaterialBlock[2];
        m_MaterialBlock[7] = m_MaterialBlock[3];
    }
    else if (shortTag[0] == 'O' && shortTag[1] == 'c' && shortTag[2] == '\0')
        RecomputeOpacityFlags(); // FUN_066fb3e0, called before color writeback

    if (index != 0)
        return GR_OK;

    const float* components = (const float*)(
        (const unsigned long*)(value) + 1);
    unsigned long red;
    unsigned long green;
    unsigned long blue;
    unsigned long alpha;
    // 066fbfaf: Wire2 packs incoming values without a second RGBA/material
    // writeback. Reduced RGB keeps 5 bits per byte.
    red = FlmWireColorByte(components[0]);
    green = FlmWireColorByte(components[1]);
    blue = FlmWireColorByte(components[2]);
    alpha = FlmWireColorByte(components[3]);
    m_WireColorARGB = (alpha << 24) | (red << 16) | (green << 8) | blue;
    m_WireColorRGB555 = ((red & 0xf8) << 13) | ((green & 0xf8) << 5) | (blue >> 3);
    m_WireGroupIndex = 0;
    return GR_OK;
}

Genresult __thiscall CColorizeMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    // 066f4ad0: separate colour and option-flag storage.
    const unsigned long* srcWords = (const unsigned long*)(value);
    if (index == COLORIZE_AMBIENT)
    {
        m_MaterialBlock[4] = *(const float*)(&srcWords[1]);
        m_MaterialBlock[5] = *(const float*)(&srcWords[2]);
        m_MaterialBlock[6] = *(const float*)(&srcWords[3]);
        m_MaterialBlock[7] = 1.0f;
        if (srcWords[0] == MATERIAL_PARAM_VECTOR4)
            m_ColorizeExtraW = *(const float*)(&srcWords[4]);
        return GR_OK;
    }
    if (index == COLORIZE_OPTIONS)
    {
        // this+0x6C, a raw dword copy.
        m_ColorizeOptionsFlags = srcWords[1];
        return GR_OK;
    }

    void* raw = GetParameterAddress(index);
    if (raw != nullptr)
    {
        unsigned long* destWords = (unsigned long*)(raw);
        switch (srcWords[0])
        {
        case MATERIAL_PARAM_VECTOR3:
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_VECTOR4:
            destWords[3] = srcWords[4];
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignStringRaw((void**)(raw), srcWords);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterfaceRaw((void**)(raw), reinterpret_cast<IDAComponent*>((srcWords[1])));
            break;
        default:
            break;
        }
    }

    const char* shortTag = *(const char* const*)(
        (const unsigned char*)(entry) + 4);
    if (shortTag[0] == 'D' && shortTag[1] == 'c' && shortTag[2] == '\0')
    {
        m_MaterialBlock[4] = m_MaterialBlock[0];
        m_MaterialBlock[5] = m_MaterialBlock[1];
        m_MaterialBlock[6] = m_MaterialBlock[2];
        m_MaterialBlock[7] = m_MaterialBlock[3];
        return GR_OK;
    }
    if (shortTag[0] == 'O' && shortTag[1] == 'c' && shortTag[2] == '\0')
        RecomputeOpacityFlags();
    return GR_OK;
}

Genresult __thiscall CMaterialImpl::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    void* raw = GetParameterAddress(index);
    if (raw != nullptr)
    {
        const unsigned long* srcWords = (const unsigned long*)(value);
        unsigned long* destWords = (unsigned long*)(raw);
        switch (srcWords[0])
        {
        case MATERIAL_PARAM_VECTOR3:
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_VECTOR4:
            destWords[3] = srcWords[4];
            destWords[2] = srcWords[3];
            destWords[1] = srcWords[2];
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_INTEGER:
        case MATERIAL_PARAM_FLOAT:
        case MATERIAL_PARAM_WRAP_MODE:
        case MATERIAL_PARAM_ADDRESS_MODE:
        case 10:
            destWords[0] = srcWords[1];
            break;
        case MATERIAL_PARAM_STRING:
        case MATERIAL_PARAM_TEXTURE_NAME:
            FlmAssignStringRaw((void**)(raw), srcWords);
            break;
        case MATERIAL_PARAM_COMPONENT:
            FlmAssignInterfaceRaw((void**)(raw),
                                  reinterpret_cast<IDAComponent*>((srcWords[1])));
            break;
        default:
            break;
        }
    }

    // 066f2b21: the entry and its ShortTag are required by retail.
    const char* shortTag = *(const char* const*)(
        (const unsigned char*)(entry) + 4);
    if (shortTag[0] == 'D' && shortTag[1] == 'c' && shortTag[2] == '\0')
    {
        m_MaterialBlock[4] = m_MaterialBlock[0];
        m_MaterialBlock[5] = m_MaterialBlock[1];
        m_MaterialBlock[6] = m_MaterialBlock[2];
        m_MaterialBlock[7] = m_MaterialBlock[3];
        return GR_OK;
    }
    if (shortTag[0] == 'O' && shortTag[1] == 'c' && shortTag[2] == '\0')
        RecomputeOpacityFlags();
    return GR_OK;
}

void CMaterialImpl::RecomputeOpacityFlags()
{
    // Shared 066f2bf5 and Colorize 066f4c43. Equal/greater/unordered clear the flag.
    m_AlphaBlend = m_MaterialBlock[3] < (float)(CLOAK_COLORIZE_THRESHOLD) ? 1 : 0;
    m_OneBitAlpha = 0;
    if (m_AlphaBlend != 0)
        return;
    int actualFormat = FlmFindPixelFormatIndex(0);
    const unsigned long handle = m_TextureBlock[2];
    if (handle == 0)
        return;
    if (m_Pipeline->GetTextureFormat((void*)(handle), &actualFormat) < 0)
        return;
    const unsigned long* actualDescriptor = FlmPixelFormatDescriptor(actualFormat);
    m_OneBitAlpha = actualDescriptor[0x38 / 4] == 1 ? 1 : 0;
    if ((actualFormat >= TEXTURE_FORMAT_DXT1 && actualFormat <= TEXTURE_FORMAT_DXT5) ||
        (FlmPixelFormatDescriptor(actualFormat)[0x48 / 4] & 0xff) != 0)
        m_AlphaBlend = m_OneBitAlpha == 0 ? 1 : 0;
    else
        m_AlphaBlend = 0;
}

unsigned long __thiscall CMaterialImpl::GetParameterTable(void** outBase)
{
    // FUN_066F2CD0: the zero-property base.
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

unsigned long __thiscall CWireMaterial::GetParameterTable(void** outBase)
{
    void* table = FlmWireColorDescBase(false);
    if (outBase != nullptr)
        *outBase = table;
    return 1;
}

unsigned long __thiscall CWire2Material::GetParameterTable(void** outBase)
{
    void* table = FlmWireColorDescBase(true);
    if (outBase != nullptr)
        *outBase = table;
    return 1;
}

unsigned long __thiscall CColorizeMaterial::GetParameterTable(void** outBase)
{
    // The eleven-property schema.
    const void* table = FlmColorizeParamsBase(false);
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 11;
}

unsigned long __thiscall CCloakMaterial::GetParameterTable(void** outBase)
{
    // DAT_066f37d0 builds the first ten Colorize descriptors: Ambient is type 4, including its
    // fourth component; no Colorize Options entry.
    const void* table = FlmColorizeParamsBase(true);
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
}

unsigned long __thiscall CNomadMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmNomadParamsBase();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 9;
}

unsigned long __thiscall CGlassMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CGlassMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
}

unsigned long __thiscall CHUDIconMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CHUDIconMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
}

unsigned long __thiscall CExclusionZoneMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CExclusionZoneMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
}

unsigned long __thiscall CPlanetWaterMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CPlanetWaterMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
}

unsigned long __thiscall CHUDAnimMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CHUDAnimMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
}

unsigned long __thiscall CEngineGlowMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CEngineGlowMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
}

void* __thiscall CMaterialImpl::GetParameterAddress(unsigned long /*Index*/)
{
    return nullptr;
}

void* __thiscall CWireMaterial::GetParameterAddress(unsigned long index)
{
    // 066fbe40: only index zero, the RGBA storage.
    if (index != 0)
        return nullptr;
    return &m_WireColorR;
}

void* __thiscall CWire2Material::GetParameterAddress(unsigned long index)
{
    // 066fbe40: only index zero, the RGBA storage.
    if (index != 0)
        return nullptr;
    return &m_WireColorR;
}

void* __thiscall CColorizeMaterial::GetParameterAddress(unsigned long index)
{
    void* result = nullptr;
    switch (index)
    {
    case COLORIZE_AMBIENT: result = &m_MaterialBlock[4]; break;   // this+0x30
    case COLORIZE_DIFFUSE: result = &m_MaterialBlock[0]; break;   // this+0x20
    case COLORIZE_EMISSIVE: result = &m_MaterialBlock[12]; break;  // this+0x50 (Emissive)
    case COLORIZE_SPECULAR: result = &m_MaterialBlock[8]; break;   // this+0x40 (Specular Color)
    case COLORIZE_SPECULAR_POWER: result = &m_MaterialBlock[16]; break;  // this+0x60 (Specular Power)
    case COLORIZE_OPACITY: result = &m_MaterialBlock[3]; break;   // this+0x2C (Ambient alpha / Opacity)
    case COLORIZE_TEXTURE_NAME: result = m_TextureBlock; break;        // *m_TextureBlock (this+0x18)
    case COLORIZE_TEXTURE_WRAP: result = (void*)((uintptr_t)(m_TextureBlock) + 0x1c); break;
    case COLORIZE_TEXTURE_ADDRESS_U: result = (void*)((uintptr_t)(m_TextureBlock) + 0x20); break;
    case COLORIZE_TEXTURE_ADDRESS_V: result = (void*)((uintptr_t)(m_TextureBlock) + 0x24); break;
    case COLORIZE_OPTIONS: result = &m_ColorizeOptionsFlags; break; // this+0x6C
    default: result = nullptr; break;
    }
    return result;
}

void* __thiscall CNomadMaterial::GetParameterAddress(unsigned long index)
{
    void* result = nullptr;
    switch (index)
    {
    case NOMAD_DIFFUSE: result = &m_NomadDiffuseColor[0]; break;
    case NOMAD_DIFFUSE_TEXTURE_NAME: result = m_TextureBlock; break;
    case NOMAD_DIFFUSE_TEXTURE_WRAP: result = (void*)((uintptr_t)(m_TextureBlock) + 0x1c); break;
    case NOMAD_DIFFUSE_TEXTURE_ADDRESS_U: result = (void*)((uintptr_t)(m_TextureBlock) + 0x20); break;
    case NOMAD_DIFFUSE_TEXTURE_ADDRESS_V: result = (void*)((uintptr_t)(m_TextureBlock) + 0x24); break;
    case NOMAD_NOMAD_TEXTURE_NAME: result = (void*)((uintptr_t)(m_TextureBlock) + 0x2c); break;
    case NOMAD_NOMAD_TEXTURE_WRAP: result = (void*)((uintptr_t)(m_TextureBlock) + 0x48); break;
    case NOMAD_NOMAD_TEXTURE_ADDRESS_U: result = (void*)((uintptr_t)(m_TextureBlock) + 0x4c); break;
    case NOMAD_NOMAD_TEXTURE_ADDRESS_V: result = (void*)((uintptr_t)(m_TextureBlock) + 0x50); break;
    default: result = nullptr; break;
    }
    return result;
}

void* __thiscall CGenericPropertyMaterial::GetParameterAddress(unsigned long index)
{
    // 066f7f70.
    void* result = nullptr;
    switch (index)
    {
    case GENERIC_PROPERTY_AMBIENT: result = &m_MaterialBlock[4]; break;   // this+0x30
    case GENERIC_PROPERTY_DIFFUSE: result = &m_MaterialBlock[0]; break;   // this+0x20
    case GENERIC_PROPERTY_EMISSIVE: result = &m_MaterialBlock[12]; break;  // this+0x50
    case GENERIC_PROPERTY_SPECULAR: result = &m_MaterialBlock[8]; break;   // this+0x40
    case GENERIC_PROPERTY_SPECULAR_POWER: result = &m_MaterialBlock[16]; break;  // this+0x60
    case GENERIC_PROPERTY_OPACITY: result = &m_MaterialBlock[3]; break;   // this+0x2C
    case GENERIC_PROPERTY_TEXTURE_NAME: result = m_TextureBlock; break;        // *m_TextureBlock (this+0x18)
    case GENERIC_PROPERTY_TEXTURE_WRAP: result = (void*)((uintptr_t)(m_TextureBlock) + 0x1c); break;
    case GENERIC_PROPERTY_TEXTURE_ADDRESS_U: result = (void*)((uintptr_t)(m_TextureBlock) + 0x20); break;
    case GENERIC_PROPERTY_TEXTURE_ADDRESS_V: result = (void*)((uintptr_t)(m_TextureBlock) + 0x24); break;
    default: result = nullptr; break;
    }
    return result;
}

// Apply this texture entry's coordinates and wrapping to the selected stage.
void CMaterialImpl::ApplyTssFromTextureBlock(unsigned long stage, const unsigned long* block)
{
    unsigned long const coord = (block[7] >= 4) ? (block[7] - 4) : 0;
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_TEXCOORDINDEX, coord);
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_ADDRESSU, block[8] + 1);
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_ADDRESSV, block[9] + 1);
}

// Block+0x08, the texture handle handed to the pipeline's SetTexture (vt+0x108) right before
// the stage setup above.
unsigned long CMaterialImpl::TextureHandleAt(const unsigned long* block) const
{
    return block[2];
}

bool CMaterialImpl::ContextWantsColorVertex(MaterialSubmitContext* context) const
{
    if (context == nullptr)
        return false;
    const RpVertexSrcDesc* source = (context)->sourceVertices;
    if (source == nullptr)
        return false;
    return source->diffuse.base != nullptr;
}

float CMaterialImpl::GetDiffuseAlpha() const
{
    return m_MaterialBlock[3];
}

Genresult DACOM_API CGlassMaterial::Bind(MaterialSubmitContext* context)
{
    if (GetDiffuseAlpha() < GLASS_RAISE_THRESHOLD)
    {
        m_MaterialBlock[3] = GLASS_RAISE_THRESHOLD;
        m_MaterialBlock[7] = GLASS_RAISE_THRESHOLD;
    }
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    PipelineSetTextureStageTexture(m_Pipeline, 0, TextureHandleAt(m_TextureBlock));
    ApplyTssFromTextureBlock(0, m_TextureBlock);
    PipelineApplyTssTable(m_Pipeline, 0, g_GlassTss0);
    PipelineApplyTssTable(m_Pipeline, 1, g_GlassTss1);
    PipelineApplyRsTable(m_Pipeline, g_GlassRs);
    return GR_OK;
}

Genresult DACOM_API CNomadMaterial::Bind(MaterialSubmitContext* /*Context*/)
{
    m_StageCounter = 0;
    PipelineApplyRsTable(m_Pipeline, g_NomadRs);
    PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    PipelineSetTextureStageTexture(m_Pipeline, m_StageCounter, TextureHandleAt(m_TextureBlock));
    ApplyTssFromTextureBlock(m_StageCounter, m_TextureBlock);
    PipelineApplyTssTable(m_Pipeline, m_StageCounter, g_NomadTss0);
    m_StageCounter += 1;
    if (m_SecondTexture != 0)
    {
        // The second of Nomad's two allocated texture records.
        const unsigned long* second = m_TextureBlock + (0x2C / 4);
        PipelineSetTextureStageTexture(m_Pipeline, m_StageCounter, TextureHandleAt(second));
        ApplyTssFromTextureBlock(m_StageCounter, second);
        PipelineSetTextureStageState(m_Pipeline, m_StageCounter, D3DTSS_COLOROP, D3DTOP_ADD);
        PipelineSetTextureStageState(m_Pipeline, m_StageCounter, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        PipelineSetTextureStageState(m_Pipeline, m_StageCounter, D3DTSS_COLORARG2, D3DTA_CURRENT);
        PipelineSetTextureStageState(m_Pipeline, m_StageCounter, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        PipelineSetTextureStageState(m_Pipeline, m_StageCounter, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        PipelineSetTextureStageState(m_Pipeline, m_StageCounter, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
        m_StageCounter += 1;
    }
    PipelineApplyTssTable(m_Pipeline, m_StageCounter, g_NomadTssTail);
    return GR_OK;
}

Genresult DACOM_API CHUDIconMaterial::Bind(MaterialSubmitContext* context)
{
    PipelineSetTextureStageTexture(m_Pipeline, 0, TextureHandleAt(m_TextureBlock));
    ApplyTssFromTextureBlock(0, m_TextureBlock);
    PipelineApplyTssTable(m_Pipeline, 0, g_GlassTss0);
    PipelineApplyTssTable(m_Pipeline, 1, g_GlassTss1);
    if (context != nullptr && g_FlmEngineOuter != nullptr)
    {
        MaterialSubmitContext* submit = context;
        const float* instanceValues = (const float*)(
            g_FlmEngineOuter->GetInstanceUserData(submit->inst));
        if (instanceValues != nullptr)
        {
            std::memcpy(&m_MaterialBlock[4], instanceValues, 4 * sizeof(float));
            m_MaterialBlock[3] = instanceValues[4];
        }
    }
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    // Unordered follows opaque when bAlphaBlend is clear, like equal/greater.
    if (!((double)(GetDiffuseAlpha()) < 1.0) && m_AlphaBlend == 0)
        PipelineApplyRsTable(m_Pipeline, g_HUDIconRsOpaque);
    else
        PipelineApplyRsTable(m_Pipeline, g_HUDIconRsBlend);
    return GR_OK;
}

Genresult DACOM_API CHUDAnimMaterial::Bind(MaterialSubmitContext* context)
{
    // LAB_06700070: the enabled flag gates the entire bind, including COLORVERTEX.
    if (m_HUDAnimFlag == 0)
        return GR_OK;
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    PipelineSetTextureStageTexture(m_Pipeline, 0, TextureHandleAt(m_TextureBlock));
    ApplyTssFromTextureBlock(0, m_TextureBlock);
    PipelineApplyTssTable(m_Pipeline, 0, g_GlassTss0); // DAT_067030c4
    PipelineApplyTssTable(m_Pipeline, 1, g_HUDAnimTss1); // DAT_067030fc
    PipelineApplyRsTable(m_Pipeline, m_AlphaBlend != 0 ? g_HUDIconRsBlend : g_HUDIconRsOpaque);
    if (m_MatAnim == nullptr)
        return GR_OK;

    float uvTransform[16];
    if (m_MatAnim->FillUVMatrix(uvTransform) != 0)
    {
        PipelineSetTextureStageState(m_Pipeline, 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        PipelineSetTextureStageTransform(m_Pipeline, 0, uvTransform);
    }
    return GR_OK;
}

Genresult DACOM_API CColorizeMaterial::Bind(MaterialSubmitContext* context)
{
    // FUN_066f4d20: preserve the separately stored Ac.W through either branch.
    float opacity = m_ColorizeExtraW;
    if ((m_ColorizeOptionsFlags & 1) != 0)
    {
        // Only this branch binds our texture/TSS.
        PipelineSetTextureStageTexture(m_Pipeline, 0, TextureHandleAt(m_TextureBlock));
        ApplyTssFromTextureBlock(0, m_TextureBlock);
        PipelineApplyTssTable(m_Pipeline, 0, g_CloakTss); // DAT_06701768
        PipelineApplyTssTable(m_Pipeline, 1, g_CloakTss);
    }
    else
    {
        if (context == nullptr)
            return (Genresult)(-1);
        MaterialSubmitContext* submit = context;
        if (submit->replacedMaterial == nullptr)
            return (Genresult)(-1);

        ScopedComponentReference batched;
        if (submit->replacedMaterial->QueryInterface(
                Iids::g_BatchedMaterial, &batched.object) >= 0)
            (static_cast<IBatchedMaterial*>(batched.object))->Bind(context);
        else
            submit->replacedMaterial->Bind(context);

        // The descriptor owns three typed values. Retail constructs it after
        // binding, then destroys range/default/current before releasing Batched.
        struct ScopedParameterDescriptor
        {
            unsigned long words[FLM_PARAM_DESC_SIZE / sizeof(unsigned long)] = {};
            ~ScopedParameterDescriptor() noexcept(false) { FlmResetDescriptorEntry(words); }
        } descriptor;

        const Genresult descriptorResult = submit->replacedMaterial->GetParameterDescriptor(5, descriptor.words);
        if (descriptorResult == GR_OK)
        {
            const char* shortTag = (const char*)(descriptor.words[1]);
            // Two characters compared, no length/null test.
            if (shortTag[0] == 'O' && shortTag[1] == 'c')
            {
                struct ScopedParameterValue
                {
                    unsigned long words[5] = {2, 0, 0, 0, 0};
                    ~ScopedParameterValue() noexcept(false) { FlmReleaseTypedValue(words); }
                } value;
                submit->replacedMaterial->GetParameterValue(5, value.words);
                const float candidateOpacity = BitCast<float>(value.words[1]);
                // Multiply in x87 precision, then round.
                opacity = (float)((double)(candidateOpacity) *
                                             (double)(opacity));
            }
        }
    }

    // Bind does not modify the cached bAlphaBlend/bOneBitAlpha.
    m_MaterialBlock[3] = opacity;
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    // Equal/greater/unordered take the plain table.
    PipelineApplyRsTable(m_Pipeline, (double)(opacity) < CLOAK_COLORIZE_THRESHOLD
        ? g_CloakRsBlend : g_CloakRsPlain); // DAT_06701738 / DAT_06701718
    return GR_OK;
}

Genresult DACOM_API CCloakMaterial::Bind(MaterialSubmitContext* context)
{
    // Cloak inherits opacity from the root-instance value and candidate material.
    float base = FlmRootInstanceValue(context, 1.0f); // 0x3f800000

    IMaterial* candidate = nullptr;
    if (context != nullptr)
        candidate = context->replacedMaterial;

    if (candidate != nullptr)
    {
        // Bind the candidate through its batched face when available.
        ScopedComponentReference batched;
        if (candidate->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        {
            // Retail pushes Context ahead of the branch, so both slots receive it.
            (static_cast<IBatchedMaterial*>(batched.object))->Bind(context);
        }
        else
        {
            candidate->Bind(context);
        }

        // Read back the candidate material before composing opacity.
        GetMaterialBlock(m_Pipeline, m_MaterialBlock);
        base *= m_MaterialBlock[3];

        // Batched's destructor balances QI here and on the retail EH path.
    }
    else
    {
        // No candidate: texture-block-driven TSS setup instead.
        PipelineSetTextureStageTexture(m_Pipeline, 0, TextureHandleAt(m_TextureBlock));
        ApplyTssFromTextureBlock(0, m_TextureBlock);
        PipelineApplyTssTable(m_Pipeline, 0, g_CloakTss);
        PipelineApplyTssTable(m_Pipeline, 1, g_CloakTss);
    }

    m_MaterialBlock[3] = base;
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    if ((double)(base) < CLOAK_COLORIZE_THRESHOLD)
    {
        m_AlphaBlend = 1;
        PipelineApplyRsTable(m_Pipeline, g_CloakRsBlend);
    }
    else
    {
        m_AlphaBlend = 0;
        PipelineApplyRsTable(m_Pipeline, g_CloakRsPlain);
    }
    return GR_OK;
}

Genresult DACOM_API CWireMaterial::Bind(MaterialSubmitContext* /*Context*/)
{
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    if ((double)(m_WireColorA) < WIRE_BLEND_THRESHOLD)
        PipelineApplyRsTable(m_Pipeline, g_WireRsBlend);
    else
        PipelineApplyRsTable(m_Pipeline, g_WireRsPlain);
    PipelineSetTextureStageTexture(m_Pipeline, 0, 0);
    PipelineApplyTssTable(m_Pipeline, 0, g_WireTss0);
    return GR_OK;
}

Genresult DACOM_API CWire2Material::Bind(MaterialSubmitContext* context)
{
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    return GR_OK;
}

Genresult DACOM_API CExclusionZoneMaterial::Bind(MaterialSubmitContext* /*Context*/)
{
    PipelineSetTextureStageTexture(m_Pipeline, 0, TextureHandleAt(m_TextureBlock));
    ApplyTssFromTextureBlock(0, m_TextureBlock);
    PipelineApplyTssTable(m_Pipeline, 0, g_ExclusionTss0);
    PipelineApplyTssTable(m_Pipeline, 1, g_ExclusionTss1);
    PipelineApplyRsTable(m_Pipeline, g_ExclusionRs);
    return GR_OK;
}

Genresult DACOM_API CEnvMapMaterial::Bind(MaterialSubmitContext* context)
{
    // 066f5af0: HRESULTs are tested only for QI and Slot22.
    m_EnvMapFlag = 0;
    const char* name = nullptr;
    IMaterial* candidate = context != nullptr
        ? context->replacedMaterial
        : nullptr;
    if (candidate != nullptr)
    {
        ScopedComponentReference batched;
        if (candidate->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        {
            (static_cast<IBatchedMaterial*>(batched.object))->Bind(context);
        }
        else
        {
            if ((g_EnvMapGlassGuard & 1) == 0)
            {
                g_EnvMapGlassGuard |= 1;
                g_EnvMapGlassCRC = DACOM_CRC::GetCRC32("GlassMaterial");
                std::atexit(FlmDestroyEnvMapGlassCRC);
            }
            m_EnvMapFlag = DACOM_CRC::GetCRC32(candidate->ClassName()) == g_EnvMapGlassCRC;
            candidate->Bind(context);
        }
        if (m_EnvMapFlag != 0)
        {
            name = "envmapglass";
        }
        else
        {
            InstanceIndex root = context->inst;
            // 066fc970 returns DAT_06704630, published by 066fca80.
            if (g_FlmEngineOuter != nullptr)
                root = g_FlmEngineOuter->GetInstanceRoot(root);
            void* found = nullptr;
            if (FlmLookupIDValue((int)((intptr_t)(root)), &found))
                name = (const char*)(found);
        }
    }

    m_EnvMapResolvedHandle = 0;
    if (name == nullptr)
    {
        if (m_TextureLibrary != nullptr && m_EnvMapTextureRecord != 0)
            m_TextureLibrary->ReleaseTextureRecord(
                (void*)(m_EnvMapTextureRecord));
        m_EnvMapTextureRecord = 0;
        m_EnvMapTexNameCRC = 0;
    }
    else
    {
        const unsigned long nameCRC = DACOM_CRC::GetCRC32(name);
        if (nameCRC != m_EnvMapTexNameCRC)
        {
            if (m_TextureLibrary != nullptr && m_EnvMapTextureRecord != 0)
                m_TextureLibrary->ReleaseTextureRecord(
                    (void*)(m_EnvMapTextureRecord));
            m_EnvMapTextureRecord = 0;
            m_EnvMapTexNameCRC = nameCRC;
            if (nameCRC != 0)
            {
                struct TextureNameQuery
                {
                    const char* name;
                    unsigned long crc;
                } query = {name, DACOM_CRC::GetCRC32(name)};
                m_TextureLibrary->FindTextureByCRC(&query,
                    (void**)(&m_EnvMapTextureRecord));
            }
        }
    }
    if (m_EnvMapTextureRecord != 0)
    {
        unsigned long out[5];
        if (m_TextureLibrary->GetTextureFrame(
                (void*)(m_EnvMapTextureRecord), 0, out) >= 0)
            m_EnvMapResolvedHandle = out[0];
    }
    if (m_EnvMapFlag != 0 || m_EnvMapResolvedHandle == 0)
        return GR_OK;

    unsigned long stage = 0;
    unsigned long probe = 1;
    PipelineGetTextureStageState(m_Pipeline, 0, 1, &probe);
    if (probe != 1)
    {
        stage = 1;
        PipelineGetTextureStageState(m_Pipeline, 1, 1, &probe);
        if (probe != 1)
            return GR_OK;
    }
    PipelineApplyTssTable(m_Pipeline, stage, g_EnvMapTss0);
    PipelineApplyTssTable(m_Pipeline, stage + 1, g_EnvMapTss1);
    PipelineSetTextureStageTexture(m_Pipeline, stage, m_EnvMapResolvedHandle);
    PipelineSetTextureStageState(m_Pipeline, stage, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEREFLECTIONVECTOR);
    PipelineSetRenderState(m_Pipeline, D3DRS_LOCALVIEWER, TRUE);
    PipelineSetRenderState(m_Pipeline, D3DRS_NORMALIZENORMALS, TRUE);
    return GR_OK;
}

namespace
{
    struct ShadowBatchedReference
    {
        void* object = nullptr;
        ~ShadowBatchedReference() noexcept(false)
        {
            if (object != nullptr)
            {
                (static_cast<IDAComponent*>(object))->Release();
                object = nullptr;
            }
        }
    };
}

Genresult DACOM_API CShadowMaterial::Bind(MaterialSubmitContext* context)
{
    // LAB_066fa3f0: cache only on the first bind; failure does not reset the latch.
    if (!m_ShadowTextureInitialized)
    {
        m_ShadowTextureLibrary = m_TextureLibrary;
        m_ShadowTextureInitialized = true;
        if (m_ShadowTextureRecord == nullptr)
        {
            struct TextureQuery { const char* name; unsigned long crc; };
            TextureQuery query = {"efxshadow", DACOM_CRC::GetCRC32("efxshadow")};
            if (m_ShadowTextureLibrary->FindTextureByCRC(&query, &m_ShadowTextureRecord) < 0)
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                    "E:\\FL\\Scratch\\Source\\FLMaterials\\shadows_inl.h", 0x24,
                    "couldnt find texture 'efxshadow' (from efx.txm?)");
            else
            {
                unsigned long frame[5];
                if (m_ShadowTextureLibrary->GetTextureFrame(m_ShadowTextureRecord, 0, frame) >= 0)
                    m_ShadowResolvedHandle = frame[0];
            }
        }
    }
    if (context == nullptr)
        return (Genresult)(-1);

    MaterialSubmitContext* submit = context;
    if (submit->replacedMaterial == nullptr)
        return (Genresult)(-1);

    int layerCount = (int)((intptr_t)(context));
    submit->replacedMaterial->GetPassCount(&layerCount);
    if ((unsigned long)(layerCount) != m_ShadowLayerCount)
        m_ShadowLayerCount = (unsigned long)(layerCount);
    ShadowBatchedReference batched;
    if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        (static_cast<IBatchedMaterial*>(batched.object))->Bind(context);
    else
        submit->replacedMaterial->Bind(context);
    return (Genresult)(-1);
}

Genresult CShadowMaterial::DrawShadow(MaterialSubmitContext* context, unsigned long prim, unsigned long start,
                                    unsigned long count, unsigned long ibStart,
                                    unsigned long indexSpan, unsigned long flags)
{
    // FUN_066fa5c0. Only the held batched reference is EH-owned; state resets are normal-path work.
    int savedZFunc;
    m_Pipeline->GetRenderState(D3DRS_ZFUNC, &savedZFunc);
    const unsigned long stage = m_ShadowLayerCount < 2 ? 1 : 0;
    m_Pipeline->SetTextureStageTexture((int)(stage), (void*)(m_ShadowResolvedHandle));
    if (stage == 1)
    {
        IRenderPipeline* tablePipeline = m_Pipeline;
        for (unsigned long index = 0; g_ShadowTss1[index] != 0; index += 2)
            tablePipeline->SetTextureStageState(1, g_ShadowTss1[index], g_ShadowTss1[index + 1]);
    }
    m_Pipeline->SetTextureStageState(stage, D3DTSS_ADDRESSU, D3DTADDRESS_CLAMP);
    m_Pipeline->SetTextureStageState(stage, D3DTSS_ADDRESSV, D3DTADDRESS_CLAMP);
    m_Pipeline->SetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, D3DTSS_TCI_CAMERASPACEPOSITION);
    m_Pipeline->SetTextureStageState(stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT3 | D3DTTFF_PROJECTED);
    MaterialSubmitContext* submit = context;
    Genresult result = (Genresult)(-1);
    if (submit != nullptr && submit->replacedMaterial != nullptr)
    {
        ShadowBatchedReference batched;
        if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
            result = (static_cast<IBatchedMaterial*>(batched.object))->Submit(context, prim, start,
                count, ibStart, indexSpan, flags);
        else
            result = submit->replacedMaterial->Submit(context, prim, start,
                count, ibStart, indexSpan, flags);
    }
    if (m_ShadowLayerCount > 1)
    {
        m_Pipeline->SetRenderState(D3DRS_LIGHTING, FALSE);
        m_Pipeline->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
        bool drawn = false;
        if ((flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
        {
            const unsigned long ibBase = submit->ibScratch->bias;
            result = m_RpDraw->DrawIndexedPrimitive(prim, start, count,
                ibBase + ibStart, indexSpan);
            drawn = result >= 0;
        }
        if (!drawn)
        {
            result = (Genresult)(-1);
            if (submit->vbListing != nullptr)
            {
                result = m_Pipeline->DrawIndexedPrimitiveVB(prim, submit->vbListing->vertexBuffer,
                    submit->vbListing->baseVertex + start, count,
                    (void*)((uintptr_t)(submit->indices) + ibStart * 2),
                    indexSpan, 0);
            }
            if (result < 0 && submit->sourceVertices != nullptr && count != 0 && indexSpan != 0)
            {
                const unsigned long requestedFvf = submit->sourceVertices->srcFvf;
                VertexMemoryLock lockOut;
                result = m_VertexBufferManager->LockVertexMemory(
                    requestedFvf, count, &lockOut);
                if (result >= 0)
                {
                    const unsigned long grantedFvf = lockOut.listing.fvf;
                    const unsigned long stride = (unsigned long)(FvfStride(grantedFvf));
                    void* destBase = (void*)((uintptr_t)(lockOut.vertices) - stride * start);
                    m_VertexBufferManager->CopyVertexData(destBase,
                        grantedFvf, submit->sourceVertices,
                        start, count);
                    m_VertexBufferManager->UnlockVertexMemory(&lockOut);
                    result = m_Pipeline->DrawIndexedPrimitiveVB(prim, lockOut.listing.vertexBuffer, lockOut.listing.baseVertex,
                        count, (void*)((uintptr_t)(submit->indices) + ibStart * 2),
                        indexSpan, 0);
                }
            }
        }
    }
    m_Pipeline->SetTextureStageState(stage, D3DTSS_TEXCOORDINDEX, stage);
    m_Pipeline->SetTextureStageState(stage, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    m_Pipeline->SetRenderState(D3DRS_ZFUNC, savedZFunc);
    m_Pipeline->SetRenderState(D3DRS_LIGHTING, TRUE);
    return result;
}

Genresult CShadowMaterial::ShadowCandidateDispatch(MaterialSubmitContext* context)
{
    if (context == nullptr)
        return (Genresult)(-1);
    MaterialSubmitContext* submit = context;
    if (submit->replacedMaterial == nullptr)
        return (Genresult)(-1);
    ShadowBatchedReference batched;
    if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        return (static_cast<IBatchedMaterial*>(batched.object))->Teardown(context);
    return submit->replacedMaterial->Teardown(context);
}

void CMaterialImpl::TeardownCandidateIgnoringResult(MaterialSubmitContext* context)
{
    // 066f42e0 / 066f5010 / 066f6240: optional candidate, result discarded.
    if (context == nullptr)
        return;
    MaterialSubmitContext* submit = context;
    if (submit->replacedMaterial == nullptr)
        return;
    ShadowBatchedReference batched;
    if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        (static_cast<IBatchedMaterial*>(batched.object))->Teardown(context);
    else
        submit->replacedMaterial->Teardown(context);
}

Genresult CMaterialImpl::SubmitCandidateGeometry(MaterialSubmitContext* context, unsigned long primType,
                                                unsigned long start, unsigned long count,
                                                unsigned long ibStart,
                                                unsigned long indexSpan,
                                                unsigned long flags)
{
    // 066f4220: caller owns the optional candidate checks and material flag.
    MaterialSubmitContext* submit = context;
    ShadowBatchedReference batched;
    if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        return (static_cast<IBatchedMaterial*>(batched.object))->Submit(context, primType, start,
            count, ibStart, indexSpan, flags);
    return submit->replacedMaterial->Submit(context, primType, start,
        count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CEngineGlowMaterial::Bind(MaterialSubmitContext* context)
{
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    PipelineApplyTssTable(m_Pipeline, 0, g_EngineGlowTss);
    PipelineApplyRsTable(m_Pipeline, g_EngineGlowRs);
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    return GR_OK;
}

Genresult DACOM_API CVisibleCounterMaterial::Bind(MaterialSubmitContext* /*Context*/)
{
    return GR_OK;
}

Genresult DACOM_API CBackdropMaterial::Bind(MaterialSubmitContext* context)
{
    if (context == nullptr)
        return (Genresult)(-1);
    MaterialSubmitContext* submit = context;
    if (submit->replacedMaterial == nullptr)
        return (Genresult)(-1);
    ShadowBatchedReference batched;
    if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        (static_cast<IBatchedMaterial*>(batched.object))->Bind(context);
    else
        submit->replacedMaterial->Bind(context);
    return (Genresult)(-1);
}

Genresult CBackdropMaterial::TeardownBackdrop(MaterialSubmitContext* context)
{
    // FUN_066f2e30 has no Context/Candidate null checks.
    MaterialSubmitContext* submit = context;
    ShadowBatchedReference batched;
    if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
        return (static_cast<IBatchedMaterial*>(batched.object))->Teardown(context);
    return submit->replacedMaterial->Teardown(context);
}

Genresult CBackdropMaterial::DrawBackdrop(MaterialSubmitContext* context, unsigned long prim, unsigned long start,
                                      unsigned long count, unsigned long ibStart,
                                      unsigned long indexSpan, unsigned long flags)
{
    if (context == nullptr)
        return (Genresult)(-1);
    MaterialSubmitContext* submit = context;
    if (submit->replacedMaterial == nullptr)
        return (Genresult)(-1);

    // 066f2ef9: capture each pipeline anew; arm only after the corresponding force.
    FlmRenderStateRestore depth(m_Pipeline, D3DRS_ZENABLE);
    depth.m_Pipeline->SetRenderState(depth.m_State, FALSE);
    depth.m_Active = true;
    FlmRenderStateRestore depthWrite(m_Pipeline, D3DRS_ZWRITEENABLE);
    depthWrite.m_Pipeline->SetRenderState(depthWrite.m_State, FALSE);
    depthWrite.m_Active = true;
    FlmRenderStateRestore depthFunction(m_Pipeline, D3DRS_ZFUNC);
    depthFunction.m_Pipeline->SetRenderState(depthFunction.m_State, 8);
    depthFunction.m_Active = true;
    Genresult result;
    {
        ShadowBatchedReference batched;
        if (submit->replacedMaterial->QueryInterface(Iids::g_BatchedMaterial, &batched.object) >= 0)
            result = (static_cast<IBatchedMaterial*>(batched.object))->Submit(context, prim, start,
                count, ibStart, indexSpan, flags);
        else
            result = submit->replacedMaterial->Submit(context, prim, start,
                count, ibStart, indexSpan, flags);
    }
    // Reverse construction order on normal and EH paths.
    depthFunction.Restore();
    depthWrite.Restore();
    depth.Restore();
    return result;
}

Genresult DACOM_API CPlanetWaterMaterial::Bind(MaterialSubmitContext* context)
{
    SetMaterialBlock(m_Pipeline, m_MaterialBlock);
    if (ContextWantsColorVertex(context))
        PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, TRUE);
    PipelineSetTextureStageTexture(m_Pipeline, 0, TextureHandleAt(m_TextureBlock));
    ApplyTssFromTextureBlock(0, m_TextureBlock);
    PipelineApplyTssTable(m_Pipeline, 0, g_PlanetTss0);
    PipelineApplyTssTable(m_Pipeline, 1, g_PlanetTss1);
    if (m_AlphaBlend != 0)
        PipelineApplyRsTable(m_Pipeline, g_PlanetRsBlend);
    else
        PipelineApplyRsTable(m_Pipeline, g_PlanetRsPlain);
    if (m_MatAnim == nullptr)
        return GR_OK;

    // Animated water supplies a UV matrix and enables the corresponding texture transform.
    float uvTransform[16];
    std::memset(uvTransform, 0, sizeof(uvTransform));
    if (m_MatAnim->FillUVMatrix(uvTransform) != 0)
    {
        PipelineSetTextureStageState(m_Pipeline, 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_COUNT2);
        PipelineSetTextureStageTransform(m_Pipeline, 0, uvTransform);
    }
    return GR_OK;
}

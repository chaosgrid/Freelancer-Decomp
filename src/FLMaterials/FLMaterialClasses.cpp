// The game material classes of flmaterials.dll other than CWire2Material, each class's
// members together: parameter tables, initialization, bind, submit and teardown through
// the fixed-function pipeline.
//
// Retail: flmaterials.dll, FLMaterials\FLMaterials.cpp and shadows_inl.h.

#include "FLMaterialsInternal.h"
#include "EngBase/EngBase.h" // IEngine
#include "Port/BitCast.h"
#include "Render/FvfSize.h"
#include "X86Math/X86Math.h" // CI3DMathEngine

#include <cmath>
#include <cstring>

// Helpers local to this file.
namespace
{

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

    // DAT_0670402C = 0x3F4CCCCD; DAT_06702818 ≈ 0.99.
    const float GLASS_RAISE_THRESHOLD = 0.8f;
    const double WIRE_BLEND_THRESHOLD = 0.99;

    // DAT_06702810 is double 255. Retail (066fb320..066fb32c) multiplies under
    // the caller's rounding mode, then MSVCRT _ftol truncates to 64 bits; the
    // low byte is kept, with no clamp.
    const double FLM_WIRE_COLOR_SCALE = 255.0;

    // Native descriptor objects keep the three typed resources alive until
    // module teardown. An array gives reverse destruction and EH cleanup.
    struct FlmOwnedDescriptor
    {
        FlmMaterialParamDesc entry = {};
        ~FlmOwnedDescriptor() noexcept(false)
        {
            entry.Reset();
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
            if (m_Descriptors[0].entry.m_Type0 != 0)
                return;
            for (unsigned long index = 0; index < count; ++index)
            {
                const FlmMaterialParamDesc& seed = seeds[index];
                const bool vector = seed.m_Type0 >= MATERIAL_PARAM_FLOAT && seed.m_Type0 <= MATERIAL_PARAM_VECTOR4;
                const void* value0 = vector ? seed.m_Value0 : (const void*)(seed.m_Value0[0]);
                const void* value1 = vector ? seed.m_Value1 : (const void*)(seed.m_Value1[0]);
                const void* value2 = vector ? seed.m_Value2 : (const void*)(seed.m_Value2[0]);
                m_Descriptors[index].entry.Set((int)(seed.m_Type0), seed.m_Path, seed.m_ShortTag, seed.m_Name,
                                               seed.m_Metadata, value0, value1, value2);
            }
        }
    };
    static_assert(sizeof(FlmOwnedDescriptor) == FLM_PARAM_DESC_SIZE, "Descriptor stride");

    struct FlmWireParameterState
    {
        FlmMaterialParamDesc entry;
        bool constructed;
    };
    FlmWireParameterState g_FlmWireParameters = {};
    FlmWireParameterState g_FlmWire2Parameters = {};

    // FUN_066fba30 / FUN_066fc7f0: each callback owns its separate one-entry table.
    void FlmDestroyWireParameters()
    {
        g_FlmWireParameters.entry.Reset();
    }

    void FlmDestroyWire2Parameters()
    {
        g_FlmWire2Parameters.entry.Reset();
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

    // DAT_06704060 / 067022C4 / 067022C8 / 06701394 — FUN_066F8C50.
    const float NOMAD_PERIOD = 5.0f;
    const float NOMAD_COLOR_SCALE = 255.0f;
    const double NOMAD_HALF = 0.5; // double DAT_067022c8
    const unsigned long NOMAD_COLOR_LO = 0x000AEAF5;
    const unsigned long NOMAD_COLOR_HI = 0x000AFFE6;
    CI3DMathEngine* g_NomadMath = nullptr;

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

    void NomadComposeViewWorld(const Transform* world, const Transform* view, Transform* out) // FUN_066f9500
    {
        if (g_NomadMath == nullptr)
            g_NomadMath = Create3DMathEngine(); // FUN_067006d0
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
            g_NomadMath = Create3DMathEngine(); // FUN_067006d0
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
        const unsigned long colorOffset = (unsigned long)(FvfPositionSize(fvf) + FvfNormalSize(fvf));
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
} // namespace

unsigned char FlmWireColorByte(float component)
{
    return (unsigned char)(long long)(component * FLM_WIRE_COLOR_SCALE);
}

// LAB_066fb090 / LAB_066fbd20: construction guard precedes construction;
// m_Type0 independently gates the mutable defaults on every invocation.
void* FlmWireColorDescBase(bool wire2)
{
    FlmWireParameterState& state = wire2 ? g_FlmWire2Parameters : g_FlmWireParameters;
    if (!state.constructed)
    {
        state.constructed = true;
        state.entry.Construct();
        std::atexit(wire2 ? FlmDestroyWire2Parameters : FlmDestroyWireParameters);
    }
    FlmMaterialParamDesc& entry = state.entry;
    if (entry.m_Type0 != 0)
        return &entry;

    // Raw PE: 067016bc=Dc, 06702808=Color, 067016d4=empty;
    // Wire 067026cc / Wire2 06702868 both contain four 1.0f words.
    const unsigned long white[4] = {0x3f800000ul, 0x3f800000ul, 0x3f800000ul, 0x3f800000ul};
    entry.m_Path = 0;
    entry.m_ShortTag = "Dc";
    entry.m_Name = "Color";
    entry.m_Metadata = "";
    FlmReleaseTypedValue(&entry.m_Type0);
    entry.m_Value0[3] = white[3];
    entry.m_Value0[0] = white[0];
    const bool releaseSecond = entry.m_Type1 != MATERIAL_PARAM_VECTOR4;
    entry.m_Type0 = MATERIAL_PARAM_VECTOR4;
    entry.m_Value0[2] = white[2];
    entry.m_Value0[1] = white[1];
    if (releaseSecond)
        FlmReleaseTypedValue(&entry.m_Type1);
    // Wire 067026bc / Wire2 06702858: four zero words.
    entry.m_Value1[3] = 0;
    entry.m_Value1[0] = 0;
    entry.m_Type1 = MATERIAL_PARAM_VECTOR4;
    entry.m_Value1[2] = 0;
    entry.m_Value1[1] = 0;
    FlmSetDescriptorSubBlockValue(&entry.m_Type2, MATERIAL_PARAM_VECTOR4, white);
    return &entry;
}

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
            FvfPositionSize(lockOut.listing.fvf) + FvfNormalSize(lockOut.listing.fvf));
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

CBackdropMaterial::CBackdropMaterial() : m_Backdrop(0), m_BackdropNameMatchCopy(0) {}

Genresult DACOM_API CBackdropMaterial::Teardown(MaterialSubmitContext* context)
{
    return TeardownBackdrop(context);
}

Genresult DACOM_API CBackdropMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                              unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                              unsigned long flags)
{
    return DrawBackdrop(context, primType, start, count, ibStart, indexSpan, flags);
}

// Slot 20. The Glass and Nomad classes answer one name for all of their factory names.
const char* __thiscall CBackdropMaterial::ClassName()
{
    return (m_Backdrop != 0) ? g_NameBackdropMaterial : g_NameStarsphereMaterial;
}

Genresult __thiscall CBackdropMaterial::InitializeFromDescriptor(void* arg)
{
    const AggDesc14* agg = static_cast<const AggDesc14*>(arg);
    m_Backdrop = std::strcmp(agg->interfaceName, g_NameBackdropMaterial) == 0 ? 1 : 0;
    m_BackdropNameMatchCopy = m_Backdrop; // Retail stores the same predicate twice.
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

Genresult DACOM_API CCloakMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    return GR_OK;
}

Genresult DACOM_API CCloakMaterial::Teardown(MaterialSubmitContext* context)
{
    // LAB_066f42e0.
    TeardownCandidateIgnoringResult(context);
    return GR_OK;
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

Genresult DACOM_API CCloakMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0x2a; // 066f3ff0
    return GR_OK;
}

const char* __thiscall CCloakMaterial::ClassName() { return g_NameCloakMaterial; }

unsigned long __thiscall CCloakMaterial::GetParameterTable(void** outBase)
{
    // DAT_066f37d0 builds the first ten Colorize descriptors: Ambient is type 4, including its
    // fourth component; no Colorize Options entry.
    const void* table = FlmColorizeParamsBase(true);
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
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

CColorizeMaterial::CColorizeMaterial() : m_ColorizeExtraW(0.0f), m_ColorizeOptionsFlags(0)
{
    SeedWhiteMaterialBlock();
}

Genresult DACOM_API CColorizeMaterial::ApplyVerify(void* /*Context*/, void* /*Extra*/)
{
    return GR_OK;
}

Genresult DACOM_API CColorizeMaterial::Teardown(MaterialSubmitContext* context)
{
    // LAB_066f5010.
    TeardownCandidateIgnoringResult(context);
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

const char* __thiscall CColorizeMaterial::ClassName() { return g_NameColorizeMaterial; }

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

unsigned long __thiscall CColorizeMaterial::GetParameterTable(void** outBase)
{
    // The eleven-property schema.
    const void* table = FlmColorizeParamsBase(false);
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 11;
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
            FlmMaterialParamDesc entry = {};
            ~ScopedParameterDescriptor() noexcept(false) { entry.Reset(); }
        } descriptor;

        const Genresult descriptorResult = submit->replacedMaterial->GetParameterDescriptor(5, &descriptor.entry);
        if (descriptorResult == GR_OK)
        {
            const char* shortTag = descriptor.entry.m_ShortTag;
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

CEngineGlowMaterial::CEngineGlowMaterial() : m_Unread68(0)
{
    SeedWhiteMaterialBlock();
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

Genresult DACOM_API CEngineGlowMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x0a : 0x08; // 066f56e0
    return GR_OK;
}

const char* __thiscall CEngineGlowMaterial::ClassName() { return g_NameEngineGlowMaterial; }

Genresult __thiscall CEngineGlowMaterial::InitializeFromDescriptor(void* /*Arg*/)
{
    // 066f6a40.
    m_Unread68 = 0;
    return GR_OK;
}

unsigned long __thiscall CEngineGlowMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CEngineGlowMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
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

CEnvMapMaterial::CEnvMapMaterial()
    : m_EnvMapTextureRecord(0), m_EnvMapFlag(0), m_EnvMapResolvedHandle(0), m_EnvMapTexNameCRC(0)
{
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

Genresult DACOM_API CEnvMapMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                            unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                            unsigned long flags)
{
    return SubmitEnvMapGeometry(m_Pipeline, m_RpDraw, m_VertexBufferManager, m_EnvMapFlag,
                           m_EnvMapResolvedHandle, context, primType, start, count, ibStart, indexSpan, flags);
}

Genresult DACOM_API CEnvMapMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x0a : 0x08; // 066f56e0
    return GR_OK;
}

const char* __thiscall CEnvMapMaterial::ClassName() { return g_NameEnvMapMaterial; }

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
                NameKey query = {name, DACOM_CRC::GetCRC32(name)};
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

CExclusionZoneMaterial::CExclusionZoneMaterial() : m_Unread68(0) {}

Genresult DACOM_API CExclusionZoneMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                   unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                   unsigned long flags)
{
    return SubmitExclusionGeometry(m_Pipeline, m_RpDraw, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags,
                              m_MaterialBlock);
}

Genresult DACOM_API CExclusionZoneMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x2a : 0x28; // 066f8010
    return GR_OK;
}

const char* __thiscall CExclusionZoneMaterial::ClassName() { return g_NameExclusionZoneMaterial; }

Genresult __thiscall CExclusionZoneMaterial::InitializeFromDescriptor(void* /*Arg*/)
{
    // 066f6a40.
    m_Unread68 = 0;
    return GR_OK;
}

unsigned long __thiscall CExclusionZoneMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CExclusionZoneMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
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

Genresult DACOM_API CGlassMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                           unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                           unsigned long flags)
{
    return SubmitGlassGeometry(m_Pipeline, m_RpDraw, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags);
}

const char* __thiscall CGlassMaterial::ClassName() { return g_NameGlassMaterial; }

unsigned long __thiscall CGlassMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CGlassMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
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

Genresult DACOM_API CHUDIconMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x2a : 0x28; // 066f8010
    return GR_OK;
}

const char* __thiscall CHUDIconMaterial::ClassName() { return g_NameHUDIconMaterial; }

unsigned long __thiscall CHUDIconMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CHUDIconMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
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

CNomadMaterial::CNomadMaterial()
    : m_NomadBendElapsed(0.0f),
      m_NomadElapsed(0.0f),
      m_NomadRegular(0),
      m_SecondTexture(0),
      m_StageCounter(0)
{
    for (int index = 0; index < 3; ++index)
        m_NomadDiffuseColor[index] = 0.0f;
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

Genresult DACOM_API CNomadMaterial::ResolveTextures(float delta)
{
    if (m_NomadRegular != 0)
        m_NomadBendElapsed = (float)((double)(delta) + m_NomadBendElapsed);
    m_NomadElapsed = (float)((double)(delta) + m_NomadElapsed);
    return CMaterialImpl::ResolveTextures(delta);
}

Genresult DACOM_API CNomadMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    // 066f8bd0: unconditional.
    PipelineSetRenderState(m_Pipeline, D3DRS_COLORVERTEX, FALSE);
    return GR_OK;
}

Genresult DACOM_API CNomadMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                           unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                           unsigned long flags)
{
    return SubmitNomadGeometry(m_SecondTexture, m_NomadElapsed, m_StageCounter, m_VertexBufferManager,
                       m_Pipeline, context, primType, start, count, ibStart, indexSpan);
}

Genresult DACOM_API CNomadMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0xa2; // 066f8930
    return GR_OK;
}

const char* __thiscall CNomadMaterial::ClassName() { return g_NameNomadMaterial; }

Genresult __thiscall CNomadMaterial::InitializeFromDescriptor(void* arg)
{
    // Both accumulators are reset before the required name lookup.
    m_NomadElapsed = 0.0f;
    m_NomadBendElapsed = 0.0f;
    const AggDesc14* agg = static_cast<const AggDesc14*>(arg);
    m_NomadRegular = std::strcmp(agg->interfaceName, g_NameNomadNoBendy) == 0 ? 0 : 1;
    m_SecondTexture = 1;
    return GR_OK;
}

unsigned long __thiscall CNomadMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmNomadParamsBase();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 9;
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

CPlanetWaterMaterial::CPlanetWaterMaterial() : m_MatAnim(nullptr) {}

CPlanetWaterMaterial::~CPlanetWaterMaterial() noexcept(false)
{
    // 066fa160.
    if (m_MatAnim != nullptr)
    {
        m_MatAnim->Release();
        m_MatAnim = nullptr;
    }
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
        NameKey query = {m_InstanceName, DACOM_CRC::GetCRC32(m_InstanceName)};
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

Genresult DACOM_API CPlanetWaterMaterial::Teardown(MaterialSubmitContext* context)
{
    // 066f9e50.
    if (m_MatAnim != nullptr)
        PipelineSetTextureStageState(m_Pipeline, 0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
    return CMaterialImpl::Teardown(context);
}

Genresult DACOM_API CPlanetWaterMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                                 unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                                 unsigned long flags)
{
    // FUN_066f9ea0.
    return SubmitPlanetWaterGeometry(m_Pipeline, m_RpDraw, m_VertexBufferManager, context, primType, start, count, ibStart, indexSpan, flags);
}

const char* __thiscall CPlanetWaterMaterial::ClassName() { return g_NamePlanetWaterMaterial; }

unsigned long __thiscall CPlanetWaterMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CPlanetWaterMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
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

CShadowMaterial::CShadowMaterial()
    : m_ShadowLayerCount(0),
      m_ShadowTextureLibrary(nullptr),
      m_ShadowResolvedHandle(0),
      m_ShadowTextureRecord(nullptr),
      m_ShadowTextureInitialized(false)
{
    SeedWhiteMaterialBlock();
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

Genresult DACOM_API CShadowMaterial::Teardown(MaterialSubmitContext* context)
{
    return ShadowCandidateDispatch(context);
}

Genresult DACOM_API CShadowMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                            unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                            unsigned long flags)
{
    return DrawShadow(context, primType, start, count, ibStart, indexSpan, flags);
}

const char* __thiscall CShadowMaterial::ClassName() { return g_NameShadowMaterial; }

Genresult DACOM_API CShadowMaterial::Bind(MaterialSubmitContext* context)
{
    // LAB_066fa3f0: cache only on the first bind; failure does not reset the latch.
    if (!m_ShadowTextureInitialized)
    {
        m_ShadowTextureLibrary = m_TextureLibrary;
        m_ShadowTextureInitialized = true;
        if (m_ShadowTextureRecord == nullptr)
        {
            NameKey query = {"efxshadow", DACOM_CRC::GetCRC32("efxshadow")};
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

Genresult DACOM_API CVisibleCounterMaterial::Teardown(MaterialSubmitContext* /*Context*/)
{
    return GR_OK;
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

Genresult DACOM_API CVisibleCounterMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x0a : 0x08; // 066f56e0
    return GR_OK;
}

const char* __thiscall CVisibleCounterMaterial::ClassName() { return g_NameVisibleCounterMaterial; }

Genresult DACOM_API CVisibleCounterMaterial::Bind(MaterialSubmitContext* /*Context*/)
{
    return GR_OK;
}

CWireMaterial::CWireMaterial()
    : m_WireColorR(0.0f), m_WireColorG(0.0f), m_WireColorB(0.0f), m_WireColorA(0.0f), m_WireColorARGB(0),
      m_WireGroupIndex(0)
{
    SeedWhiteMaterialBlock();
}

Genresult DACOM_API CWireMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                          unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                          unsigned long flags)
{
    return SubmitWireGeometry(m_WireColorARGB, m_Pipeline, m_VertexBufferManager, &m_WireGroupIndex, context, start,
                      count, indexSpan);
}

Genresult DACOM_API CWireMaterial::GetRenderFlags(unsigned long* out)
{
    *out = 0xa0; // 066fb1e0
    return GR_OK;
}

const char* __thiscall CWireMaterial::ClassName() { return g_NameWireMaterial; }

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

unsigned long __thiscall CWireMaterial::GetParameterTable(void** outBase)
{
    void* table = FlmWireColorDescBase(false);
    if (outBase != nullptr)
        *outBase = table;
    return 1;
}

void* __thiscall CWireMaterial::GetParameterAddress(unsigned long index)
{
    // 066fbe40: only index zero, the RGBA storage.
    if (index != 0)
        return nullptr;
    return &m_WireColorR;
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

CHUDAnimMaterial::CHUDAnimMaterial() : m_MatAnim(nullptr), m_HUDAnimFlag(0), m_MaterialLibrary(nullptr)
{
    SeedWhiteMaterialBlock();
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

Genresult DACOM_API CHUDAnimMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                             unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                             unsigned long flags)
{
    // LAB_06700260.
    return SubmitHUDAnimatedGeometry(m_HUDAnimFlag, m_RpDraw, m_Pipeline, m_VertexBufferManager, context, primType, start, count,
                         ibStart, indexSpan, flags);
}

Genresult DACOM_API CHUDAnimMaterial::GetRenderFlags(unsigned long* out)
{
    *out = m_AlphaBlend != 0 ? 0x0a : 0x08; // 066f56e0
    return GR_OK;
}

const char* __thiscall CHUDAnimMaterial::ClassName() { return g_NameHUDAnimMaterial; }

unsigned long __thiscall CHUDAnimMaterial::GetParameterTable(void** outBase)
{
    const void* table = FlmGenericParamsBase<CHUDAnimMaterial>();
    if (outBase != nullptr)
        *outBase = const_cast<void*>(table);
    return 10;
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

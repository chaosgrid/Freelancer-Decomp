// The render pipeline implementation: the Direct3D 9 translation of retail's Direct3D 8
// renderer. Device creation and reset, render-state and texture-stage caches, transforms,
// lights, vertex and index buffers, textures, gamma, drawing, and DllMain registration.
//
// Function order and names follow retail; each member carries a "// RP8: <owner>::<Name>"
// line naming its retail original. The retail addresses are evidence for rp8.dll and do not
// claim that the D3D9 calls are retail. Where Direct3D 9 cannot reproduce retail exactly the
// code says "RP9-GAP:"; docs/re/rp9.md lists them with the D3D8 -> D3D9 translation table.
//
// Retail: rp8.dll, Src\RenderPipeline\DX8\rp_dx8.cpp, dx8_texture.h, dx8_index_buffer.h,
// dx8_vertex_buffer.h, dx8_shader_inl.h, Src\RenderPipeline\StateCache.cpp and
// Src\RenderPipeline\RPUL\Pixel.cpp.

#include "RP9Internal.h"
#include "Port/BitCast.h"
#include "Mgsdb.h"
#include "ReadFile/ReadFile.h"
#include "Render/Slots.h"
#include "X86Math/X86Math.h"
#include "Port/MsvcrtCompat.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ddraw.h>
#include <map>
#include <new>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "dacom.lib")
#pragma comment(lib, "ddraw.lib")
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "version.lib")

// Zero-SDK D3D9 image, surface, texture, and HRESULT helpers (replaces D3DX9 / DxErr).
#include "Image.h"

// IRPTexture::GetImageInfo hands the caller's D3DX 8.1 D3DXIMAGE_INFO (d3dx8tex.h: Width, Height,
// Depth, MipLevels, Format, ResourceType, ImageFileFormat) to Rp9GetImageInfoFromMemory, whose
// record has the same tag and the same seven dwords; D3DXIFF_DDS is 4 in both (Shading's
// load_dds_mips tests it).
static_assert(sizeof(_D3DXIMAGE_INFO) == 0x1C, "D3DX9 D3DXIMAGE_INFO is the D3DX8 7-dword record");
static_assert(offsetof(_D3DXIMAGE_INFO, Format) == 0x10, "D3DXIMAGE_INFO Format");
static_assert(offsetof(_D3DXIMAGE_INFO, ResourceType) == 0x14, "D3DXIMAGE_INFO ResourceType");
static_assert(offsetof(_D3DXIMAGE_INFO, ImageFileFormat) == 0x18, "D3DXIMAGE_INFO ImageFileFormat");
static_assert(D3DXIFF_DDS == 4 && D3DXIFF_DIB == 6, "D3DXIMAGE_FILEFORMAT ids 0..6 match D3DX8");

namespace
{
    // Retail pushes one literal per kind: "%s(%d) : WARNING:General:%s" (184 sites),
    // "... NOTICE ..." (24), "... ERROR ..." (1); the %s-substituted kind below yields the
    // same text.
    const char g_FdumpFmt[] = "%s(%d) : %s:General:%s";
    // __FILE__ strings pushed by the retail FDUMP sites (read from rp8.dll .data).
    const char g_SrcRpDx8[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\DX8\\rp_dx8.cpp";
    const char g_SrcDx8Texture[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\DX8\\dx8_texture.h";
    const char g_SrcDx8ShaderInl[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\DX8\\dx8_shader_inl.h";
    const char g_SrcDx8IndexBuffer[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\DX8\\dx8_index_buffer.h";
    const char g_SrcDx8VertexBuffer[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\DX8\\dx8_vertex_buffer.h";
    const char g_SrcStateCache[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\StateCache.cpp";
    const char g_SrcPixel[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\RenderPipeline\\RPUL\\Pixel.cpp";

    // ---- Direct3D 8 numbering kept by the caches (dx8/include/d3d8types.h) ----
    //
    // The render-state and texture-stage caches stay indexed in D3D8 numbers, so every Get*
    // answers exactly what RP8 answers. Only the values sent to the device are translated.
    // d3d8types.h cannot be included here, hence the named literals.

    // D3DRENDERSTATETYPE values that Direct3D 9 dropped (d3d8types.h lines 324..388).
    const unsigned int D3D8_RS_LINE_PATTERN = 10;               // D3DRS_LINEPATTERN
    const unsigned int D3D8_RS_Z_VISIBLE = 30;                  // D3DRS_ZVISIBLE
    const unsigned int D3D8_RS_EDGE_ANTIALIAS = 40;             // D3DRS_EDGEANTIALIAS
    const unsigned int D3D8_RS_Z_BIAS = 47;                     // D3DRS_ZBIAS
    const unsigned int D3D8_RS_SOFTWARE_VERTEX_PROCESSING = 153; // D3DRS_SOFTWAREVERTEXPROCESSING
    const unsigned int D3D8_RS_PATCH_SEGMENTS = 164;            // D3DRS_PATCHSEGMENTS

    // D3DTEXTURESTAGESTATETYPE values that Direct3D 9 moved to sampler states (d3d8types.h
    // lines 446..458). The values they carry (D3DTEXTUREADDRESS, D3DTEXTUREFILTERTYPE, D3DCOLOR,
    // float bits, DWORD) keep their encoding in D3D9.
    const unsigned long D3D8_TSS_ADDRESS_U = 13;      // D3DTSS_ADDRESSU
    const unsigned long D3D8_TSS_ADDRESS_V = 14;      // D3DTSS_ADDRESSV
    const unsigned long D3D8_TSS_BORDER_COLOR = 15;   // D3DTSS_BORDERCOLOR
    const unsigned long D3D8_TSS_MAG_FILTER = 16;     // D3DTSS_MAGFILTER
    const unsigned long D3D8_TSS_MIN_FILTER = 17;     // D3DTSS_MINFILTER
    const unsigned long D3D8_TSS_MIP_FILTER = 18;     // D3DTSS_MIPFILTER
    const unsigned long D3D8_TSS_MIP_MAP_LOD_BIAS = 19; // D3DTSS_MIPMAPLODBIAS
    const unsigned long D3D8_TSS_MAX_MIP_LEVEL = 20;   // D3DTSS_MAXMIPLEVEL
    const unsigned long D3D8_TSS_MAX_ANISOTROPY = 21; // D3DTSS_MAXANISOTROPY
    const unsigned long D3D8_TSS_ADDRESS_W = 25;      // D3DTSS_ADDRESSW

    // One map insertion of FUN_06d01c68 / FUN_06d19530 / FUN_06d176e0 / FUN_06d19c30: the
    // arguments of FUN_06d175f0 / FUN_06d176a0 (id, name, default, value 0, enabled), in the
    // order the listing inserts them. Names are the rp8.dll .data strings.
    struct Rp9PropertyInit
    {
        int id;
        const char* name;
        unsigned long defaultValue;
        unsigned char enabled;
    };

    // FUN_06d01c68, map object+0x278.
    const Rp9PropertyInit g_PipelineProperties[] = {
        {PIPELINE_STATE_TEXTURE, "TEXTURE", 0x1, 1},
        {PIPELINE_STATE_LIGHTING, "LIGHTING", 0x1, 1},
        {PIPELINE_STATE_VIEWSPACE_LIGHTS, "VIEWSPACE_LIGHTS", 0x1, 1},
        {PIPELINE_STATE_STATE_CACHE, "STATE_CACHE", 0x1, 1},
        {PIPELINE_STATE_CLEAR_COLOR, "CLEAR_COLOR", 0x0, 1},
        {PIPELINE_STATE_CLEAR_Z_DEPTH, "CLEAR_ZDEPTH", 0x3F800000, 1},
        {PIPELINE_STATE_CLEAR_STENCIL, "CLEAR_STENCIL", 0xFFFFFFFF, 1},
        {PIPELINE_STATE_TEXTURE_LOD, "TEXTURE_LOD", 0x1, 1},
        {PIPELINE_STATE_TEXTURE_ALLOW8_BIT, "TEXTURE_ALLOW_8BIT", 0x0, 1},
        {PIPELINE_STATE_TEXTURE_ALLOW32_BIT, "TEXTURE_ALLOW_32BIT", 0x1, 1},
        {PIPELINE_STATE_TEXTURE_ALLOW_DXT, "TEXTURE_ALLOW_DXT", 0x1, 1},
        {PIPELINE_STATE_STAGE_COUNT, "BROKEN_MULTITEXTURE", 0x1, 1},
        {PIPELINE_STATE_BROKEN_MOD2X, "BROKEN_MOD2X", 0x0, 1},
        {PIPELINE_STATE_BROKEN_FLIP, "BROKEN_FLIP", 0x0, 1},
    };

    // FUN_06d19530, map object+0x28C: disabled until startup finds the key in the INI.
    const Rp9PropertyInit g_AbilityProperties[] = {
        {Render::DEVICE_ABILITY_GEOMETRY, "DEVICE_GEOMETRY", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, "TEXTURE_SQUARE_ONLY", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH, "TEXTURE_MAX_WIDTH", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT, "TEXTURE_MAX_HEIGHT", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS, "TEXTURE_CUBEMAPS", 0x0, 0},
        {Render::DEVICE_ABILITY_DEPTH_BIAS, "DEPTH_BIAS", 0x0, 0},
        {Render::DEVICE_ABILITY_FOG_VERTEX, "FOG_VERTEX", 0x0, 0},
        {Render::DEVICE_ABILITY_FOG_PIXEL, "FOG_PIXEL", 0x0, 0},
        {Render::DEVICE_ABILITY_FOG_RANGE, "FOG_RANGE", 0x0, 0},
        {Render::DEVICE_ABILITY_FOG_W, "FOG_W", 0x0, 0},
        {Render::DEVICE_ABILITY_RASTER_ANTIALIAS_EDGES, "RASTER_ANTIALIASEDGES", 0x0, 0},
        {Render::DEVICE_ABILITY_SUPPORT_LEVEL, "DEVICE_SUPPORT_LEVEL", 0x0, 0},
        {Render::DEVICE_ABILITY_TEXTURE_TRILINEAR, "TEXTURE_TRILINEAR", 0x0, 0},
        {Render::DEVICE_ABILITY_BAD_MODE, "DEVICE_BAD_MODE", 0x0, 0},
        {Render::DEVICE_ABILITY_BAD4444, "DEVICE_BAD_4444", 0x0, 0},
    };

    // FUN_06d176e0, map object+0x2A0 (D3DRENDERSTATETYPE ids).
    const Rp9PropertyInit g_RenderStateProperties[] = {
        {D3DRS_ZENABLE, "ZENABLE", D3DZB_TRUE, 1},
        {D3DRS_FILLMODE, "FILLMODE", D3DFILL_SOLID, 1},
        {D3DRS_SHADEMODE, "SHADEMODE", D3DSHADE_GOURAUD, 1},
        {D3D8_RS_LINE_PATTERN, "LINEPATTERN", 0x0, 1},
        {D3DRS_ZWRITEENABLE, "ZWRITEENABLE", 0x1, 1},
        {D3DRS_ALPHATESTENABLE, "ALPHATESTENABLE", 0x0, 1},
        {D3DRS_LASTPIXEL, "LASTPIXEL", 0x1, 1},
        {D3DRS_SRCBLEND, "SRCBLEND", D3DBLEND_ONE, 1},
        {D3DRS_DESTBLEND, "DESTBLEND", D3DBLEND_ZERO, 1},
        {D3DRS_CULLMODE, "CULLMODE", D3DCULL_NONE, 1},
        {D3DRS_ZFUNC, "ZFUNC", D3DCMP_LESS, 1},
        {D3DRS_ALPHAREF, "ALPHAREF", 0x0, 1},
        {D3DRS_ALPHAFUNC, "ALPHAFUNC", D3DCMP_ALWAYS, 1},
        {D3DRS_DITHERENABLE, "DITHERENABLE", 0x0, 1},
        {D3DRS_ALPHABLENDENABLE, "ALPHABLENDENABLE", 0x0, 1},
        {D3DRS_FOGENABLE, "FOGENABLE", 0x0, 1},
        {D3DRS_SPECULARENABLE, "SPECULARENABLE", 0x0, 1},
        {D3D8_RS_Z_VISIBLE, "ZVISIBLE", 0x1, 1},
        {D3DRS_FOGCOLOR, "FOGCOLOR", 0x0, 1},
        {D3DRS_FOGTABLEMODE, "FOGTABLEMODE", D3DFOG_EXP, 1},
        {D3DRS_FOGSTART, "FOGSTART", 0x0, 1},
        {D3DRS_FOGEND, "FOGEND", 0x0, 1},
        {D3DRS_FOGDENSITY, "FOGDENSITY", 0x0, 1},
        {D3D8_RS_EDGE_ANTIALIAS, "EDGEANTIALIAS", 0x0, 1},
        {D3D8_RS_Z_BIAS, "ZBIAS", 0x0, 1},
        {D3DRS_RANGEFOGENABLE, "RANGEFOGENABLE", 0x0, 1},
        {D3DRS_STENCILENABLE, "STENCILENABLE", 0x0, 1},
        {D3DRS_STENCILFAIL, "STENCILFAIL", D3DSTENCILOP_KEEP, 1},
        {D3DRS_STENCILZFAIL, "STENCILZFAIL", D3DSTENCILOP_KEEP, 1},
        {D3DRS_STENCILPASS, "STENCILPASS", D3DSTENCILOP_KEEP, 1},
        {D3DRS_STENCILFUNC, "STENCILFUNC", D3DCMP_ALWAYS, 1},
        {D3DRS_STENCILREF, "STENCILREF", 0xFFFFFFFF, 1},
        {D3DRS_STENCILMASK, "STENCILMASK", 0xFFFFFFFF, 1},
        {D3DRS_STENCILWRITEMASK, "STENCILWRITEMASK", 0xFFFFFFFF, 1},
        {D3DRS_TEXTUREFACTOR, "TEXTUREFACTOR", 0x0, 1},
        {D3DRS_WRAP0, "WRAP0", 0x0, 1},
        {D3DRS_WRAP1, "WRAP1", 0x0, 1},
        {D3DRS_WRAP2, "WRAP2", 0x0, 1},
        {D3DRS_WRAP3, "WRAP3", 0x0, 1},
        {D3DRS_WRAP4, "WRAP4", 0x0, 1},
        {D3DRS_WRAP5, "WRAP5", 0x0, 1},
        {D3DRS_WRAP6, "WRAP6", 0x0, 1},
        {D3DRS_WRAP7, "WRAP7", 0x0, 1},
        {D3DRS_CLIPPING, "CLIPPING", 0x1, 1},
        {D3DRS_LIGHTING, "LIGHTING", 0x0, 1},
        {D3DRS_AMBIENT, "AMBIENT", 0x0, 1},
        {D3DRS_FOGVERTEXMODE, "FOGVERTEXMODE", D3DFOG_NONE, 1},
        {D3DRS_COLORVERTEX, "COLORVERTEX", 0x0, 1},
        {D3DRS_LOCALVIEWER, "LOCALVIEWER", 0x0, 1},
        {D3DRS_NORMALIZENORMALS, "NORMALIZENORMALS", 0x0, 1},
        {D3DRS_DIFFUSEMATERIALSOURCE, "DIFFUSEMATERIALSOURCE", D3DMCS_COLOR1, 1},
        {D3DRS_SPECULARMATERIALSOURCE, "SPECULARMATERIALSOURCE", D3DMCS_COLOR2, 1},
        {D3DRS_AMBIENTMATERIALSOURCE, "AMBIENTMATERIALSOURCE", D3DMCS_COLOR2, 1},
        {D3DRS_EMISSIVEMATERIALSOURCE, "EMISSIVEMATERIALSOURCE", D3DMCS_MATERIAL, 1},
        {D3DRS_VERTEXBLEND, "VERTEXBLEND", D3DVBF_DISABLE, 1},
        {D3DRS_CLIPPLANEENABLE, "CLIPPLANEENABLE", 0x0, 1},
        {D3D8_RS_SOFTWARE_VERTEX_PROCESSING, "SOFTWAREVERTEXPROCESSING", 0x0, 1},
        {D3DRS_POINTSIZE, "POINTSIZE", 0x3F800000, 1},
        {D3DRS_POINTSIZE_MIN, "POINTSIZE_MIN", 0x3F800000, 1},
        {D3DRS_POINTSPRITEENABLE, "POINTSPRITEENABLE", 0x0, 1},
        {D3DRS_POINTSCALEENABLE, "POINTSCALEENABLE", 0x0, 1},
        {D3DRS_POINTSCALE_A, "POINTSCALE_A", 0x3F800000, 1},
        {D3DRS_POINTSCALE_B, "POINTSCALE_B", 0x0, 1},
        {D3DRS_POINTSCALE_C, "POINTSCALE_C", 0x0, 1},
        {D3DRS_MULTISAMPLEANTIALIAS, "MULTISAMPLEANTIALIAS", 0x1, 1},
        {D3DRS_MULTISAMPLEMASK, "MULTISAMPLEMASK", 0xFFFFFFFF, 1},
        {D3DRS_PATCHEDGESTYLE, "PATCHEDGESTYLE", 0x0, 1},
        {D3D8_RS_PATCH_SEGMENTS, "PATCHSEGMENTS", 0x0, 1},
        {D3DRS_DEBUGMONITORTOKEN, "DEBUGMONITORTOKEN", 0x0, 1},
        {D3DRS_POINTSIZE_MAX, "POINTSIZE_MAX", 0x3F800000, 1},
        {D3DRS_INDEXEDVERTEXBLENDENABLE, "INDEXEDVERTEXBLENDENABLE", 0x0, 1},
        {D3DRS_COLORWRITEENABLE, "COLORWRITEENABLE",
         D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE |
             D3DCOLORWRITEENABLE_ALPHA, 1},
        {D3DRS_TWEENFACTOR, "TWEENFACTOR", 0x0, 1},
        {D3DRS_BLENDOP, "BLENDOP", D3DBLENDOP_ADD, 1},
        {D3DRS_POSITIONDEGREE, "POSITIONORDER", D3DDEGREE_LINEAR, 1},
        {D3DRS_NORMALDEGREE, "NORMALORDER", D3DDEGREE_LINEAR, 1},
    };

    // FUN_06d19c30(map, bFirstStage): a non-zero flag inserts COLOROP 4 / ALPHAOP 2 (MODULATE /
    // SELECTARG1), zero inserts 1 / 1 (DISABLE); the rest is shared.
    const Rp9PropertyInit g_StageOpsFirstStage[] = {
        {D3DTSS_COLOROP, "COLOROP", D3DTOP_MODULATE, 1},
        {D3DTSS_ALPHAOP, "ALPHAOP", D3DTOP_SELECTARG1, 1},
    };
    const Rp9PropertyInit g_StageOpsOtherStage[] = {
        {D3DTSS_COLOROP, "COLOROP", D3DTOP_DISABLE, 1},
        {D3DTSS_ALPHAOP, "ALPHAOP", D3DTOP_DISABLE, 1},
    };
    const Rp9PropertyInit g_StageStateProperties[] = {
        {D3DTSS_COLORARG1, "COLORARG1", D3DTA_TEXTURE, 1},
        {D3DTSS_COLORARG2, "COLORARG2", D3DTA_CURRENT, 1},
        {D3DTSS_ALPHAARG1, "ALPHAARG1", D3DTA_TEXTURE, 1},
        {D3DTSS_ALPHAARG2, "ALPHAARG2", D3DTA_CURRENT, 1},
        {D3DTSS_BUMPENVMAT00, "BUMPENVMAT00", 0x0, 1},
        {D3DTSS_BUMPENVMAT01, "BUMPENVMAT01", 0x0, 1},
        {D3DTSS_BUMPENVMAT10, "BUMPENVMAT10", 0x0, 1},
        {D3DTSS_BUMPENVMAT11, "BUMPENVMAT11", 0x0, 1},
        {D3DTSS_TEXCOORDINDEX, "TEXCOORDINDEX", 0x0, 1},
        {D3D8_TSS_ADDRESS_U, "ADDRESSU", D3DTADDRESS_WRAP, 1},
        {D3D8_TSS_ADDRESS_V, "ADDRESSV", D3DTADDRESS_WRAP, 1},
        {D3D8_TSS_BORDER_COLOR, "BORDERCOLOR", 0x0, 1},
        {D3D8_TSS_MAG_FILTER, "MAGFILTER", D3DTEXF_LINEAR, 1},
        {D3D8_TSS_MIN_FILTER, "MINFILTER", D3DTEXF_LINEAR, 1},
        {D3D8_TSS_MIP_FILTER, "MIPFILTER", D3DTEXF_POINT, 1},
        {D3D8_TSS_MIP_MAP_LOD_BIAS, "MIPMAPLODBIAS", 0x0, 1},
        {D3D8_TSS_MAX_MIP_LEVEL, "MAXMIPLEVEL", 0x0, 1},
        {D3D8_TSS_MAX_ANISOTROPY, "MAXANISOTROPY", 0x1, 1},
        {D3DTSS_BUMPENVLSCALE, "BUMPENVLSCALE", 0x0, 1},
        {D3DTSS_BUMPENVLOFFSET, "BUMPENVLOFFSET", 0x0, 1},
        {D3DTSS_TEXTURETRANSFORMFLAGS, "TEXTURETRANSFORMFLAGS", D3DTTFF_DISABLE, 1},
        {D3D8_TSS_ADDRESS_W, "ADDRESSW", D3DTADDRESS_WRAP, 1},
        {D3DTSS_COLORARG0, "COLORARG0", D3DTA_CURRENT, 1},
        {D3DTSS_ALPHAARG0, "ALPHAARG0", D3DTA_CURRENT, 1},
        {D3DTSS_RESULTARG, "RESULTARG", D3DTA_CURRENT, 1},
    };

    // FUN_06d16ff0 (clear) followed by one insertion per row (FUN_06d15f80 operator[] +
    // FUN_06d17630 assignment, or FUN_06d16b90 insert into the just-cleared map -- same result).
    void FillPropertyMap(Rp9PropertyMap* map, const Rp9PropertyInit* rows, unsigned int count,
                         bool clear)
    {
        if (clear)
            map->clear();
        for (unsigned int index = 0; index < count; ++index)
        {
            Rp9Property property;
            property.name = rows[index].name;
            property.id = rows[index].id;
            property.defaultValue = rows[index].defaultValue;
            property.value = 0;
            property.enabled = rows[index].enabled;
            (*map)[rows[index].id] = property;
        }
    }

    // FUN_06d19c30.
    void FillStageStateMap(Rp9PropertyMap* map, bool firstStage)
    {
        map->clear();
        if (firstStage)
            FillPropertyMap(map, g_StageOpsFirstStage,
                            sizeof(g_StageOpsFirstStage) / sizeof(g_StageOpsFirstStage[0]), false);
        else
            FillPropertyMap(map, g_StageOpsOtherStage,
                            sizeof(g_StageOpsOtherStage) / sizeof(g_StageOpsOtherStage[0]), false);
        FillPropertyMap(map, g_StageStateProperties,
                        sizeof(g_StageStateProperties) / sizeof(g_StageStateProperties[0]), false);
    }

    // DAT_06d73580 / DAT_06d739a0 / DAT_06d73dc0: the three static 0x400-byte buffers startup and
    // FUN_06d16930 read INI strings into (string keys / numeric keys / the ability-key probe).
    char g_ProfileStringBuf[0x400];
    char g_ProfileValueBuf[0x400];
    char g_ProfileProbeBuf[0x400];

    // Startup's smart-pointer idiom (FUN_06d15f20 assign + AddRef, FUN_06d167a0 Release): take
    // the held parser, or ask DACOM for one when none is held. False = the QI failed.
    bool AcquireStartupParser(ICOManager* dacom, IProfileParser* held, IProfileParser** out)
    {
        *out = nullptr;
        if (held != nullptr)
        {
            *out = held;
            held->AddRef();
            return true;
        }
        return dacom->QueryInterface(Iids::g_ProfileParser, (void**)(out)) == GR_OK;
    }

    void ReleaseStartupParser(IProfileParser** parser)
    {
        if (*parser != nullptr)
        {
            (*parser)->Release();
            *parser = nullptr;
        }
    }

    unsigned long ReadProfileNumber(ICOManager* dacom, IProfileParser* held, const char* section,
                                    const char* key, unsigned long defaultValue, unsigned long* out)
    {
        // Retail's local_c is uninitialized and only read back when the IProfileParser QI fails
        // (then *Out is returned unwritten); the port starts it at 0 instead of reading garbage.
        unsigned long local = 0;
        if (out == nullptr)
            out = &local;
        IProfileParser* parser = nullptr;
        if (AcquireStartupParser(dacom, held, &parser))
        {
            *out = defaultValue;
            void* handle = parser->OpenSection(section, 3);
            if (handle != nullptr)
            {
                if (parser->GetString(handle, key, g_ProfileValueBuf, 0x400) != 0)
                {
                    const size_t span =
                        strspn(g_ProfileValueBuf, "0123456789truefalsynoxTRUEFALSYNOX+-");
                    if (span != 0)
                        g_ProfileValueBuf[span] = '\0';
                    if (_stricmp(g_ProfileValueBuf, "true") == 0)
                        *out = 1;
                    else if (_stricmp(g_ProfileValueBuf, "yes") == 0)
                        *out = 1;
                    else if (_stricmp(g_ProfileValueBuf, "false") == 0)
                        *out = 0;
                    else if (_stricmp(g_ProfileValueBuf, "no") == 0)
                        *out = 0;
                    else if (strchr(g_ProfileValueBuf, 'x') != nullptr ||
                             strchr(g_ProfileValueBuf, 'X') != nullptr)
                        *out = strtoul(g_ProfileValueBuf, nullptr, 16);
                    else
                        // Retail also runs strspn(buf, "0123456789+-") and drops the result.
                        *out = (unsigned long)(MsvcrtAtoi(g_ProfileValueBuf));
                }
                parser->CloseSection(handle);
            }
        }
        const unsigned long result = *out;
        ReleaseStartupParser(&parser);
        return result;
    }

    // Startup's inlined string reads (DeviceId, DeviceType, MGSDB): once a parser is held, Out
    // gets Default (strncpy 0x80), then the key's text (GetString into DAT_06d73580, strncpy
    // 0x80) when present.
    void ReadProfileString(ICOManager* dacom, IProfileParser* held, const char* section,
                           const char* key, const char* defaultObject, char* out)
    {
        IProfileParser* parser = nullptr;
        if (AcquireStartupParser(dacom, held, &parser))
        {
            strncpy(out, defaultObject, 0x80);
            void* handle = parser->OpenSection(section, 3);
            if (handle != nullptr)
            {
                if (parser->GetString(handle, key, g_ProfileStringBuf, 0x400) != 0)
                    strncpy(out, g_ProfileStringBuf, 0x80);
                parser->CloseSection(handle);
            }
        }
        ReleaseStartupParser(&parser);
    }

    struct FZFormatRow
    {
        D3DFORMAT format;
        int zBits;
        int stencilBits;
    };

    const FZFormatRow g_ZTable[] = {
        {D3DFMT_D16, 0x10, 0}, {D3DFMT_D32, 0x20, 0},
        {D3DFMT_D15S1, 0x0F, 1}, {D3DFMT_D24S8, 0x18, 8},
        {D3DFMT_D24X8, 0x18, 0}, {D3DFMT_D24X4S4, 0x18, 4},
    };

    // FUN_06d15b0d / FUN_06d15b45: walk DAT_06d64040 (rows {fmt, z bits, stencil bits}, ended
    // by fmt 0) for the given depth format; its z / stencil bits, 0 when absent.
    int DepthFormatZBits(D3DFORMAT format)
    {
        for (unsigned int index = 0; index < sizeof(g_ZTable) / sizeof(g_ZTable[0]); ++index)
        {
            if (g_ZTable[index].format == format)
                return g_ZTable[index].zBits;
        }
        return 0;
    }
    int DepthFormatStencilBits(D3DFORMAT format)
    {
        for (unsigned int index = 0; index < sizeof(g_ZTable) / sizeof(g_ZTable[0]); ++index)
        {
            if (g_ZTable[index].format == format)
                return g_ZTable[index].stencilBits;
        }
        return 0;
    }

    // DAT_06d6ffa8 — 22 dword (FUN_06d5cc20). Numeric ids only; no PF_* names.
    // Values at idx 2/7 are 0x14/0x15 (also valid indices 20/21 = DAA4/DAA8).
    const unsigned int g_PfToD3d[22] = {
        0,    D3DFMT_P8, D3DFMT_R8G8B8, D3DFMT_R5G6B5, D3DFMT_X1R5G5B5, D3DFMT_A4R4G4B4,
        D3DFMT_A1R5G5B5, D3DFMT_A8R8G8B8, D3DFMT_X8R8G8B8, 0,
        D3DFMT_DXT1, D3DFMT_DXT2, D3DFMT_DXT3, D3DFMT_DXT4, D3DFMT_DXT5,
        0x504F4144, 0x544F4144, 0x41414144, 0x4C414144, 0x31414144,
        0x34414144, 0x38414144};

    // bpp from descriptor +4 (ximage DAT_06f841a8 idx 1–8 = RP8 DAT_06d70000).
    const unsigned int g_PfBpp[22] = {
        0, 8, 24, 16, 16, 16, 16, 32, 32, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};

    // Retail FUN_06d5cc70(id)+4: per-pfenum-id bpp in BITS (not bytes), used by
    // check_texture_format's capability gate. Ids above 14 clamp to id 0 (bpp 0).
    unsigned int RetailPfBppBits(unsigned int pfID)
    {
        return (pfID <= 14) ? g_PfBpp[pfID] : g_PfBpp[0];
    }

    struct PixelFormatDescriptor
    {
        unsigned int pfID; // pfenum id — same domain as g_PfToD3d/g_PfBpp indices
        unsigned int bpp;
        unsigned int rBits; // retail's table also uses this same field for the B-bit compare
        unsigned int gBits;
        unsigned int aBits;
    };

    // Supported pixel-format channel descriptors, ordered by format ID.
    const PixelFormatDescriptor g_PfDescriptors[] = {
        {1, 8, 0, 0, 0},   {2, 24, 8, 8, 0},  {3, 16, 5, 6, 0},  {4, 16, 5, 5, 0},
        {5, 16, 4, 4, 4},  {6, 16, 5, 5, 1},  {7, 32, 8, 8, 8},  {8, 32, 8, 8, 0},
    };

    // FUN_06d0e3d9: dword0 = IDirect3DTexture9* (or cube); dword1 0=2D, 1=cube.
    struct Rp9TextureHandle
    {
        union
        {
            IDirect3DTexture9* texture;         // Extra == 0
            IDirect3DCubeTexture9* cubeTexture; // Extra == 1
        };
        unsigned long extra;
    };

    // RP8's buffer lists (kOffVbList 0x22E4 / kOffIbList 0x22F0), the scratch IB node (+0x14C)
    // and the pipeline-state slots (kOffViewspaceLights 0x3A8, kOffStageCount 0x39C) are the
    // named members m_VBList, m_IBList, m_ScratchIB and m_PipelineStates of CDirectX9 (RP9Internal.h).

    // FUN_06d1b480(0x200): Flags = 0x200|8 (D3DUSAGE_DYNAMIC|WRITEONLY).
    static const unsigned long VB_POOL_USAGE = D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY;

    // D3D8 caps bits with no D3D9 define (dx8/include/d3d8caps.h).
    const DWORD D3D8_CAPS2_CAN_RENDER_WINDOWED = 0x00080000;   // D3DCAPS2_CANRENDERWINDOWED
    const DWORD D3D8_RASTER_CAPS_ANTIALIAS_EDGES = 0x00001000; // D3DPRASTERCAPS_ANTIALIASEDGES
    const DWORD D3D8_RASTER_CAPS_Z_BIAS = 0x00004000;          // D3DPRASTERCAPS_ZBIAS
    // Every D3DPRASTERCAPS_* / D3DCAPS2_* bit d3d8caps.h defines (lines 108..116, 197..212).
    const DWORD D3D8_RASTER_CAPS_MASK = 0x00F7F199;
    const DWORD D3D8_CAPS2_MASK = 0x321A0002;

    // D3D8 swap effect D3DSWAPEFFECT_COPY_VSYNC (d3d8types.h line 1345); D3D9 has no value 4
    // (it is D3DSWAPEFFECT_OVERLAY there).
    const DWORD D3D8_SWAP_EFFECT_COPY_VSYNC = 4;

    // D3D8 TSS number -> D3D9 sampler state; false when the state stays a texture-stage state.
    bool Rp9SamplerStateFromTss(unsigned long d3D8Type, D3DSAMPLERSTATETYPE* out)
    {
        switch (d3D8Type)
        {
        case D3D8_TSS_ADDRESS_U: *out = D3DSAMP_ADDRESSU; return true;
        case D3D8_TSS_ADDRESS_V: *out = D3DSAMP_ADDRESSV; return true;
        case D3D8_TSS_BORDER_COLOR: *out = D3DSAMP_BORDERCOLOR; return true;
        case D3D8_TSS_MAG_FILTER: *out = D3DSAMP_MAGFILTER; return true;
        case D3D8_TSS_MIN_FILTER: *out = D3DSAMP_MINFILTER; return true;
        case D3D8_TSS_MIP_FILTER: *out = D3DSAMP_MIPFILTER; return true;
        case D3D8_TSS_MIP_MAP_LOD_BIAS: *out = D3DSAMP_MIPMAPLODBIAS; return true;
        case D3D8_TSS_MAX_MIP_LEVEL: *out = D3DSAMP_MAXMIPLEVEL; return true;
        case D3D8_TSS_MAX_ANISOTROPY: *out = D3DSAMP_MAXANISOTROPY; return true;
        case D3D8_TSS_ADDRESS_W: *out = D3DSAMP_ADDRESSW; return true;
        default: return false;
        }
    }

    // IDirect3DDevice8::SetTextureStageState with a D3D8 type number.
    // RP9-GAP: D3D8's D3DTEXF_FLATCUBIC (4) / D3DTEXF_GAUSSIANCUBIC (5) filter values are passed
    // through unchanged; D3D9 has no such filters (4/5 are not D3DTEXF values there).
    HRESULT Rp9SetStageState(IDirect3DDevice9* device, DWORD stage, unsigned long d3D8Type,
                             DWORD value)
    {
        D3DSAMPLERSTATETYPE sampler;
        if (Rp9SamplerStateFromTss(d3D8Type, &sampler))
            return device->SetSamplerState(stage, sampler, value);
        return device->SetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)(d3D8Type), value);
    }

    // IDirect3DDevice8::GetTextureStageState with a D3D8 type number.
    HRESULT Rp9GetStageState(IDirect3DDevice9* device, DWORD stage, unsigned long d3D8Type,
                             DWORD* out)
    {
        D3DSAMPLERSTATETYPE sampler;
        if (Rp9SamplerStateFromTss(d3D8Type, &sampler))
            return device->GetSamplerState(stage, sampler, out);
        return device->GetTextureStageState(stage, (D3DTEXTURESTAGESTATETYPE)(d3D8Type), out);
    }

    // IDirect3DDevice8::SetRenderState with a D3D8 state number. States D3D9 kept are sent as
    // they are (same numbers, same value encodings, D3DORDER_* = D3DDEGREE_*); the six D3D9
    // dropped are translated here.
    HRESULT Rp9SendRenderState(IDirect3DDevice9* device, unsigned int d3D8State, unsigned long value,
                               int depthBiasZBits)
    {
        switch (d3D8State)
        {
        case D3D8_RS_LINE_PATTERN:
        case D3D8_RS_Z_VISIBLE:
            // RP9-GAP: no D3D9 counterpart (D3D9 removed line patterns; ZVISIBLE was already
            // unsupported by D3D8 drivers). The value lives in the cache only and counts as set.
            return D3D_OK;
        case D3D8_RS_EDGE_ANTIALIAS:
            // D3D9 renamed D3DRS_EDGEANTIALIAS to D3DRS_ANTIALIASEDLINEENABLE (both: antialias
            // lines, BOOL).
            return device->SetRenderState(D3DRS_ANTIALIASEDLINEENABLE, value);
        case D3D8_RS_Z_BIAS:
        {
            // RP9-GAP (the one approximation): D3D8 ZBIAS is an integer 0..16 whose unit is
            // driver-defined; D3D9 DEPTHBIAS is a float added to the [0,1] depth. One ZBIAS
            // step is taken as one step of the depth buffer, 2^-ZBits (16-bit Z: 1/65536,
            // 24-bit Z: 1/16777216), negated because a larger ZBIAS pulls geometry towards the
            // viewer while a positive DEPTHBIAS pushes it away. ZBits is the auto depth format's
            // depth width (create_buffers' mode blob dword 5).
            const float bias = (float)(-(double)(LONG)(value) * ldexp(1.0, -depthBiasZBits));
            return device->SetRenderState(D3DRS_DEPTHBIAS, BitCast<DWORD>(bias));
        }
        case D3D8_RS_SOFTWARE_VERTEX_PROCESSING:
            // D3D9 moved the switch out of the render states. Like D3D8 it is only meaningful
            // on a D3DCREATE_MIXED_VERTEXPROCESSING device, which RP9 creates exactly when RP8
            // does (MIXED_VERTEXPROCESSING in the INI).
            // RP9-GAP: on a non-mixed device the D3D9 runtime may return a different HRESULT
            // than D3D8's SetRenderState did; a failure only leaves the cache's device copy
            // unchanged, as in RP8.
            return device->SetSoftwareVertexProcessing(value != 0 ? TRUE : FALSE);
        case D3D8_RS_PATCH_SEGMENTS:
        {
            // D3D9 replaced D3DRS_PATCHSEGMENTS (float segments per N-patch edge) with
            // SetNPatchMode(float).
            return device->SetNPatchMode(BitCast<float>(value));
        }
        default:
            return device->SetRenderState((D3DRENDERSTATETYPE)(d3D8State), value);
        }
    }

    // D3DCAPS9 -> the D3D8-shaped caps RP8's code and the MGSDB scanner read. The D3DCAPS8
    // member list is a prefix of D3DCAPS9 (Rp9D3d8Types.h asserts it) and is copied as is; two
    // dwords are rewritten because bits moved:
    //  - RasterCaps: D3DPRASTERCAPS_ZBIAS (ability 9 DEPTH_BIAS) <- D3DPRASTERCAPS_DEPTHBIAS,
    //    D3DPRASTERCAPS_ANTIALIASEDGES (ability 14) <- D3DLINECAPS_ANTIALIAS (the line
    //    antialiasing EDGEANTIALIAS maps to); D3D9-only bits are cleared.
    //  - Caps2: D3DCAPS2_CANRENDERWINDOWED is set (D3D9 dropped the cap because every D3D9
    //    driver renders windowed); D3D9-only bits are cleared.
    // RP9-GAP: the other caps dwords pass through with whatever D3D9-only bits the driver
    // reports. RP8 reads none of those bits, and flconfigdatabase.txt tests no caps key, so no
    // ability or MGSDB flag depends on them today.
    void Rp9Caps8FromCaps9(const D3DCAPS9& caps9, Rp9Caps8* out)
    {
        memcpy(out, &caps9, sizeof(*out));
        // The two moved bits are re-derived, never taken from the D3D9 dword (0x1000 / 0x4000
        // are undefined there).
        DWORD raster = caps9.RasterCaps & D3D8_RASTER_CAPS_MASK &
                       ~(D3D8_RASTER_CAPS_Z_BIAS | D3D8_RASTER_CAPS_ANTIALIAS_EDGES);
        if ((caps9.RasterCaps & D3DPRASTERCAPS_DEPTHBIAS) != 0)
            raster |= D3D8_RASTER_CAPS_Z_BIAS;
        if ((caps9.LineCaps & D3DLINECAPS_ANTIALIAS) != 0)
            raster |= D3D8_RASTER_CAPS_ANTIALIAS_EDGES;
        out->RasterCaps = raster;
        out->Caps2 = (caps9.Caps2 & D3D8_CAPS2_MASK) | D3D8_CAPS2_CAN_RENDER_WINDOWED;
    }

    // D3DADAPTER_IDENTIFIER9 -> D3DADAPTER_IDENTIFIER8 (D3D9 inserted DeviceName[32]).
    void Rp9Identifier8FromIdentifier9(const D3DADAPTER_IDENTIFIER9& ident9, Rp9Identifier8* out)
    {
        memcpy(out->Driver, ident9.Driver, sizeof(out->Driver));
        memcpy(out->Description, ident9.Description, sizeof(out->Description));
        out->DriverVersion = ident9.DriverVersion;
        out->VendorId = ident9.VendorId;
        out->DeviceId = ident9.DeviceId;
        out->SubSysId = ident9.SubSysId;
        out->Revision = ident9.Revision;
        out->DeviceIdentifier = ident9.DeviceIdentifier;
        out->WHQLLevel = ident9.WHQLLevel;
    }

    // Display formats whose modes RP9 lists, in this order, as one index space.
    // RP9-GAP: IDirect3D8::GetAdapterModeCount/EnumAdapterModes walk every display mode in one
    // list ordered by the D3D8 runtime; D3D9 enumerates per format. R5G6B5 stands for the
    // 16-bit modes (D3D9 treats 565 and 555 as one and reports the driver's real format) and
    // X8R8G8B8 for the 32-bit ones -- the display formats D3D8 drivers expose (D3D9 cannot show
    // R8G8B8; A2R10G10B10 is D3D9-only). The mode indices are therefore RP9's own and may
    // differ from RP8's for the same mode; they are only valid within RP9.
    const D3DFORMAT g_Rp9ModeFormats[2] = {D3DFMT_R5G6B5, D3DFMT_X8R8G8B8};


    CRp9Factory* g_Factory = nullptr;

    // Retail calls FDUMP unconditionally (no null test).
    void Rp9Fdump(int flags, int line, const char* kind, const char* message,
                  const char* file = g_SrcRpDx8)
    {
        g_Fdump(flags, g_FdumpFmt, file, line, kind, message);
    }

    // FUN_06d168f0 (cdecl): _vsnprintf(Buffer, 0x2000, Format, ...), returns Buffer. The text
    // is left unterminated when it fills all 0x2000 bytes; every caller's buffer is 0x2000+.
    char* Rp9Sprintf(char* buffer, const char* format, ...)
    {
        va_list args;
        va_start(args, format);
        _vsnprintf(buffer, 0x2000, format, args);
        va_end(args);
        return buffer;
    }

    // RP8's FUN_06d020ab offset list (kOffFmt8888* 0x384..0x38C, kOffFmtDxt* 0x390..0x398,
    // kOffFmtMod2x* 0x3E4..0x3EC, kOffNoAlpha* 0x548/0x5D8/0x5E8) is m_PipelineStates[4], [5],
    // [0xC] and m_RenderStates.Entries[15/24/25].bEnabled here.

    // FUN_06d01000 (cdecl; the name is pushed but never read): the value of the first record
    // of the database's live set whose name has the DACOM CRC Crc, or null.
    const char* MgsdbFindFlag(MgsdbDatabase* db, const char* name, unsigned long crc)
    {
        (void)name;
        const MgsdbRecordSet* set = db->GetRecords();
        for (size_t index = 0; index < set->m_Records.size(); ++index)
        {
            if (DACOM_CRC::GetCRC32(set->m_Records[index].name.c_str()) == crc)
                return set->m_Records[index].value.c_str();
        }
        return nullptr;
    }

    // FUN_06d020ab's per-flag test: FUN_06d01000(db, name, DACOM_CRC::GetCRC32(name)).
    bool MgsdbHasFlag(MgsdbDatabase* db, const char* name)
    {
        return MgsdbFindFlag(db, name, DACOM_CRC::GetCRC32(name)) != nullptr;
    }

    // ---- StateCache.cpp light state (FUN_06d2be34..FUN_06d2d032) ----
    //
    // One record per light handle (the map value at node+0x10, 0x10 bytes). Its destructor
    // (inlined, also in the map's erase) returns the D3D index to the pool.
    struct Rp9LightRecord
    {
        unsigned char enabled;     // +0 LightEnable state last committed to the device
        unsigned char wantEnabled; // +1 state asked for by set_light_enable
        unsigned char dataDirty;   // +2 Data must be resent with SetLight at the next flush
        long generation;            // +4 manager generation the record was queued in
        int d3DIndex;               // +8 D3D light index from the pool, -1 = none
        const D3DLIGHT8* data;      // +C light data (add_light passes the handle itself)
        ~Rp9LightRecord();
    };

    static_assert(sizeof(Rp9LightRecord) == 0x10, "light record 0x10");

    // The three globals in static-initializer order (table 06d64004/06d64008/06d6400c), so they
    // are destroyed in reverse, as retail's atexit entries run: the map first (its records
    // hand their indices back to the still-live pool), then the dirty list, then the pool.
    // FUN_06d2bc44: DAT_06d728e0 = vector<int>(0x40, 0), the free-index pool.
    std::vector<int> g_LightIndexPool(0x40, 0);
    // DAT_06d72908: pool entries handed out. DAT_06d7290c: next never-used D3D index.
    unsigned int g_LightIndexUsed = 0;
    unsigned int g_LightIndexNext = 0;
    // FUN_06d2bd86: DAT_06d728f0 = empty vector of records queued for the next flush.
    std::vector<Rp9LightRecord*> g_DirtyLights;
    // FUN_06d2c01a: DAT_06d728cc = map<handle, record> (keys compared unsigned).
    std::map<unsigned long, Rp9LightRecord> g_LightRecords;

    // FUN_06d2c553: take an index from the pool, growing it by 0x10 (with a warning) when full.
    int LightIndexAlloc()
    {
        const unsigned int size = (unsigned int)(g_LightIndexPool.size());
        if (g_LightIndexUsed >= size)
        {
            const unsigned int newSize = size + 0x10;
            g_LightIndexPool.resize(newSize, 0);
            char text[0x2000];
            _snprintf(text, sizeof(text), " exceeded 64 allocated lights. now at: %d",
                      (int)(newSize));
            text[sizeof(text) - 1] = '\0';
            Rp9Fdump(FDUMP_WARNING, 0x7c, "WARNING", text, g_SrcStateCache);
        }
        if (g_LightIndexUsed >= g_LightIndexNext)
        {
            g_LightIndexPool[g_LightIndexUsed] = (int)(g_LightIndexNext);
            ++g_LightIndexNext;
        }
        const int index = g_LightIndexPool[g_LightIndexUsed];
        ++g_LightIndexUsed;
        return index;
    }

    // FUN_06d2c7a2.
    void LightIndexFree(int index)
    {
        --g_LightIndexUsed;
        g_LightIndexPool[g_LightIndexUsed] = index;
    }

    Rp9LightRecord::~Rp9LightRecord()
    {
        if (d3DIndex != -1)
            LightIndexFree(d3DIndex);
    }

    // map::find on DAT_06d728cc (FUN_06d2e9f0); the callers turn end into a null record.
    Rp9LightRecord* LightFind(unsigned long handle)
    {
        std::map<unsigned long, Rp9LightRecord>::iterator it = g_LightRecords.find(handle);
        if (it == g_LightRecords.end())
            return nullptr;
        return &it->second;
    }

    // FUN_06d2be34 (cdecl): queue a record for the next flush once per generation, and only when
    // its enable state changes or it is on with data to resend.
    void LightQueueDirty(Rp9LightManager* manager, Rp9LightRecord* record)
    {
        if (record->generation == manager->m_Generation)
            return;
        if (record->enabled == record->wantEnabled)
        {
            if (record->wantEnabled == 0)
                return;
            if (record->dataDirty == 0)
                return;
        }
        const size_t count = g_DirtyLights.size();
        g_DirtyLights.resize(count + 1, nullptr);
        g_DirtyLights[count] = record;
        record->generation = manager->m_Generation;
    }

    // FUN_06d2b964: DAT_06d72848[0] = 0; D3DXGetErrorStringA(Hr, DAT_06d72848, 0x80) (the
    // statically linked d3dx8 FUN_06d3095a, stdcall); returns the static 0x80-byte buffer.
    // RP9: Rp9HrToString (Image.cpp) gives the same kind of text (the HRESULT's symbolic
    // name), truncated into the same 0x80-byte buffer.
    // RP9-GAP: codes Rp9HrToString does not know read "Unknown" where D3DX 8.1 had its own wording.
    char g_HrText[0x80];
    const char* HrToText(HRESULT hr)
    {
        g_HrText[0] = '\0';
        const char* name = Rp9HrToString(hr);
        if (name != nullptr)
        {
            strncpy(g_HrText, name, sizeof(g_HrText) - 1);
            g_HrText[sizeof(g_HrText) - 1] = '\0';
        }
        return g_HrText;
    }

    // Every failed D3D call in rp_dx8.cpp/dx8_*.h: FUN_06d168f0 (sprintf) of the literal
    // "<name>: %s" with FUN_06d2b964(hr) into a 0x2000-byte stack buffer, then
    // FDUMP(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", <file>, <line>, buffer).
    void FdumpHr(const char* format, HRESULT hr, int line, const char* file = g_SrcRpDx8)
    {
        char text[0x2000];
        _snprintf(text, sizeof(text), format, HrToText(hr));
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, line, "WARNING", text, file);
    }

    bool TextureGetDesc(Rp9TextureHandle* handle, UINT level, D3DSURFACE_DESC* desc)
    {
        IDirect3DTexture9* texture = handle->extra != 0 ? nullptr : handle->texture;
        if (texture != nullptr)
        {
            const HRESULT hr = texture->GetLevelDesc(level, desc);
            if (hr < 0)
            {
                FdumpHr("get_desc: %s", hr, 0xe3, g_SrcDx8Texture);
                return false;
            }
            return true;
        }
        IDirect3DCubeTexture9* cube = handle->extra == 1 ? handle->cubeTexture : nullptr;
        if (cube == nullptr)
            return true;

        const HRESULT hr = cube->GetLevelDesc(level, desc);
        if (hr < 0)
        {
            FdumpHr("get_desc: %s", hr, 0xf0, g_SrcDx8Texture);
            return false;
        }
        return true;
    }

    // dx8_texture.h get_subsurface, inlined in lock_texture and unlock_texture. A cube texture
    // (Extra == 1) takes Level as the face, mip 0.
    HRESULT TextureGetSubSurface(Rp9TextureHandle* handle, UINT level, IDirect3DSurface9** out)
    {
        HRESULT hr = E_FAIL;
        IDirect3DTexture9* texture = handle->extra != 0 ? nullptr : handle->texture;
        if (texture != nullptr)
            hr = texture->GetSurfaceLevel(level, out);
        else
        {
            IDirect3DCubeTexture9* cube = handle->extra == 1 ? handle->cubeTexture : nullptr;
            if (cube != nullptr)
                hr = cube->GetCubeMapSurface((D3DCUBEMAP_FACES)(level), 0, out);
        }
        if (hr < 0)
            FdumpHr("get_subsurface: %s", hr, 0xab, g_SrcDx8Texture);
        return hr;
    }

    // dx8_index_buffer.h line 49 (two sites).
    void FdumpIBCreate(HRESULT hr, unsigned int bytes)
    {
        char text[0x2000];
        _snprintf(text, sizeof(text), "couldnt create ib (err:%x) %d bytes ",
                  (unsigned int)(hr), (int)(bytes));
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, 49, "WARNING", text, g_SrcDx8IndexBuffer);
    }
}

// RP8: FRp8LightManager::Initialize
void Rp9LightManager::Initialize()
{
    m_Generation = 0;
    m_EnabledCount = 0;
    g_DirtyLights.reserve(0x40);
}

// RP8: FRp8LightManager::FindOrCreate
int Rp9LightManager::FindOrCreate(unsigned long handle, const D3DLIGHT8* data)
{
    Rp9LightRecord record;
    record.enabled = 0;
    record.wantEnabled = 0;
    record.dataDirty = 0;
    record.generation = -1;
    record.d3DIndex = -1;
    record.data = data;
    std::pair<std::map<unsigned long, Rp9LightRecord>::iterator, bool> result =
        g_LightRecords.insert(std::pair<unsigned long, Rp9LightRecord>(handle, record));
    if (result.second)
    {
        result.first->second.d3DIndex = LightIndexAlloc();
        if (data != nullptr)
            result.first->second.dataDirty = 1;
    }
    return result.first->second.d3DIndex;
}

// RP8: FRp8LightManager::Remove
bool Rp9LightManager::Remove(unsigned long handle)
{
    std::map<unsigned long, Rp9LightRecord>::iterator it = g_LightRecords.find(handle);
    if (it == g_LightRecords.end())
        return false;
    Rp9LightRecord* record = &it->second;
    const int count = (int)(g_DirtyLights.size());
    for (int index = 0; index < count; ++index)
    {
        if (g_DirtyLights[index] != record)
            continue;

        if (record->enabled != 0)
            --m_EnabledCount;
        g_DirtyLights[index] = nullptr;
        break;
    }
    g_LightRecords.erase(it);
    return true;
}

// RP8: FRp8LightManager::GetEnable
unsigned char Rp9LightManager::GetEnable(unsigned long handle)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        Rp9Fdump(FDUMP_NOTICE, 0x14b, "NOTICE", "light not found", g_SrcStateCache);
        return 0;
    }
    return record->wantEnabled;
}

// RP8: FRp8LightManager::Update
bool Rp9LightManager::Update(unsigned long handle)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        Rp9Fdump(FDUMP_NOTICE, 0x157, "NOTICE", "light not found", g_SrcStateCache);
        return false;
    }
    record->dataDirty = 1;
    LightQueueDirty(this, record);
    return true;
}

// RP8: FRp8LightManager::SetEnable
bool Rp9LightManager::SetEnable(unsigned long handle, int enable)
{
    Rp9LightRecord* record = LightFind(handle);
    if (record == nullptr)
    {
        if (enable == 0)
            return true;
        FindOrCreate(handle, nullptr);
        record = LightFind(handle);
    }
    record->wantEnabled = enable != 0 ? 1 : 0;
    LightQueueDirty(this, record);
    return true;
}

// RP8: FRp8LightManager::Reset
void Rp9LightManager::Reset()
{
    g_DirtyLights.clear();
    m_Generation = 0;
    m_EnabledCount = 0;
    for (std::map<unsigned long, Rp9LightRecord>::iterator it = g_LightRecords.begin();
         it != g_LightRecords.end(); ++it)
    {
        Rp9LightRecord* record = &it->second;
        if (record->data != nullptr)
            record->dataDirty = 1;
        if (record->wantEnabled != 0)
        {
            record->enabled = 0;
            LightQueueDirty(this, record);
        }
    }
}

// RP8: FRp8LightManager::Flush
HRESULT Rp9LightManager::Flush(IDirect3DDevice9* device)
{
    HRESULT result = 0;
    const int count = (int)(g_DirtyLights.size());
    for (int index = 0; index < count; ++index)
    {
        Rp9LightRecord* record = g_DirtyLights[index];
        if (record == nullptr)
            continue;
        const unsigned char wasEnabled = record->enabled;
        HRESULT hr = 0;
        if (record->dataDirty != 0 && record->wantEnabled != 0)
        {
            record->dataDirty = 0;
            hr = device->SetLight((DWORD)record->d3DIndex, record->data);
        }
        if (record->wantEnabled != record->enabled && hr >= 0)
        {
            hr = device->LightEnable((DWORD)record->d3DIndex,
                                     (BOOL)record->wantEnabled);
            if (hr >= 0)
                record->enabled = record->wantEnabled;
        }
        result = hr;
        if (result < 0)
            break;
        if (wasEnabled == record->enabled)
            continue;

        if (record->enabled != 0)
            ++m_EnabledCount;
        else
            --m_EnabledCount;
    }
    g_DirtyLights.clear();
    ++m_Generation;
    return result;
}

// RP8: FRp8Inner::FRp8Inner
CRp9Inner::CRp9Inner() : m_RefCount(1), m_Owner(nullptr) {}

// RP8: FRp8Inner::QueryInterface
Genresult DACOM_API CRp9Inner::QueryInterface(const char* iid, void** out)
{
    if (m_Owner == nullptr)
        return GR_INTERFACE_UNSUPPORTED;
    return m_Owner->QueryLocal(iid, out);
}

// RP8: FRp8Inner::AddRef
unsigned long DACOM_API CRp9Inner::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// RP8: FRp8Inner::Release
unsigned long DACOM_API CRp9Inner::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    if (m_RefCount != 0)
        return m_RefCount;

    // The nondelegating controller remains referenced during owner teardown.
    ++m_RefCount;
    CDirectX9* object = m_Owner;
    if (object != nullptr)
    {
        object->~CDirectX9();
        free(object); // paired with the factory's calloc
    }
    return 0;
}

// RP8: FRp8Factory::FRp8Factory (registers "g_DirectX9" instead of "g_DirectX8")
CRp9Factory::CRp9Factory() : m_RefCount(1), m_Name(g_Rp9ComponentName) {}

// RP8: FRp8Factory::QueryInterface
Genresult DACOM_API CRp9Factory::QueryInterface(const char* iid, void** out)
{
    if (out == nullptr)
        return GR_GENERIC;
    *out = nullptr;
    if (!Iids::Equal(iid, Iids::g_ComponentFactory))
        return GR_INTERFACE_UNSUPPORTED;
    *out = static_cast<IComponentFactory*>(this);
    AddRef();
    return GR_OK;
}

// RP8: FRp8Factory::AddRef
unsigned long DACOM_API CRp9Factory::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// RP8: FRp8Factory::Release
unsigned long DACOM_API CRp9Factory::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    unsigned long left = m_RefCount;
    if (left == 0)
    {
        delete this;
        if (g_Factory == this)
            g_Factory = nullptr;
    }
    return left;
}

// RP8: FRp8Factory::CreateInstance
Genresult DACOM_API CRp9Factory::CreateInstance(Aggdesc* desc, void** instance)
{
    Genresult result = GR_OK;
    CDirectX9* object = nullptr;
    Rp9AggDesc* ext = reinterpret_cast<Rp9AggDesc*>(desc);
    if (ext->size != 0x14 || std::strcmp(ext->name, m_Name) != 0)
    {
        result = GR_INTERFACE_UNSUPPORTED;
    }
    else
    {
        // RP8 allocates the retail object size kRp8ObjectSize (0x230C); RP9's object is its own.
        void* memory = calloc(sizeof(CDirectX9), 1);
        if (memory != nullptr)
        {
            object = new (memory) CDirectX9();
            object->m_Inner.m_Owner = object;
            object->m_Outer = ext->outer;
            if (object->m_Outer == nullptr)
                object->m_Outer = &object->m_Inner;
            else
                *ext->innerOut = &object->m_Inner;
        }
        if (object == nullptr)
        {
            result = GR_OUT_OF_MEMORY;
        }
        else
        {
            result = object->ApplySectionName(ext);
            if (result != GR_OK)
            {
                if (ext->innerOut != nullptr)
                    *ext->innerOut = nullptr;
                object->~CDirectX9();
                free(object);
                object = nullptr;
            }
        }
    }
    *instance = static_cast<IRenderPipeline*>(object);
    return result;
}

// FUN_06d01143 on calloc'd memory: everything not named below stays zero. The containers
// (adapter vector +0x198, the property maps +0x278..+0x354) are constructed by their own
// constructors here.
// RP8: FDirectX8::FDirectX8
CDirectX9::CDirectX9()
    : m_Parser(nullptr), m_CreateFlags(0), m_SwapFlags(0), m_D3D(nullptr), m_Device(nullptr),
      m_LockBufferSurf(nullptr), m_VidMem(0), m_VBPoolBytes(0), m_DeviceReady(0),
      m_FormatCatalogBegin(nullptr), m_FormatCatalogEnd(nullptr), m_FormatCatalogCap(nullptr),
      m_AdapterIndex(0xFFFFFFFF), m_DeviceType(D3DDEVTYPE_HAL), m_DisplayPfIndex(0), m_BbPfIndex(0), m_Hwnd(nullptr),
      m_WindowX(0), m_WindowY(0), m_WindowW(0), m_WindowH(0), m_WindowOverride(nullptr),
      m_DepthRangeValid(0), m_ViewportRectValid(0), m_DeviceBaseVertex(0), m_Outer(nullptr)
{
    memset(m_SectionName, 0, sizeof(m_SectionName));
    memset(m_LastSection, 0, sizeof(m_LastSection));
    memset(&m_StreamCache, 0, sizeof(m_StreamCache));
    // The stream cache +0x138 = {0, 0, 0, -1, 0}.
    m_StreamCache.m_BaseVertex = 0xFFFFFFFF;
    // RP8's ScratchIbFlags_ / m_ScratchIB / Pad154_ / IbUsed_ / IbCapacity_.
    memset(&m_ScratchIB, 0, sizeof(m_ScratchIB));
    m_ScratchIB.m_Flags = D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY;
    // +0x230 and +0x234 = FUN_06d5cc30(0).
    m_DisplayPfIndex = PfIndex(0);
    m_BbPfIndex = PfIndex(0);
    memset(m_MgsdbPath, 0, sizeof(m_MgsdbPath));
    memset(m_ModeBlob, 0, sizeof(m_ModeBlob));
    // The pipeline-state slots of ids 0..0xD = {0, 0, 0} (RP8 also starts BltNotFlip_,
    // Field3F4_ and Field3F8_ -- slot 0xD -- at 0; its calloc zeroes the rest).
    memset(m_PipelineStates, 0, sizeof(m_PipelineStates));
    memset(m_Ability, 0, sizeof(m_Ability));
    memset(&m_RenderStates, 0, sizeof(m_RenderStates));
    memset(&m_DeviceStates, 0, sizeof(m_DeviceStates));
    // FUN_06d2c31c(this + 0x21F4), between the texture-transform cache loop and the VIEW matrix
    // flags.
    m_LightManager.Initialize();
    memset(&m_Transforms, 0, sizeof(m_Transforms));
    memset(&m_ViewportCache, 0, sizeof(m_ViewportCache));
    // RP8's Pad22E2_ (the two buffer lists).
    memset(&m_VBList, 0, sizeof(m_VBList));
    memset(&m_IBList, 0, sizeof(m_IBList));
    m_RenderStates.Initialize();
    m_Inner.m_Owner = this;
}

// RP8: FDirectX8::~FDirectX8
CDirectX9::~CDirectX9()
{
    ShutdownPipeline();
    // The VB pool map (object+0x16C): the destructor frees the nodes that destroy_buffers /
    // VBMgr slot 4 only strip of their buffers.
    ReleasePoolVbs();
    if (m_Parser != nullptr)
    {
        m_Parser->Release();
        m_Parser = nullptr;
    }
    // The adapter vector and the property maps are released by their own destructors after
    // this body (retail tears them down inline).
    ClearFormatCatalog(); // frees each node's Values array
    delete[] m_FormatCatalogBegin;
    m_FormatCatalogBegin = nullptr;
    m_FormatCatalogEnd = nullptr;
    m_FormatCatalogCap = nullptr;
}

// RP8: FDirectX8::QueryLocal (the same eight IIDs)
Genresult CDirectX9::QueryLocal(const char* iid, void** out)
{
    if (out == nullptr)
        return GR_GENERIC;
    *out = nullptr;
    IDAComponent* face = nullptr;
    if (Iids::Equal(iid, Iids::g_RenderPipeline8B))
        face = static_cast<IRenderPipeline*>(this);
    else if (Iids::Equal(iid, Iids::g_VertexBufferManager))
        face = static_cast<IVertexBufferManager*>(this);
    else if (Iids::Equal(iid, Iids::g_RPDraw))
        face = static_cast<IRPDraw*>(this);
    else if (Iids::Equal(iid, Iids::g_RPIndexBuffer))
        face = static_cast<IRPIndexBuffer*>(this);
    else if (Iids::Equal(iid, Iids::g_RPVertexBuffer))
        face = static_cast<IRPVertexBuffer*>(this);
    else if (Iids::Equal(iid, Iids::g_GammaControl))
        face = static_cast<IGammaControl*>(this);
    else if (Iids::Equal(iid, Iids::g_RPTexture))
        face = static_cast<IRPTexture*>(this);
    else if (Iids::Equal(iid, Iids::g_AggregateComponent))
        face = static_cast<IAggregateComponent*>(this);
    if (face == nullptr)
        return GR_INTERFACE_UNSUPPORTED;
    face->AddRef();
    *out = face;
    return GR_OK;
}

// RP8: FDirectX8::QueryInterface
Genresult DACOM_API CDirectX9::QueryInterface(const char* iid, void** out)
{
    if (m_Outer != nullptr && m_Outer != &m_Inner)
        return m_Outer->QueryInterface(iid, out);
    return QueryLocal(iid, out);
}

// RP8: FDirectX8::AddRef
unsigned long DACOM_API CDirectX9::AddRef()
{
    if (m_Outer != nullptr && m_Outer != &m_Inner)
        return m_Outer->AddRef();
    ++m_Inner.m_RefCount;
    return m_Inner.m_RefCount;
}

// RP8: FDirectX8::Release
unsigned long DACOM_API CDirectX9::Release()
{
    return m_Outer->Release();
}

// FUN_06d01a06 (CreateInstance's last step): a non-empty AGGDESC+0x10 is strcpy'd into the
// 0x80-byte name buffer +0x24 (unbounded, as in retail), else "RenderPipeline".
// RP8: FDirectX8::ApplySectionName
Genresult CDirectX9::ApplySectionName(const Rp9AggDesc* desc)
{
    if (desc->extra != nullptr && desc->extra[0] != '\0')
        strcpy(m_SectionName, desc->extra);
    else
        strcpy(m_SectionName, g_Rp9DefaultSection);
    Rp9Fdump(FDUMP_NOTICE, 0x2fb, "NOTICE", m_SectionName);
    return GR_OK;
}

// e.g. get_pipeline_state FUN_06d0823e: tests AdapterIndex (+0x1a8) against -1.
// RP8: FDirectX8::NeedStartup
Genresult CDirectX9::NeedStartup(const char* message, int line)
{
    if (m_AdapterIndex != 0xFFFFFFFF)
        return GR_OK;
    Rp9Fdump(FDUMP_WARNING, line, "WARNING", message);
    return GR_GENERIC;
}

// e.g. clear_buffers FUN_06d09b4c: tests bit 0 of +0x184 only; Device_ is not looked at.
// RP8: FDirectX8::NeedBuffers
Genresult CDirectX9::NeedBuffers(const char* message, int line)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) != 0)
        return GR_OK;
    Rp9Fdump(FDUMP_WARNING, line, "WARNING", message);
    return GR_GENERIC;
}

// e.g. set_world FUN_06d0b09d: tests Device_ (+0x130) only; the create_buffers flag is not
// looked at.
// RP8: FDirectX8::NeedDeviceLifetime
Genresult CDirectX9::NeedDeviceLifetime(const char* message, int line)
{
    if (m_Device != nullptr)
        return GR_OK;
    Rp9Fdump(FDUMP_WARNING, line, "WARNING", message);
    return GR_GENERIC;
}

// RP9 only (no RP8 counterpart). IDirect3D8::GetAdapterIdentifier(Adapter, 2 =
// D3DENUM_NO_WHQL_LEVEL, ..): D3D9 inverted the flag, so 0 (no D3DENUM_WHQL_LEVEL) asks for the
// same "no WHQL check". The result is converted to the D3D8 record; the HRESULT is ignored as in
// RP8's two call sites.
void CDirectX9::ReadAdapterIdentifier8(UINT adapter, Rp9Identifier8* out)
{
    D3DADAPTER_IDENTIFIER9 ident9;
    memset(&ident9, 0, sizeof(ident9));
    m_D3D->GetAdapterIdentifier(adapter, 0, &ident9);
    Rp9Identifier8FromIdentifier9(ident9, out);
}

// RP9 only: IDirect3D8::GetAdapterModeCount(Adapter) over the formats of g_Rp9ModeFormats.
UINT CDirectX9::AdapterModeCount(UINT adapter)
{
    UINT count = 0;
    for (unsigned int format = 0; format < sizeof(g_Rp9ModeFormats) / sizeof(g_Rp9ModeFormats[0]);
         ++format)
        count += m_D3D->GetAdapterModeCount(adapter, g_Rp9ModeFormats[format]);
    return count;
}

// RP9 only: IDirect3D8::EnumAdapterModes(Adapter, Index, Out) over the same index space. An
// index past the end fails with D3DERR_INVALIDCALL, as D3D8 does.
HRESULT CDirectX9::EnumAdapterMode(UINT adapter, UINT index, D3DDISPLAYMODE* out)
{
    UINT remaining = index;
    for (unsigned int format = 0; format < sizeof(g_Rp9ModeFormats) / sizeof(g_Rp9ModeFormats[0]);
         ++format)
    {
        const UINT count = m_D3D->GetAdapterModeCount(adapter, g_Rp9ModeFormats[format]);
        if (remaining < count)
            return m_D3D->EnumAdapterModes(adapter, g_Rp9ModeFormats[format], remaining, out);
        remaining -= count;
    }
    return D3DERR_INVALIDCALL;
}

// RP8: FDirectX8::EnumAdapters
void CDirectX9::EnumAdapters()
{
    const UINT count = m_D3D->GetAdapterCount();
    std::vector<Rp9Adapter>& adapters = m_Adapters;
    if (adapters.capacity() < count)
        adapters.reserve(count);
    for (UINT index = 0; index < count; ++index)
    {
        adapters.resize(index + 1);
        Rp9Adapter& adapter = adapters[index];
        ReadAdapterIdentifier8(index, &adapter.identifier);
        m_D3D->GetAdapterDisplayMode(index, &adapter.displayMode);
        adapter.modeCount = AdapterModeCount(index);
        adapter.modes = new Rp9AdapterMode[adapter.modeCount];
        for (unsigned long mode = 0; mode < adapter.modeCount; ++mode)
        {
            adapter.modes[mode].pfIndex10 = PfIndex(0);
            adapter.modes[mode].pfIndex14 = PfIndex(0);
        }
        D3DCAPS9 caps9;
        memset(&caps9, 0, sizeof(caps9));
        m_D3D->GetDeviceCaps(index, (D3DDEVTYPE)(m_DeviceType), &caps9);
        Rp9Caps8FromCaps9(caps9, &adapter.caps);
        adapter.canRenderWindowed = adapter.caps.Caps2 & D3D8_CAPS2_CAN_RENDER_WINDOWED;
    }
}

// RP8: FDirectX8::QueryVidMem (FUN_06d2b6e0; DirectDraw 7, unchanged but for the rounding of a
// total above 0xFC000000)
unsigned long CDirectX9::QueryVidMem()
{
    static const GUID IID_DIRECT_DRAW7 = {
        0x15e65ec0, 0x3b9c, 0x11d2, {0xb9, 0x2f, 0x00, 0x60, 0x97, 0x97, 0xea, 0x5b}};
    static const GUID direct3D7IID = {
        0xf5049e77, 0x4861, 0x11d2, {0xa4, 0x07, 0x00, 0xa0, 0xc9, 0x06, 0x29, 0xa8}};
    IDirectDraw7* draw = nullptr;
    // Only the retained Direct3D7 interface's IUnknown::Release contract is needed.
    IUnknown* direct3D7 = nullptr;
    HRESULT hr = DirectDrawCreateEx(nullptr, (void**)&draw, IID_DIRECT_DRAW7, nullptr);
    if (SUCCEEDED(hr))
        hr = draw->QueryInterface(direct3D7IID, (void**)&direct3D7);
    unsigned long best = 0;
    if (SUCCEEDED(hr))
    {
        const unsigned long masks[3] = {
            DDSCAPS_LOCALVIDMEM | DDSCAPS_VIDEOMEMORY | DDSCAPS_3DDEVICE | DDSCAPS_TEXTURE,
            DDSCAPS_LOCALVIDMEM | DDSCAPS_VIDEOMEMORY | DDSCAPS_TEXTURE,
            DDSCAPS_LOCALVIDMEM | DDSCAPS_VIDEOMEMORY | DDSCAPS_OFFSCREENPLAIN};
        for (int index = 0; index < 3; ++index)
        {
            DDSCAPS2 caps = {};
            caps.dwCaps = masks[index];
            unsigned long total = 0;
            unsigned long freeValue = 0;
            if (SUCCEEDED(draw->GetAvailableVidMem(&caps, &total, &freeValue)) && total != 0)
            {
                if (best == 0 || total < best)
                    best = total;
            }
        }
    }
    if (best != 0)
    {
        if (best < 0x1000001ul)
            best = (best + 0x7FFFFFul) & 0xFF800000ul;  // round up to 8MB grain
        else if (best < 0x4000001ul)
            best = (best + 0x1FFFFFFul) & 0xFE000000ul;  // round up to 32MB grain
        else if (best <= 0xFC000000ul)
            best = (best + 0x3FFFFFFul) & 0xFC000000ul;  // round up to 64MB grain
        else
            // RP8 (06d2b8c5) rounds every total above 64 MB as above, which wraps a total
            // above 0xFC000000 (4032 MB) to 0. The port gives such a total 0xFC000000, the
            // largest 64 MB step.
            best = 0xFC000000;
    }
    if (direct3D7 != nullptr)
        direct3D7->Release();
    if (draw != nullptr)
        draw->Release();
    return best;
}

// FUN_06d020ab's MGSDB part, after the database's Load succeeded: one DACOM-CRC lookup per
// quirk flag (FUN_06d01000), each with its own NOTICE.
// RP8: FDirectX8::ApplyMgsdbFlags
void CDirectX9::ApplyMgsdbFlags(MgsdbDatabase* db)
{
    const char* deviceName = db->GetDeviceName(); // vtable +0x1C
    const char* vendorName = db->GetVendorName(); // vtable +0x20
    char text[0x2008];
    Rp9Fdump(FDUMP_NOTICE, 0x3fb, "NOTICE",
             Rp9Sprintf(text, "found d3d device %s %s", vendorName != nullptr ? vendorName : "???",
                        deviceName != nullptr ? deviceName : "???"));

    if (MgsdbHasFlag(db, "NoAlphaTest"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x3ff, "NOTICE", "MGS: ALPHA TEST DISALED");
        // Three default render states forced into the +0x2A0 map (FUN_06d16b90 insert, then
        // the node's value overwritten): {name, id, default, value, enabled}.
        Rp9PropertyMap& states = m_RenderStateMap;
        Rp9Property& alphaTest = states[D3DRS_ALPHATESTENABLE];
        alphaTest.name = "ALPHATESTENABLE";
        alphaTest.id = D3DRS_ALPHATESTENABLE;
        alphaTest.defaultValue = 0;
        alphaTest.value = 0;
        alphaTest.enabled = 1;
        Rp9Property& alphaRef = states[D3DRS_ALPHAREF];
        alphaRef.name = "ALPHAREF";
        alphaRef.id = D3DRS_ALPHAREF;
        alphaRef.defaultValue = 0;
        alphaRef.value = 0;
        alphaRef.enabled = 1;
        Rp9Property& alphaFunc = states[D3DRS_ALPHAFUNC];
        alphaFunc.name = "ALPHAFUNC";
        alphaFunc.id = D3DRS_ALPHAFUNC;
        alphaFunc.defaultValue = D3DCMP_ALWAYS;
        alphaFunc.value = 0;
        alphaFunc.enabled = 1;
        m_RenderStates.m_Entries[D3DRS_ALPHATESTENABLE].enabled = 0;
        m_RenderStates.m_Entries[D3DRS_ALPHAREF].enabled = 0;
        m_RenderStates.m_Entries[D3DRS_ALPHAFUNC].enabled = 0;
    }
    if (MgsdbHasFlag(db, "NoTriLinear"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x410, "NOTICE", "MGS: TRILINEAR FILTERING DISABLED");
        m_Ability[Render::DEVICE_ABILITY_TEXTURE_TRILINEAR] = 0;
    }
    if (MgsdbHasFlag(db, "DefaultBltNotFlip"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x416, "NOTICE", "MGS: SCREEN FLIP DISABLED");
        // RP8 Field3F4_ / Field3F8_ / BltNotFlip_ = pipeline-state 0xD (BROKEN_FLIP).
        Rp9PipelineStateSlot& slot = m_PipelineStates[PIPELINE_STATE_BROKEN_FLIP];
        if (slot.hasDefault != 0)
        {
            slot.overridden = 1;
            slot.value = 1;
        }
        slot.hasDefault = 0;
    }
    if (MgsdbHasFlag(db, "NoParallelism"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x421, "NOTICE", "MGS: PARALLELISM DISABLED");
        m_Ability[19] = 1;
    }
    if (MgsdbHasFlag(db, "Disable1600x1200"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x428, "NOTICE", "MGS: 1600x1200 (and above) DISABLED");
        m_Ability[Render::DEVICE_ABILITY_BAD_MODE] = 0x640;
    }
    if (MgsdbHasFlag(db, "Bad4444"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x42d, "NOTICE", "MGS: 4x4x4x4 TEXTURES DISABLED");
        m_Ability[Render::DEVICE_ABILITY_BAD4444] = 1;
    }
    if (MgsdbHasFlag(db, "LimitTextureSize"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x432, "NOTICE", "MGS: LARGE TEXTURES DISABLED");
        if (m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH] > 0x100)
            m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH] = 0x100;
        if (m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT] > 0x100)
            m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT] = 0x100;
    }
    if (MgsdbHasFlag(db, "ForceSquareTextures"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x43b, "NOTICE", "MGS: NON-SQUARE TEXTURES DISABLED");
        m_Ability[Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY] = 1;
    }
    if (MgsdbHasFlag(db, "Bad8888"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x440, "NOTICE", "MGS: 32 BIT TEXTURES DISABLED");
        // RP8 Field388_ / Field38C_ / TextureAllow32Bit_ = pipeline-state 4.
        Rp9PipelineStateSlot& slot = m_PipelineStates[PIPELINE_STATE_TEXTURE_ALLOW32_BIT];
        if (slot.hasDefault != 0)
        {
            slot.overridden = 1;
            slot.value = 0;
        }
        slot.hasDefault = 0;
    }
    if (MgsdbHasFlag(db, "FL_BAD_DXTN"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x449, "NOTICE", "MGS: DTXN USAGE DISABLED");
        // RP8 Field394_ / Field398_ / TextureAllowDxt_ = pipeline-state 5.
        Rp9PipelineStateSlot& slot = m_PipelineStates[PIPELINE_STATE_TEXTURE_ALLOW_DXT];
        if (slot.hasDefault != 0)
        {
            slot.overridden = 1;
            slot.value = 0;
        }
        slot.hasDefault = 0;
    }
    if (MgsdbHasFlag(db, "FL_BAD_MOD2X"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x450, "NOTICE", "MGS: MOD2X USAGE DISABLED");
        // RP8 kOffFmtMod2x 0x3E8 / kOffFmtMod2xMirror 0x3EC / kOffFmtMod2xAlt 0x3E4 =
        // pipeline-state 0xC (BROKEN_MOD2X) has-default / set-by-ini / value.
        Rp9PipelineStateSlot& slot = m_PipelineStates[PIPELINE_STATE_BROKEN_MOD2X];
        if (slot.hasDefault != 0)
        {
            slot.overridden = 1;
            slot.value = 1;
        }
        slot.hasDefault = 0;
    }
    if (MgsdbHasFlag(db, "FL_BAD_ENVMAP"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x457, "NOTICE", "MGS: ENVMAP USAGE DISABLED");
        m_Ability[Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS] = 0;
    }
    if (MgsdbHasFlag(db, "FL_BAD_WFOG"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x45d, "NOTICE", "MGS: WFOG USAGE DISABLED");
        m_Ability[Render::DEVICE_ABILITY_FOG_W] = 0;
    }
    if (MgsdbHasFlag(db, "UnknownHardware"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x466, "NOTICE", "MGS: Unknown hardware");
        m_Ability[Render::DEVICE_ABILITY_SUPPORT_LEVEL] = 1;
    }
    if (MgsdbHasFlag(db, "UnsupportedDriver"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x46b, "NOTICE", "MGS: Unsupported Driver");
        m_Ability[Render::DEVICE_ABILITY_SUPPORT_LEVEL] = 2;
    }
    if (MgsdbHasFlag(db, "UnsupportedHardware"))
    {
        Rp9Fdump(FDUMP_NOTICE, 0x470, "NOTICE", "MGS: Unsupported hardware");
        m_Ability[Render::DEVICE_ABILITY_SUPPORT_LEVEL] = 3;
    }
}

// FUN_06d020ab's closing loop (both early exits of the MGSDB part land here too): every
// enabled node of the ability map +0x28C overrides [this + Id*4 + 0x3FC] with its Value.
// RP8: FDirectX8::ApplyAbilityOverrides
void CDirectX9::ApplyAbilityOverrides()
{
    Rp9PropertyMap& map = m_AbilityMap;
    for (Rp9PropertyMap::iterator it = map.begin(); it != map.end(); ++it)
    {
        if (it->second.enabled != 0)
            m_Ability[it->second.id] = it->second.value;
    }
}

// FUN_06d020ab(caps), from startup and create_buffers: the 0x14 abilities from the caps, the
// texture-stage count into pipeline-state id 6, the MGSDB database and the INI ability
// overrides.
// RP8: FDirectX8::ApplyDeviceCaps. Caps is the D3D8-shaped copy of the D3D9 caps
// (Rp9Caps8FromCaps9), so every bit test below reads what it reads in RP8.
void CDirectX9::ApplyDeviceCaps(const Rp9Caps8* caps)
{
    memset(m_Ability, 0, 0x14 * sizeof(unsigned long));
    m_Ability[3] = m_VidMem;
    m_Ability[1] = (caps->RasterCaps & D3DPRASTERCAPS_ANISOTROPY) != 0;
    m_Ability[2] = (caps->RasterCaps & D3DPRASTERCAPS_WFOG) != 0;
    m_Ability[Render::DEVICE_ABILITY_GEOMETRY] = ((caps->DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT) != 0 &&
                   (caps->DevCaps & D3DDEVCAPS_DRAWPRIMITIVES2EX) != 0) ? 1 : 0;
    m_Ability[Render::DEVICE_ABILITY_FOG_VERTEX] = (caps->RasterCaps & D3DPRASTERCAPS_FOGVERTEX) != 0;
    m_Ability[Render::DEVICE_ABILITY_FOG_PIXEL] = (caps->RasterCaps & D3DPRASTERCAPS_FOGTABLE) != 0;
    m_Ability[Render::DEVICE_ABILITY_FOG_RANGE] = (caps->RasterCaps & D3DPRASTERCAPS_FOGRANGE) != 0;
    const bool wFog = (caps->RasterCaps & D3DPRASTERCAPS_WFOG) != 0;
    const bool zFog = (caps->RasterCaps & D3DPRASTERCAPS_ZFOG) != 0;
    const bool tnl = m_Ability[Render::DEVICE_ABILITY_GEOMETRY] != 0;
    bool useWFog = wFog;
    if (wFog && zFog && !tnl)
        useWFog = false;
    m_Ability[Render::DEVICE_ABILITY_FOG_W] = useWFog ? 1 : 0;
    m_Ability[Render::DEVICE_ABILITY_DEPTH_BIAS] = (caps->RasterCaps & D3D8_RASTER_CAPS_Z_BIAS) != 0;
    m_Ability[Render::DEVICE_ABILITY_RASTER_ANTIALIAS_EDGES] = (caps->RasterCaps & D3D8_RASTER_CAPS_ANTIALIAS_EDGES) != 0;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS] = ((caps->TextureCaps & D3DPTEXTURECAPS_CUBEMAP) != 0 &&
                   (caps->VertexProcessingCaps & D3DVTXPCAPS_TEXGEN) != 0 &&
                   m_Ability[Render::DEVICE_ABILITY_GEOMETRY] != 0)
                      ? 1
                      : 0;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY] = (caps->TextureCaps & D3DPTEXTURECAPS_SQUAREONLY) != 0;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_TRILINEAR] = (caps->TextureFilterCaps & D3DPTFILTERCAPS_MIPFLINEAR) != 0;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_WIDTH] = caps->MaxTextureWidth != 0 ? caps->MaxTextureWidth : 0x100;
    m_Ability[Render::DEVICE_ABILITY_TEXTURE_MAX_HEIGHT] = caps->MaxTextureHeight != 0 ? caps->MaxTextureHeight : 0x100;

    unsigned long stages = caps->MaxTextureBlendStages;
    if (stages >= 8)
        stages = 7;
    // Pipeline-state id 6 {value +0x39C, +0x3A0, +0x3A4}: written only when +0x3A0 is set.
    Rp9PipelineStateSlot& stageSlot = m_PipelineStates[PIPELINE_STATE_STAGE_COUNT];
    if (stageSlot.hasDefault != 0)
    {
        stageSlot.overridden = 1;
        stageSlot.value = stages;
    }

    if (m_MgsdbPath[0] != '\0')
    {
        MgsdbDatabase* db = MgsdbDatabase::Create();
        if (db != nullptr)
        {
            Rp9Identifier8 ident;
            ReadAdapterIdentifier8(m_AdapterIndex, &ident);
            if (db->Load(m_MgsdbPath, &ident, caps, 0, m_Ability[3], 0))
                ApplyMgsdbFlags(db);
            db->Destroy(); // vtable +0x4
        }
    }

    ApplyAbilityOverrides();
}

// RP8: FDirectX8::PickDepthFormat (same D3DFMT_D* numbers in D3D9)
D3DFORMAT CDirectX9::PickDepthFormat(D3DFORMAT adapterFormat, D3DFORMAT backBufferFormat,
                                     int* wantedZ, int* wantedS)
{
    const FZFormatRow* best = nullptr;
    int bestSDelta = 0x64;
    int bestZDelta = 0x64;
    for (unsigned int index = 0; index < sizeof(g_ZTable) / sizeof(g_ZTable[0]); ++index)
    {
        const FZFormatRow* row = &g_ZTable[index];
        const int zDelta = *wantedZ - row->zBits;
        const int sDelta = *wantedS - row->stencilBits;
        if (sDelta < 0 || zDelta < 0)
            continue;
        if (best != nullptr && sDelta > bestSDelta)
            continue;
        if (m_D3D->CheckDeviceFormat(0, D3DDEVTYPE_HAL, adapterFormat, D3DUSAGE_DEPTHSTENCIL,
                                    D3DRTYPE_SURFACE, row->format) < 0)
            continue;
        if (m_D3D->CheckDepthStencilMatch(0, D3DDEVTYPE_HAL, adapterFormat, backBufferFormat,
                                         row->format) < 0)
            continue;
        if (best != nullptr && sDelta >= bestSDelta && zDelta >= bestZDelta)
            continue;
        best = row;
        bestSDelta = sDelta;
        bestZDelta = zDelta;
    }
    if (best == nullptr)
        return D3DFMT_UNKNOWN;
    *wantedZ = best->zBits;
    *wantedS = best->stencilBits;
    return best->format;
}

// Keep format-specific capability gates before asking the device.
// RP8: FDirectX8::CheckTextureFormat
bool CDirectX9::CheckTextureFormat(unsigned int format, unsigned long usage, D3DRESOURCETYPE rType)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3051, "WARNING",
                 "check_texture_format() called outside of device lifetime");
        return true;
    }
    if (format == 0)
        return false;
    // this+0x378 gate: TEXTURE_ALLOW_8BIT (default disabled) blocks D3DFMT_P8.
    if (m_PipelineStates[PIPELINE_STATE_TEXTURE_ALLOW8_BIT].value == 0 && format == 1)
        return false;
    // Unconditional check, not gated by any capability flag.
    if (format != 1 && RetailPfBppBits(format) < 0x10 && FormatClassKeyFromPfID(format) == 0)
        return false;
    // this+0x384 gate: TEXTURE_ALLOW_32BIT (default enabled)
    // blocks any format whose bpp is >= 32 once hardware is flagged "Bad8888".
    if (m_PipelineStates[PIPELINE_STATE_TEXTURE_ALLOW32_BIT].value == 0 &&
        RetailPfBppBits(format) > 0x1F)
        return false;
    // this+0x390 gate: TEXTURE_ALLOW_DXT (default enabled) blocks the
    // compressed pfenum range [10..14] (DXT1..DXT5) once hardware is flagged "FL_BAD_DXTN".
    if (m_PipelineStates[PIPELINE_STATE_TEXTURE_ALLOW_DXT].value == 0 && (int)(format) >= 10 &&
        (int)(format) <= 14)
        return false;
    // CheckDeviceFormat against the adapter format (+0x230); true only for hr == 0.
    const unsigned int adapterFormat = PfToD3d(m_DisplayPfIndex);
    const unsigned int checkFormat = PfToD3d(format);
    const HRESULT hr = m_D3D->CheckDeviceFormat(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType),
                                               (D3DFORMAT)(adapterFormat), usage, rType,
                                               (D3DFORMAT)(checkFormat));
    return hr == 0;
}

// Retail FUN_06d04693: linear scan for the node whose Key matches (node stride 0xC).
// RP8: FDirectX8::FindFormatClass
FormatClassNode* CDirectX9::FindFormatClass(unsigned int key)
{
    for (FormatClassNode* node = m_FormatCatalogBegin; node != m_FormatCatalogEnd; ++node)
    {
        if (node->key == key)
            return node;
    }
    return nullptr;
}

// RP8: FDirectX8::FindOrInsertFormatClass
FormatClassNode* CDirectX9::FindOrInsertFormatClass(unsigned int key)
{
    FormatClassNode* existing = FindFormatClass(key);
    if (existing != nullptr)
        return existing;
    const unsigned int count = (m_FormatCatalogBegin == nullptr)
        ? 0
        : (unsigned int)(m_FormatCatalogEnd - m_FormatCatalogBegin);
    const unsigned int spare = (unsigned int)(m_FormatCatalogCap - m_FormatCatalogEnd);
    if (spare < 1)
    {
        const unsigned int newCapacity = count + (count > 1 ? count : 1);
        FormatClassNode* newArray = new FormatClassNode[newCapacity];
        for (unsigned int index = 0; index < count; ++index)
            newArray[index] = m_FormatCatalogBegin[index];
        delete[] m_FormatCatalogBegin;
        m_FormatCatalogBegin = newArray;
        m_FormatCatalogEnd = newArray + count;
        m_FormatCatalogCap = newArray + newCapacity;
    }
    m_FormatCatalogEnd->key = key;
    m_FormatCatalogEnd->count = 0;
    m_FormatCatalogEnd->values = nullptr;
    ++m_FormatCatalogEnd;
    return m_FormatCatalogBegin + (count + 1 - 1);
}

// Retail FUN_06d16530 -- resets one node's candidate list (frees Values, Count=0), used by
// PopulateFormatCatalog's ini-override path when a "TextureFormatClasses" line replaces an
// existing class's candidates instead of appending to them.
// RP8: FDirectX8::ClearFormatClassCandidates
void CDirectX9::ClearFormatClassCandidates(FormatClassNode* node)
{
    if (node == nullptr)
        return;
    delete[] node->values;
    node->values = nullptr;
    node->count = 0;
}

// RP8: FDirectX8::ClearFormatCatalog
void CDirectX9::ClearFormatCatalog()
{
    for (FormatClassNode* node = m_FormatCatalogBegin; node != m_FormatCatalogEnd; ++node)
        ClearFormatClassCandidates(node);
    m_FormatCatalogEnd = m_FormatCatalogBegin;
}

// RP8: FDirectX8::AppendFormatCandidate
void CDirectX9::AppendFormatCandidate(FormatClassNode* node, unsigned int value)
{
    if (node == nullptr || value == 0)
        return;
    unsigned int* newValues = new (std::nothrow) unsigned int[node->count + 1];
    if (newValues == nullptr)
        return;
    for (unsigned int index = 0; index < node->count; ++index)
        newValues[index] = node->values[index];
    newValues[node->count] = value;
    delete[] node->values;
    node->values = newValues;
    node->count += 1;
}

// RP8: FDirectX8::ResolvePixelFormatByComponents
unsigned int CDirectX9::ResolvePixelFormatByComponents(unsigned int bpp, unsigned int rBits,
                                                       unsigned int gBits, unsigned int bBits,
                                                       unsigned int alphaBits)
{
    for (unsigned int index = 0; index < sizeof(g_PfDescriptors) / sizeof(g_PfDescriptors[0]); ++index)
    {
        const PixelFormatDescriptor& d = g_PfDescriptors[index];
        if (d.bpp == bpp && d.rBits == rBits && d.rBits == bBits && d.gBits == gBits &&
            d.aBits == alphaBits)
            return d.pfID;
    }
    return 0;
}

// RP8: FDirectX8::FormatClassKeyFromPfID
unsigned int CDirectX9::FormatClassKeyFromPfID(unsigned int pfID)
{
    const int signedValue = (int)(pfID);
    if (signedValue <= 9)
        return 0;
    if (signedValue < 0x16)
        return g_PfToD3d[pfID];
    return pfID;
}

// Populate format candidates in profile order; retain the documented malformed-line behavior.
// RP8: FDirectX8::PopulateFormatCatalog
void CDirectX9::PopulateFormatCatalog()
{
    ClearFormatCatalog();

    const unsigned int KEY_DAOP = 0x504F4144; // "DAOP"
    const unsigned int KEY_DAOT = 0x544F4144; // "DAOT"
    const unsigned int KEY_DAA1 = 0x31414144; // "DAA1"
    const unsigned int KEY_DAA4 = 0x34414144; // "DAA4"
    const unsigned int KEY_DAA8 = 0x38414144; // "DAA8"
    const unsigned int KEY_DXT1 = 0x31545844; // "DXT1"
    const unsigned int KEY_DXT2 = 0x32545844; // "DXT2"
    const unsigned int KEY_DXT3 = 0x33545844; // "DXT3"
    const unsigned int KEY_DXT4 = 0x34545844; // "DXT4"
    const unsigned int KEY_DXT5 = 0x35545844; // "DXT5"

    FormatClassNode* node = FindOrInsertFormatClass(KEY_DAOP);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(8, 0, 0, 0, 0));     // P8
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 6, 5, 0));  // R5G6B5
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 0));  // X1R5G5B5
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));  // A1R5G5B5
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x18, 8, 8, 8, 0));  // R8G8B8
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));  // A8R8G8B8

    node = FindOrInsertFormatClass(KEY_DAOT);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 6, 5, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x18, 8, 8, 8, 0));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));

    node = FindOrInsertFormatClass(KEY_DAA1);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));

    node = FindOrInsertFormatClass(KEY_DAA4);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));

    node = FindOrInsertFormatClass(KEY_DAA8);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));

    node = FindOrInsertFormatClass(KEY_DXT1);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 5, 5, 5, 1));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    node = FindOrInsertFormatClass(KEY_DXT2);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    node = FindOrInsertFormatClass(KEY_DXT3);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    node = FindOrInsertFormatClass(KEY_DXT4);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    node = FindOrInsertFormatClass(KEY_DXT5);
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x20, 8, 8, 8, 8));
    AppendFormatCandidate(node, ResolvePixelFormatByComponents(0x10, 4, 4, 4, 4));

    IProfileParser* parser = nullptr;
    if (DACOM_Acquire()->QueryInterface(Iids::g_ProfileParser, (void**)(&parser)) >= 0)
    {
        void* section = parser->OpenSection("TextureFormatClasses", 3);
        if (section != nullptr)
        {
            // Retail's buffer is 0x400 bytes; the extra zeroed byte keeps the unconditional
            // step past the '=' search (below) inside the array for a 0x3FF-character line
            // without '=' (retail reads the next stack byte there).
            char line[0x400 + 1];
            line[0x400] = '\0';
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex, line, 0x400) != 0)
            {
                ++lineIndex;
                char* semicolon = strchr(line, ';');
                if (semicolon != nullptr)
                    *semicolon = '\0';
                char* cursor = line;
                while (*cursor != '\0' && (*cursor == ' ' || *cursor == '\t'))
                    ++cursor;
                char* tokenStart = cursor;
                if (_strnicmp(cursor, "clear", 3) == 0)
                {
                    ClearFormatCatalog();
                    continue;
                }
                // The key is the four bytes at the token, little-endian, whatever
                // they are (bytes past a short token are stale buffer content, as in retail).
                unsigned int key = 0;
                memcpy(&key, tokenStart, sizeof(key));
                FormatClassNode* overrideNode = FindOrInsertFormatClass(key);
                if (overrideNode == nullptr)
                    continue;
                if (overrideNode->count != 0)
                    ClearFormatClassCandidates(overrideNode);
                while (*cursor != '\0' && *cursor != '=')
                    ++cursor;
                // Stepped past unconditionally, also when the scan stopped at the terminator.
                ++cursor;
                while (*cursor != '\0')
                {
                    while (*cursor != '\0' && (*cursor == ' ' || *cursor == '\t'))
                        ++cursor;
                    char* valueStart = cursor;
                    while (*cursor != '\0' && *cursor != ',')
                        ++cursor;
                    if (*cursor != '\0')
                    {
                        *cursor = '\0';
                        ++cursor;
                    }
                    if (valueStart == cursor)
                        continue;

                    int bpp = 0, r = 0, g = 0, b = 0, a = 0;
                    sscanf(valueStart, "%d:%d:%d:%d:%d", &bpp, &r, &g, &b, &a);
                    AppendFormatCandidate(
                        overrideNode,
                        ResolvePixelFormatByComponents(
                            (unsigned int)(bpp), (unsigned int)(r),
                            (unsigned int)(g), (unsigned int)(b),
                            (unsigned int)(a)));
                }
            }
            parser->CloseSection(section);
        }
    }
    // FUN_06d167a0.
    if (parser != nullptr)
    {
        parser->Release();
        parser = nullptr;
    }
}

// Retail RP8 FUN_06d163f0 — vertex stride from D3D8 FVF dword.
static unsigned int VertexStrideFromFvf(unsigned long fvf)
{
    unsigned int stride = 0;
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        stride = 0x1c;
    else if ((fvf & D3DFVF_XYZRHW) != 0)
        stride = 0x10;
    else if ((fvf & D3DFVF_XYZ) != 0)
        stride = 0xc;

    unsigned int normalSize = 0;
    if ((fvf & D3DFVF_NORMAL) != 0)
        normalSize = 0xc;

    unsigned int diffuseSize = 0;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        diffuseSize = 4;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        diffuseSize += 4;

    unsigned int texSize = 0;
    const unsigned int texCount = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    for (unsigned int texIndex = 0; texIndex < texCount; ++texIndex)
    {
        switch ((fvf >> (texIndex * 2 + 16)) & 3)
        {
        case D3DFVF_TEXTUREFORMAT2:
            texSize += 8;
            break;
        case D3DFVF_TEXTUREFORMAT3:
            texSize += 12;
            break;
        case D3DFVF_TEXTUREFORMAT4:
            texSize += 16;
            break;
        case D3DFVF_TEXTUREFORMAT1:
            texSize += 4;
            break;
        }
    }
    return stride + normalSize + diffuseSize + texSize;
}

// Requested states are deferred until Flush; failed device writes leave Cached unchanged.
// RP8: FRp8RenderStateCache::Initialize
void Rp9RenderStateCache::Initialize()
{
    for (unsigned int index = 0; index < STATE_COUNT; ++index)
    {
        Rp9RenderStateEntry& entry = m_Entries[index];
        entry.cached = 0;
        entry.pending = 0;
        entry.generation = 0xFFFFFFFF;
        entry.enabled = 1;
    }
    m_Generation = 0;
}

// RP8: FRp8RenderStateCache::ResetGeneration
void Rp9RenderStateCache::ResetGeneration()
{
    m_DirtyCount = 0;
    ++m_Generation;
}

// Returns the requested value even when a later device write fails.
// RP8: FRp8RenderStateCache::GetPending
unsigned long Rp9RenderStateCache::GetPending(unsigned int stateID) const
{
    return m_Entries[stateID].pending;
}

// RP8: FRp8RenderStateCache::Apply. StateId is a D3D8 number; the device receives its D3D9
// translation (Rp9SendRenderState), the cache keeps the D3D8 value.
HRESULT Rp9RenderStateCache::Apply(IDirect3DDevice9* device, unsigned int stateID,
                                    unsigned long value)
{
    const HRESULT hr = Rp9SendRenderState(device, stateID, value, m_DepthBiasZBits);
    if (SUCCEEDED(hr))
    {
        m_Entries[stateID].pending = value;
        m_Entries[stateID].cached = value;
    }
    return hr;
}

static bool g_RsQueueOverflowReported = false;

// Disabled states ignore requests; the result indicates membership in this generation.
// RP8: FRp8RenderStateCache::MarkDirty
bool Rp9RenderStateCache::MarkDirty(unsigned int stateID, unsigned long value)
{
    Rp9RenderStateEntry& entry = m_Entries[stateID];
    if (entry.enabled == 0)
        return entry.generation == m_Generation;

    if (entry.generation != m_Generation && entry.cached != value)
    {
        if (m_DirtyCount < STATE_COUNT)
        {
            m_DirtyStates[m_DirtyCount] = stateID;
            ++m_DirtyCount;
            entry.generation = m_Generation;
        }
        else if (!g_RsQueueOverflowReported)
        {
            g_RsQueueOverflowReported = true;
            Rp9Fdump(FDUMP_ERROR, 0x41, "ERROR",
                     "critical error: too many renderstate requests", g_SrcStateCache);
        }
    }
    entry.pending = value;
    return entry.generation == m_Generation;
}

// RP8: FRp8RenderStateCache::Flush
void Rp9RenderStateCache::Flush(IDirect3DDevice9* device)
{
    for (unsigned long index = 0; index < m_DirtyCount; ++index)
    {
        const unsigned long stateID = m_DirtyStates[index];
        const Rp9RenderStateEntry& entry = m_Entries[stateID];
        if (entry.pending != entry.cached)
            Apply(device, stateID, entry.pending);
    }
    ResetGeneration();
}

// RP8: FRp8TransformCache::Commit
void Rp9TransformCache::Commit(IDirect3DDevice9* device, D3DTRANSFORMSTATETYPE type)
{
    if (m_Committed != 0)
        return;
    m_ApplyMarker = 0;
    m_Committed = 1;
    const HRESULT hr = device->SetTransform(type, reinterpret_cast<const D3DMATRIX*>(m_Values));
    m_Committed = hr >= 0 ? 1 : 0;
}

// Flush deferred states, stream bindings, projection/view/world transforms, then lights.
// RP8: FDirectX8::FlushDrawState
void CDirectX9::FlushDrawState(IDirect3DDevice9* device)
{
    m_RenderStates.Flush(device);
    Rp9StreamCache& cache = m_StreamCache;
    bool streamDone = false;
    if ((cache.m_Flags.dirty & STREAM_DIRTY_INDICES) != 0)
    {
        cache.m_Flags.dirty = (unsigned char)(cache.m_Flags.dirty & ~STREAM_DIRTY_INDICES);
        Rp9IB* ib = cache.m_IndexBuffer;
        IDirect3DIndexBuffer9* ibGPU = nullptr;
        if (ib != nullptr)
            ibGPU = ib->m_GPU;
        // D3D8 SetIndices(IbGpu, BaseVertex): D3D9 binds only the buffer; the base vertex the
        // D3D8 device would now hold goes to every later DrawIndexedPrimitive.
        const HRESULT indicesHr = device->SetIndices(ibGPU);
        if (indicesHr >= 0)
            m_DeviceBaseVertex = (INT)(cache.m_BaseVertex);
        if (indicesHr < 0)
        {
            FdumpHr("flush_indices: %s", indicesHr, 0x34, g_SrcDx8ShaderInl);
            streamDone = true;
        }
    }
    if (!streamDone && (cache.m_Flags.dirty & STREAM_DIRTY_VERTEX_SOURCE) != 0)
    {
        cache.m_Flags.dirty = (unsigned char)(cache.m_Flags.dirty & ~STREAM_DIRTY_VERTEX_SOURCE);
        Rp9VB* vb = cache.m_VertexBuffer;
        IDirect3DVertexBuffer9* vbGPU = nullptr;
        unsigned long shader = 0;
        if (vb == nullptr)
        {
            shader = cache.m_Fvf;
        }
        else
        {
            vbGPU = vb->m_GPU;
            if (cache.m_Fvf != 0)
                shader = cache.m_Fvf;
            else
                shader = vb->m_Fvf;
        }
        bool shaderOk = true;
        if (shader != 0)
        {
            // D3D8 SetVertexShader(FVF) -> D3D9 SetFVF(FVF); no vertex shader object is ever
            // bound (the device default after create/reset is none), so the FVF is in effect.
            const HRESULT shaderHr = device->SetFVF(shader);
            if (shaderHr < 0)
            {
                FdumpHr("flush_vertex_shader: %s", shaderHr, 0x4f, g_SrcDx8ShaderInl);
                shaderOk = false;
            }
        }
        if (shaderOk)
        {
            // D3D9 adds the byte offset into the buffer: 0, the D3D8 behaviour.
            const HRESULT streamHr =
                device->SetStreamSource(0, vbGPU, 0, VertexStrideFromFvf(shader));
            if (streamHr < 0)
                FdumpHr("flush_stream_source: %s", streamHr, 0x54, g_SrcDx8ShaderInl);
        }
    }
    m_Transforms.projection.Commit(device, D3DTS_PROJECTION);
    m_Transforms.view.Commit(device, D3DTS_VIEW);
    m_Transforms.world.Commit(device, D3DTS_WORLD);
    // FUN_06d2d032; the hr is stored and not used by any caller.
    m_LightManager.Flush(device);
}

// RP8: FRp8DeviceStateCaches::ReadTextureStageState
unsigned long Rp9DeviceStateCaches::ReadTextureStageState(IDirect3DDevice9* device,
                                                         unsigned long stage,
                                                         unsigned long type)
{
    Rp9TextureStageState& entry = m_TextureStates[stage][type];
    if (entry.valid != 0)
        return entry.value;

    const HRESULT hr = Rp9GetStageState(device, stage, type, &entry.value);
    entry.valid = hr >= 0 ? 1 : 0;
    if (entry.valid == 0)
        entry.value = 0;
    return entry.value;
}

// RP8: FRp8StreamCache::Reset
void Rp9StreamCache::Reset()
{
    m_Fvf = 0;
    m_VertexBuffer = nullptr;
    m_IndexBuffer = nullptr;
    m_BaseVertex = 0xFFFFFFFF;
    memset(&m_Flags, 0, sizeof(m_Flags));
}

// FUN_06d1bc60 (thiscall on the VB node). Every caller passes a live node.
// RP8: FRp8Vb::ReleaseGPU
void Rp9VB::ReleaseGPU()
{
    if (m_GPU == nullptr)
        return;
    if (m_Locked != 0)
    {
        m_Locked = 0;
        m_GPU->Unlock();
    }
    m_GPU->Release();
    m_GPU = nullptr;
}

// The same release block, inlined for index buffers in destroy_buffers, destroy_ib and
// resize_ib.
static void ReleaseIBGPU(Rp9IB* wrapper)
{
    if (wrapper->m_GPU == nullptr)
        return;
    if (wrapper->m_LockedBits != nullptr)
    {
        wrapper->m_LockedBits = nullptr;
        wrapper->m_GPU->Unlock();
    }
    wrapper->m_GPU->Release();
    wrapper->m_GPU = nullptr;
}

// FUN_06d19aa0 (VC6 map insert) of the pair {Fvf, FUN_06d1b480(0x200)}: the pool entry for
// Fvf, a fresh {Flags 0x200|8, everything else 0} node when there is none. (Retail's
// temporary leaves +0x1C uninitialized; every grow zeroes it before use.)
// RP8: FDirectX8::FindOrInsertPoolVB
Rp9VB* CDirectX9::FindOrInsertPoolVB(unsigned int fvf)
{
    Rp9VB fresh = {};
    fresh.m_Flags = VB_POOL_USAGE;
    std::pair<std::map<unsigned long, Rp9VB>::iterator, bool> inserted =
        m_VBPool.insert(std::pair<const unsigned long, Rp9VB>(fvf, fresh));
    return &inserted.first->second;
}

// Grow the pooled buffer in blocks of 0x400 vertices.
// RP8: FDirectX8::GrowPoolVB
void CDirectX9::GrowPoolVB(Rp9VB* wrapper, unsigned int fvf, unsigned int count)
{
    if (wrapper->m_GPU != nullptr && wrapper->m_Count >= count)
        return;
    m_VBPoolBytes -= FvfStride(wrapper->m_Fvf) * wrapper->m_Count;
    unsigned int newCount = wrapper->m_Count;
    if (newCount == 0)
        newCount = 0x400;
    if (newCount < count)
        newCount = count + 0x3FF;
    newCount = (newCount >> 10) << 10;
    wrapper->ReleaseGPU();
    wrapper->m_Fvf = fvf;
    wrapper->m_Count = newCount;
    wrapper->m_Used = 0;
    wrapper->m_LockStartVertex = 0;
    m_Device->CreateVertexBuffer(FvfStride(wrapper->m_Fvf) * wrapper->m_Count, wrapper->m_Flags, fvf,
                                D3DPOOL_DEFAULT, &wrapper->m_GPU, nullptr);
    m_VBPoolBytes += FvfStride(wrapper->m_Fvf) * wrapper->m_Count;
    if (wrapper == m_StreamCache.m_VertexBuffer)
        SelectVB(nullptr);
}

// The destructor's FUN_06d1a780 over the pool: every node's value goes through
// FUN_06d1bc60 before the node is freed.
// RP8: FDirectX8::ReleasePoolVbs
void CDirectX9::ReleasePoolVbs()
{
    std::map<unsigned long, Rp9VB>& pool = m_VBPool;
    for (std::map<unsigned long, Rp9VB>::iterator it = pool.begin(); it != pool.end(); ++it)
        it->second.ReleaseGPU();
    pool.clear();
}

// RP8: FRp8StreamCache::SelectVertexStream
void Rp9StreamCache::SelectVertexStream(Rp9VB* buffer, unsigned long inFvf)
{
    if (buffer != m_VertexBuffer || inFvf != m_Fvf)
    {
        m_Flags.dirty = (unsigned char)(m_Flags.dirty | STREAM_DIRTY_VERTEX_SOURCE);
        m_VertexBuffer = buffer;
        m_Fvf = inFvf;
    }
}

// RP8: FRp8StreamCache::SelectIndices
void Rp9StreamCache::SelectIndices(Rp9IB* buffer, unsigned int inBaseVertex)
{
    if (buffer != m_IndexBuffer || inBaseVertex != m_BaseVertex)
    {
        m_Flags.dirty = (unsigned char)(m_Flags.dirty | STREAM_DIRTY_INDICES);
        m_IndexBuffer = buffer;
        m_BaseVertex = inBaseVertex;
    }
}

// Ring-buffer offsets count 16-bit indices; OutBits is required.
// RP8: FRp8Ib::LockRange
HRESULT Rp9IB::LockRange(unsigned int start, unsigned int count, void** outBits,
                           unsigned int* outStart, unsigned char sysLock)
{
    if (m_GPU == nullptr)
        return E_FAIL;
    if (count > m_Capacity)
        return E_FAIL;
    unsigned long lockFlags = sysLock != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
    if ((m_Flags & D3DUSAGE_DYNAMIC) != 0)
    {
        if (m_Cursor + count > m_Capacity)
        {
            lockFlags |= D3DLOCK_DISCARD;
            m_Cursor = 0;
            start = 0;
        }
        else
        {
            lockFlags |= D3DLOCK_NOOVERWRITE;
            start = m_Cursor;
        }
    }
    const HRESULT hr = m_GPU->Lock(start * 2, count * 2, &m_LockedBits, lockFlags);
    if (hr < 0)
        return hr;

    if (outStart != nullptr)
        *outStart = start;
    *outBits = m_LockedBits;
    m_Cursor = start + count;
    return hr;
}

// RP8: FDirectX8::PrimCountFromVerts (D3DPRIMITIVETYPE values are the same in D3D9)
unsigned int CDirectX9::PrimCountFromVerts(unsigned long prim, unsigned int count)
{
    // FUN_06d010cf. The /2 and /3 are signed divisions, so a negative count stays <= 0 for the
    // callers' test.
    switch (prim)
    {
    case 0:
        return 0;
    case D3DPT_POINTLIST:
        return count;
    case D3DPT_LINELIST:
        return (unsigned int)((int)(count) / 2);
    case D3DPT_LINESTRIP:
        return count - 1;
    case D3DPT_TRIANGLELIST:
        return (unsigned int)((int)(count) / 3);
    case D3DPT_TRIANGLESTRIP:
        return count - 2;
    case D3DPT_TRIANGLEFAN:
        return count - 2;
    default:
        return 0;
    }
}

// RP8: FDirectX8::ObjectBase has no counterpart (its raw offsets are named members here).
// RP8 Get/SetPipelineState address [this + 0x354 + Id*0xC] with Id unchecked (set) or
// 0 <= Id <= 0xE (get). Ids 0..0xD are m_PipelineStates; RP8's Id 0xE lands on the three
// ability dwords that follow the slots, Ability_[0..2], kept here.
// RP9-GAP: any other id makes RP8 touch unrelated object memory; RP9 reports "no slot".
bool CDirectX9::PipelineStateWords(int id, unsigned long** outValue,
                                   unsigned long** outHasDefault, unsigned long** outOverridden)
{
    if (id >= 0 && id < (int)(RP9_PIPELINE_STATE_COUNT))
    {
        *outValue = &m_PipelineStates[id].value;
        *outHasDefault = &m_PipelineStates[id].hasDefault;
        *outOverridden = &m_PipelineStates[id].overridden;
        return true;
    }
    if (id != (int)(RP9_PIPELINE_STATE_COUNT))
        return false;

    *outValue = &m_Ability[0];
    *outHasDefault = &m_Ability[1];
    *outOverridden = &m_Ability[2];
    return true;
}

// RP8: ResolveIBHandle (a free function there: Handle==-1 -> IbThis + 0x140 = object +0x14C,
// the inline scratch node).
Rp9IB* CDirectX9::ResolveIBHandle(void* handle)
{
    if (handle == (void*)((intptr_t)(-1)))
        return &m_ScratchIB;
    return static_cast<Rp9IB*>(handle);
}

// RP8: FDirectX8::PipelineStateValue
int CDirectX9::PipelineStateValue(int id)
{
    // Retail reads [this + 0x354 + id*0xC] inline at each site (all constant ids 0..0xA).
    return (int)(m_PipelineStates[id].value);
}

// RP8: FDirectX8::StageCount (kOffStageCount 0x39C = pipeline-state 6's value)
unsigned long CDirectX9::StageCount()
{
    return m_PipelineStates[PIPELINE_STATE_STAGE_COUNT].value;
}

// RP8: FRp8TransformCache::StoreAffine
void Rp9TransformCache::StoreAffine(const Transform* xform)
{
    m_Values[0] = xform->rotation.e[0][0];
    m_Values[4] = xform->rotation.e[0][1];
    m_Values[8] = xform->rotation.e[0][2];
    m_Values[1] = xform->rotation.e[1][0];
    m_Values[5] = xform->rotation.e[1][1];
    m_Values[9] = xform->rotation.e[1][2];
    m_Values[2] = xform->rotation.e[2][0];
    m_Values[6] = xform->rotation.e[2][1];
    m_Values[10] = xform->rotation.e[2][2];
    m_Values[12] = xform->translation.x;
    m_Values[13] = xform->translation.y;
    m_Values[14] = xform->translation.z;
    m_Values[3] = 0.0f;
    m_Values[7] = 0.0f;
    m_Values[11] = 0.0f;
    m_Values[15] = 1.0f;
    m_Committed = 0;
}

// RP8: FRp8TransformCache::LoadAffine
void Rp9TransformCache::LoadAffine(Transform* out) const
{
    out->rotation.e[0][0] = m_Values[0];
    out->rotation.e[0][1] = m_Values[4];
    out->rotation.e[0][2] = m_Values[8];
    out->rotation.e[1][0] = m_Values[1];
    out->rotation.e[1][1] = m_Values[5];
    out->rotation.e[1][2] = m_Values[9];
    out->rotation.e[2][0] = m_Values[2];
    out->rotation.e[2][1] = m_Values[6];
    out->rotation.e[2][2] = m_Values[10];
    out->translation = {m_Values[12], m_Values[13], m_Values[14]};
}

// DAT_06d70540: rp8.dll's lazily created 3DMathEngine. Every user (FUN_06d15e60, FUN_06d15ec0,
// FUN_06d172f0, get_modelview FUN_06d0bf39) does `if (DAT_06d70540 == 0) DAT_06d70540 =
// FUN_06d5cd40();` and then calls through it without a null check.
static CI3DMathEngine* g_Rp9MathEngine = nullptr;

// FUN_06d5cd40.
static CI3DMathEngine* Rp9CreateMathEngine()
{
    MathDesc desc;
    desc.size = sizeof(MathDesc);
    desc.interfaceName = "3DMathEngine";
    desc.implementation = nullptr;
    void* instance = nullptr;
    ICOManager* manager = DACOM_Acquire();
    manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &instance);
    return static_cast<CI3DMathEngine*>(instance);
}

static CI3DMathEngine* Rp9MathEngine()
{
    if (g_Rp9MathEngine == nullptr)
        g_Rp9MathEngine = Rp9CreateMathEngine();
    return g_Rp9MathEngine;
}

// FUN_06d15d10 plus the inline normalise set_lookat does three times. The squared length and
// sqrt stay on the x87 stack (double); the reciprocal and each component are stored as float.
// No zero-length check, as in retail.
static void Rp9NormalizeInPlace(Vector& vec)
{
    const double length = std::sqrt((double)vec.x * vec.x +
                                    (double)vec.y * vec.y +
                                    (double)vec.z * vec.z);
    const float inverse = (float)(1.0 / length);
    vec.x = (float)((double)vec.x * inverse);
    vec.y = (float)((double)vec.y * inverse);
    vec.z = (float)((double)vec.z * inverse);
}

static_assert(sizeof(Transform) == 12 * sizeof(float), "Transform is the 12-float DA transform");

// RP8: FDirectX8::MulZFlip12
void CDirectX9::MulZFlip12(Transform* out, const Transform* in)
{
    // The engine product uses a temporary, so Out may alias In.
    Transform zFlip;
    zFlip.rotation.e[0][0] = 1.0f;
    zFlip.rotation.e[0][1] = 0.0f;
    zFlip.rotation.e[0][2] = 0.0f;
    zFlip.rotation.e[1][0] = 0.0f;
    zFlip.rotation.e[1][1] = 1.0f;
    zFlip.rotation.e[1][2] = 0.0f;
    zFlip.rotation.e[2][0] = 0.0f;
    zFlip.rotation.e[2][1] = 0.0f;
    zFlip.rotation.e[2][2] = -1.0f;
    zFlip.translation = {0.0f, 0.0f, 0.0f};
    Transform product;
    Rp9MathEngine()->MulTransform(product, zFlip, *in);
    *out = product;
}

// RP8: FRp8TransformCache::StoreTransposed
void Rp9TransformCache::StoreTransposed(const float* m16)
{
    m_Values[0] = m16[0];
    m_Values[4] = m16[1];
    m_Values[8] = m16[2];
    m_Values[12] = m16[3];
    m_Values[1] = m16[4];
    m_Values[5] = m16[5];
    m_Values[9] = m16[6];
    m_Values[13] = m16[7];
    m_Values[2] = m16[8];
    m_Values[6] = m16[9];
    m_Values[10] = m16[10];
    m_Values[14] = m16[11];
    m_Values[3] = m16[12];
    m_Values[7] = m16[13];
    m_Values[11] = m16[14];
    m_Values[15] = m16[15];
    m_Committed = 0;
}

// RP8: FRp8TransformCache::LoadTransposed
void Rp9TransformCache::LoadTransposed(float* out16) const
{
    out16[0] = m_Values[0];
    out16[1] = m_Values[4];
    out16[2] = m_Values[8];
    out16[3] = m_Values[12];
    out16[4] = m_Values[1];
    out16[5] = m_Values[5];
    out16[6] = m_Values[9];
    out16[7] = m_Values[13];
    out16[8] = m_Values[2];
    out16[9] = m_Values[6];
    out16[10] = m_Values[10];
    out16[11] = m_Values[14];
    out16[12] = m_Values[3];
    out16[13] = m_Values[7];
    out16[14] = m_Values[11];
    out16[15] = m_Values[15];
}

// Apply View, World and Projection in order; keep each flip selector independent.
// RP8: FDirectX8::ApplyIdentityTransforms
void CDirectX9::ApplyIdentityTransforms()
{
    const float identity12[12] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                                  0.0f, 0.0f, 0.0f};
    // RP8 kOffViewspaceLights 0x3A8 = pipeline-state 7 (VIEWSPACE_LIGHTS) value.
    const bool viewspaceLightsOff =
        m_PipelineStates[PIPELINE_STATE_VIEWSPACE_LIGHTS].value == 0;
    struct IdentityStep
    {
        Rp9TransformCache* cache;
        bool flip;
        D3DTRANSFORMSTATETYPE type;
    };
    const IdentityStep steps[3] = {
        {&m_Transforms.view, viewspaceLightsOff, D3DTS_VIEW},
        {&m_Transforms.world, !viewspaceLightsOff, D3DTS_WORLD},
        {&m_Transforms.projection, false, D3DTS_PROJECTION},
    };
    for (int index = 0; index < 3; ++index)
    {
        Rp9TransformCache& block = *steps[index].cache;
        if (steps[index].flip)
        {
            Transform flipped;
            MulZFlip12(&flipped, reinterpret_cast<const Transform*>(identity12));
            block.StoreAffine(&flipped);
        }
        else
            block.StoreAffine(reinterpret_cast<const Transform*>(identity12));
        block.m_Committed = 0;
        block.Commit(m_Device, steps[index].type);
        block.m_ApplyMarker = 1;
    }
}

// RP8: FDirectX8::ApplyDeviceViewport (D3DVIEWPORT9 = D3DVIEWPORT8 layout)
void CDirectX9::ApplyDeviceViewport()
{
    // Successful initialization leaves both cache validity bytes clear.
    m_DepthRangeValid = 0;
    m_ViewportRectValid = 0;
    m_ViewportCache.X = 0;
    m_ViewportCache.Y = 0;
    m_ViewportCache.Width = (DWORD)(m_ModeBlob[2]);
    m_ViewportCache.Height = (DWORD)(m_ModeBlob[3]);
    HRESULT hr = m_Device->SetViewport(&m_ViewportCache);
    if (hr >= 0)
        m_ViewportRectValid = 0;
    if (hr < 0)
        FdumpHr("set_viewport: %s", hr, 2340);

    m_ViewportCache.MinZ = 0.f;
    m_ViewportCache.MaxZ = 1.f;
    hr = m_Device->SetViewport(&m_ViewportCache);
    if (hr >= 0)
        m_DepthRangeValid = 0;
}

// RP8: FDirectX8::ApplyDefaultRenderStates
void CDirectX9::ApplyDefaultRenderStates()
{
    // Apply defaults immediately, bypassing the later per-state enable gate.
    m_RenderStates.ResetGeneration();
    Rp9PropertyMap& states = m_RenderStateMap;
    for (Rp9PropertyMap::iterator it = states.begin(); it != states.end(); ++it)
    {
        if (it->second.enabled != 0)
            m_RenderStates.Apply(m_Device, (unsigned int)it->second.id,
                         it->second.value);
    }
}

// Apply the per-stage defaults, including the final disabled stage.
// RP8: FDirectX8::ApplyDefaultTextureStages
void CDirectX9::ApplyDefaultTextureStages()
{
    const float identity12[12] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                                  0.0f, 0.0f, 0.0f};
    const unsigned long stages = StageCount();
    for (unsigned long stage = 0; stage <= stages; ++stage)
    {
        Rp9TextureBinding& cache = m_DeviceStates.m_TextureBindings[stage];
        cache.valid = 0;
        cache.handle = nullptr;
        const HRESULT textureHr = m_Device->SetTexture(stage, nullptr);
        if (textureHr >= 0)
        {
            cache.handle = nullptr;
            cache.valid = 1;
        }

        Rp9TransformCache& textureTransform = m_DeviceStates.m_TextureTransforms[stage];
        textureTransform.StoreAffine(reinterpret_cast<const Transform*>(identity12));
        textureTransform.Commit(m_Device,
                           (D3DTRANSFORMSTATETYPE)(D3DTS_TEXTURE0 + stage));
        textureTransform.m_ApplyMarker = 1;

        Rp9PropertyMap& states = m_StageStateMaps[stage];
        for (Rp9PropertyMap::iterator it = states.begin(); it != states.end(); ++it)
        {
            const Rp9Property& state = it->second;
            if (state.enabled == 0)
                continue;
            Rp9TextureStageState& tss = m_DeviceStates.m_TextureStates[stage][state.id];
            tss.valid = 0;
            const HRESULT hr = Rp9SetStageState(m_Device, stage, (unsigned long)state.id,
                                                state.defaultValue);
            tss.valid = hr >= 0 ? 1 : 0;
            if (tss.valid != 0)
                tss.value = state.defaultValue;
        }
    }
}

// The tail of create_buffers FUN_06d08811, in retail order.
// RP8: FDirectX8::ApplyPostDeviceHelpers
void CDirectX9::ApplyPostDeviceHelpers()
{
    ApplyDefaultRenderStates();  // FUN_06d0376f
    ApplyDefaultTextureStages(); // FUN_06d038ba
    ApplyIdentityTransforms();   // FUN_06d03c94
    PopulateFormatCatalog();     // FUN_06d047df
    ApplyDeviceViewport();
    // FUN_06d2ce6a: the StateCache light records are re-queued for the new device (data resent,
    // requested-on lights re-enabled at the next draw).
    m_LightManager.Reset();
    // Stream cache +0x138 = {0, 0, 0, -1, 0}.
    m_StreamCache.Reset();
    // D3D9 only: a created or reset D3D8 device holds SetIndices(NULL, 0).
    m_DeviceBaseVertex = 0;
}

// Remove the handle from all stage bindings before releasing or updating its texture.
// RP8: FDirectX8::UnbindTextureHandle
void CDirectX9::UnbindTextureHandle(void* handle)
{
    for (unsigned int stage = 0; stage < Rp9DeviceStateCaches::STAGE_COUNT; ++stage)
    {
        Rp9TextureBinding& cache = m_DeviceStates.m_TextureBindings[stage];
        if (cache.valid == 0)
        {
            cache.valid = 1;
            cache.handle = nullptr;
        }
        if (cache.handle != handle)
            continue;

        if (cache.valid != 0 && cache.handle == nullptr)
            continue;
        const HRESULT hr = m_Device->SetTexture(stage, nullptr);
        if (hr >= 0)
        {
            cache.handle = nullptr;
            cache.valid = 1;
        }
    }
}

// RP8: FDirectX8::PfIndex (D3DFORMAT codes are the same in D3D9)
unsigned int CDirectX9::PfIndex(unsigned int format)
{
    for (unsigned int index = 0; index < 22; ++index)
    {
        if (g_PfToD3d[index] == format)
            return index;
    }
    return 0;
}

// RP8: FDirectX8::PfToD3d
unsigned int CDirectX9::PfToD3d(unsigned int format)
{
    // FUN_06d5cbb0. A signed negative pf is >= 22 as unsigned, so one unsigned compare covers
    // both of retail's range tests.
    if (format < 22)
        return g_PfToD3d[format];
    {
        // RPUL\Pixel.cpp line 82.
        char text[0x2000];
        _snprintf(text, sizeof(text), "pf_to_d3d: unknown pfenum passed (%x)", format);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, 0x52, "WARNING", text, g_SrcPixel);
    }
    return g_PfToD3d[0];
}

// RP8: FDirectX8::FvfStride
unsigned int CDirectX9::FvfStride(unsigned int fvf)
{
    unsigned int base = 0;
    if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
        base = 0x1C;
    else if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
        base = 0x10;
    else if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
        base = 0xC;
    if ((fvf & D3DFVF_NORMAL) != 0)
        base += 0xC;
    if ((fvf & D3DFVF_DIFFUSE) != 0)
        base += 4;
    if ((fvf & D3DFVF_SPECULAR) != 0)
        base += 4;
    const unsigned int texCount = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
    for (unsigned int index = 0; index < texCount; ++index)
    {
        const unsigned int size = (fvf >> (index * 2 + 0x10)) & 3;
        if (size == D3DFVF_TEXTUREFORMAT2)
            base += 8;
        else if (size == D3DFVF_TEXTUREFORMAT3)
            base += 0xC;
        else if (size == D3DFVF_TEXTUREFORMAT4)
            base += 0x10;
        else
            base += 4;
    }
    return base;
}

// FUN_06d01c68 (IAggregateComponent slot 3). Returns 0 on every path.
// RP8: FDirectX8::Initialize
Genresult DACOM_API CDirectX9::Initialize()
{
    // The QI result is not checked.
    if (m_Parser == nullptr)
        DACOM_Acquire()->QueryInterface(Iids::g_ProfileParser, (void**)(&m_Parser));
    // DAT_06d70540 = FUN_06d5cd40() once.
    Rp9MathEngine();
    FillPropertyMap(&m_PropertyMap, g_PipelineProperties,
                    sizeof(g_PipelineProperties) / sizeof(g_PipelineProperties[0]), true);
    // FUN_06d19530.
    FillPropertyMap(&m_AbilityMap, g_AbilityProperties,
                    sizeof(g_AbilityProperties) / sizeof(g_AbilityProperties[0]), true);
    // FUN_06d176e0.
    FillPropertyMap(&m_RenderStateMap, g_RenderStateProperties,
                    sizeof(g_RenderStateProperties) / sizeof(g_RenderStateProperties[0]), true);
    // Retail quirk: FUN_06d19c30(stage 0, 1), then FUN_06d19c30(stage i, 0) for i = 0..7 --
    // stage 0 is rebuilt with the flag clear, so every stage ends up COLOROP 1 / ALPHAOP 1.
    FillStageStateMap(&m_StageStateMaps[0], true);
    for (unsigned int stage = 0; stage < 8; ++stage)
        FillStageStateMap(&m_StageStateMaps[stage], false);
    return GR_OK;
}

// FUN_06d05da0 (IRenderPipeline slot 3). No device is created here (create_buffers does).
// RP8: FDirectX8::Startup
Genresult DACOM_API CDirectX9::Startup(const char* sectionName)
{
    ICOManager* dacom = DACOM_Acquire();
    // RP8: Direct3DCreate8(0x78). D3D9 takes its own SDK version.
    m_D3D = Direct3DCreate9(D3D_SDK_VERSION);
    if (m_D3D == nullptr)
    {
        // RP8's text, kept so logs read the same.
        Rp9Fdump(FDUMP_WARNING, 0x5CE, "WARNING", "DX8RP: startup: couldnt create directx8 device");
        return GR_GENERIC;
    }
    if (sectionName == nullptr)
        sectionName = m_SectionName;

    if (strcmp(sectionName, m_LastSection) != 0)
    {
        char deviceID[0x80];
        ReadProfileString(dacom, m_Parser, sectionName, "DeviceId",
                          "{00000000-0000-0000-0000-000000000000}", deviceID);
        char deviceType[0x80];
        ReadProfileString(dacom, m_Parser, sectionName, "DeviceType", "Hardware", deviceType);
        unsigned long deviceTypeFallback = 0;
        ReadProfileNumber(dacom, m_Parser, sectionName, "DeviceTypeFallback", 0,
                          &deviceTypeFallback);
        strcpy(m_LastSection, sectionName);
    }

    // MGSDB -> +0x1B0 (default DAT_06d70544, an empty string).
    ReadProfileString(dacom, m_Parser, sectionName, "MGSDB", "", m_MgsdbPath);

    EnumAdapters();

    m_AdapterIndex = 0;
    m_DeviceType = D3DDEVTYPE_HAL;
    m_CreateFlags = 0;
    // FUN_06d16930 inlined, default 0. The D3DCREATE_* bits are the same
    // in D3D9 (FPU_PRESERVE 2, MULTITHREADED 4, PUREDEVICE 0x10, SOFTWARE/HARDWARE/MIXED
    // _VERTEXPROCESSING 0x20/0x40/0x80). Without FPU_PRESERVE Direct3D 9 CreateDevice drops the
    // thread's x87 precision to 24 bits exactly as Direct3D 8 does (Directory.Build.props).
    if (ReadProfileNumber(dacom, m_Parser, sectionName, "FPU_PRESERVE", 0, nullptr) != 0)
        m_CreateFlags |= D3DCREATE_FPU_PRESERVE;
    if (ReadProfileNumber(dacom, m_Parser, sectionName, "MULTITHREADED", 0, nullptr) != 0)
        m_CreateFlags |= D3DCREATE_MULTITHREADED;
    if (ReadProfileNumber(dacom, m_Parser, sectionName, "PUREDEVICE", 0, nullptr) != 0)
        m_CreateFlags |= D3DCREATE_PUREDEVICE;
    // SOFTWARE -> 0x20, else MIXED -> 0x80, else 0x40 whatever HARDWARE_VERTEXPROCESSING
    // says (it is read, and both of its outcomes OR 0x40).
    if (ReadProfileNumber(dacom, m_Parser, sectionName, "SOFTWARE_VERTEXPROCESSING", 0, nullptr) != 0)
        m_CreateFlags |= D3DCREATE_SOFTWARE_VERTEXPROCESSING;
    else if (ReadProfileNumber(dacom, m_Parser, sectionName, "MIXED_VERTEXPROCESSING", 0, nullptr) != 0)
        m_CreateFlags |= D3DCREATE_MIXED_VERTEXPROCESSING;
    else if (ReadProfileNumber(dacom, m_Parser, sectionName, "HARDWARE_VERTEXPROCESSING", 0, nullptr) !=
             0)
        m_CreateFlags |= D3DCREATE_HARDWARE_VERTEXPROCESSING;
    else
        m_CreateFlags |= D3DCREATE_HARDWARE_VERTEXPROCESSING;

    // +0x128 = 0, then bit0 LOCKABLE_BACKBUFFER (dacom.ini's commented-out
    // "LOCAKABLE_BACKBUFFER" is a typo retail never reads), bit1 USE_SYSLOCK, bit2 HANDLE_SWAPLOSS
    // (default 1).
    m_SwapFlags = 0;
    unsigned char* swapByte = (unsigned char*)(&m_SwapFlags);
    const unsigned char lockable =
        ReadProfileNumber(dacom, m_Parser, sectionName, "LOCKABLE_BACKBUFFER", 0, nullptr) != 0 ? 1 : 0;
    *swapByte = (unsigned char)((*swapByte & ~SWAP_FLAG_LOCKABLE_BACKBUFFER) | lockable);
    const unsigned char sysLock =
        ReadProfileNumber(dacom, m_Parser, sectionName, "USE_SYSLOCK", 0, nullptr) != 0 ? 1 : 0;
    *swapByte = (unsigned char)((*swapByte & ~SWAP_FLAG_USE_SYSLOCK) | (sysLock << 1));
    const unsigned char swapLoss =
        ReadProfileNumber(dacom, m_Parser, sectionName, "HANDLE_SWAPLOSS", 1, nullptr) != 0 ? 1 : 0;
    *swapByte = (unsigned char)((*swapByte & ~SWAP_FLAG_HANDLE_SWAP_LOSS) | (swapLoss << 2));

    // Every enabled pipeline-state property is read into its node and stored as
    // {Value, 1, 1} at +0x354 + Id*0xC (the slot is first reset to {0, 1, 0}).
    Rp9PropertyMap& properties = m_PropertyMap;
    for (Rp9PropertyMap::iterator it = properties.begin(); it != properties.end(); ++it)
    {
        Rp9Property& property = it->second;
        if (property.enabled == 0)
            continue;
        ReadProfileNumber(dacom, m_Parser, sectionName, property.name, property.defaultValue,
                          &property.value);
        // Property ids are the table's 0..0xD.
        Rp9PipelineStateSlot& slot = m_PipelineStates[property.id];
        slot.hasDefault = 1;
        slot.overridden = 0;
        slot.value = 0;
        if (slot.hasDefault != 0)
        {
            slot.overridden = 1;
            slot.value = property.value;
        }
    }

    // An ability key present in the last-read section (+0xA4) enables its node and
    // is read into it; FUN_06d020ab applies it.
    Rp9PropertyMap& abilities = m_AbilityMap;
    for (Rp9PropertyMap::iterator it = abilities.begin(); it != abilities.end(); ++it)
    {
        Rp9Property& ability = it->second;
        int found = -1;
        IProfileParser* parser = nullptr;
        if (AcquireStartupParser(dacom, m_Parser, &parser))
        {
            void* handle = parser->OpenSection(m_LastSection, 3);
            if (handle != nullptr)
            {
                if (parser->GetString(handle, ability.name, g_ProfileProbeBuf, 0x400) != 0)
                    found = 0;
                parser->CloseSection(handle);
            }
        }
        ReleaseStartupParser(&parser);
        if (found >= 0)
        {
            ability.enabled = 1;
            ReadProfileNumber(dacom, m_Parser, m_LastSection, ability.name, ability.defaultValue,
                              &ability.value);
        }
    }

    // Every enabled render-state node is read from the INI (FUN_06d0376f applies it).
    Rp9PropertyMap& renderStates = m_RenderStateMap;
    for (Rp9PropertyMap::iterator it = renderStates.begin(); it != renderStates.end(); ++it)
    {
        Rp9Property& state = it->second;
        if (state.enabled != 0)
            ReadProfileNumber(dacom, m_Parser, sectionName, state.name, state.defaultValue, &state.value);
    }

    // FUN_06d2b6e0.
    m_VidMem = QueryVidMem();
    // GetDeviceCaps(+0x1A8, +0x1AC) -- the result is kept in a local nobody reads --
    // then FUN_06d020ab. (RP8 passes its uninitialised local on when the call fails; RP9's
    // starts zeroed.)
    D3DCAPS9 caps9;
    memset(&caps9, 0, sizeof(caps9));
    m_D3D->GetDeviceCaps(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType), &caps9);
    Rp9Caps8 caps;
    Rp9Caps8FromCaps9(caps9, &caps);
    ApplyDeviceCaps(&caps);
    return GR_OK;
}

// RP8: FDirectX8::ShutdownPipeline
Genresult DACOM_API CDirectX9::ShutdownPipeline()
{
    // FUN_06d07aa8. Retail's inlined resize(0) has a dead grow branch. +0x1A8 is left as it is.
    DestroyGPUResources();
    std::vector<Rp9Adapter>& adapters = m_Adapters;
    for (std::vector<Rp9Adapter>::iterator it = adapters.begin(); it != adapters.end(); ++it)
    {
        delete[] it->modes;
        it->modes = nullptr;
    }
    adapters.resize(0);
    if (m_Device != nullptr)
    {
        m_Device->Release();
        m_Device = nullptr;
    }
    if (m_D3D != nullptr)
    {
        m_D3D->Release();
        m_D3D = nullptr;
    }
    return GR_OK;
}

// FUN_06d081c2 (slot 5): no startup check, no id range check. Slot = +0x354 + Id*0xC; unless
// it already holds this value (Slot[2] != 0 && Slot[0] == Value), and only while Slot[1] != 0:
// Slot[2] = 1, Slot[0] = Value. Always 0.
// RP8: FDirectX8::SetPipelineState
Genresult DACOM_API CDirectX9::SetPipelineState(int id, int value)
{
    unsigned long* slotValue = nullptr;
    unsigned long* slotHasDefault = nullptr;
    unsigned long* slotOverridden = nullptr;
    // RP9-GAP: ids outside 0..0xE write nothing (RP8 writes wherever the id points).
    if (!PipelineStateWords(id, &slotValue, &slotHasDefault, &slotOverridden))
        return GR_OK;
    const bool changed = !(*slotOverridden != 0 && (int)(*slotValue) == value);
    if (changed && *slotHasDefault != 0)
    {
        *slotOverridden = 1;
        *slotValue = (unsigned long)(value);
    }
    return GR_OK;
}

// RP8: FDirectX8::GetPipelineState
Genresult DACOM_API CDirectX9::GetPipelineState(int id, int* out)
{
    // FUN_06d0823e. Only 0 <= Id <= 0xE (signed) reads the slot; any other Id leaves *Out
    // alone. Returns 0 either way.
    const Genresult ready =
        NeedStartup("get_pipeline_state() called outside of startup/shutdown", 1753);
    if (ready != GR_OK)
        return ready;
    if (id < 0 || id > 0xE)
        return GR_OK;

    unsigned long* slotValue = nullptr;
    unsigned long* slotHasDefault = nullptr;
    unsigned long* slotOverridden = nullptr;
    PipelineStateWords(id, &slotValue, &slotHasDefault, &slotOverridden);
    *out = (int)(*slotValue);
    return GR_OK;
}

// RP8: FDirectX8::GetDeviceInfo. The record keeps RP8's D3D8 shape (Rp9Adapter).
Genresult DACOM_API CDirectX9::GetDeviceInfo(void* out520)
{
    // FUN_06d082d1.
    const Genresult ready =
        NeedStartup("get_device_info() called outside of startup/shutdown", 1771);
    if (ready != GR_OK)
        return ready;
    const std::vector<Rp9Adapter>& adapters = m_Adapters;
    const unsigned long count = (unsigned long)(adapters.size());
    if (m_AdapterIndex >= count)
        return GR_GENERIC;
    memcpy(out520, &adapters[m_AdapterIndex], sizeof(Rp9Adapter));
    return GR_OK;
}

// RP8: FDirectX8::QueryDeviceAbility
Genresult DACOM_API CDirectX9::QueryDeviceAbility(unsigned int index, unsigned long* out)
{
    // FUN_06d083d2.
    const Genresult ready =
        NeedStartup("query_device_ability() called outside of startup/shutdown", 1788);
    if (ready != GR_OK)
        return ready;
    if (index > 0x14 || out == nullptr)
        return GR_INVALID_PARMS;
    // RP8's ability array is 0x14 dwords; index 0x14 reads the dword after it, which is the
    // Cached value of render-state entry 0 (RP8.h's Ability_/m_RenderStates union).
    if (index < RP9_ABILITY_COUNT)
        *out = m_Ability[index];
    else
        *out = m_RenderStates.m_Entries[0].cached;
    return GR_OK;
}

// RP8: FDirectX8::GetDisplayModeCount
Genresult DACOM_API CDirectX9::GetDisplayModeCount(unsigned int* out)
{
    // FUN_06d08461. RP9: the count of the RP9 mode list (AdapterModeCount).
    const Genresult ready =
        NeedStartup("get_display_mode() called outside of startup/shutdown", 1814);
    if (ready != GR_OK)
        return ready;
    *out = AdapterModeCount(m_AdapterIndex);
    return GR_OK;
}

// RP8: FDirectX8::GetDisplayModeEnum
Genresult DACOM_API CDirectX9::GetDisplayModeEnum(unsigned int index, void* out)
{
    const Genresult ready =
        NeedStartup("get_display_mode() called outside of startup/shutdown", 1825);
    if (ready != GR_OK)
        return ready;
    D3DDISPLAYMODE display;
    const HRESULT hr = EnumAdapterMode(m_AdapterIndex, index, &display);
    if (hr < 0)
    {
        FdumpHr("get_display_mode: %s", hr, 1829);
        return (Genresult)(hr);
    }
    unsigned long* record = (unsigned long*)(out);
    record[0] = index;
    record[1] = display.Width;
    record[2] = display.Height;
    record[3] = display.RefreshRate;
    record[4] = PfIndex((unsigned int)(display.Format));
    if (m_Ability[Render::DEVICE_ABILITY_BAD_MODE] != 0 && record[1] >= m_Ability[Render::DEVICE_ABILITY_BAD_MODE])
        return (Genresult)(0xFFFFFFF8);
    return GR_OK;
}

// RP8: FDirectX8::SelectMode
Genresult DACOM_API CDirectX9::SelectMode(int* mode, unsigned int* outIndex)
{
    const Genresult ready = NeedStartup("select_mode() called outside of startup/shutdown", 1906);
    if (ready != GR_OK)
        return ready;
    Rp9Mode* desc = reinterpret_cast<Rp9Mode*>(mode);
    const UINT count = AdapterModeCount(m_AdapterIndex);
    int found = -1;
    UINT index = 0;
    for (; index < count; ++index)
    {
        // RP8 ignores the enumeration result; the local starts zeroed here (RP8: whatever the
        // stack held when D3D8 fails, which it does not for an index below the count).
        D3DDISPLAYMODE display;
        memset(&display, 0, sizeof(display));
        EnumAdapterMode(m_AdapterIndex, index, &display);
        const unsigned int pfID = PfIndex((unsigned int)(display.Format));
        if ((int)(display.Width) != desc->width ||
            (int)(display.Height) != desc->height)
            continue;
        if ((int)(RetailPfBppBits(pfID)) != desc->format)
            continue;
        if (m_Ability[Render::DEVICE_ABILITY_BAD_MODE] != 0 && display.Width >= m_Ability[Render::DEVICE_ABILITY_BAD_MODE])
            continue;
        found = (int)(index);
        break;
    }
    if (found < 0)
        return GR_GENERIC;
    *outIndex = (unsigned int)(found);
    return GR_OK;
}

// RP8: FDirectX8::CreateBuffers
Genresult DACOM_API CDirectX9::CreateBuffers(HWND hwnd, int* mode, int* outMode)
{
    // FUN_06d08811.
    const Genresult ready =
        NeedStartup("create_buffers() called outside of startup/shutdown", 1991);
    if (ready != GR_OK)
        return ready;
    Rp9Mode* desc = reinterpret_cast<Rp9Mode*>(mode);
    // A live device whose TestCooperativeLevel is D3DERR_DEVICELOST -> -1.
    if (m_Device != nullptr &&
        m_Device->TestCooperativeLevel() == D3DERR_DEVICELOST)
        return GR_GENERIC;
    // vtbl[0x38] = destroy_buffers.
    DestroyGPUResources();
    D3DFORMAT backBuffer = D3DFMT_UNKNOWN;
    int modeIndex = -1;
    D3DDISPLAYMODE display;
    HRESULT hr = m_D3D->GetAdapterDisplayMode(m_AdapterIndex, &display);
    if (hr < 0)
    {
        FdumpHr("create_buffers_select_mode: %s", hr, 2018);
        return (Genresult)(hr);
    }
    // Full screen (mode byte +0x25) picks an adapter mode: mode[0] < 0 -> a copy of
    // the descriptor (bits -1 -> the display format's bits) through this->vtbl[0x2c]
    // (select_mode), then EnumAdapterModes (+0x1c) of the found index, whose format becomes
    // the back buffer's; mode[0] >= 0 -> EnumAdapterModes of that index only.
    if (desc->fullscreen != 0)
    {
        modeIndex = desc->modeIndex;
        if (modeIndex < 0)
        {
            Rp9Mode wanted = *desc;
            if (desc->format == -1)
                wanted.format = (int)(RetailPfBppBits(PfIndex(
                    (unsigned int)(display.Format))));
            hr = (HRESULT)(SelectMode((int*)(&wanted),
                                                 (unsigned int*)(&modeIndex)));
            if (hr < 0)
            {
                FdumpHr("create_buffers_select_mode: %s", hr, 2046);
                return (Genresult)(hr);
            }
            hr = EnumAdapterMode(m_AdapterIndex, (UINT)(modeIndex), &display);
            if (hr < 0)
            {
                FdumpHr("create_buffers_select_mode: %s", hr, 2050);
                return (Genresult)(hr);
            }
            backBuffer = display.Format;
        }
        else
        {
            hr = EnumAdapterMode(m_AdapterIndex, (UINT)(modeIndex), &display);
            if (hr < 0)
            {
                FdumpHr("create_buffers_select_mode: %s", hr, 2062);
                return (Genresult)(hr);
            }
        }
    }
    // No back-buffer format yet: bits -1 or equal to the display's -> the display format; else
    // the first of pfenum 0..8 with those bits that passes CheckDeviceFormat as a render
    // target. Still none -> -1.
    const unsigned int displayPf = PfIndex((unsigned int)(display.Format));
    if (backBuffer == D3DFMT_UNKNOWN)
    {
        if (desc->format == -1 || desc->format == (int)(RetailPfBppBits(displayPf)))
            backBuffer = display.Format;
        else
        {
            for (int pf = 0; pf < 9; ++pf)
            {
                if ((int)(RetailPfBppBits((unsigned int)(pf))) !=
                    desc->format)
                    continue;
                const D3DFORMAT candidate =
                    (D3DFORMAT)(PfToD3d((unsigned int)(pf)));
                if (m_D3D->CheckDeviceFormat(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType),
                                            display.Format, D3DUSAGE_RENDERTARGET,
                                            D3DRTYPE_SURFACE, candidate) >= 0)
                {
                    backBuffer = candidate;
                    break;
                }
            }
        }
    }
    if (backBuffer == D3DFMT_UNKNOWN)
        return GR_GENERIC;
    // Depth bits wanted = mode[5] (-1 -> the back buffer's colour bits), stencil =
    // mode[6] as given; FUN_06d159ff picks the depth format; none -> -1.
    int wantedZ = desc->wantedZ;
    if (wantedZ == -1)
        wantedZ = (int)(RetailPfBppBits(PfIndex((unsigned int)(backBuffer))));
    int wantedS = desc->wantedStencil;
    const D3DFORMAT depth = PickDepthFormat(display.Format, backBuffer, &wantedZ, &wantedS);
    if (depth == D3DFMT_UNKNOWN)
        return GR_GENERIC;

    // SwapEffect and PresentInterval are computed exactly as RP8 does, in D3D8 values; the D3D9
    // present parameters are derived from them below. BltNotFlip_ is pipeline-state 0xD.
    const unsigned long bltNotFlip = m_PipelineStates[PIPELINE_STATE_BROKEN_FLIP].value;
    BOOL windowed = TRUE;
    UINT backBufferCount = 1;
    UINT presentInterval = 0;
    DWORD swapEffect = D3DSWAPEFFECT_FORCE_DWORD;
    if (desc->fullscreen == 0)
    {
        if (desc->swapExtra != 0 && bltNotFlip == 0 && desc->interval != 0)
            swapEffect = D3D8_SWAP_EFFECT_COPY_VSYNC;
        else
            swapEffect = D3DSWAPEFFECT_COPY;
    }
    else
    {
        windowed = FALSE;
        if (desc->swapExtra != 0 && bltNotFlip == 0)
        {
            backBufferCount = (UINT)(desc->bufferCount - 1);
            swapEffect = D3DSWAPEFFECT_FLIP;
        }
        else if (desc->interval == 0)
            swapEffect = D3DSWAPEFFECT_COPY;
        else
            swapEffect = D3D8_SWAP_EFFECT_COPY_VSYNC;
        switch ((unsigned int)(desc->interval))
        {
        case 0:
            presentInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
            break;
        case 1:
            presentInterval = D3DPRESENT_INTERVAL_ONE;
            break;
        case 2:
            presentInterval = D3DPRESENT_INTERVAL_TWO;
            break;
        case 3:
            presentInterval = D3DPRESENT_INTERVAL_THREE;
            break;
        case 4:
            presentInterval = D3DPRESENT_INTERVAL_FOUR;
            break;
        default:
            break;
        }
    }
    // The D3DPRESENT_PARAMETERS. D3D9 translation:
    //  - D3DSWAPEFFECT_COPY_VSYNC does not exist: it becomes COPY presented on the vertical
    //    blank (PresentationInterval ONE in a window; in full screen the interval RP8 computed,
    //    which is never IMMEDIATE on this path).
    //  - A windowed D3D8 COPY presents at once (D3D8 windowed swap chains do not wait for the
    //    vertical blank and FullScreen_PresentationInterval must be DEFAULT); D3D9's windowed
    //    DEFAULT interval waits, so IMMEDIATE keeps D3D8's behaviour.
    //  - Full screen: FullScreen_PresentationInterval is D3D9's PresentationInterval, same bits.
    //  - MultiSampleQuality (D3D9 only) = 0 with D3DMULTISAMPLE_NONE.
    D3DSWAPEFFECT swapEffect9 = (D3DSWAPEFFECT)(swapEffect);
    UINT presentInterval9 = presentInterval;
    if (windowed != FALSE)
    {
        if (swapEffect == D3D8_SWAP_EFFECT_COPY_VSYNC)
        {
            swapEffect9 = D3DSWAPEFFECT_COPY;
            presentInterval9 = D3DPRESENT_INTERVAL_ONE;
        }
        else
            presentInterval9 = D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    else if (swapEffect == D3D8_SWAP_EFFECT_COPY_VSYNC)
        swapEffect9 = D3DSWAPEFFECT_COPY;
    D3DPRESENT_PARAMETERS present;
    memset(&present, 0, sizeof(present));
    present.BackBufferWidth = (UINT)(desc->width);
    present.BackBufferHeight = (UINT)(desc->height);
    present.BackBufferFormat = backBuffer;
    present.BackBufferCount = backBufferCount;
    present.MultiSampleType = D3DMULTISAMPLE_NONE;
    present.MultiSampleQuality = 0;
    present.SwapEffect = swapEffect9;
    present.hDeviceWindow = hwnd;
    present.Windowed = windowed;
    present.EnableAutoDepthStencil = TRUE;
    present.AutoDepthStencilFormat = depth;
    // D3DPRESENTFLAG_LOCKABLE_BACKBUFFER is 1 in both versions.
    present.Flags = (m_SwapFlags & SWAP_FLAG_LOCKABLE_BACKBUFFER) != 0 ? 1 : 0;
    present.FullScreen_RefreshRateInHz = 0;
    present.PresentationInterval = presentInterval9;
    if (m_Device == nullptr)
    {
        // A failed CreateDevice with a HARDWARE/MIXED bit (0xc0) set is retried with
        // SOFTWARE_VERTEXPROCESSING (0x20).
        HWND focus = GetAncestor(hwnd, GA_ROOT);
        for (;;)
        {
            hr = m_D3D->CreateDevice(m_AdapterIndex, (D3DDEVTYPE)(m_DeviceType), focus,
                                    m_CreateFlags, &present, &m_Device);
            if (hr >= 0 ||
                (m_CreateFlags & (D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING)) == 0)
                break;
            m_CreateFlags = (m_CreateFlags & ~(D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING)) |
                           D3DCREATE_SOFTWARE_VERTEXPROCESSING;
        }
        if (hr < 0)
        {
            FdumpHr("create_device: %s", hr, 2273);
            return (Genresult)(hr);
        }
        // FUN_06d020ab(caps) (abilities + MGSDB flags), on the D3D8-shaped caps.
        D3DCAPS9 caps9;
        memset(&caps9, 0, sizeof(caps9));
        hr = m_Device->GetDeviceCaps(&caps9);
        if (hr < 0)
        {
            FdumpHr("create_device_caps: %s", hr, 2281);
            return (Genresult)(hr);
        }
        Rp9Caps8 caps;
        Rp9Caps8FromCaps9(caps9, &caps);
        ApplyDeviceCaps(&caps);
    }
    else
    {
        hr = m_Device->Reset(&present);
        if (hr < 0)
        {
            FdumpHr("create_device: %s", hr, 2292);
            return (Genresult)(hr);
        }
    }

    // RP8: the inline scratch node at object +0x14C.
    Rp9IB* scratchWrapper = &m_ScratchIB;
    ReleaseIBGPU(scratchWrapper);
    scratchWrapper->m_Capacity = 0x4000;
    scratchWrapper->m_Cursor = 0;
    hr = m_Device->CreateIndexBuffer(0x4000 * 2, scratchWrapper->m_Flags, D3DFMT_INDEX16,
                                    D3DPOOL_DEFAULT, &scratchWrapper->m_GPU, nullptr);
    if (hr < 0)
        FdumpIBCreate(hr, 0x4000 * 2);
    if (hr < 0)
    {
        FdumpHr("create_buffers_index_create: %s", hr, 2299);
        return (Genresult)(hr);
    }

    m_DeviceReady |= DEVICE_READY_BUFFERS;
    m_DisplayPfIndex = displayPf;
    m_BbPfIndex = PfIndex((unsigned int)(present.BackBufferFormat));
    m_Hwnd = hwnd;
    m_ModeBlob[0] = modeIndex;
    m_ModeBlob[2] = (int)(present.BackBufferWidth);
    m_ModeBlob[3] = (int)(present.BackBufferHeight);
    m_ModeBlob[4] = (int)(RetailPfBppBits(m_BbPfIndex));
    m_ModeBlob[5] = DepthFormatZBits(present.AutoDepthStencilFormat);
    m_ModeBlob[6] = DepthFormatStencilBits(present.AutoDepthStencilFormat);
    m_ModeBlob[7] = desc->interval;
    m_ModeBlob[8] = (int)(present.BackBufferCount + 1);
    unsigned char* const modeFlags = (unsigned char*)(&m_ModeBlob[9]);
    // RP8 tests bit 1 of its D3D8 swap effect (FLIP 2 / COPY 3 set it, COPY_VSYNC 4 does not);
    // the D3D8 value is the one tested here too.
    modeFlags[0] = (swapEffect & 2) != 0 ? 1 : 0;
    modeFlags[1] = present.Windowed == 0 ? 1 : 0;
    // D3D9 only: the depth width the D3DRS_ZBIAS conversion scales by; set before the default
    // render states (ZBIAS among them) are applied below.
    m_RenderStates.m_DepthBiasZBits = m_ModeBlob[5];
    // Out mode (if given) = the 10 dwords at +0x238.
    if (outMode != nullptr)
        memcpy(outMode, m_ModeBlob, sizeof(m_ModeBlob));
    ApplyPostDeviceHelpers();
    return (Genresult)(hr);
}

// FUN_06d09982 (destroy_buffers, slot 14). The device and the IDirect3D8 stay alive; only the
// D3DPOOL_DEFAULT resources go.
// RP8: FDirectX8::DestroyGpuResources
Genresult DACOM_API CDirectX9::DestroyGPUResources()
{
    m_StreamCache.Reset();
    // Every node of the VB list (+0x22E4) loses its buffer.
    Rp9VB* vb = m_VBList.first;
    while (vb != nullptr)
    {
        vb->ReleaseGPU();
        vb = vb->m_Next;
    }
    // Same for the IB list (+0x22F0).
    Rp9IB* ib = m_IBList.first;
    while (ib != nullptr)
    {
        ReleaseIBGPU(ib);
        ib = ib->m_Next;
    }
    // IVertexBufferManager vtbl[0x10]: the VB pool.
    VBMgrReleaseAll();
    // The inline scratch IB node at +0x14C.
    ReleaseIBGPU(&m_ScratchIB);
    m_WindowOverride = nullptr;
    m_DeviceReady &= ~(unsigned long)DEVICE_READY_BUFFERS;
    return GR_OK;
}

// RP8: FDirectX8::ClearBuffers
Genresult DACOM_API CDirectX9::ClearBuffers(unsigned long flags, const void* rects)
{
    const Genresult ready = NeedBuffers(
        "clear_buffers() called outside of create_buffers/destroy_buffers", 2402);
    if (ready != GR_OK)
        return ready;
    unsigned long d3DFlags = 0;
    int zBits = 0x3F800000;
    if ((flags & D3DCLEAR_TARGET) != 0)
        d3DFlags |= D3DCLEAR_TARGET;
    if ((flags & D3DCLEAR_ZBUFFER) != 0)
    {
        d3DFlags |= D3DCLEAR_ZBUFFER;
        zBits = PipelineStateValue(PIPELINE_STATE_CLEAR_Z_DEPTH);
    }
    if ((flags & D3DCLEAR_STENCIL) != 0)
        d3DFlags |= D3DCLEAR_STENCIL;
    float z;
    BitCopy(z, zBits);
    const unsigned long color = (unsigned long)(PipelineStateValue(PIPELINE_STATE_CLEAR_COLOR));
    const unsigned long stencil = (unsigned long)(PipelineStateValue(PIPELINE_STATE_CLEAR_STENCIL));
    const DWORD count = (rects != nullptr) ? 1 : 0;
    const HRESULT hr = m_Device->Clear(count, static_cast<const D3DRECT*>(rects), d3DFlags,
                                      color, z, stencil);
    if (FAILED(hr))
        FdumpHr("clear: %s", hr, 2435);
    return (Genresult)(hr);
}

// RP8: FDirectX8::SwapBuffers
Genresult DACOM_API CDirectX9::SwapBuffers()
{
    const Genresult ready = NeedBuffers(
        "swap_buffers() called outside of create_buffers/destroy_buffers", 2442);
    if (ready != GR_OK)
        return ready;
    RECT srcRect;
    RECT destRect;
    const RECT* src = nullptr;
    const RECT* dest = nullptr;
    HWND presentHwnd = m_Hwnd;
    if (m_WindowOverride != nullptr)
    {
        unsigned int srcW = (unsigned int)(m_ModeBlob[2]);
        unsigned int srcH = (unsigned int)(m_ModeBlob[3]);
        if ((unsigned int)(m_WindowW) < srcW)
            srcW = (unsigned int)(m_WindowW);
        if ((unsigned int)(m_WindowH) < srcH)
            srcH = (unsigned int)(m_WindowH);
        SetRect(&srcRect, 0, 0, (int)(srcW), (int)(srcH));
        SetRect(&destRect, m_WindowX, m_WindowY, m_WindowX + m_WindowW, m_WindowY + m_WindowH);
        src = &srcRect;
        dest = &destRect;
        presentHwnd = m_WindowOverride;
    }
    // FUN_06d09d28: the no-override branch also SetRects two locals (0,0,+0x240,+0x244) but
    // passes NULL for both rect pointers; those locals are never read, so they are not kept.
    HRESULT hr = m_Device->Present(src, dest, presentHwnd, nullptr);
    // D3DERR_DEVICELOST with HANDLE_SWAPLOSS -> TestCooperativeLevel; when that also answers
    // D3DERR_DEVICELOST (retail tests the same constant twice) -> create_buffers with the saved
    // mode blob. Returns hr of whichever call ran last.
    if (hr == D3DERR_DEVICELOST && ((m_SwapFlags >> 2) & 1) != 0)
    {
        hr = m_Device->TestCooperativeLevel();
        if (hr == D3DERR_DEVICELOST)
            hr = (HRESULT)(CreateBuffers(m_Hwnd, m_ModeBlob, nullptr));
    }
    return (Genresult)(hr);
}

// RP8: FDirectX8::BeginScene
Genresult DACOM_API CDirectX9::BeginScene()
{
    const Genresult ready = NeedBuffers(
        "begin_scene() called outside of create_buffers/destroy_buffers", 3524);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0f786.
    const HRESULT hr = m_Device->BeginScene();
    if (hr < 0)
        FdumpHr("begin_scene: %s", hr, 3544);
    return (Genresult)(hr);
}

// RP8: FDirectX8::EndScene
Genresult DACOM_API CDirectX9::EndScene()
{
    const Genresult ready = NeedBuffers(
        "end_scene() called outside of create_buffers/destroy_buffers", 3556);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0f8b5.
    const HRESULT hr = m_Device->EndScene();
    if (hr < 0)
        FdumpHr("end_scene: %s", hr, 3560);
    return (Genresult)(hr);
}

// RP8: FDirectX8::DrawIndexedPrimitive (IRPDraw slot 3)
Genresult DACOM_API CDirectX9::DrawIndexedPrimitive(unsigned long prim, unsigned int minIndex,
                                                    unsigned int numVertices,
                                                    unsigned int startIndex, unsigned int count)
{
    // RP8 reads the IRPDraw-adjusted [this+0x128] (Device_) and [this+0x17c] (m_DeviceReady).
    IDirect3DDevice9* device = m_Device;
    // FUN_06d111e1 tests the ready bit only; the device pointer is not looked at.
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 3945, "WARNING",
                 "draw_indexed_primitive() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }
    // FUN_06d010cf; a signed PrimCount <= 0 returns E_FAIL. FUN_06d04138 flushes.
    HRESULT hr = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    if ((int)(primCount) <= 0)
        return (Genresult)(hr);
    FlushDrawState(device);
    // D3D9 takes the base vertex index here; it is the one the D3D8 device holds
    // (m_DeviceBaseVertex, see FlushDrawState).
    hr = device->DrawIndexedPrimitive((D3DPRIMITIVETYPE)(prim), m_DeviceBaseVertex, minIndex,
                                      numVertices, startIndex, primCount);
    if (hr < 0)
        FdumpHr("draw_indexed_primitive: %s", hr, 3961);
    return (Genresult)(hr);
}

// RP8: FDirectX8::VBMgrInit
Genresult DACOM_API CDirectX9::VBMgrInit(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/)
{
    // FUN_06d11354: four explicit dwords, none of them read.
    return GR_OK;
}

// RP8: FDirectX8::GetModeBlob
Genresult DACOM_API CDirectX9::GetModeBlob(unsigned long* outAdapter, void* outMode)
{
    // LAB_06d098f3 (no C++ name in RP8). Retail's success path has no return statement: EAX
    // still holds m_AdapterIndex, reproduced.
    const Genresult ready =
        NeedStartup("create_buffers() called outside of startup/shutdown", 2357);
    if (ready != GR_OK)
        return ready;
    *(unsigned long*)(outAdapter) = m_AdapterIndex;
    memcpy(outMode, m_ModeBlob, sizeof(m_ModeBlob));
    return (Genresult)(m_AdapterIndex);
}
// RP8: FDirectX8::LockBuffer
Genresult DACOM_API CDirectX9::LockBuffer(void* out)
{
    // FUN_06d09f96. Out = 5 dwords {w, h, pitch, bits, pfenum}.
    const Genresult ready = NeedBuffers(
        "lock_buffer() called outside of create_buffers/destroy_buffers", 2478);
    if (ready != GR_OK)
        return ready;
    // LOCKABLE_BACKBUFFER.
    if ((m_SwapFlags & SWAP_FLAG_LOCKABLE_BACKBUFFER) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 2482, "WARNING",
                 "lock_buffer: lock called but [RenderPipeline] wasnt configured with "
                 "LOCAKABLE_BACKBUFFER");
        return GR_GENERIC;
    }
    if (m_LockBufferSurf != nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 2488, "WARNING", "lock_buffer: buffer already locked");
        return GR_GENERIC;
    }

    IDirect3DSurface9* back = nullptr;
    // D3D9 adds the swap-chain index (0, the implicit chain).
    HRESULT hr = m_Device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back);
    if (hr < 0)
    {
        FdumpHr("lock_buffer_get_back_buffer: %s", hr, 2495);
        if (back != nullptr)
        {
            back->Release();
            back = nullptr;
        }
        return (Genresult)(hr);
    }

    // No override -> a NULL rect pointer; override -> Area = (0,0,min(+0x26c,+0x240),
    // min(+0x270,+0x244)) with unsigned compares. Width/height are taken from Area either way.
    RECT area = {};
    const RECT* srcRects = nullptr;
    unsigned int rectCount = 0;
    int width = m_ModeBlob[2];
    int height = m_ModeBlob[3];
    if (m_WindowOverride != nullptr)
    {
        if ((unsigned int)(m_WindowW) < (unsigned int)(width))
            width = m_WindowW;
        if ((unsigned int)(m_WindowH) < (unsigned int)(height))
            height = m_WindowH;
        SetRect(&area, 0, 0, width, height);
        srcRects = &area;
        rectCount = 1;
    }
    else
        SetRect(&area, 0, 0, width, height);
    width = area.right - area.left;
    height = area.bottom - area.top;

    const unsigned int d3DFormat = PfToD3d(m_BbPfIndex);
    // Release a surface still at +0x134 (already excluded above; kept as retail).
    if (m_LockBufferSurf != nullptr)
    {
        m_LockBufferSurf->Release();
        m_LockBufferSurf = nullptr;
    }
    // D3D8 CreateImageSurface: image surfaces are lockable system-memory surfaces, D3D9's
    // CreateOffscreenPlainSurface in D3DPOOL_SYSTEMMEM.
    hr = m_Device->CreateOffscreenPlainSurface((UINT)(width), (UINT)(height),
                                              (D3DFORMAT)(d3DFormat), D3DPOOL_SYSTEMMEM,
                                              &m_LockBufferSurf, nullptr);
    if (hr < 0)
    {
        FdumpHr("lock_buffer_create_copy: %s", hr, 2506);
        if (back != nullptr)
        {
            back->Release();
            back = nullptr;
        }
        return (Genresult)(hr);
    }

    // D3D8 CopyRects(Back, rect, rect != 0, surface, NULL); D3D9 has no CopyRects. Without a rect the copy is the whole back buffer into a surface of
    // its size and format: GetRenderTargetData. With the window-override rect the copy is the
    // top-left Width x Height corner, 1:1 and unconverted: Rp9LoadSurfaceFromSurface with
    // D3DX_FILTER_NONE (the back buffer is lockable -- lock_buffer requires
    // LOCKABLE_BACKBUFFER above -- so it can be read).
    if (rectCount == 0)
        hr = m_Device->GetRenderTargetData(back, m_LockBufferSurf);
    else
        hr = Rp9LoadSurfaceFromSurface(m_LockBufferSurf, nullptr, nullptr, back, nullptr,
                                       srcRects, D3DX_FILTER_NONE, 0);
    if (hr < 0)
        FdumpHr("lock_buffer_copy: %s", hr, 2509);

    if (hr >= 0)
    {
        // USE_SYSLOCK ? 0 : D3DLOCK_NOSYSLOCK, plus D3DLOCK_READONLY.
        unsigned long lockFlags = ((m_SwapFlags >> 1) & 1) != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
        lockFlags |= D3DLOCK_READONLY;
        D3DLOCKED_RECT locked;
        hr = m_LockBufferSurf->LockRect(&locked, nullptr, lockFlags);
        if (hr < 0)
            FdumpHr("lock_buffer_lock_rect: %s", hr, 2519);
        else
        {
            unsigned long* outDwords = (unsigned long*)(out);
            outDwords[2] = (unsigned long)(locked.Pitch);
            outDwords[3] = (unsigned long)(locked.pBits);
            outDwords[4] = PfIndex(d3DFormat);
            outDwords[0] = (unsigned long)(width);
            outDwords[1] = (unsigned long)(height);
        }
    }

    if (hr < 0 && m_LockBufferSurf != nullptr)
    {
        m_LockBufferSurf->Release();
        m_LockBufferSurf = nullptr;
    }
    if (back != nullptr)
    {
        back->Release();
        back = nullptr;
    }
    return (Genresult)(hr);
}
// RP8: FDirectX8::UnlockBuffer
Genresult DACOM_API CDirectX9::UnlockBuffer()
{
    // FUN_06d0a6c1.
    const Genresult ready = NeedBuffers(
        "unlock_buffer() called outside of create_buffers/destroy_buffers", 2541);
    if (ready != GR_OK)
        return ready;
    if (m_LockBufferSurf == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 2545, "WARNING", "unlock_buffer: buffer not locked");
        return GR_GENERIC;
    }
    m_LockBufferSurf->UnlockRect();
    m_LockBufferSurf->Release();
    m_LockBufferSurf = nullptr;
    return GR_OK;
}
// RP8: FDirectX8::GetBufferInterface
Genresult DACOM_API CDirectX9::GetBufferInterface(void* /*Out*/, void* /*Unused*/)
{
    // FUN_06d0a7ec: checks the ready bit only (not the device pointer).
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 2573, "WARNING",
                 "get_buffer_interface() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }
    return (Genresult)(0xFFFFFFF9);
}
// RP8: FDirectX8::GetDeviceStats
Genresult DACOM_API CDirectX9::GetDeviceStats(void* /*Out*/)
{
    // FUN_06d0a863: checks the device pointer only (not the ready bit).
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 2583, "WARNING",
                 "get_device_stats() called outside of device lifetime");
        return GR_GENERIC;
    }
    return (Genresult)(0xFFFFFFF9);
}
// RP8: FDirectX8::SetViewportRect
Genresult DACOM_API CDirectX9::SetViewportRect(int x, int y, int w, int h)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 2603, "WARNING", "set_viewport() called outside of device lifetime");
        return GR_GENERIC;
    }

    HRESULT hr = 0;
    if (m_ViewportRectValid == 0 || m_ViewportCache.X != (DWORD)(x) ||
        m_ViewportCache.Y != (DWORD)(y) || m_ViewportCache.Width != (DWORD)(w) ||
        m_ViewportCache.Height != (DWORD)(h))
    {
        m_ViewportCache.X = (DWORD)(x);
        m_ViewportCache.Y = (DWORD)(y);
        m_ViewportCache.Width = (DWORD)(w);
        m_ViewportCache.Height = (DWORD)(h);
        hr = m_Device->SetViewport(&m_ViewportCache);
        if (!FAILED(hr))
            m_ViewportRectValid = 1;
    }
    if (FAILED(hr))
        FdumpHr("set_viewport: %s", hr, 2606);
    return (Genresult)(hr);
}
// RP8: FDirectX8::GetViewportRect
Genresult DACOM_API CDirectX9::GetViewportRect(int* outX, int* outY, int* outW, int* outH)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 2613, "WARNING", "get_viewport() called outside of device lifetime");
        return GR_GENERIC;
    }

    if (m_ViewportRectValid == 0)
    {
        const HRESULT hr = m_Device->GetViewport(&m_ViewportCache);
        if (FAILED(hr))
            memset(&m_ViewportCache, 0, sizeof(m_ViewportCache));
        else
        {
            m_DepthRangeValid = 1;
            m_ViewportRectValid = 1;
        }
    }
    *outX = (int)(m_ViewportCache.X);
    *outY = (int)(m_ViewportCache.Y);
    *outW = (int)(m_ViewportCache.Width);
    *outH = (int)(m_ViewportCache.Height);
    return GR_OK;
}
// RP8: FDirectX8::SetDepthRange
Genresult DACOM_API CDirectX9::SetDepthRange(float minZ, float maxZ)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_depth_range() called outside of device lifetime", 2622);
    if (ready != GR_OK)
        return ready;
    if (m_DepthRangeValid != 0 && minZ == m_ViewportCache.MinZ && maxZ == m_ViewportCache.MaxZ)
        return GR_OK;

    m_ViewportCache.MinZ = minZ;
    m_ViewportCache.MaxZ = maxZ;
    const HRESULT hr = m_Device->SetViewport(&m_ViewportCache);
    if (SUCCEEDED(hr))
        m_DepthRangeValid = 1;
    return GR_OK;
}
// RP8: FDirectX8::GetDepthRange
Genresult DACOM_API CDirectX9::GetDepthRange(float* outMinZ, float* outMaxZ)
{
    const Genresult ready = NeedDeviceLifetime(
        "get_depth_range() called outside of device lifetime", 2631);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0aca6. The out pointers are not tested.
    if (m_DepthRangeValid == 0)
    {
        const HRESULT hr = m_Device->GetViewport(&m_ViewportCache);
        if (hr >= 0)
            m_DepthRangeValid = 1;
        else
            memset(&m_ViewportCache, 0, sizeof(m_ViewportCache));
    }
    *outMinZ = m_ViewportCache.MinZ;
    *outMaxZ = m_ViewportCache.MaxZ;
    return GR_OK;
}
// RP8: FDirectX8::SetWindow
Genresult DACOM_API CDirectX9::SetWindow(HWND hwnd, int x, int y, int w, int h)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 2643, "WARNING", "set_window() called outside of device lifetime");
        return GR_GENERIC;
    }
    m_WindowX = x;
    m_WindowY = y;
    m_WindowW = w;
    m_WindowH = h;
    m_WindowOverride = hwnd;
    return GR_OK;
}

// RP8: FDirectX8::GetWindow
Genresult DACOM_API CDirectX9::GetWindow(HWND* outHwnd, int* outLeft, int* outRight, int* outW,
                                        int* outH)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 2658, "WARNING", "get_window() called outside of device lifetime");
        return GR_GENERIC;
    }
    RECT rect;
    if (m_WindowOverride == nullptr)
    {
        *outHwnd = m_Hwnd;
        SetRect(&rect, 0, 0, m_ModeBlob[2], m_ModeBlob[3]);
    }
    else
    {
        *outHwnd = m_WindowOverride;
        SetRect(&rect, m_WindowX, m_WindowY, m_WindowX + m_WindowW, m_WindowY + m_WindowH);
    }
    *outLeft = rect.left;
    *outRight = rect.right;
    *outW = rect.right - rect.left;
    *outH = rect.bottom - rect.top;
    return GR_OK;
}
// The matrix accessors below all inline FUN_06d172f0 / its unpack twin with a constant
// "commit" argument of 0, so FUN_06d17290 never runs: a setter only writes the store and clears
// its dirty byte (+0x40); FUN_06d04138 (FlushDrawState) sends it at draw time. None of them
// tests the matrix pointer.
// RP8: FDirectX8::SetWorld
Genresult DACOM_API CDirectX9::SetWorld(const Transform* m12)
{
    // FUN_06d0b09d: no flip.
    const Genresult ready =
        NeedDeviceLifetime("set_world() called outside of device lifetime", 0xa9a);
    if (ready != GR_OK)
        return ready;
    m_Transforms.world.StoreAffine(m12);
    return GR_OK;
}
// RP8: FDirectX8::GetWorld
Genresult DACOM_API CDirectX9::GetWorld(Transform* out12)
{
    // FUN_06d0b3dd: unpack +0x2240, no flip.
    const Genresult ready =
        NeedDeviceLifetime("get_world() called outside of device lifetime", 0xaa5);
    if (ready != GR_OK)
        return ready;
    m_Transforms.world.LoadAffine(out12);
    return GR_OK;
}
// RP8: FDirectX8::SetView
Genresult DACOM_API CDirectX9::SetView(const Transform* m12)
{
    // FUN_06d0b607: ZFlip * (const float*)M12 into +0x21FC, dirty, no commit.
    const Genresult ready =
        NeedDeviceLifetime("set_view() called outside of device lifetime", 0xaaf);
    if (ready != GR_OK)
        return ready;
    Transform flipped;
    MulZFlip12(&flipped, m12);
    m_Transforms.view.StoreAffine(&flipped);
    return GR_OK;
}
// RP8: FDirectX8::GetView
Genresult DACOM_API CDirectX9::GetView(Transform* out12)
{
    // FUN_06d0b939 (retail's message really says get_modelview): ZFlip * stored, which undoes
    // set_view.
    const Genresult ready =
        NeedDeviceLifetime("get_modelview() called outside of device lifetime", 0xaba);
    if (ready != GR_OK)
        return ready;
    Transform stored;
    m_Transforms.view.LoadAffine(&stored);
    MulZFlip12(out12, &stored);
    return GR_OK;
}
// RP8: FDirectX8::SetModelview
Genresult DACOM_API CDirectX9::SetModelview(const Transform* m12)
{
    // FUN_06d0bb58. bOff = VIEWSPACE_LIGHTS (state 7, +0x3A8) == 0. WORLD: !bOff -> ZFlip * (const float*)M12,
    // else (const float*)M12; dirty, no commit. VIEW, only while its apply marker (+0x41) is clear: an identity
    // transform, flipped when bOff, then the marker is set.
    const Genresult ready =
        NeedDeviceLifetime("set_modelview() called outside of device lifetime", 0xac4);
    if (ready != GR_OK)
        return ready;

    const bool viewspaceLightsOff = PipelineStateValue(PIPELINE_STATE_VIEWSPACE_LIGHTS) == 0;
    if (!viewspaceLightsOff)
    {
        Transform flipped;
        MulZFlip12(&flipped, m12);
        m_Transforms.world.StoreAffine(&flipped);
    }
    else
    {
        m_Transforms.world.StoreAffine(m12);
    }

    if (m_Transforms.view.m_ApplyMarker != 0)
        return GR_OK;

    const float identity12[12] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                                  0.0f, 0.0f, 0.0f};
    if (viewspaceLightsOff)
    {
        Transform flipped;
        MulZFlip12(&flipped, reinterpret_cast<const Transform*>(identity12));
        m_Transforms.view.StoreAffine(&flipped);
    }
    else
    {
        m_Transforms.view.StoreAffine(reinterpret_cast<const Transform*>(identity12));
    }
    m_Transforms.view.m_ApplyMarker = 1;
    return GR_OK;
}
// RP8: FDirectX8::GetModelview
Genresult DACOM_API CDirectX9::GetModelview(Transform* out12)
{
    // Undo the stored flips before multiplying View by World.
    const Genresult ready =
        NeedDeviceLifetime("get_modelview() called outside of device lifetime", 0xad4);
    if (ready != GR_OK)
        return ready;
    const bool viewspaceLightsOff = PipelineStateValue(PIPELINE_STATE_VIEWSPACE_LIGHTS) == 0;

    Transform world;
    Transform* world12 = &world;
    m_Transforms.world.LoadAffine(world12);
    if (!viewspaceLightsOff)
        MulZFlip12(world12, world12);

    Transform view;
    Transform* view12 = &view;
    m_Transforms.view.LoadAffine(view12);
    if (viewspaceLightsOff)
        MulZFlip12(view12, view12);

    Transform modelview;
    Rp9MathEngine()->MulTransform(modelview, view, world);
    *out12 = modelview;
    return GR_OK;
}
// RP8: FDirectX8::SetProjection
Genresult DACOM_API CDirectX9::SetProjection(const float* m16)
{
    // FUN_06d0c2a1: transposed into +0x2284, dirty; the commit block sits behind a constant 0
    // and never runs.
    const Genresult ready =
        NeedDeviceLifetime("set_projection() called outside of device lifetime", 0xae4);
    if (ready != GR_OK)
        return ready;
    m_Transforms.projection.StoreTransposed(m16);
    return GR_OK;
}
// RP8: FDirectX8::GetProjection
Genresult DACOM_API CDirectX9::GetProjection(float* out16)
{
    // FUN_06d0c438.
    const Genresult ready =
        NeedDeviceLifetime("get_projection() called outside of device lifetime", 0xaed);
    if (ready != GR_OK)
        return ready;
    m_Transforms.projection.LoadTransposed(out16);
    return GR_OK;
}
// RP8: FDirectX8::SetLookat
Genresult DACOM_API CDirectX9::SetLookat(float eyeX, float eyeY, float eyeZ, float atX, float atY,
                                         float atZ, float upX, float upY, float upZ)
{
    // FUN_06d0c57c.
    const Genresult ready =
        NeedDeviceLifetime("set_lookat() called outside of device lifetime", 0xaf6);
    if (ready != GR_OK)
        return ready;

    Vector eye = {eyeX, eyeY, eyeZ};

    // FUN_06d15da0(&Fwd, &At, &Eye): Fwd = At - Eye, then normalised (no zero check).
    Vector fwd = {atX - eyeX, atY - eyeY, atZ - eyeZ};
    Rp9NormalizeInPlace(fwd);

    // FUN_06d15d50: Z = -Fwd.
    Vector axisZ;
    axisZ.x = -fwd.x;
    axisZ.y = -fwd.y;
    axisZ.z = -fwd.z;

    // X = Up x Z: each component a*b - c*d on the x87 stack, stored as float by FUN_06d15ce0;
    // then normalised. No fallback axis.
    Vector axisX;
    axisX.x = (float)((double)upY * axisZ.z -
                                 (double)upZ * axisZ.y);
    axisX.y = (float)((double)upZ * axisZ.x -
                                 (double)upX * axisZ.z);
    axisX.z = (float)((double)upX * axisZ.y -
                                 (double)upY * axisZ.x);
    Rp9NormalizeInPlace(axisX);

    // Y = Z x X, then normalised as well.
    Vector axisY;
    axisY.x = (float)((double)axisZ.y * axisX.z -
                                 (double)axisZ.z * axisX.y);
    axisY.y = (float)((double)axisZ.z * axisX.x -
                                 (double)axisZ.x * axisX.z);
    axisY.z = (float)((double)axisZ.x * axisX.y -
                                 (double)axisZ.y * axisX.x);
    Rp9NormalizeInPlace(axisY);

    // FUN_06d15e00: rotation rows X, Y, Z. FUN_06d15e60 = MathEngine->TransformMatrix(Rotation,
    // Eye) (slot +0x2C), negated by FUN_06d15d50 into the translation.
    Transform xform;
    xform.rotation.e[0][0] = axisX.x;
    xform.rotation.e[0][1] = axisX.y;
    xform.rotation.e[0][2] = axisX.z;
    xform.rotation.e[1][0] = axisY.x;
    xform.rotation.e[1][1] = axisY.y;
    xform.rotation.e[1][2] = axisY.z;
    xform.rotation.e[2][0] = axisZ.x;
    xform.rotation.e[2][1] = axisZ.y;
    xform.rotation.e[2][2] = axisZ.z;
    Vector rotated;
    Rp9MathEngine()->TransformMatrix(rotated, xform.rotation, eye);
    xform.translation.x = -rotated.x;
    xform.translation.y = -rotated.y;
    xform.translation.z = -rotated.z;
    const Transform* xform12 = &xform;

    // Every store goes through FUN_06d172f0 with its last argument 0: the matrix is written
    // and marked dirty (+0x40 = 0) but NOT sent to the device here -- FUN_06d04138 commits it
    // at draw time (FlushDrawState). The flip argument multiplies ZFlip in first.
    Transform flipped;
    if (PipelineStateValue(PIPELINE_STATE_VIEWSPACE_LIGHTS) != 0)
    {
        // FUN_06d172f0(+0x2240, device, flip=1, D3DTS_WORLD, &Xform, 0)
        MulZFlip12(&flipped, xform12);
        m_Transforms.world.StoreAffine(&flipped);
        // Only while the VIEWSPACE view is unset (+0x41 clear): FUN_06d172f0(+0x21FC, device,
        // flip=0, D3DTS_VIEW, &Identity, 0).
        if (m_Transforms.view.m_ApplyMarker == 0)
        {
            const Transform identity12 = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                          {0.0f, 0.0f, 0.0f}};
            m_Transforms.view.StoreAffine(&identity12);
            m_Transforms.view.m_ApplyMarker = 1;
        }
    }
    else
    {
        // FUN_06d172f0(+0x21FC, device, flip=1, D3DTS_VIEW, &Xform, 0)
        MulZFlip12(&flipped, xform12);
        m_Transforms.view.StoreAffine(&flipped);
    }
    return GR_OK;
}
// RP8: FDirectX8::SetOrtho
Genresult DACOM_API CDirectX9::SetOrtho(float left, float right, float bottom, float top,
                                        float nearPlane, float farPlane)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_ortho() called outside of device lifetime", 2855);
    if (ready != GR_OK)
        return ready;
    // Keep differences as double until the individual float stores.
    float matrix[16];
    memset(matrix, 0, sizeof(matrix));
    const double width = (double)right - (double)left;
    const double height = (double)top - (double)bottom;
    const double depth = (double)farPlane - (double)nearPlane;
    matrix[0] = (float)(2.0 / width);
    matrix[5] = (float)(2.0 / height);
    matrix[10] = (float)(2.0 / depth);
    matrix[12] = (float)(-((double)right + (double)left) / width);
    matrix[13] = (float)(-((double)bottom + (double)top) / height);
    matrix[14] = (float)(-(double)nearPlane / depth);
    matrix[15] = 1.0f;
    memcpy(m_Transforms.projection.m_Values, matrix, sizeof(matrix));
    m_Transforms.projection.m_Committed = 0;
    return GR_OK;
}
// RP8: FDirectX8::SetPerspective
Genresult DACOM_API CDirectX9::SetPerspective(float fovDeg, float aspect, float nearPlane,
                                              float farPlane)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_perspective() called outside of device lifetime", 2877);
    if (ready != GR_OK)
        return ready;
    // Invalid near/far values fail; aspect/FOV and descending far ranges are accepted.
    if (nearPlane < 0.0f || nearPlane == 0.0f)
        return GR_GENERIC;
    if (farPlane < 0.0f || farPlane == 0.0f)
        return GR_GENERIC;
    if (farPlane == nearPlane)
        return GR_GENERIC;
    // cot = float(1.0 / _CItan(pi/180.0 * fov)) with the product unrounded on the x87 stack;
    // inv = float(1.0f / (far - near)).
    const float cot = (float)(
        1.0 / tan(3.141592653589793 / 180.0 * (double)fovDeg));
    const float invDepth =
        (float)(1.0 / ((double)farPlane - (double)nearPlane));
    // Into PROJECTION +0x2284, dirty; the constant-0 commit is not sent.
    float matrix[16];
    memset(matrix, 0, sizeof(matrix));
    matrix[0] = (float)((double)cot / (double)aspect);
    matrix[5] = cot;
    matrix[10] = (float)((double)farPlane * (double)invDepth);
    matrix[11] = 1.0f;
    matrix[14] = (float)(-(double)farPlane * (double)nearPlane *
                                    (double)invDepth);
    memcpy(m_Transforms.projection.m_Values, matrix, sizeof(matrix));
    m_Transforms.projection.m_Committed = 0;
    return GR_OK;
}
// RP8: FDirectX8::SetLight (D3DLIGHT8 = D3DLIGHT9 layout)
Genresult DACOM_API CDirectX9::SetLight(void* handle, const D3DLIGHT8* light)
{
    // FUN_06d0ce57: the record's index (FUN_06d2c487(Handle, 0), created without data when
    // new), then SetLight at once.
    const Genresult ready = NeedDeviceLifetime(
        "set_light() called outside of device lifetime", 0xb8b);
    if (ready != GR_OK)
        return ready;
    const int index = m_LightManager.FindOrCreate(
                                        (unsigned long)(uintptr_t)handle,
                                        nullptr);
    const HRESULT hr =
        m_Device->SetLight((DWORD)index, light);
    if (hr < 0)
        FdumpHr("set_light: %s", hr, 0xb96);
    return (Genresult)hr;
}
// RP8: FDirectX8::DestroyLight
Genresult DACOM_API CDirectX9::DestroyLight(void* handle)
{
    // FUN_06d0cf9c: FUN_06d2cb6f(Handle, 0), the flush FUN_06d2d032 (the LightEnable(FALSE)
    // reaches the device now), FUN_06d2c7cf(Handle).
    const Genresult ready = NeedDeviceLifetime(
        "destroy_light() called outside of device lifetime", 0xb9e);
    if (ready != GR_OK)
        return ready;
    const unsigned long key = (unsigned long)(uintptr_t)handle;
    m_LightManager.SetEnable(key, 0);
    m_LightManager.Flush(m_Device);
    m_LightManager.Remove(key);
    return GR_OK;
}
// RP8: FDirectX8::GetLight
Genresult DACOM_API CDirectX9::GetLight(void* handle, D3DLIGHT8* outLight)
{
    // FUN_06d0d044: the handle is passed through unchanged as the D3D light index.
    const Genresult ready = NeedDeviceLifetime(
        "get_light() called outside of device lifetime", 0xbad);
    if (ready != GR_OK)
        return ready;
    return (Genresult)(
        m_Device->GetLight((DWORD)((uintptr_t)handle),
                          outLight));
}
// RP8: FDirectX8::SetLightEnable
Genresult DACOM_API CDirectX9::SetLightEnable(void* handle, int enable)
{
    // FUN_06d0d0d7: the request is only recorded; the draw-time flush commits it.
    const Genresult ready = NeedDeviceLifetime(
        "set_light_enable() called outside of device lifetime", 0xbb8);
    if (ready != GR_OK)
        return ready;
    m_LightManager.SetEnable((unsigned long)(uintptr_t)handle,
                   enable);
    return GR_OK;
}
// RP8: FDirectX8::GetLightEnable
Genresult DACOM_API CDirectX9::GetLightEnable(void* handle, int* outEnable)
{
    // FUN_06d0d157: the requested state (FUN_06d2c92a), zero-extended.
    const Genresult ready = NeedDeviceLifetime(
        "get_light_enable() called outside of device lifetime", 0xbc2);
    if (ready != GR_OK)
        return ready;
    *outEnable = m_LightManager.GetEnable(
                                (unsigned long)(uintptr_t)handle);
    return GR_OK;
}
// RP8: FDirectX8::SetMaterial (D3DMATERIAL8 = D3DMATERIAL9 layout)
Genresult DACOM_API CDirectX9::SetMaterial(const D3DMATERIAL8* material)
{
    const Genresult ready = NeedBuffers(
        "set_material() called outside of create_buffers/destroy_buffers", 3020);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0d1dc.
    const HRESULT hr = m_Device->SetMaterial(material);
    if (hr < 0)
        FdumpHr("set_material: %s", hr, 3024);
    return (Genresult)hr;
}
// RP8: FDirectX8::GetMaterial
Genresult DACOM_API CDirectX9::GetMaterial(D3DMATERIAL8* material)
{
    const Genresult ready = NeedBuffers(
        "get_material() called outside of create_buffers/destroy_buffers", 3035);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0d310.
    const HRESULT hr = m_Device->GetMaterial(material);
    if (hr < 0)
        FdumpHr("get_material: %s", hr, 3039);
    return (Genresult)hr;
}
// RP8: FDirectX8::CreateTexture
Genresult DACOM_API CDirectX9::CreateTexture(int width, int height, unsigned int* format,
                                             unsigned int levels, unsigned int flags,
                                             void** outHandle)
{
    // FUN_06d0d628 tests the device first; nothing is written to OutHandle.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3099, "WARNING", "create_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // flags & 1 -> 0xFFFFFFFE (nothing written).
    if ((flags & 1) != 0)
        return GR_INVALID_PARMS;
    unsigned int winningFormat = PfIndex(0);
    // TEXTURE_SQUARE_ONLY through the vtable; the result is not checked. Square-only and
    // W != H -> both become the larger (signed compare).
    unsigned long squareOnly = 0;
    QueryDeviceAbility(Render::DEVICE_ABILITY_TEXTURE_SQUARE_ONLY, &squareOnly);
    if (width != height && squareOnly != 0)
    {
        if (width > height)
            height = width;
        else
            width = height;
    }
    // Try candidates in catalog order; keep the selected format and mip-chain policy.
    bool found = CheckTextureFormat(*format, 0, D3DRTYPE_TEXTURE);
    if (found)
    {
        winningFormat = *format;
    }
    else if (FormatClassKeyFromPfID(*format) != 0)
    {
        FormatClassNode* node = FindFormatClass(FormatClassKeyFromPfID(*format));
        if (node != nullptr)
        {
            for (unsigned int index = 0; index < node->count; ++index)
            {
                if (CheckTextureFormat(node->values[index], 0, D3DRTYPE_TEXTURE))
                {
                    found = true;
                    winningFormat = node->values[index];
                    break;
                }
            }
        }
    }
    // Nothing usable -> NOTICE (the text ends in '\n').
    if (!found)
    {
        Rp9Fdump(FDUMP_NOTICE, 0xc67, "NOTICE",
                 "DX8RP: create_texture: cannot find suitable texture format.\n");
        return GR_GENERIC;
    }
    // *OutHandle is written either way; the handle is operator new(8) {texture, 0}.
    IDirect3DTexture9* texture = nullptr;
    const HRESULT hr = m_Device->CreateTexture((UINT)(width), (UINT)(height),
                                              levels, 0,
                                              (D3DFORMAT)(PfToD3d(winningFormat)),
                                              D3DPOOL_MANAGED, &texture, nullptr);
    if (hr < 0)
        FdumpHr("create_texture: %s", hr, 0xc87);
    Rp9TextureHandle* handle = nullptr;
    if (texture != nullptr)
    {
        handle = new Rp9TextureHandle;
        handle->texture = texture;
        handle->extra = 0;
    }
    *outHandle = handle;
    return (Genresult)(hr);
}
// RP8: FDirectX8::DestroyTexture
Genresult DACOM_API CDirectX9::DestroyTexture(void* handle)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3217, "WARNING", "destroy_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    // FUN_06d0d997: an invalid handle/texture is reported and teardown carries on; the
    // stage-unbind loop runs only for a live texture.
    if (wrapper == nullptr || wrapper->texture == nullptr)
        Rp9Fdump(FDUMP_WARNING, 0xc95, "WARNING", "destroy_texture: invalid texture\n");
    if (wrapper != nullptr && wrapper->texture != nullptr)
        UnbindTextureHandle(wrapper);
    if (wrapper == nullptr)
        return GR_OK;

    // The handle's scalar deleting destructor, then operator delete.
    if (wrapper->texture != nullptr)
    {
        wrapper->texture->Release();
        wrapper->texture = nullptr;
    }
    delete wrapper;
    return GR_OK;
}
// RP8: FDirectX8::IsTexture
Genresult DACOM_API CDirectX9::IsTexture(void* a)
{
    const Genresult ready = NeedDeviceLifetime(
        "is_texture() called outside of device lifetime", 3232);
    if (ready != GR_OK)
        return ready;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(a);
    if (wrapper == nullptr || wrapper->texture == nullptr)
        return GR_GENERIC;
    return GR_OK;
}
// RP8: FDirectX8::LockTexture
Genresult DACOM_API CDirectX9::LockTexture(void* a, int level, unsigned long* c)
{
    void* handle = a;
    unsigned long* out = (unsigned long*)(c);
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3244, "WARNING", "lock_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d0dce3.
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    D3DSURFACE_DESC desc;
    if (!TextureGetDesc(wrapper, (UINT)(level), &desc))
        return GR_GENERIC;
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)(level), &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    // USE_SYSLOCK ? 0 : D3DLOCK_NOSYSLOCK.
    const unsigned long lockFlags = ((m_SwapFlags >> 1) & 1) != 0 ? 0ul : D3DLOCK_NOSYSLOCK;
    D3DLOCKED_RECT locked;
    hr = surface->LockRect(&locked, nullptr, lockFlags);
    if (hr < 0)
        FdumpHr("lock_texture: %s", hr, 3272);
    // Out is written whatever the lock returned.
    out[4] = PfIndex((unsigned int)(desc.Format));
    out[0] = desc.Width;
    out[1] = desc.Height;
    out[2] = (unsigned long)(locked.Pitch);
    out[3] = (unsigned long)(locked.pBits);
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}
// RP8: FDirectX8::UnlockTexture
Genresult DACOM_API CDirectX9::UnlockTexture(void* a, int level)
{
    void* handle = a;
    if (m_Device == nullptr)
    {
        // FUN_06d0e1af (unlock_texture) reuses lock_texture's message verbatim.
        Rp9Fdump(FDUMP_WARNING, 3286, "WARNING", "lock_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d0e1af.
    if (handle == nullptr)
        return GR_INVALID_PARMS;
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)(level), &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    hr = surface->UnlockRect();
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}
// RP8: FDirectX8::GetTextureFormat
Genresult DACOM_API CDirectX9::GetTextureFormat(void* handle, int* outFormat)
{
    // FUN_06d0e3d9. A null handle returns -2 without a dump.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0xce9, "WARNING",
                 "get_texture_format() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr)
        return GR_INVALID_PARMS;
    if (wrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0xcf5, "WARNING", "get_texture_format: invalid texture\n");
        return GR_GENERIC;
    }
    // A handle tagged neither 0 nor 1 reports success with the descriptor untouched: retail
    // then converts stack garbage; the port's descriptor starts zeroed.
    D3DSURFACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    if (!TextureGetDesc(wrapper, 0, &desc))
        return GR_GENERIC;
    *outFormat = (int)(PfIndex((unsigned int)(desc.Format)));
    return GR_OK;
}
// RP8: FDirectX8::GetTextureDim
Genresult DACOM_API CDirectX9::GetTextureDim(void* handle, unsigned int* outW, unsigned int* outH,
                                             int* outLevels)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0xd01, "WARNING", "get_texture_dim() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0xd09, "WARNING", "set_texture_dim: invalid texture\n");
        return GR_GENERIC;
    }
    // Retail leaves the descriptor as stack garbage when get_desc fails or the tag is neither
    // 0 nor 1; the port's starts zeroed.
    D3DSURFACE_DESC desc;
    memset(&desc, 0, sizeof(desc));
    TextureGetDesc(wrapper, 0, &desc);
    *outW = desc.Width;
    *outH = desc.Height;
    if (wrapper->extra == 0)
        *outLevels = (int)(wrapper->texture->GetLevelCount());
    else if (wrapper->extra == 1)
        *outLevels = 6;
    return GR_OK;
}
// RP8: FDirectX8::GetTextureInterface
Genresult DACOM_API CDirectX9::GetTextureInterface(void* /*A*/, void* /*UnusedA*/, void* /*UnusedB*/)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3349, "WARNING",
                 "get_texture_interface() called outside of device lifetime");
        return GR_GENERIC;
    }
    return (Genresult)(0xFFFFFFF9);
}
// RP8: FDirectX8::SetTextureLevelData (D3DX 8.1 -> Rp9LoadSurfaceFromMemory of Image.cpp)
Genresult DACOM_API CDirectX9::SetTextureLevelData(void* handle, int level, int srcW, int srcH,
                                                   unsigned int pitch, unsigned int* srcFormat,
                                                   const void* pixels, void* /*A*/, void* palette)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3358, "WARNING",
                 "set_texture_level_data() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d0ea78. The eighth argument is never read. The texts keep retail's leading space
    // and 'passsed' spelling.
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3363, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed");
        return GR_INVALID_PARMS;
    }
    // The SrcFormat pointer is not tested.
    if (*srcFormat == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 3369, "WARNING",
                 " set_texture_level_data: invalid src format passed");
        return GR_INVALID_PARMS;
    }
    UnbindTextureHandle(wrapper);
    // A non-zero level with TEXTURE_LOD (pipeline state 2, +0x36c) off -> 0.
    if (level != 0 && PipelineStateValue(PIPELINE_STATE_TEXTURE_LOD) == 0)
        return GR_OK;
    // FUN_06d1b1c0 = get_desc of level 0 (its format result is never used).
    D3DSURFACE_DESC level0Desc;
    if (!TextureGetDesc(wrapper, 0, &level0Desc))
        return GR_GENERIC;
    IDirect3DSurface9* surface = nullptr;
    HRESULT hr = TextureGetSubSurface(wrapper, (UINT)(level), &surface);
    if (hr < 0)
    {
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_GENERIC;
    }
    // Retail reports a GetDesc failure here as 'get_texture_dim'.
    RECT srcRect;
    SetRect(&srcRect, 0, 0, srcW, srcH);
    DWORD filter = D3DX_FILTER_NONE;
    D3DSURFACE_DESC desc;
    hr = surface->GetDesc(&desc);
    if (hr < 0)
    {
        FdumpHr("get_texture_dim: %s", hr, 3419);
        surface->Release();
        surface = nullptr;
        return (Genresult)(hr);
    }
    // A size mismatch switches the filter to D3DX_FILTER_TRIANGLE.
    if (desc.Width != (UINT)(srcW) || desc.Height != (UINT)(srcH))
        filter = D3DX_FILTER_TRIANGLE;
    // An RGB palette (3 bytes/entry) becomes 256 PALETTEENTRY with flags 0xff.
    PALETTEENTRY paletteEntries[256];
    const PALETTEENTRY* srcPalette = nullptr;
    if (palette != nullptr)
    {
        srcPalette = paletteEntries;
        const unsigned char* paletteBytes = (const unsigned char*)(palette);
        for (int index = 0; index < 0x100; ++index)
        {
            paletteEntries[index].peRed = paletteBytes[index * 3];
            paletteEntries[index].peGreen = paletteBytes[index * 3 + 1];
            paletteEntries[index].peBlue = paletteBytes[index * 3 + 2];
            paletteEntries[index].peFlags = 0xFF;
        }
    }
    // D3DXLoadSurfaceFromMemory (statically linked in retail: FUN_06d2f6ee).
    hr = Rp9LoadSurfaceFromMemory(surface, nullptr, nullptr, pixels,
                                  (D3DFORMAT)(PfToD3d(*srcFormat)), pitch,
                                  srcPalette, &srcRect, filter, 0);
    if (hr < 0)
        FdumpHr("set_texture_level_data: %s", hr, 3454);
    surface->Release();
    surface = nullptr;
    return (Genresult)(hr);
}
// Blit through temporary surfaces; preserve release order on every failure.
// RP8: FDirectX8::BlitTexture (D3DX 8.1 -> Rp9LoadSurfaceFromSurface of Image.cpp)
Genresult DACOM_API CDirectX9::BlitTexture(void* dstHandle, int dstLevel, void* srcHandle, int srcLevel)
{
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3463, "WARNING", "blit_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A null handle (or texture) reports retail's set_texture_level_data text.
    Rp9TextureHandle* dstWrapper = static_cast<Rp9TextureHandle*>(dstHandle);
    if (dstWrapper == nullptr || dstWrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3468, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed");
        return GR_INVALID_PARMS;
    }
    Rp9TextureHandle* srcWrapper = static_cast<Rp9TextureHandle*>(srcHandle);
    if (srcWrapper == nullptr || srcWrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 3475, "WARNING",
                 " set_texture_level_data: invalid texture handle passsed");
        return GR_INVALID_PARMS;
    }
    IDirect3DSurface9* dstSurf = nullptr;
    HRESULT hr = TextureGetSubSurface(dstWrapper, (UINT)(dstLevel), &dstSurf);
    if (hr < 0)
    {
        if (dstSurf != nullptr)
        {
            dstSurf->Release();
            dstSurf = nullptr;
        }
        return GR_GENERIC;
    }
    // A source failure releases both (FUN_06d167a0 on the source).
    IDirect3DSurface9* srcSurf = nullptr;
    hr = TextureGetSubSurface(srcWrapper, (UINT)(srcLevel), &srcSurf);
    if (hr < 0)
    {
        if (srcSurf != nullptr)
        {
            srcSurf->Release();
            srcSurf = nullptr;
        }
        dstSurf->Release();
        dstSurf = nullptr;
        return GR_GENERIC;
    }
    // D3DXLoadSurfaceFromSurface (FUN_06d2fd77); no text on failure.
    hr = Rp9LoadSurfaceFromSurface(dstSurf, nullptr, nullptr, srcSurf, nullptr, nullptr,
                                   D3DX_FILTER_POINT, 0);
    srcSurf->Release();
    srcSurf = nullptr;
    dstSurf->Release();
    dstSurf = nullptr;
    return (Genresult)(hr);
}
// RP8: FDirectX8::SetRenderTarget (unsupported there too; no device call)
Genresult DACOM_API CDirectX9::SetRenderTarget(void* /*A*/, void* /*UnusedA*/, void* /*UnusedB*/)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 3508, "WARNING",
                 "set_render_target() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }
    return (Genresult)(0xFFFFFFF9);
}
// RP8: FDirectX8::GetRenderTarget
Genresult DACOM_API CDirectX9::GetRenderTarget(void* /*A*/)
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 3512, "WARNING",
                 "get_render_target() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }
    return (Genresult)(0xFFFFFFF9);
}
// RP8: FDirectX8::ResetRenderStatesToDefaults
Genresult DACOM_API CDirectX9::ResetRenderStatesToDefaults()
{
    // FUN_06d0f9e4: FUN_06d0376f + FUN_06d038ba.
    const Genresult ready = NeedBuffers(
        "reset_render_states_to_defaults() called outside of create_buffers/destroy_buffers",
        3572);
    if (ready != GR_OK)
        return ready;
    ApplyDefaultRenderStates();
    ApplyDefaultTextureStages();
    return GR_OK;
}
// RP8: FDirectX8::SetRenderState. State is a D3D8 D3DRENDERSTATETYPE number (the public
// interface's language); the cache stays in D3D8 numbering and the flush translates.
Genresult DACOM_API CDirectX9::SetRenderState(D3DRENDERSTATETYPE state, int value)
{
    const Genresult ready = NeedBuffers(
        "set_render_state() called outside of create_buffers/destroy_buffers", 3586);
    if (ready != GR_OK)
        return ready;
    // Requests are deferred; device errors occur at the next draw-state flush.
    const bool dirtyThisGeneration = m_RenderStates.MarkDirty(state, (unsigned long)value);
    if (dirtyThisGeneration && (unsigned int)(state) == D3D8_RS_SOFTWARE_VERTEX_PROCESSING)
        m_StreamCache.Reset();
    return GR_OK;
}
// RP8: FDirectX8::GetRenderState
Genresult DACOM_API CDirectX9::GetRenderState(D3DRENDERSTATETYPE state, int* out)
{
    const Genresult ready = NeedBuffers(
        "get_render_state() called outside of create_buffers/destroy_buffers", 3628);
    if (ready != GR_OK)
        return ready;
    *out = (int)m_RenderStates.GetPending(state);
    return GR_OK;
}
// RP8: FDirectX8::SetTextureStageState. Type is a D3D8 D3DTSS_* number; the D3D8 states D3D9
// moved to sampler states go through SetSamplerState (Rp9SetStageState).
Genresult DACOM_API CDirectX9::SetTextureStageState(int stage, int type, int value)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_state() called outside of create_buffers/destroy_buffers", 3640);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0fbcf.
    Rp9TextureStageState& cache = m_DeviceStates.m_TextureStates[stage][type];
    if (cache.valid != 0 && cache.value == (unsigned long)value)
        return GR_OK;
    const HRESULT hr = Rp9SetStageState(m_Device, (DWORD)stage, (unsigned long)type,
                                        (DWORD)value);
    cache.valid = hr >= 0 ? 1 : 0;
    if (cache.valid != 0)
        cache.value = (unsigned long)value;
    return GR_OK;
}
// RP8: FDirectX8::GetTextureStageState
Genresult DACOM_API CDirectX9::GetTextureStageState(int stage, int type, int* out)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_state() called outside of create_buffers/destroy_buffers", 3657);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0fcd5 (cache entry +0x1854 + stage*0xE8 + type*8). Out is not tested.
    *out = (int)m_DeviceStates.ReadTextureStageState(m_Device, (unsigned long)stage,
                                                  (unsigned long)type);
    return GR_OK;
}
// RP8: FDirectX8::SetTextureStageTransform
Genresult DACOM_API CDirectX9::SetTextureStageTransform(int stage, const float* m16)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_transform() called outside of create_buffers/destroy_buffers", 3667);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0fdd2 (block +0x1FD4 + stage*0x44). M16 is not tested; the inlined FUN_06d17290
    // commits at once.
    Rp9TransformCache& cache = m_DeviceStates.m_TextureTransforms[(unsigned int)stage];
    cache.StoreTransposed(m16);
    cache.Commit(m_Device, (D3DTRANSFORMSTATETYPE)((unsigned long)stage + D3DTS_TEXTURE0));
    return GR_OK;
}
// RP8: FDirectX8::GetTextureStageTransform
Genresult DACOM_API CDirectX9::GetTextureStageTransform(int stage, float* out16)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_transform() called outside of create_buffers/destroy_buffers", 3677);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0ff7d. Out16 is not tested.
    m_DeviceStates.m_TextureTransforms[(unsigned int)stage].LoadTransposed(out16);
    return GR_OK;
}
// RP8: FDirectX8::SetTextureStageTexture
Genresult DACOM_API CDirectX9::SetTextureStageTexture(int stage, void* handle)
{
    const Genresult ready = NeedBuffers(
        "set_texture_stage_texture() called outside of create_buffers/destroy_buffers", 3687);
    if (ready != GR_OK)
        return ready;
    // FUN_06d100d3 (stage entry +0x1F94 + stage*8). Nothing happens while pipeline state 0
    // (TEXTURE) is off. A handle without a texture is reported and bound as null.
    if (PipelineStateValue(PIPELINE_STATE_TEXTURE) == 0)
        return GR_OK;
    Rp9TextureBinding& cache = m_DeviceStates.m_TextureBindings[(unsigned int)stage];
    if (cache.valid != 0 && cache.handle == handle)
        return GR_OK;
    IDirect3DTexture9* texture = nullptr;
    if (handle != nullptr)
    {
        Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
        if (wrapper->texture == nullptr)
            Rp9Fdump(FDUMP_WARNING, 0x139, "WARNING", "set_texture_stage_texture: invalid texture\n",
                     g_SrcDx8Texture);
        texture = wrapper->texture;
    }
    const HRESULT hr = m_Device->SetTexture((unsigned long)stage, texture);
    if (hr >= 0)
    {
        cache.handle = handle;
        cache.valid = 1;
    }
    return GR_OK;
}
// RP8: FDirectX8::GetTextureStageTexture
Genresult DACOM_API CDirectX9::GetTextureStageTexture(int stage, void** out)
{
    const Genresult ready = NeedBuffers(
        "get_texture_stage_texture() called outside of create_buffers/destroy_buffers", 3701);
    if (ready != GR_OK)
        return ready;
    // FUN_06d10247. Out is not tested.
    void* result = nullptr;
    if (PipelineStateValue(PIPELINE_STATE_TEXTURE) != 0)
    {
        Rp9TextureBinding& cache = m_DeviceStates.m_TextureBindings[(unsigned int)stage];
        if (cache.valid == 0)
        {
            cache.valid = 1;
            cache.handle = nullptr;
        }
        result = cache.handle;
    }
    *out = result;
    return GR_OK;
}
// RP8: FDirectX8::VerifyState
Genresult DACOM_API CDirectX9::VerifyState()
{
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 3717, "WARNING",
                 "verify_state() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }
    // RP8 kOffStageCount 0x39C = pipeline-state 6's value.
    const unsigned long stageCount = m_PipelineStates[PIPELINE_STATE_STAGE_COUNT].value;
    const unsigned int fvf = (stageCount == 1) ? (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1)
                                                 : (D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2);
    m_StreamCache.SelectVertexStream(nullptr, fvf);
    FlushDrawState(m_Device);

    DWORD numPasses = 0;
    HRESULT hr = m_Device->ValidateDevice(&numPasses);
    Genresult result = (Genresult)hr;
    if (hr >= 0)
    {
        if (numPasses == 0)
            result = (Genresult)E_FAIL;
        if (m_DeviceStates.ReadTextureStageState(m_Device, stageCount, D3DTSS_COLOROP) != D3DTOP_DISABLE)
            return GR_GENERIC;
        if (m_DeviceStates.ReadTextureStageState(m_Device, stageCount, D3DTSS_ALPHAOP) != D3DTOP_DISABLE)
            return GR_GENERIC;
        // RP8 [+0x3E4] = pipeline-state 0xC (BROKEN_MOD2X) value.
        const unsigned long mod2XFlag = m_PipelineStates[PIPELINE_STATE_BROKEN_MOD2X].value;
        if (mod2XFlag != 0)
        {
            for (unsigned long s = 0; s <= stageCount; ++s)
            {
                const unsigned long colorOp = m_DeviceStates.ReadTextureStageState(m_Device, s, D3DTSS_COLOROP);
                if (colorOp == D3DTOP_DISABLE)
                    break;
                if (colorOp == D3DTOP_MODULATE2X)
                    return GR_GENERIC;
            }
        }
    }
    m_StreamCache.Reset();
    return result;
}
// RP8: FDirectX8::DrawPrimitive
Genresult DACOM_API CDirectX9::DrawPrimitive(unsigned long prim, unsigned int fvf, const void* verts,
                                            unsigned int count, void* /*Unused*/)
{
    // FUN_06d1067f.
    const Genresult ready = NeedBuffers(
        "draw_primitive() called outside of create_buffers/destroy_buffers", 3789);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    if ((int)count <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(nullptr, fvf);
    FlushDrawState(m_Device);
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    const unsigned int stride = VertexStrideFromFvf(fvf);
    result = m_Device->DrawPrimitiveUP((D3DPRIMITIVETYPE)(prim), primCount, verts, stride);
    m_StreamCache.Reset();
    if (FAILED(result))
        FdumpHr("draw_primitive: %s", result, 3809);
    return (Genresult)result;
}
// RP8: FDirectX8::DrawIndexedPrimitiveUp
Genresult DACOM_API CDirectX9::DrawIndexedPrimitiveUp(unsigned long prim, unsigned int fvf,
                                                     const void* verts, unsigned int vertCount,
                                                     const void* indices, unsigned int indexCount,
                                                     unsigned long unused)
{
    // FUN_06d1097d: the seventh argument is never read, but the callee pops it and
    // Freelancer.exe 0x004217b6 / 0x00421973 push it.
    (void)unused;
    const Genresult ready = NeedBuffers(
        "draw_indexed_primitive() called outside of create_buffers/destroy_buffers", 3819);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
    if ((int)primCount <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(nullptr, fvf);
    FlushDrawState(m_Device);
    const unsigned int stride = VertexStrideFromFvf(fvf);
    result = m_Device->DrawIndexedPrimitiveUP((D3DPRIMITIVETYPE)(prim), 0, vertCount,
                                             primCount, indices, D3DFMT_INDEX16, verts, stride);
    m_StreamCache.Reset();
    if (FAILED(result))
        FdumpHr("draw_indexed_primitive: %s", result, 3844);
    return (Genresult)result;
}
// RP8: FDirectX8::DrawPrimitiveVb
Genresult DACOM_API CDirectX9::DrawPrimitiveVB(unsigned long prim, void* vb, unsigned int startVertex,
                                              unsigned int count, void* /*Unused*/)
{
    // FUN_06d10c89.
    const Genresult ready = NeedBuffers(
        "draw_primitive_vb() called outside of create_buffers/destroy_buffers", 3853);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, count);
    if ((int)primCount <= 0)
        return (Genresult)result;

    m_StreamCache.SelectVertexStream(static_cast<Rp9VB*>(vb), 0);
    FlushDrawState(m_Device);
    result = m_Device->DrawPrimitive((D3DPRIMITIVETYPE)(prim), startVertex, primCount);
    if (FAILED(result))
        FdumpHr("draw_primitive_vb: %s", result, 3866);
    return (Genresult)result;
}
// RP8: FDirectX8::DrawIndexedPrimitiveVb
Genresult DACOM_API CDirectX9::DrawIndexedPrimitiveVB(unsigned long prim, void* vb,
                                                     unsigned int baseVertex, unsigned int numVerts,
                                                     const void* indices, unsigned int indexCount,
                                                     unsigned long unused)
{
    (void)unused;
    const Genresult ready = NeedBuffers(
        "draw_indexed_primitive_vb() called outside of create_buffers/destroy_buffers", 3878);
    if (ready != GR_OK)
        return GR_GENERIC;
    HRESULT result = E_FAIL;
    const unsigned int primCount = PrimCountFromVerts(prim, indexCount);
    if ((int)primCount <= 0)
        return (Genresult)result;

    // FUN_06d1c660 on the scratch IB node +0x14C (start 0); the Unlock result is ignored and the
    // start index is the lock start. No null tests on the source or the locked pointer.
    Rp9IB* scratch = &m_ScratchIB;
    void* lockedBits = nullptr;
    unsigned int lockOffset = 0;
    // RP8 byte [+0x128] bit1 = m_SwapFlags USE_SYSLOCK.
    const HRESULT lockHr = scratch->LockRange(0, indexCount, &lockedBits, &lockOffset,
                                       (unsigned char)((m_SwapFlags >> 1) & 1));
    if (lockHr >= 0)
    {
        memcpy(lockedBits, indices, indexCount * 2);
        scratch->m_LockedBits = nullptr;
        scratch->m_GPU->Unlock();
    }
    result = lockHr;
    if (result < 0)
    {
        FdumpHr("copy_indices: %s", result, 3887);
        return (Genresult)result;
    }

    m_StreamCache.SelectVertexStream(static_cast<Rp9VB*>(vb), 0);
    m_StreamCache.SelectIndices(&m_ScratchIB, baseVertex);
    FlushDrawState(m_Device);
    // D3D9: the base vertex index set by the flush above travels with the draw call.
    result = m_Device->DrawIndexedPrimitive((D3DPRIMITIVETYPE)(prim), m_DeviceBaseVertex, 0,
                                           numVerts, lockOffset, primCount);
    if (result < 0)
        FdumpHr("draw_indexed_primitive_vb: %s", result, 3931);
    return (Genresult)result;
}
// RP8: FDirectX8::AddLight
Genresult DACOM_API CDirectX9::AddLight(void* handle)
{
    // FUN_06d0ccb2: FUN_06d2c487(Handle, Handle) -- the handle is the caller's D3DLIGHT8 and
    // doubles as the record's data, so a new record is sent with SetLight at the next flush.
    const Genresult ready = NeedDeviceLifetime(
        "add_light() called outside of device lifetime", 0xb60);
    if (ready != GR_OK)
        return ready;
    m_LightManager.FindOrCreate((unsigned long)(uintptr_t)handle,
                      static_cast<const D3DLIGHT8*>(handle));
    return GR_OK;
}
// RP8: FDirectX8::RemoveLight
Genresult DACOM_API CDirectX9::RemoveLight(void* handle)
{
    // FUN_06d0cd32: set_light_enable(Handle, 0) through the vtable, the flush FUN_06d2d032,
    // FUN_06d2c7cf(Handle).
    const Genresult ready = NeedDeviceLifetime(
        "remove_light() called outside of device lifetime", 0xb6c);
    if (ready != GR_OK)
        return ready;
    SetLightEnable(handle, 0);
    m_LightManager.Flush(m_Device);
    m_LightManager.Remove((unsigned long)(uintptr_t)handle);
    return GR_OK;
}
// RP8: FDirectX8::UpdateLight
Genresult DACOM_API CDirectX9::UpdateLight(void* handle)
{
    // FUN_06d0cddb: FUN_06d2ca43 (the record's data is resent at the next flush).
    const Genresult ready = NeedDeviceLifetime(
        "update_light() called outside of device lifetime", 0xb7b);
    if (ready != GR_OK)
        return ready;
    m_LightManager.Update((unsigned long)(uintptr_t)handle);
    return GR_OK;
}
// RP8: FDirectX8::SetWorldN
Genresult DACOM_API CDirectX9::SetWorldN(int worldIndex, const Transform* m12)
{
    const Genresult ready = NeedDeviceLifetime(
        "set_world_n() called outside of device lifetime", 2681);
    if (ready != GR_OK)
        return ready;
    // FUN_06d0af55: unpack into the global DAT_06d70500 (a function-static here) and send at
    // once. The matrix pointer is not tested.
    static float scratch[16];
    scratch[0] = m12->rotation.e[0][0];
    scratch[4] = m12->rotation.e[0][1];
    scratch[8] = m12->rotation.e[0][2];
    scratch[1] = m12->rotation.e[1][0];
    scratch[5] = m12->rotation.e[1][1];
    scratch[9] = m12->rotation.e[1][2];
    scratch[2] = m12->rotation.e[2][0];
    scratch[6] = m12->rotation.e[2][1];
    scratch[10] = m12->rotation.e[2][2];
    scratch[12] = m12->translation.x;
    scratch[13] = m12->translation.y;
    scratch[14] = m12->translation.z;
    scratch[3] = 0.0f;
    scratch[7] = 0.0f;
    scratch[11] = 0.0f;
    scratch[15] = 1.0f;
    const HRESULT hr = m_Device->SetTransform(
        (D3DTRANSFORMSTATETYPE)((unsigned long)worldIndex + D3DTS_WORLDMATRIX(0)),
        reinterpret_cast<D3DMATRIX*>(scratch));
    return (Genresult)hr;
}

// RP8: FDirectX8::VBMgrReleaseAll
Genresult DACOM_API CDirectX9::VBMgrReleaseAll()
{
    // FUN_06d1135d (this = object+4).
    m_StreamCache.Reset();
    // Every pool node's VB is released (FUN_06d1bc60 inlined); the nodes themselves stay.
    std::map<unsigned long, Rp9VB>& pool = m_VBPool;
    for (std::map<unsigned long, Rp9VB>::iterator it = pool.begin(); it != pool.end(); ++it)
        it->second.ReleaseGPU();
    m_VBPoolBytes = 0;
    return GR_OK;
}
// RP8: FDirectX8::LockVertexMemory
Genresult DACOM_API CDirectX9::LockVertexMemory(unsigned int fvf, unsigned int count, VertexMemoryLock* out)
{
    Rp9VB* wrapper = FindOrInsertPoolVB(fvf);
    GrowPoolVB(wrapper, fvf, count);
    m_StreamCache.SelectVertexStream(wrapper, 0);
    unsigned int offset = 0;
    const Genresult result = LockVB(wrapper, &offset, &out->vertices, count);
    if ((int)result >= 0)
    {
        out->listing.baseVertex = offset;
        out->listing.vertexBuffer = wrapper;
        out->listing.fvf = wrapper->m_Fvf;
    }
    else
        FdumpHr("lock_vertex_memory: %s", result, 4018);
    return result;
}
// RP8: FDirectX8::UnlockVertexMemory
Genresult DACOM_API CDirectX9::UnlockVertexMemory(VertexMemoryLock* out)
{
    // FUN_06d11877. Out itself is not tested.
    Rp9VB* wrapper = static_cast<Rp9VB*>(out->listing.vertexBuffer);
    if (wrapper == nullptr)
        return GR_INVALID_PARMS;
    wrapper->m_Locked = 0;
    return (Genresult)(wrapper->m_GPU->Unlock());
}
// RP8: FDirectX8::UnsupportedManagerOperation
Genresult DACOM_API CDirectX9::UnsupportedManagerOperation()
{
    return (Genresult)0xFFFFFFF9;
}
namespace
{
    // Conversion callbacks read the canonical source-stream descriptor.

    typedef void (*RpVertexConvFn)(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                   unsigned int startVertex, unsigned int count);

    unsigned int Rp9TexelByteSize(unsigned int code)
    {
        switch (code & 3)
        {
        case D3DFVF_TEXTUREFORMAT2: return 8;
        case D3DFVF_TEXTUREFORMAT3: return 0xC;
        case D3DFVF_TEXTUREFORMAT4: return 0x10;
        default: return 4;
        }
    }

    // CDirectX9::FvfStride's formula (retail inlines it in case3, FUN_06d21450 and
    // FUN_06d2230f), duplicated so the free-function converters need no CDirectX9 instance.
    unsigned int Rp9ComputeFvfStride(unsigned int fvf)
    {
        unsigned int stride = 0;
        if ((fvf & D3DFVF_XYZB4) == D3DFVF_XYZB4)
            stride = 0x1C;
        else if ((fvf & D3DFVF_XYZRHW) == D3DFVF_XYZRHW)
            stride = 0x10;
        else if ((fvf & D3DFVF_XYZ) == D3DFVF_XYZ)
            stride = 0xC;
        if ((fvf & D3DFVF_NORMAL) != 0)
            stride += 0xC;
        if ((fvf & D3DFVF_DIFFUSE) != 0)
            stride += 4;
        if ((fvf & D3DFVF_SPECULAR) != 0)
            stride += 4;
        const unsigned int texCount = (fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        for (unsigned int index = 0; index < texCount; ++index)
            stride += Rp9TexelByteSize(fvf >> (index * 2 + 0x10));
        return stride;
    }

    // FUN_06d1f5fd: retail's empty no-op jump-table target.
    void ConvNoOp(unsigned char*, unsigned int, const RpVertexSrcDesc*, unsigned int, unsigned int)
    {
    }

    // Copy sequential position/normal/UV channels using their fixed source strides.
    void ConvSeqPosNormTex1_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        const unsigned char* posPtr = src->position.base + startVertex * 0xC;
        const unsigned char* normPtr = src->normal.base + startVertex * 0xC;
        const unsigned char* texPtr = src->tex[0].base + startVertex * 8;
        unsigned char* out = dst + startVertex * 0x20;
        for (unsigned int index = 0; index < count; ++index)
        {
            std::memcpy(out, posPtr, 0xC);
            std::memcpy(out + 0xC, normPtr, 0xC);
            std::memcpy(out + 0x18, texPtr, 8);
            out += 0x20;
            posPtr += 0xC;
            normPtr += 0xC;
            texPtr += 8;
        }
    }

    // Indexed converters retain fixed per-channel source strides.

    void ConvIndexedPosNorm_S18(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // FUN_06d1f602 — dest stride 0x18 (pos+normal, exact fit, no gap).
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x18;
        for (unsigned int i = 0; i < count; ++i, out += 0x18, ++posIdx, ++normIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
        }
    }

    void ConvIndexedPosNorm_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // FUN_06d1f818 — dest stride 0x28; only pos+normal (0x18 bytes) populated, bytes
        // [0x18,0x28) of every record are left untouched.
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x28;
        for (unsigned int i = 0; i < count; ++i, out += 0x28, ++posIdx, ++normIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
        }
    }

    void ConvIndexedPosNorm_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // FUN_06d1fa33 — dest stride 0x2C; pos+normal populated, rest left untouched.
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, ++posIdx, ++normIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
        }
    }

    void ConvIndexedPosNorm_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                 unsigned int startVertex, unsigned int count)
    {
        // FUN_06d1fc57 — dest stride 0x20; pos+normal populated, rest left untouched.
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x20;
        for (unsigned int i = 0; i < count; ++i, out += 0x20, ++posIdx, ++normIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
        }
    }

    void ConvIndexedPosNormTex1_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // FUN_06d1fe6f — dest stride 0x28: pos[0x0], normal[0xC], tex0[0x18] (no gap).
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        const unsigned long* texIdx = src->tex[0].indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x28;
        for (unsigned int i = 0; i < count; ++i, out += 0x28, ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->tex[0].base + (*texIdx) * 8, 8);
        }
    }

    void ConvIndexedPosNormTex1_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // FUN_06d20138 — dest stride 0x2C: pos[0x0], normal[0xC], 4-byte gap at [0x18,0x1C),
        // tex0[0x1C]. Bytes [0x24,0x2C) left untouched.
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        const unsigned long* texIdx = src->tex[0].indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x1C, src->tex[0].base + (*texIdx) * 8, 8);
        }
    }

    void ConvIndexedPosNormDiffTex1S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                        unsigned int startVertex, unsigned int count)
    {
        // FUN_06d20409 — dest stride 0x2C: pos[0x0], normal[0xC], diffuse[0x18] (1 dword),
        // tex0[0x1C]. Bytes [0x24,0x2C) left untouched.
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        const unsigned long* diffIdx = src->diffuse.indexArray + startVertex;
        const unsigned long* texIdx = src->tex[0].indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, ++posIdx, ++normIdx, ++diffIdx, ++texIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->diffuse.base + (*diffIdx) * 4, 4);
            std::memcpy(out + 0x1C, src->tex[0].base + (*texIdx) * 8, 8);
        }
    }

    void ConvIndexedPosNormTex2S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // FUN_06d20754 — dest stride 0x2C: pos[0x0], normal[0xC], 4-byte gap at [0x18,0x1C),
        // tex0[0x1C], tex1[0x24].
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        const unsigned long* tex0Idx = src->tex[0].indexArray + startVertex;
        const unsigned long* tex1Idx = src->tex[1].indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, ++posIdx, ++normIdx, ++tex0Idx, ++tex1Idx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x1C, src->tex[0].base + (*tex0Idx) * 8, 8);
            std::memcpy(out + 0x24, src->tex[1].base + (*tex1Idx) * 8, 8);
        }
    }

    void ConvIndexedPosNormTex1_S20(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // FUN_06d20ad2 — dest stride 0x20: pos[0x0], normal[0xC], tex0[0x18] (exact fit).
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        const unsigned long* texIdx = src->tex[0].indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x20;
        for (unsigned int i = 0; i < count; ++i, out += 0x20, ++posIdx, ++normIdx, ++texIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->tex[0].base + (*texIdx) * 8, 8);
        }
    }

    void ConvIndexedPosNormDiffTex1S24(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                        unsigned int startVertex, unsigned int count)
    {
        // FUN_06d20d92 — dest stride 0x24: pos[0x0], normal[0xC], diffuse[0x18], tex0[0x1C]
        // (exact fit, no gap).
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        const unsigned long* diffIdx = src->diffuse.indexArray + startVertex;
        const unsigned long* texIdx = src->tex[0].indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x24;
        for (unsigned int i = 0; i < count; ++i, out += 0x24, ++posIdx, ++normIdx, ++diffIdx, ++texIdx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->diffuse.base + (*diffIdx) * 4, 4);
            std::memcpy(out + 0x1C, src->tex[0].base + (*texIdx) * 8, 8);
        }
    }

    void ConvIndexedPosNormTex2S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                    unsigned int startVertex, unsigned int count)
    {
        // FUN_06d210dd — dest stride 0x28: pos[0x0], normal[0xC], tex0[0x18], tex1[0x20]
        // (exact fit, no gap).
        const unsigned long* posIdx = src->position.indexArray + startVertex;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;
        const unsigned long* tex0Idx = src->tex[0].indexArray + startVertex;
        const unsigned long* tex1Idx = src->tex[1].indexArray + startVertex;
        unsigned char* out = dst + startVertex * 0x28;
        for (unsigned int i = 0; i < count; ++i, out += 0x28, ++posIdx, ++normIdx, ++tex0Idx, ++tex1Idx)
        {
            std::memcpy(out, src->position.base + (*posIdx) * 0xC, 0xC);
            std::memcpy(out + 0xC, src->normal.base + (*normIdx) * 0xC, 0xC);
            std::memcpy(out + 0x18, src->tex[0].base + (*tex0Idx) * 8, 8);
            std::memcpy(out + 0x20, src->tex[1].base + (*tex1Idx) * 8, 8);
        }
    }

    // ---- Fixed-shape sequential (family-A) converters: source streams are already in
    // vertex order (no per-channel index arrays); source strides are again retail's literal
    // constants (0xC pos/normal, 8 per texcoord), advanced directly by StartVertex/vertex.

    void ConvSeqPosNormTex2S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        // FUN_06d21be9 — dest stride 0x2C: pos[0x0], normal[0xC], 4-byte gap at [0x18,0x1C),
        // tex0[0x1C], tex1[0x24].
        const unsigned char* posPtr = src->position.base + startVertex * 0xC;
        const unsigned char* normPtr = src->normal.base + startVertex * 0xC;
        const unsigned char* tex0Ptr = src->tex[0].base + startVertex * 8;
        const unsigned char* tex1Ptr = src->tex[1].base + startVertex * 8;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, posPtr += 0xC, normPtr += 0xC,
                                 tex0Ptr += 8, tex1Ptr += 8)
        {
            std::memcpy(out, posPtr, 0xC);
            std::memcpy(out + 0xC, normPtr, 0xC);
            std::memcpy(out + 0x1C, tex0Ptr, 8);
            std::memcpy(out + 0x24, tex1Ptr, 8);
        }
    }

    void ConvSeqPosNormTex1_S2C(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        // FUN_06d21ea6 — dest stride 0x2C: pos[0x0], normal[0xC], 4-byte gap at [0x18,0x1C),
        // tex0[0x1C]. Bytes [0x24,0x2C) left untouched (only 1 of 2 possible texcoord slots
        // populated here).
        const unsigned char* posPtr = src->position.base + startVertex * 0xC;
        const unsigned char* normPtr = src->normal.base + startVertex * 0xC;
        const unsigned char* texPtr = src->tex[0].base + startVertex * 8;
        unsigned char* out = dst + startVertex * 0x2C;
        for (unsigned int i = 0; i < count; ++i, out += 0x2C, posPtr += 0xC, normPtr += 0xC, texPtr += 8)
        {
            std::memcpy(out, posPtr, 0xC);
            std::memcpy(out + 0xC, normPtr, 0xC);
            std::memcpy(out + 0x1C, texPtr, 8);
        }
    }

    void ConvSeqPosNormTex1_S28(unsigned char* dst, unsigned int, const RpVertexSrcDesc* src,
                                unsigned int startVertex, unsigned int count)
    {
        // FUN_06d220df — dest stride 0x28: pos[0x0], normal[0xC], tex0[0x18] (no gap). Bytes
        // [0x20,0x28) left untouched.
        const unsigned char* posPtr = src->position.base + startVertex * 0xC;
        const unsigned char* normPtr = src->normal.base + startVertex * 0xC;
        const unsigned char* texPtr = src->tex[0].base + startVertex * 8;
        unsigned char* out = dst + startVertex * 0x28;
        for (unsigned int i = 0; i < count; ++i, out += 0x28, posPtr += 0xC, normPtr += 0xC, texPtr += 8)
        {
            std::memcpy(out, posPtr, 0xC);
            std::memcpy(out + 0xC, normPtr, 0xC);
            std::memcpy(out + 0x18, texPtr, 8);
        }
    }

    // DAT_06d70548 / DAT_06d70648: the static buffers the generic converters sprintf their
    // "SLOOOW" message into (0x100 apart in .data; nothing reads them back).
    char g_ConvSeqMessage[0x100];
    char g_ConvIndexedMessage[0x100];

    // Generic conversions retain the unchecked byte walk for texture channels.

    void ConvIndexedGeneric(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                            unsigned int startVertex, unsigned int count)
    {
        // FUN_06d21450 -- family-B (indexed) generic FVF conversion fallback. The message only
        // goes into the static buffer DAT_06d70648; nothing prints it.
        sprintf(g_ConvIndexedMessage,
                "VertexBufferManager: Using SLOOOW indexed copy. src_fmt=0x%x dst_fmt=0x%x\n",
                src->srcFvf, dstFvf);

        const unsigned char* base = (const unsigned char*)(src);
        const unsigned int srcFvf = src->srcFvf;

        const unsigned int posStride = src->position.stride;
        const unsigned long* posIdx = src->position.indexArray + startVertex;

        const bool srcHasNormal = (srcFvf & D3DFVF_NORMAL) != 0;
        const unsigned int normStride = src->normal.stride;
        const unsigned long* normIdx = src->normal.indexArray + startVertex;

        const bool srcHasDiffuse = (srcFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int diffStride = src->diffuse.stride;
        const unsigned long* diffIdx = src->diffuse.indexArray + startVertex;

        const unsigned int srcTexCount = (srcFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        const unsigned char* texBase[8] = {};
        unsigned int texStride[8] = {};
        unsigned int texByteSize[8] = {};
        const unsigned long* texIdx[8] = {};
        for (unsigned int index = 0; index < srcTexCount && index < 8; ++index)
        {
            const RpVertexStream* set = reinterpret_cast<const RpVertexStream*>(base + 0x40 + index * 0x14);
            texBase[index] = set->base;
            texByteSize[index] = set->byteSize;
            texStride[index] = set->stride;
            texIdx[index] = set->indexArray + startVertex;
        }

        const bool dstHasNormal = (dstFvf & D3DFVF_NORMAL) != 0;
        const bool dstHasDiffuse = (dstFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int dstTexCount = (dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        unsigned int dstTexByteSize[8] = {};
        for (unsigned int index = 0; index < dstTexCount && index < 8; ++index)
            dstTexByteSize[index] = Rp9TexelByteSize(dstFvf >> (index * 2 + 0x10));

        const unsigned int dstStride = Rp9ComputeFvfStride(dstFvf);

        for (unsigned int vertexIndex = 0; vertexIndex < count; ++vertexIndex)
        {
            unsigned char* out = dst + (startVertex + vertexIndex) * dstStride;

            std::memcpy(out, src->position.base + (*posIdx) * posStride, 0xC);
            ++posIdx;
            unsigned char* cursor = out + 0xC;

            if (dstHasNormal)
            {
                if (srcHasNormal)
                {
                    std::memcpy(cursor, src->normal.base + (*normIdx) * normStride, 0xC);
                    ++normIdx;
                }
                cursor += 0xC;
            }
            if (dstHasDiffuse)
            {
                if (srcHasDiffuse)
                {
                    std::memcpy(cursor, src->diffuse.base + (*diffIdx) * diffStride, 4);
                    ++diffIdx;
                }
                cursor += 4;
            }
            for (unsigned int index = 0; index < dstTexCount && index < 8; ++index)
            {
                if (index < srcTexCount)
                {
                    std::memcpy(cursor, texBase[index] + (*texIdx[index]) * texStride[index], texByteSize[index]);
                    ++texIdx[index];
                }
                cursor += dstTexByteSize[index];
            }
        }
    }

    void ConvSeqGeneric(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                        unsigned int startVertex, unsigned int count)
    {
        // FUN_06d2230f -- family-A (sequential) generic FVF conversion fallback. The message only
        // goes into the static buffer DAT_06d70548; nothing prints it.
        sprintf(g_ConvSeqMessage,
                "VertexBufferManager: Using SLOOOW unindexed copy. src_fmt=0x%x dst_fmt=0x%x\n",
                src->srcFvf, dstFvf);

        const unsigned char* base = (const unsigned char*)(src);
        const unsigned int srcFvf = src->srcFvf;

        const unsigned int posStride = src->position.stride;
        const unsigned char* posPtr = src->position.base + startVertex * posStride;

        const bool srcHasNormal = (srcFvf & D3DFVF_NORMAL) != 0;
        const unsigned int normStride = src->normal.stride;
        const unsigned char* normPtr = src->normal.base + startVertex * normStride;

        const bool srcHasDiffuse = (srcFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int diffStride = src->diffuse.stride;
        const unsigned char* diffPtr = src->diffuse.base + startVertex * diffStride;

        const unsigned int srcTexCount = (srcFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        const unsigned char* texPtr[8] = {};
        unsigned int texStride[8] = {};
        unsigned int texByteSize[8] = {};
        for (unsigned int index = 0; index < srcTexCount && index < 8; ++index)
        {
            const RpVertexStream* set = reinterpret_cast<const RpVertexStream*>(base + 0x40 + index * 0x14);
            texByteSize[index] = set->byteSize;
            texStride[index] = set->stride;
            const unsigned char* setBase = set->base;
            texPtr[index] = setBase + startVertex * texStride[index];
        }

        const bool dstHasNormal = (dstFvf & D3DFVF_NORMAL) != 0;
        const bool dstHasDiffuse = (dstFvf & D3DFVF_DIFFUSE) != 0;
        const unsigned int dstTexCount = (dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
        unsigned int dstTexByteSize[8] = {};
        for (unsigned int index = 0; index < dstTexCount && index < 8; ++index)
            dstTexByteSize[index] = Rp9TexelByteSize(dstFvf >> (index * 2 + 0x10));

        const unsigned int dstStride = Rp9ComputeFvfStride(dstFvf);

        for (unsigned int vertexIndex = 0; vertexIndex < count; ++vertexIndex)
        {
            unsigned char* out = dst + (startVertex + vertexIndex) * dstStride;

            std::memcpy(out, posPtr, 0xC);
            posPtr += posStride;
            unsigned char* cursor = out + 0xC;

            if (dstHasNormal)
            {
                if (srcHasNormal)
                {
                    std::memcpy(cursor, normPtr, 0xC);
                    normPtr += normStride;
                }
                cursor += 0xC;
            }
            if (dstHasDiffuse)
            {
                if (srcHasDiffuse)
                {
                    std::memcpy(cursor, diffPtr, 4);
                    diffPtr += diffStride;
                }
                cursor += 4;
            }
            for (unsigned int index = 0; index < dstTexCount && index < 8; ++index)
            {
                if (index < srcTexCount)
                {
                    std::memcpy(cursor, texPtr[index], texByteSize[index]);
                    texPtr[index] += texStride[index];
                }
                cursor += dstTexByteSize[index];
            }
        }
    }

    // Retail's two 0x41-entry jump tables (data 0x06d6ba60 / 0x06d6b858). Index 0x40 in each is
    // the "3+ texcoords, non-direct" fallback slot.
    const RpVertexConvFn g_FamilyASeqJumpTable[0x41] = {
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqPosNormTex1_S20, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvSeqGeneric, ConvNoOp, ConvSeqGeneric, ConvNoOp,
        ConvSeqGeneric,
    };

    const RpVertexConvFn g_FamilyBIndexedJumpTable[0x41] = {
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNorm_S18, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormTex1_S20, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormDiffTex1S24, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedPosNormTex2S28, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvNoOp, ConvNoOp, ConvNoOp, ConvNoOp,
        ConvIndexedGeneric, ConvNoOp, ConvIndexedGeneric, ConvNoOp,
        ConvIndexedGeneric,
    };

    unsigned int Rp9FvfJumpIndex(unsigned int fvf)
    {
        // Retail's index formula (the same in switch cases 1 and 5).
        unsigned int texBucket = (fvf >> 8) & 3;
        unsigned int high = texBucket << 4;
        if (texBucket == 2)
            high = 0x30;
        return high | (((fvf >> 6) & 3) << 2) | (((fvf >> 4) & 1) << 1) | ((fvf >> 2) & 1);
    }

    unsigned int Rp9JumpTableIndex(unsigned int dstFvf)
    {
        if (((dstFvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) < 3 || (dstFvf & D3DFVF_XYZRHW) != 0)
            return Rp9FvfJumpIndex(dstFvf);
        return 0x40;
    }

    // The layouts the hard-coded converters below are specialised for (Pos = XYZ, Norm = NORMAL,
    // Diff = DIFFUSE; the TexN suffix is the texture-coordinate count).
    const unsigned int FVF_POS_NORM = D3DFVF_XYZ | D3DFVF_NORMAL;
    const unsigned int FVF_POS_NORM_TEX1 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1;
    const unsigned int FVF_POS_NORM_DIFF_TEX1 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    const unsigned int FVF_POS_NORM_TEX2 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX2;
    const unsigned int FVF_POS_NORM_DIFF_TEX2 = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEX2;

    // FUN_06d1f040 case 4's nested if/goto chain, flattened into an equivalent truth table.
    void DispatchFamilyBHardcoded(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                  unsigned int startVertex, unsigned int count, unsigned int srcFvf)
    {
        if (srcFvf == FVF_POS_NORM)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNorm_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvIndexedPosNorm_S28(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX1) { ConvIndexedPosNorm_S20(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormTex1_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvIndexedPosNormTex1_S28(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_DIFF_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormDiffTex1S2C(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX2)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvIndexedPosNormTex2S2C(dst, dstFvf, src, startVertex, count); return; }
        }
        ConvIndexedGeneric(dst, dstFvf, src, startVertex, count);
    }

    // FUN_06d1f040 case 0's nested if/goto chain, flattened the same way.
    void DispatchFamilyASeqHardcoded(unsigned char* dst, unsigned int dstFvf, const RpVertexSrcDesc* src,
                                     unsigned int startVertex, unsigned int count, unsigned int srcFvf)
    {
        if (srcFvf == FVF_POS_NORM_TEX1)
        {
            if (dstFvf == FVF_POS_NORM_DIFF_TEX2) { ConvSeqPosNormTex1_S2C(dst, dstFvf, src, startVertex, count); return; }
            if (dstFvf == FVF_POS_NORM_TEX2) { ConvSeqPosNormTex1_S28(dst, dstFvf, src, startVertex, count); return; }
        }
        else if (srcFvf == FVF_POS_NORM_TEX2 && dstFvf == FVF_POS_NORM_DIFF_TEX2)
        {
            ConvSeqPosNormTex2S2C(dst, dstFvf, src, startVertex, count);
            return;
        }
        ConvSeqGeneric(dst, dstFvf, src, startVertex, count);
    }
} // namespace

// RP8: FDirectX8::CopyVertexData
Genresult DACOM_API CDirectX9::CopyVertexData(void* destination, unsigned int dstFvf,
                                           const RpVertexSrcDesc* src,
                                           unsigned int startVertex, unsigned int count)
{
    // Retail FUN_06d114c5 calls FUN_06d1f040, the FVF mismatch-conversion dispatcher, and always
    // returns 0.
    unsigned char* dst = (unsigned char*)destination;

    // No test of Dst, Src or Count (a zero Count reaches the converters, which copy nothing).
    const unsigned int srcFvf = src->srcFvf;
    const unsigned int selector = (unsigned int)(srcFvf == dstFvf) | (src->flags & (RP_VERTEX_SRC_INTERLEAVED | RP_VERTEX_SRC_INDEXED));

    switch (selector)
    {
    case 0:
        DispatchFamilyASeqHardcoded(dst, dstFvf, src, startVertex, count, srcFvf);
        break;
    case 1:
        g_FamilyASeqJumpTable[Rp9JumpTableIndex(dstFvf)](dst, dstFvf, src, startVertex, count);
        break;
    case 2:
        ConvSeqGeneric(dst, dstFvf, src, startVertex, count);
        break;
    case 3:
    {
        // Direct/interleaved source, matching layout: byte-for-byte copy.
        const unsigned int stride = FvfStride(dstFvf);
        const unsigned char* srcBuf = src->position.base + startVertex * src->position.stride;
        std::memcpy(dst + startVertex * stride, srcBuf, (size_t)(stride) * count);
        break;
    }
    case 4:
        DispatchFamilyBHardcoded(dst, dstFvf, src, startVertex, count, srcFvf);
        break;
    case 5:
        g_FamilyBIndexedJumpTable[Rp9JumpTableIndex(dstFvf)](dst, dstFvf, src, startVertex, count);
        break;
    case 7:
        ConvIndexedGeneric(dst, dstFvf, src, startVertex, count);
        break;
    default:
        // case 6 (Flags&6 == 6, SrcFvf != DstFvf): retail's switch has no case for this value,
        // so nothing is copied.
        break;
    }
    return GR_OK;
}

// RP8: FDirectX8::CreateIB
Genresult DACOM_API CDirectX9::CreateIB(unsigned int count, unsigned int** out,
                                        unsigned int flags)
{
    // FUN_06d12d4e (sub = object+0xC).
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4347, "WARNING",
                 "create_index_buffer() called outside of device lifetime");
        return GR_GENERIC;
    }
    unsigned long usage = 0;
    if ((flags & RP_BUFFER_DYNAMIC) != 0)
        usage |= D3DUSAGE_DYNAMIC;
    if ((flags & RP_BUFFER_SOFTWARE_PROCESSING) != 0)
        usage |= D3DUSAGE_SOFTWAREPROCESSING;
    // operator new(0x1c). +0x14 (Cursor) is not written here; ResizeIB below zeroes it before
    // anyone reads it.
    Rp9IB* wrapper = new Rp9IB;
    wrapper->m_Flags = usage | D3DUSAGE_WRITEONLY;
    wrapper->m_GPU = nullptr;
    wrapper->m_LockedBits = nullptr;
    wrapper->m_Next = nullptr;
    wrapper->m_Prev = nullptr;
    wrapper->m_Capacity = 0;
    // Append to the IB list (object+0x22F0).
    Rp9IBList* list = &m_IBList;
    Rp9IB* oldLast = list->last;
    list->last = wrapper;
    if (oldLast == nullptr)
        list->first = wrapper;
    else
        oldLast->m_Next = wrapper;
    wrapper->m_Next = nullptr;
    wrapper->m_Prev = oldLast;
    list->count += 1;
    const Genresult hr = ResizeIB(wrapper, count);
    if ((HRESULT)hr < 0)
        FdumpHr("create_ib: %s", (HRESULT)hr, 4363);
    // *Out = node even when resize failed (the node stays in the list).
    *out = (unsigned int*)(wrapper);
    return hr;
}
// FUN_06d13002: Handle points at the caller's handle variable.
// RP8: FDirectX8::DestroyIB
Genresult DACOM_API CDirectX9::DestroyIB(void** handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4372, "WARNING",
                 "destroy_index_buffer() called outside of device lifetime");
        return GR_GENERIC;
    }
    // *H is cleared before the null test.
    if (*handle == (void*)((intptr_t)-1))
        return GR_GENERIC;
    Rp9IB* wrapper = static_cast<Rp9IB*>(*handle);
    *handle = nullptr;
    if (wrapper == nullptr)
        return GR_GENERIC;
    // The selected IB -> select_ib(0,0,0,0) through the vtable.
    if (wrapper == m_StreamCache.m_IndexBuffer)
        SelectIB(nullptr, 0, 0, 0);
    Rp9IBList* list = &m_IBList;
    if (wrapper->m_Prev == nullptr)
        list->first = wrapper->m_Next;
    else
        wrapper->m_Prev->m_Next = wrapper->m_Next;
    if (wrapper->m_Next == nullptr)
        list->last = wrapper->m_Prev;
    else
        wrapper->m_Next->m_Prev = wrapper->m_Prev;
    list->count -= 1;
    ReleaseIBGPU(wrapper);
    delete wrapper;
    return GR_OK;
}
// FUN_06d131b2.
// RP8: FDirectX8::ResizeIB
Genresult DACOM_API CDirectX9::ResizeIB(void* a, unsigned int count)
{
    Rp9IB* wrapper = static_cast<Rp9IB*>(a);
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4401, "WARNING", "resize() called outside of device lifetime");
        return GR_GENERIC;
    }
    if (wrapper == nullptr || wrapper == reinterpret_cast<Rp9IB*>((intptr_t)-1))
        return (Genresult)E_FAIL;
    if (wrapper->m_GPU != nullptr && count == wrapper->m_Capacity)
        return GR_OK;
    ReleaseIBGPU(wrapper);
    wrapper->m_Capacity = count;
    wrapper->m_Cursor = 0;
    const unsigned int bytes = count * 2;
    const HRESULT hr = device->CreateIndexBuffer(bytes, wrapper->m_Flags, D3DFMT_INDEX16,
                                                 D3DPOOL_DEFAULT, &wrapper->m_GPU, nullptr);
    if (hr < 0)
        FdumpIBCreate(hr, bytes);
    return (Genresult)hr;
}
// RP8: FDirectX8::CopyIndices
Genresult DACOM_API CDirectX9::CopyIndices(void* handle, unsigned int* outOffset, const unsigned short* srcData,
                                           unsigned int count)
{
    // FUN_06d13847. Handle -1 is the inline scratch IB.
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4472, "WARNING", "copy_indices() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9IB* wrapper = ResolveIBHandle(handle);
    if (wrapper == nullptr)
        return (Genresult)E_FAIL;
    unsigned int* inOutStart = outOffset;
    void* lockedBits = nullptr;
    unsigned int start = 0;
    // RP8 byte [IbThis+0x11C] bit1 = m_SwapFlags USE_SYSLOCK.
    const HRESULT hr = wrapper->LockRange(*inOutStart, count, &lockedBits, &start,
                                   (unsigned char)((m_SwapFlags >> 1) & 1));
    if (hr >= 0)
    {
        memcpy(lockedBits, srcData, count * 2);
        wrapper->m_LockedBits = nullptr;
        wrapper->m_GPU->Unlock();
    }
    if (hr < 0)
        FdumpHr("copy_indices: %s", hr, 4488);
    if (hr >= 0)
        *inOutStart = start;
    return (Genresult)hr;
}
// RP8: FDirectX8::LockIB
Genresult DACOM_API CDirectX9::LockIB(void* handle, unsigned int* offset, void** out,
                                      unsigned int count)
{
    // FUN_06d134ec. Handle -1 is the inline scratch IB (object+0x14C).
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4419, "WARNING", "lock_ib() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A null node -> E_FAIL with no dump. The body is FUN_06d1c660 inlined (Out not tested); any
    // lock failure, including Gpu == 0 and Count > Capacity, dumps "ib_lock".
    Rp9IB* wrapper = ResolveIBHandle(handle);
    if (wrapper == nullptr)
        return (Genresult)E_FAIL;
    unsigned int start = 0;
    if (offset != nullptr)
        start = *offset;
    const HRESULT hr = wrapper->LockRange(start, count, out, offset,
                                   (unsigned char)((m_SwapFlags >> 1) & 1));
    if (hr < 0)
        FdumpHr("ib_lock: %s", hr, 4442);
    return (Genresult)hr;
}
// RP8: FDirectX8::UnlockIB
Genresult DACOM_API CDirectX9::UnlockIB(void* handle)
{
    // FUN_06d13794.
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4450, "WARNING", "unlock_ib() called outside of device lifetime");
        return GR_GENERIC;
    }
    // No Gpu test.
    if (handle == nullptr)
        return (Genresult)E_FAIL;
    Rp9IB* wrapper = ResolveIBHandle(handle);
    wrapper->m_LockedBits = nullptr;
    const HRESULT hr = wrapper->m_GPU->Unlock();
    return (Genresult)hr;
}
// RP8: FDirectX8::SelectIB
Genresult DACOM_API CDirectX9::SelectIB(void* handle, unsigned int baseVertexIndex,
                                        unsigned int /*Unused3*/, unsigned int /*Unused4*/)
{
    // FUN_06d13bce. Retail only marks the stream block; FUN_06d04138 calls SetIndices at the
    // next draw. RP8 [IbThis+0x178] = m_DeviceReady.
    const unsigned long ready = m_DeviceReady;
    // The device pointer is not read at all.
    if ((ready & 1) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 4520, "WARNING",
                 "select_ib() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }

    Rp9StreamCache& cache = m_StreamCache;
    const unsigned int baseVertex = baseVertexIndex;
    if (handle == nullptr)
    {
        Rp9IB* prevIB = cache.m_IndexBuffer;
        const unsigned int prevBase = cache.m_BaseVertex;
        if (prevIB != nullptr || prevBase != 0)
        {
            cache.m_Flags.dirty = (unsigned char)(cache.m_Flags.dirty | STREAM_DIRTY_INDICES);
            cache.m_IndexBuffer = nullptr;
            cache.m_BaseVertex = 0;
        }
        return (Genresult)E_FAIL;
    }

    Rp9IB* wrapper = ResolveIBHandle(handle);
    if (wrapper == nullptr || wrapper->m_GPU == nullptr)
        return (Genresult)E_FAIL;

    Rp9IB* current = cache.m_IndexBuffer;
    const unsigned int currentBase = cache.m_BaseVertex;
    if (wrapper != current || baseVertex != currentBase)
    {
        cache.m_Flags.dirty = (unsigned char)(cache.m_Flags.dirty | STREAM_DIRTY_INDICES);
        cache.m_IndexBuffer = wrapper;
        cache.m_BaseVertex = baseVertex;
    }
    return GR_OK;
}
// FUN_06d13d23.
// RP8: FDirectX8::GetIBCapacity
Genresult DACOM_API CDirectX9::GetIBCapacity(void* a, unsigned int* outCapacity)
{
    Rp9IB* wrapper = ResolveIBHandle(a);
    if (wrapper == nullptr || outCapacity == nullptr)
        return (Genresult)E_FAIL;
    *outCapacity = wrapper->m_Capacity;
    return GR_OK;
}
// RP8: FDirectX8::IsIBValid
Genresult DACOM_API CDirectX9::IsIBValid(void* a)
{
    // FUN_06d13b69.
    if (a == nullptr)
        return GR_OK;
    Rp9IB* wrapper = ResolveIBHandle(a);
    if (wrapper != nullptr && wrapper->m_GPU != nullptr)
        return 1;
    return GR_OK;
}

// RP8: FDirectX8::CreateVB
Genresult DACOM_API CDirectX9::CreateVB(unsigned int fvf, unsigned int count, unsigned int** out,
                                        unsigned int flags)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4048, "WARNING", "create_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // flags & 1 -> the pooled buffer for Fvf: find-or-insert, the inlined grow (select_vb(0)
    // only when it grew the selected node), FUN_06d1c770.
    if ((flags & RP_BUFFER_DYNAMIC) != 0)
    {
        Rp9VB* wrapper = FindOrInsertPoolVB(fvf);
        GrowPoolVB(wrapper, fvf, count);
        m_StreamCache.SelectVertexStream(wrapper, 0);
        *out = (unsigned int*)(wrapper);
        return GR_OK;
    }
    // operator new(0x24); +0x1c is left as allocated (ResizeVB zeroes it before use).
    unsigned long usage = 0;
    if ((flags & RP_BUFFER_SOFTWARE_PROCESSING) != 0)
        usage |= D3DUSAGE_SOFTWAREPROCESSING;
    Rp9VB* wrapper = new Rp9VB;
    wrapper->m_Flags = usage | D3DUSAGE_WRITEONLY;
    wrapper->m_Fvf = 0;
    wrapper->m_Count = 0;
    wrapper->m_Used = 0;
    wrapper->m_Locked = 0;
    wrapper->m_Next = nullptr;
    wrapper->m_Prev = nullptr;
    wrapper->m_GPU = nullptr;
    // Append to the VB list (object+0x22E4).
    Rp9VBList* list = &m_VBList;
    Rp9VB* oldLast = list->last;
    list->last = wrapper;
    if (oldLast == nullptr)
        list->first = wrapper;
    else
        oldLast->m_Next = wrapper;
    wrapper->m_Next = nullptr;
    wrapper->m_Prev = oldLast;
    list->count += 1;
    // resize_vb always returns 0. No hr text here.
    const Genresult hr = ResizeVB(wrapper, fvf, count);
    if ((HRESULT)hr >= 0)
        *out = (unsigned int*)(wrapper);
    return hr;
}
// FUN_06d11db3. The argument points at the caller's handle variable: retail reads it, clears
// it, and only then tears the buffer down.
// RP8: FDirectX8::DestroyVB
Genresult DACOM_API CDirectX9::DestroyVB(void** handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4081, "WARNING", "destroy_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // *H == -1 -> 0 with the handle untouched.
    if (*handle == (void*)((intptr_t)-1))
        return GR_OK;
    Rp9VB* wrapper = static_cast<Rp9VB*>(*handle);
    *handle = nullptr;
    if (wrapper == nullptr)
        return GR_OK;
    // A pool buffer (usage bit 0x200, create_vb flags&1) is not destroyed here.
    if ((wrapper->m_Flags & D3DUSAGE_DYNAMIC) != 0)
        return GR_OK;
    // The selected VB -> select_vb(0) through the vtable.
    if (wrapper == m_StreamCache.m_VertexBuffer)
        SelectVB(nullptr);
    Rp9VBList* list = &m_VBList;
    if (wrapper->m_Prev == nullptr)
        list->first = wrapper->m_Next;
    else
        wrapper->m_Prev->m_Next = wrapper->m_Next;
    if (wrapper->m_Next == nullptr)
        list->last = wrapper->m_Prev;
    else
        wrapper->m_Next->m_Prev = wrapper->m_Prev;
    list->count -= 1;
    wrapper->ReleaseGPU();
    delete wrapper;
    return GR_OK;
}
// RP8: FDirectX8::ResizeVB
Genresult DACOM_API CDirectX9::ResizeVB(void* handle, unsigned int fvf, unsigned int count)
{
    IDirect3DDevice9* device = m_Device;
    // FUN_06d11f78. The text keeps retail's "ressize_vb" spelling.
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4112, "WARNING", "ressize_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == reinterpret_cast<Rp9VB*>((intptr_t)-1) || wrapper == nullptr)
        return GR_OK;
    wrapper->ReleaseGPU();
    wrapper->m_Fvf = fvf;
    wrapper->m_Count = count;
    wrapper->m_Used = 0;
    wrapper->m_LockStartVertex = 0;
    // FvfStride is inlined in retail.
    const unsigned int stride = FvfStride(wrapper->m_Fvf);
    const HRESULT hr = device->CreateVertexBuffer(
        stride * wrapper->m_Count, wrapper->m_Flags,
        fvf, D3DPOOL_DEFAULT, &wrapper->m_GPU, nullptr);
    if (hr < 0)
        FdumpHr("create_vb: %s", hr, 4123);
    // The hr is not returned: always 0.
    if (wrapper == m_StreamCache.m_VertexBuffer)
        SelectVB(nullptr);
    return GR_OK;
}
// RP8: FDirectX8::CopyVertices
Genresult DACOM_API CDirectX9::CopyVertices(void* handle, unsigned int* outOffset, const RpVertexSrcDesc* src, unsigned int startVertex, unsigned int count)
{
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);

    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4136, "WARNING", "copy_vertices() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d1228c.
    HRESULT hr = (HRESULT)0xFFFFFFFF;
    if (wrapper == nullptr)
        return (Genresult)hr;

    // node -1 -> the pooled buffer for the source descriptor's FVF ([desc+0x68], read
    // unguarded): find-or-insert, the grow (FUN_06d1b650), FUN_06d1c770 on the stream cache.
    if (wrapper == reinterpret_cast<Rp9VB*>((intptr_t)-1))
    {
        const unsigned int fvf = src->srcFvf;
        wrapper = FindOrInsertPoolVB(fvf);
        GrowPoolVB(wrapper, fvf, count);
        m_StreamCache.SelectVertexStream(wrapper, 0);
    }

    // A node that is already locked (+0x10 holds its data pointer) is written in
    // place at stride * offset with hr 0; otherwise lock_vb (vtbl+0x1c) locks Count vertices and
    // updates the offset.
    unsigned int offset = outOffset != nullptr ? *outOffset : 0;
    unsigned char* bits = nullptr;
    const unsigned int stride = FvfStride(wrapper->m_Fvf);
    const bool wasLocked = wrapper->m_Locked != 0;
    if (wasLocked)
    {
        bits = (unsigned char*)((uintptr_t)wrapper->m_Locked) + stride * offset;
        hr = 0;
    }
    else
    {
        hr = (HRESULT)(LockVB(wrapper, &offset, (void**)(&bits), count));
    }
    if (hr < 0)
        return (Genresult)hr;

    // FUN_06d1f040 adds StartVertex back; a node locked here is unlocked again, Unlock's hr
    // being the result.
    bits -= stride * startVertex;
    CopyVertexData(bits, wrapper->m_Fvf, src, startVertex, count);
    if (!wasLocked)
    {
        wrapper->m_Locked = 0;
        hr = wrapper->m_GPU->Unlock();
    }
    if (outOffset != nullptr)
        *outOffset = offset;
    return (Genresult)hr;
}
// RP8: FDirectX8::LockVB
Genresult DACOM_API CDirectX9::LockVB(void* handle, unsigned int* offset, void** out,
                                      unsigned int count)
{
    // FUN_06d126bb.
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4189, "WARNING", "lock_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A null or -1 node returns E_FAIL with no text.
    HRESULT hr = E_FAIL;
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper == reinterpret_cast<Rp9VB*>((INT_PTR)-1))
        return (Genresult)hr;
    // The caller's offset is taken as a BYTE offset (it is not scaled); on success the vertex
    // index is written back.
    unsigned int startBytes = offset != nullptr ? *offset : 0;
    // RP8 [sub+0x118] = m_SwapFlags.
    const bool sysLock = ((m_SwapFlags >> 1) & 1) != 0;
    if (wrapper->m_GPU == nullptr)
        hr = E_FAIL;
    else if (wrapper->m_Count < count)
    {
        // dx8_vertex_buffer.h line 0xa9.
        char text[0x2000];
        _snprintf(text, sizeof(text),
                  "vertex buffer %x at %d verts too small to hold requested locked verts %d",
                  (unsigned int)((UINT_PTR)wrapper->m_GPU),
                  (int)wrapper->m_Count, (int)count);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_NOTICE, 169, "NOTICE", text, g_SrcDx8VertexBuffer);
        hr = E_FAIL;
    }
    else
    {
        const unsigned int stride = FvfStride(wrapper->m_Fvf);
        const unsigned int capacityBytes = stride * wrapper->m_Count;
        const unsigned int requestBytes = count * stride;
        unsigned long lockFlags = sysLock ? 0ul : D3DLOCK_NOSYSLOCK;
        // Dynamic (usage 0x200): a ring that restarts at 0 with DISCARD when full, else appends
        // with NOOVERWRITE.
        if ((wrapper->m_Flags & D3DUSAGE_DYNAMIC) != 0)
        {
            if (wrapper->m_Used + requestBytes > capacityBytes)
            {
                wrapper->m_Used = 0;
                wrapper->m_LockStartVertex = 0;
                lockFlags |= D3DLOCK_DISCARD;
                startBytes = 0;
            }
            else
            {
                lockFlags |= D3DLOCK_NOOVERWRITE;
                startBytes = wrapper->m_Used;
            }
        }
        // The data pointer lands in +0x10, which doubles as the "locked" marker everywhere else.
        hr = wrapper->m_GPU->Lock(startBytes, requestBytes,
                                (void**)(&wrapper->m_Locked), lockFlags);
        if (hr >= 0)
        {
            wrapper->m_LockStartVertex = startBytes / stride;
            if (offset != nullptr)
                *offset = wrapper->m_LockStartVertex;
            *out = (void*)((UINT_PTR)wrapper->m_Locked);
            wrapper->m_Used = startBytes + requestBytes;
        }
    }
    // Also reached by the two early failures.
    if (hr < 0)
        FdumpHr("vb_lock: %s", hr, 4213);
    return (Genresult)hr;
}
// RP8: FDirectX8::UnlockVB
Genresult DACOM_API CDirectX9::UnlockVB(void* handle)
{
    IDirect3DDevice9* device = m_Device;
    if (device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 4222, "WARNING", "unlock_vb() called outside of device lifetime");
        return GR_GENERIC;
    }
    // FUN_06d12a8b. The buffer pointer is not tested.
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper == reinterpret_cast<Rp9VB*>((INT_PTR)-1))
        return (Genresult)E_FAIL;
    wrapper->m_Locked = 0;
    return (Genresult)(wrapper->m_GPU->Unlock());
}
// RP8: FDirectX8::UnsupportedVertexBufferOperation
Genresult DACOM_API CDirectX9::UnsupportedVertexBufferOperation(void* /*Handle*/)
{
    // FUN_06d12b30: one explicit dword, unread.
    return (Genresult)0xFFFFFFF9;
}
// RP8: FDirectX8::SelectVB
Genresult DACOM_API CDirectX9::SelectVB(void* handle)
{
    // FUN_06d12b9d (IRPVertexBuffer this = object+0x10). RP8 [VbThis+0x174] = m_DeviceReady.
    const unsigned long ready = m_DeviceReady;
    // The device pointer is not read at all.
    if ((ready & 1) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 4265, "WARNING",
                 "select_vb() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }

    Rp9StreamCache& cache = m_StreamCache;
    if (handle == nullptr)
    {
        cache.m_Fvf = 0;
        cache.m_VertexBuffer = nullptr;
        cache.m_IndexBuffer = nullptr;
        cache.m_BaseVertex = 0xFFFFFFFF;
        memset(&cache.m_Flags, 0, sizeof(cache.m_Flags));
        return (Genresult)E_FAIL;
    }

    // -1 -> the node already selected. The device is not called here -- FUN_06d04138 binds the
    // stream at the next draw.
    Rp9VB* wrapper = nullptr;
    if (handle == (void*)((INT_PTR)-1))
        wrapper = cache.m_VertexBuffer;
    else
        wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper == nullptr || wrapper->m_GPU == nullptr)
        return (Genresult)E_FAIL;

    Rp9VB* current = cache.m_VertexBuffer;
    const unsigned long overrideFvf = cache.m_Fvf;
    if (wrapper != current || overrideFvf != 0)
    {
        cache.m_Flags.dirty = (unsigned char)(cache.m_Flags.dirty | STREAM_DIRTY_VERTEX_SOURCE);
        cache.m_VertexBuffer = wrapper;
        cache.m_Fvf = 0;
    }
    return GR_OK;
}
// RP8: FDirectX8::GetVBInfo
Genresult DACOM_API CDirectX9::GetVBInfo(void* handle, unsigned int* outFvf, unsigned int* outCount)
{
    if (handle == nullptr || handle == (void*)((intptr_t)(-1)))
        return (Genresult)E_FAIL;
    Rp9VB* wrapper = static_cast<Rp9VB*>(handle);
    if (wrapper->m_GPU == nullptr)
        return (Genresult)E_FAIL;
    Genresult result = (Genresult)E_FAIL;
    if (outFvf != nullptr)
    {
        *outFvf = wrapper->m_Fvf;
        result = GR_OK;
    }
    if (outCount != nullptr)
    {
        *outCount = wrapper->m_Count;
        result = GR_OK;
    }
    return result;
}
// RP8: FDirectX8::IsVBValid
Genresult DACOM_API CDirectX9::IsVBValid(void* a)
{
    if (a == nullptr)
        return GR_OK;
    if (a == (void*)((intptr_t)(-1)))
        return 1;
    Rp9VB* wrapper = static_cast<Rp9VB*>(a);
    return (wrapper->m_GPU != nullptr) ? (Genresult)(1) : GR_OK;
}

// RP8: FDirectX8::SetGammaEnable
Genresult DACOM_API CDirectX9::SetGammaEnable(unsigned char enable)
{
    // FUN_06d1535d.
    if (m_Ability[1] == 0 || m_Ability[2] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    m_DeviceReady = (m_DeviceReady & ~(unsigned long)DEVICE_READY_GAMMA_ENABLE) | ((unsigned long)(enable & 1) << 1);
    return GR_OK;
}
// RP8: FDirectX8::GetGammaEnable
Genresult DACOM_API CDirectX9::GetGammaEnable()
{
    // FUN_06d153a4.
    if (m_Ability[1] == 0 || m_Ability[2] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    if (((m_DeviceReady >> 1) & 1) == 0)
        return GR_GENERIC;
    return GR_OK;
}
// RP8: FDirectX8::SetGammaFunction
Genresult DACOM_API CDirectX9::SetGammaFunction(unsigned int channelMask, float gamma,
                                                float brightness, float contrast, float bias)
{
    // Gamma calculations retain double intermediates and float storage boundaries.
    if ((m_DeviceReady & DEVICE_READY_BUFFERS) == 0)
    {
        Rp9Fdump(FDUMP_WARNING, 4819, "WARNING",
                 "set_gamma_function() called outside of create_buffers/destroy_buffers");
        return GR_GENERIC;
    }
    if (m_Ability[1] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    D3DGAMMARAMP ramp;
    const float invGamma = (float)(1.0 / (double)(gamma));
    const float scale = 65535.0f;
    for (unsigned int index = 0; index < 0x100; ++index)
    {
        const float x = (float)((double)(index) / 255.0);
        float value = (float)(
            (double)(brightness) +
            pow((double)(contrast) * (double)(x) + (double)(bias),
                (double)(invGamma)));
        if (value < 0.0f)
            value = 0.0f;
        if (value > 1.0f)
            value = 1.0f;
        const long word = (long)((double)(value) * (double)(scale));
        if ((channelMask & RP_GAMMA_RED) != 0)
            ramp.red[index] = (WORD)(word);
        if ((channelMask & RP_GAMMA_GREEN) != 0)
            ramp.green[index] = (WORD)(word);
        if ((channelMask & RP_GAMMA_BLUE) != 0)
            ramp.blue[index] = (WORD)(word);
    }
    const DWORD flags = ((m_DeviceReady >> 1) & 1) != 0 ? 1u : 0u;
    // D3D9 names the swap chain (0, the implicit one); D3DSGR_CALIBRATE is 1 in both.
    m_Device->SetGammaRamp(0, flags, &ramp);
    return GR_OK;
}
// RP8: FDirectX8::SetGammaRamp
Genresult DACOM_API CDirectX9::SetGammaRamp(unsigned int channelMask, const unsigned short* rampData)
{
    // FUN_06d1560c. Every selected channel gets the same source ramp.
    if (m_AdapterIndex == 0xFFFFFFFF)
    {
        Rp9Fdump(FDUMP_WARNING, 4860, "WARNING",
                 "set_gamma_ramp() called outside of startup/shutdown");
        return GR_GENERIC;
    }
    if (m_Ability[1] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    D3DGAMMARAMP ramp;
    if (channelMask != (RP_GAMMA_RED | RP_GAMMA_GREEN | RP_GAMMA_BLUE))
        m_Device->GetGammaRamp(0, &ramp);
    if ((channelMask & RP_GAMMA_RED) != 0)
        memcpy(ramp.red, rampData, sizeof(ramp.red));
    if ((channelMask & RP_GAMMA_GREEN) != 0)
        memcpy(ramp.green, rampData, sizeof(ramp.green));
    if ((channelMask & RP_GAMMA_BLUE) != 0)
        memcpy(ramp.blue, rampData, sizeof(ramp.blue));
    const DWORD flags = ((m_DeviceReady >> 1) & 1) != 0 ? 1u : 0u;
    m_Device->SetGammaRamp(0, flags, &ramp);
    return GR_OK;
}
// RP8: FDirectX8::GetGammaRamp
Genresult DACOM_API CDirectX9::GetGammaRamp(unsigned int channel, unsigned short* outRamp)
{
    // FUN_06d15757.
    if (m_AdapterIndex == 0xFFFFFFFF)
    {
        Rp9Fdump(FDUMP_WARNING, 4900, "WARNING",
                 "get_gamma_ramp() called outside of startup/shutdown");
        return GR_GENERIC;
    }
    if (m_Ability[1] == 0)
        return GR_INTERFACE_UNSUPPORTED;
    D3DGAMMARAMP ramp;
    m_Device->GetGammaRamp(0, &ramp);
    if (channel == RP_GAMMA_RED)
        memcpy(outRamp, ramp.red, sizeof(ramp.red));
    else if (channel == RP_GAMMA_GREEN)
        memcpy(outRamp, ramp.green, sizeof(ramp.green));
    else if (channel == RP_GAMMA_BLUE)
        memcpy(outRamp, ramp.blue, sizeof(ramp.blue));
    else
    {
        Rp9Fdump(FDUMP_WARNING, 0x1334, "WARNING", "get_gamma_ramp: bad gamma ramp requested\n");
        return GR_GENERIC;
    }
    return GR_OK;
}

// RP8: FDirectX8::PrintScreen
Genresult DACOM_API CDirectX9::PrintScreen(void* parentFileSystem, const char* fileName)
{
    // FUN_06d13d70 (interface this = object+0x18).
    const Genresult ready = NeedBuffers(
        "print_screen() called outside of create_buffers/destroy_buffers", 4579);
    if (ready != GR_OK)
        return ready;
    // Both argument failures return -2.
    if (parentFileSystem != nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x11e7, "WARNING", "IFilesystem parent not yet supported");
        return GR_INVALID_PARMS;
    }
    if (fileName == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x11ec, "WARNING", "filename not specified");
        return GR_INVALID_PARMS;
    }
    // The extension table is PE 06d6a0e8..06d6a118; the ids are D3DXIMAGE_FILEFORMAT.
    char text[0x2000];
    const char* extension = strrchr(fileName, '.');
    if (extension == nullptr || *extension == '\0')
    {
        _snprintf(text, sizeof(text), "couldnt find appropriate extension for %s", fileName);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, 0x11f4, "WARNING", text);
        return GR_GENERIC;
    }
    struct PrintScreenFormat
    {
        const char* extension;
        unsigned long format;
    };
    const PrintScreenFormat formats[7] = {{".BMP", D3DXIFF_BMP}, {".JPG", D3DXIFF_JPG}, {".TGA", D3DXIFF_TGA}, {".PNG", D3DXIFF_PNG},
                                           {".DDS", D3DXIFF_DDS}, {".PPM", D3DXIFF_PPM}, {".DIB", D3DXIFF_DIB}};
    const int formatCount = 7;
    int formatIndex = 0;
    for (formatIndex = 0; formatIndex < formatCount; ++formatIndex)
    {
        if (_stricmp(extension, formats[formatIndex].extension) == 0)
            break;
    }
    if (formatIndex >= formatCount)
    {
        _snprintf(text, sizeof(text), "couldnt find appropriate extension for %s", fileName);
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, 0x1214, "WARNING", text);
        return GR_GENERIC;
    }
    D3DDISPLAYMODE mode;
    HRESULT hr = m_D3D->GetAdapterDisplayMode(m_AdapterIndex, &mode);
    if (hr < 0)
    {
        FdumpHr("print_screen_get_display_mode: %s", hr, 0x121d);
        return (Genresult)(hr);
    }
    // D3D9: CreateImageSurface -> CreateOffscreenPlainSurface(D3DPOOL_SYSTEMMEM);
    // GetFrontBuffer(surf) -> GetFrontBufferData(swap chain 0, surf). Both want an A8R8G8B8
    // system-memory surface of the display-mode size, as in D3D8.
    IDirect3DSurface9* surface = nullptr;
    hr = m_Device->CreateOffscreenPlainSurface(mode.Width, mode.Height, D3DFMT_A8R8G8B8,
                                              D3DPOOL_SYSTEMMEM, &surface, nullptr);
    if (hr < 0)
    {
        FdumpHr("print_screen_create_copy: %s", hr, 0x1224);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    hr = m_Device->GetFrontBufferData(0, surface);
    if (hr < 0)
    {
        FdumpHr("print_screen_get_front_buffer: %s", hr, 0x1227);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    // Byte [+0x25D] == 0 (windowed) -> the source rect is the window's client area in
    // screen coordinates: SetRect from the mode size (+0x240/+0x244) with Hwnd_, or from
    // WindowX/Y/W/H with m_WindowOverride when that is set; then GetClientRect overwrites it and
    // MapWindowPoints(hwnd, 0, rect, 2) maps it. Fullscreen passes no rect.
    // (RP8 byte [+0x25D] = the fullscreen byte of m_ModeBlob[9]; +0x240/+0x244 = m_ModeBlob[2]/[3].)
    RECT clientRect;
    RECT* sourceRect = nullptr;
    const unsigned char* modeFlags = (const unsigned char*)(&m_ModeBlob[9]);
    if (modeFlags[1] == 0)
    {
        sourceRect = &clientRect;
        HWND window = nullptr;
        if (m_WindowOverride == nullptr)
        {
            window = m_Hwnd;
            SetRect(&clientRect, 0, 0, m_ModeBlob[2], m_ModeBlob[3]);
        }
        else
        {
            window = m_WindowOverride;
            SetRect(&clientRect, m_WindowX, m_WindowY, m_WindowX + m_WindowW, m_WindowY + m_WindowH);
        }
        GetClientRect(window, sourceRect);
        MapWindowPoints(window, nullptr, reinterpret_cast<POINT*>(sourceRect), 2);
    }
    hr = Rp9SaveSurfaceToFileA(fileName,
                               (D3DXIMAGE_FILEFORMAT)(formats[formatIndex].format),
                               surface, nullptr, sourceRect);
    if (hr < 0)
    {
        FdumpHr("print_screen_save_surface: %s", hr, 0x123b);
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return (Genresult)(hr);
    }
    if (surface != nullptr)
    {
        surface->Release();
        surface = nullptr;
    }
    return GR_OK;
}
namespace
{
    void InitTextureFileDesc(FileSystemDesc* desc, const char* name, const char* component)
    {
        desc->m_Size = offsetof(FileSystemDesc, m_MemBuffer);
        desc->m_ComponentName = component;
        desc->m_Implementation = nullptr;
        desc->m_Path = name;
        desc->m_Access = GENERIC_READ;
        desc->m_ShareMode = FILE_SHARE_READ;
        desc->m_Security = nullptr;
        desc->m_Creation = OPEN_EXISTING;
        desc->m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc->m_TemplateFile = nullptr;
        desc->m_Parent = nullptr;
        desc->m_Extra = 0;
        desc->m_FindHandle = 0xFFFFFFFF;
    }

    // The file mapping load_texture and load_cubemap open around the D3DX decode (the same
    // inlined sequence in both).
    struct Rp9TextureFileMap
    {
        IFileSystem* fileSystem;
        int handle;
        int mapping;
        unsigned long size;
        int view;
    };

    // -8 when the open fails, -6 when the mapping fails, 0 for a non-zero view (a zero view
    // keeps -1).
    HRESULT OpenTextureFileMap(Rp9TextureFileMap* map, const char* name)
    {
        map->handle = -1;
        map->size = 0;
        map->view = 0;
        FileSystemDesc desc;
        InitTextureFileDesc(&desc, name, "FileSystem");
        HRESULT hr = (HRESULT)(-1);
        map->handle = map->fileSystem->OpenByDesc(&desc);
        if (map->handle == -1)
            return (HRESULT)(-8);
        map->size = map->fileSystem->GetSize((unsigned long)(map->handle), 0);
        map->mapping = map->fileSystem->CreateMapping((unsigned long)(map->handle), 0, PAGE_READONLY, 0, 0, 0);
        if (map->mapping == -1)
            return (HRESULT)(-6);
        map->view = map->fileSystem->MapFileView((unsigned long)(map->mapping), FILE_MAP_READ, 0, 0, 0);
        if (map->view != 0)
            hr = 0;
        return hr;
    }

    void CloseTextureFileMap(Rp9TextureFileMap* map)
    {
        if (map->handle == -1)
            return;
        if (map->mapping != -1)
        {
            if (map->view != 0)
            {
                map->fileSystem->UnmapFileView((unsigned long)(map->view));
                map->view = 0;
            }
            map->fileSystem->CloseFile((unsigned long)(map->mapping));
        }
        map->fileSystem->CloseFile((unsigned long)(map->handle));
        map->handle = -1;
    }

    // Only for hr == -6; "<null>" stands in for a null name.
    void FdumpTextureMapping(const char* format, IFileSystem* fileSystem, const char* name, int line)
    {
        char text[0x2000];
        _snprintf(text, sizeof(text), format,
                  (unsigned int)((uintptr_t)(fileSystem)),
                  name != nullptr ? name : "<null>");
        text[sizeof(text) - 1] = '\0';
        Rp9Fdump(FDUMP_WARNING, line, "WARNING", text);
    }
}  // namespace

// RP8: FDirectX8::LoadTexture (D3DX 8.1 -> Rp9CreateTextureFromFileInMemory of Image.cpp)
// RP9-GAP: Image.cpp, not D3DX 8.1, decides the created format and mip chain for a file.
Genresult DACOM_API CDirectX9::LoadTexture(IFileSystem* fileSystem, const char* fileName,
                                           void** outHandle)
{
    // FUN_06d148d4 (interface this = object+0x18).
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1265, "WARNING", "load_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    // A smart pointer holds FileSystem for the whole call. There is no null check before
    // OpenByDesc.
    Rp9TextureFileMap map;
    map.fileSystem = fileSystem;
    if (fileSystem != nullptr)
        fileSystem->AddRef();
    HRESULT hr = OpenTextureFileMap(&map, fileName);
    if (hr < 0)
    {
        // Only the mapping failure is reported.
        if (hr == (HRESULT)(-6))
            FdumpTextureMapping("load_texture: couldnt create file mapping %x %s", fileSystem,
                                fileName, 0x1271);
    }
    else
    {
        // FUN_06d308fa = the statically linked D3DX 8.1 D3DXCreateTextureFromFileInMemory. RP9
        // calls Rp9CreateTextureFromFileInMemory (Image.cpp) with the same arguments.
        IDirect3DTexture9* texture = nullptr;
        hr = Rp9CreateTextureFromFileInMemory(m_Device,
                                              (const void*)(
                                                  (uintptr_t)(map.view)),
                                              map.size, &texture);
        if (hr < 0)
            FdumpHr("load_texture: %s", hr, 0x1278);
        if (hr >= 0)
        {
            // *OutHandle is written either way.
            Rp9TextureHandle* handle = nullptr;
            if (texture != nullptr)
            {
                handle = new Rp9TextureHandle;
                handle->texture = texture;
                handle->extra = 0;
            }
            *outHandle = handle;
        }
    }
    CloseTextureFileMap(&map);
    if (fileSystem != nullptr)
        fileSystem->Release();
    return (Genresult)(hr);
}
// RP8: FDirectX8::LoadSurfaceData (Rp9LoadSurfaceFromFileInMemory of Image.cpp, same arguments)
Genresult DACOM_API CDirectX9::LoadSurfaceData(void* handle, int level, unsigned int srcSize,
                                               const void* srcData)
{
    // FUN_06d1455e (interface this = object+0x18).
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1242, "WARNING",
                 "load_surface_from_file() called outside of device lifetime");
        return GR_GENERIC;
    }
    Rp9TextureHandle* wrapper = static_cast<Rp9TextureHandle*>(handle);
    if (wrapper == nullptr || wrapper->texture == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1249, "WARNING", "load_tga_surface_data: invalid texture\n");
        return GR_INVALID_PARMS;
    }
    IDirect3DSurface9* surface = nullptr;
    const HRESULT subHr = TextureGetSubSurface(wrapper, (UINT)(level), &surface);
    if (subHr < 0)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1250, "WARNING",
                 "load_tga_surface_data: invalid sub surface specified\n");
        if (surface != nullptr)
        {
            surface->Release();
            surface = nullptr;
        }
        return GR_INVALID_PARMS;
    }
    // FUN_06d2fcbf = the statically linked D3DX 8.1 D3DXLoadSurfaceFromFileInMemory.
    const HRESULT hr = Rp9LoadSurfaceFromFileInMemory(surface, nullptr, nullptr, srcData, srcSize,
                                                      nullptr, D3DX_FILTER_NONE, 0, nullptr);
    if (hr < 0)
        FdumpHr("load_surface_data: %s", hr, 0x125e);
    if (surface != nullptr)
    {
        surface->Release();
        surface = nullptr;
    }
    return (Genresult)(hr);
}
// RP8: FDirectX8::GetImageInfo (the image info record has the D3DX8 layout; asserted at the top)
Genresult DACOM_API CDirectX9::GetImageInfo(_D3DXIMAGE_INFO* info, unsigned int srcSize,
                                            const void* srcData)
{
    // FUN_06d152e4 (interface this = object+0x18): FUN_06d2f6b6 = the statically linked D3DX
    // 8.1 D3DXGetImageInfoFromFileInMemory. Without a device it reports the load_texture text.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x12ac, "WARNING", "load_texture() called outside of device lifetime");
        return GR_GENERIC;
    }
    return (Genresult)(Rp9GetImageInfoFromMemory(srcData, srcSize, info));
}
// RP8: FDirectX8::LoadCubemap (Rp9CreateCubeTextureFromFileInMemory of Image.cpp)
Genresult DACOM_API CDirectX9::LoadCubemap(IFileSystem* fileSystem, const char* fileName,
                                           void** outHandle)
{
    // FUN_06d14dd7 (interface this = object+0x18): load_texture's body with the
    // cube-map ability gate, its own texts/lines, the cube D3DX entry and handle tag 1.
    if (m_Device == nullptr)
    {
        Rp9Fdump(FDUMP_WARNING, 0x1286, "WARNING", "load_cubemap() called outside of device lifetime");
        return GR_GENERIC;
    }
    // TEXTURE_CUBEMAPS (object+0x41C) off -> -7 before the FileSystem is touched.
    HRESULT hr = (HRESULT)(-7);
    if (m_Ability[Render::DEVICE_ABILITY_TEXTURE_CUBEMAPS] == 0)
        return (Genresult)(hr);
    Rp9TextureFileMap map;
    map.fileSystem = fileSystem;
    if (fileSystem != nullptr)
        fileSystem->AddRef();
    hr = OpenTextureFileMap(&map, fileName);
    if (hr < 0)
    {
        // The retail text for the cube path is spelled "maopping".
        if (hr == (HRESULT)(-6))
            FdumpTextureMapping("load_texture: couldnt create file maopping %x %s", fileSystem,
                                fileName, 0x1296);
    }
    else
    {
        // FUN_06d3092a = the statically linked D3DX 8.1 D3DXCreateCubeTextureFromFileInMemory.
        IDirect3DCubeTexture9* cubeTexture = nullptr;
        hr = Rp9CreateCubeTextureFromFileInMemory(m_Device,
                                                  (const void*)(
                                                      (uintptr_t)(map.view)),
                                                  map.size, &cubeTexture);
        if (hr < 0)
            FdumpHr("load_texture: %s", hr, 0x129d);
        if (hr >= 0)
        {
            // Handle tag 1 marks a cube texture.
            Rp9TextureHandle* handle = nullptr;
            if (cubeTexture != nullptr)
            {
                handle = new Rp9TextureHandle;
                handle->cubeTexture = cubeTexture;
                handle->extra = 1;
            }
            *outHandle = handle;
        }
    }
    CloseTextureFileMap(&map);
    if (fileSystem != nullptr)
        fileSystem->Release();
    return (Genresult)(hr);
}

// RP8: DllMain (registers "g_DirectX9" with RP8's priority 0x40000000)
BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;
    DisableThreadLibraryCalls(module);
    ICOManager* dacom = DACOM_Acquire();
    if (dacom == nullptr)
        return TRUE;
    g_Factory = new (std::nothrow) CRp9Factory();
    if (g_Factory == nullptr)
        return TRUE;
    dacom->RegisterComponent(g_Factory, g_Rp9ComponentName,
                             (void*)(RP9_REGISTER_PRIORITY));
    g_Factory->Release();
    return TRUE;
}

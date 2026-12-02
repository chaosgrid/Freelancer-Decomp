// Shared helpers of the effects module: name CRC, FDUMP reporting, the appearance particle
// pools (allocate, free, emit, integrate), the particle vertex buffer and draw context (begin,
// submit quads, flush batches), and the ALE readers for ramps, properties and node links.
// Declared in alchemy_common.h.
//
// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp, Src\Alchemy\g_FXNodeLibrary.cpp and
// Src\ALIL\ImpFxDrawContext.cpp.

#include "alchemy_common.h"
#include "bit_cast.h"
#include "common_misc.h"
#include "msvcrt_compat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

// CGenericFXObjectBase's definition, for IntegratePool / ApplyFieldsToPool (its friends);
// included here rather than in alchemy_common.h to avoid an include cycle.
#include "alchemy_genericfx.h"
#include "alchemy_appearances.h" // ParticleAppRecord (the g_PoolParticle record)

// The concrete ramp classes the node-lib readers construct with `new`, as retail does
// (FUN_06229eb0 / FUN_06229f00 children, the FUN_06227c70 IAnimatedSingle children).
#include "alchemy_ramp.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <intrin.h>
#include <xmmintrin.h>

// alchemy.dll shared helpers, and the definitions of the globals declared in
// alchemy_common.h.
namespace AlchemyImpl
{
    const Genresult GR_ALE_LOAD_FAIL = (Genresult)0xFFFFFFFA;
    const Genresult GR_ALE_CREATE_FAIL = (Genresult)0xFFFFFFF8;
    const void* g_RegisterPriority = reinterpret_cast<void*>(0x80000000);

    const char g_ALENodeName[] = "ALEffectLib";
    const char g_NodeLibName[] = "AlchemyNodeLibrary";
    const char g_FXNodeFactory[] = "FxNode";
    const char g_ColideTypo[] = "FxColideField";
    const char g_CollideFixed[] = "FxCollideField";
    const unsigned long NODE_PARENT_ROOT = 0x8000;
    const char g_ALELeaveNode[] = "..";
    const char g_ALEFileSystemName[] = "FileSystem";
    const unsigned long ALE_DESC_SIZE = 0x34;
    const unsigned long ALE_ACCESS_READ = GENERIC_READ;
    const unsigned long ALE_ACCESS_WRITE = GENERIC_READ | GENERIC_WRITE;
    const unsigned long ALE_SHARE_READ = FILE_SHARE_READ;
    const unsigned long ALE_OPEN_EXISTING = OPEN_EXISTING;
    const unsigned long ALE_CREATE_ALWAYS = CREATE_ALWAYS;
    const unsigned long ALE_FILE_FLAGS = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    const unsigned long ALE_VERSION10_BITS = 0x3F800000; // 1.0f DAT_0624bac4
    const unsigned long ALE_VERSION11_BITS = 0x3F8CCCCD; // 1.1f
    // FUN_0623ef70 / IAlchemy+0x14 / DAT_06256d68: same 256-dword table as
    // dacom.dll DAT_065b8530 (NOT IEEE poly 0xEDB88320). Case-preserving —
    // unlike DACOM_CRC::GetCRC32 which lowercases. VisEffect effect_crc and
    // InsertArchetype keys are this hash of the ALE effect name.
    static const unsigned long g_AlchemyCRC32Table[256] = {
        0x00000000u, 0x09073096u, 0x120E612Cu, 0x1B0951BAu, 0xFF6DC419, 0xF66AF48F, 0xED63A535, 0xE46495A3,
        0xFEDB8832, 0xF7DCB8A4, 0xECD5E91E, 0xE5D2D988, 0x01B64C2Bu, 0x08B17CBDu, 0x13B82D07u, 0x1ABF1D91u,
        0xFDB71064, 0xF4B020F2, 0xEFB97148, 0xE6BE41DE, 0x02DAD47Du, 0x0BDDE4EBu, 0x10D4B551u, 0x19D385C7u,
        0x036C9856u, 0x0A6BA8C0u, 0x1162F97Au, 0x1865C9ECu, 0xFC015C4F, 0xF5066CD9, 0xEE0F3D63, 0xE7080DF5,
        0xFB6E20C8, 0xF269105E, 0xE96041E4, 0xE0677172, 0x0403E4D1u, 0x0D04D447u, 0x160D85FDu, 0x1F0AB56Bu,
        0x05B5A8FAu, 0x0CB2986Cu, 0x17BBC9D6u, 0x1EBCF940u, 0xFAD86CE3, 0xF3DF5C75, 0xE8D60DCF, 0xE1D13D59,
        0x06D930ACu, 0x0FDE003Au, 0x14D75180u, 0x1DD06116u, 0xF9B4F4B5, 0xF0B3C423, 0xEBBA9599, 0xE2BDA50F,
        0xF802B89E, 0xF1058808, 0xEA0CD9B2, 0xE30BE924, 0x076F7C87u, 0x0E684C11u, 0x15611DABu, 0x1C662D3Du,
        0xF6DC4190, 0xFFDB7106, 0xE4D220BC, 0xEDD5102A, 0x09B18589u, 0x00B6B51Fu, 0x1BBFE4A5u, 0x12B8D433u,
        0x0807C9A2u, 0x0100F934u, 0x1A09A88Eu, 0x130E9818u, 0xF76A0DBB, 0xFE6D3D2D, 0xE5646C97, 0xEC635C01,
        0x0B6B51F4u, 0x026C6162u, 0x196530D8u, 0x1062004Eu, 0xF40695ED, 0xFD01A57B, 0xE608F4C1, 0xEF0FC457,
        0xF5B0D9C6, 0xFCB7E950, 0xE7BEB8EA, 0xEEB9887C, 0x0ADD1DDFu, 0x03DA2D49u, 0x18D37CF3u, 0x11D44C65u,
        0x0DB26158u, 0x04B551CEu, 0x1FBC0074u, 0x16BB30E2u, 0xF2DFA541, 0xFBD895D7, 0xE0D1C46D, 0xE9D6F4FB,
        0xF369E96A, 0xFA6ED9FC, 0xE1678846, 0xE860B8D0, 0x0C042D73u, 0x05031DE5u, 0x1E0A4C5Fu, 0x170D7CC9u,
        0xF005713C, 0xF90241AA, 0xE20B1010, 0xEB0C2086, 0x0F68B525u, 0x066F85B3u, 0x1D66D409u, 0x1461E49Fu,
        0x0EDEF90Eu, 0x07D9C998u, 0x1CD09822u, 0x15D7A8B4u, 0xF1B33D17, 0xF8B40D81, 0xE3BD5C3B, 0xEABA6CAD,
        0xEDB88320, 0xE4BFB3B6, 0xFFB6E20C, 0xF6B1D29A, 0x12D54739u, 0x1BD277AFu, 0x00DB2615u, 0x09DC1683u,
        0x13630B12u, 0x1A643B84u, 0x016D6A3Eu, 0x086A5AA8u, 0xEC0ECF0B, 0xE509FF9D, 0xFE00AE27, 0xF7079EB1,
        0x100F9344u, 0x1908A3D2u, 0x0201F268u, 0x0B06C2FEu, 0xEF62575D, 0xE66567CB, 0xFD6C3671, 0xF46B06E7,
        0xEED41B76, 0xE7D32BE0, 0xFCDA7A5A, 0xF5DD4ACC, 0x11B9DF6Fu, 0x18BEEFF9u, 0x03B7BE43u, 0x0AB08ED5u,
        0x16D6A3E8u, 0x1FD1937Eu, 0x04D8C2C4u, 0x0DDFF252u, 0xE9BB67F1, 0xE0BC5767, 0xFBB506DD, 0xF2B2364B,
        0xE80D2BDA, 0xE10A1B4C, 0xFA034AF6, 0xF3047A60, 0x1760EFC3u, 0x1E67DF55u, 0x056E8EEFu, 0x0C69BE79u,
        0xEB61B38C, 0xE266831A, 0xF96FD2A0, 0xF068E236, 0x140C7795u, 0x1D0B4703u, 0x060216B9u, 0x0F05262Fu,
        0x15BA3BBEu, 0x1CBD0B28u, 0x07B45A92u, 0x0EB36A04u, 0xEAD7FFA7, 0xE3D0CF31, 0xF8D99E8B, 0xF1DEAE1D,
        0x1B64C2B0u, 0x1263F226u, 0x096AA39Cu, 0x006D930Au, 0xE40906A9, 0xED0E363F, 0xF6076785, 0xFF005713,
        0xE5BF4A82, 0xECB87A14, 0xF7B12BAE, 0xFEB61B38, 0x1AD28E9Bu, 0x13D5BE0Du, 0x08DCEFB7u, 0x01DBDF21u,
        0xE6D3D2D4, 0xEFD4E242, 0xF4DDB3F8, 0xFDDA836E, 0x19BE16CDu, 0x10B9265Bu, 0x0BB077E1u, 0x02B74777u,
        0x18085AE6u, 0x110F6A70u, 0x0A063BCAu, 0x03010B5Cu, 0xE7659EFF, 0xEE62AE69, 0xF56BFFD3, 0xFC6CCF45,
        0xE00AE278, 0xE90DD2EE, 0xF2048354, 0xFB03B3C2, 0x1F672661u, 0x166016F7u, 0x0D69474Du, 0x046E77DBu,
        0x1ED16A4Au, 0x17D65ADCu, 0x0CDF0B66u, 0x05D83BF0u, 0xE1BCAE53, 0xE8BB9EC5, 0xF3B2CF7F, 0xFAB5FFE9,
        0x1DBDF21Cu, 0x14BAC28Au, 0x0FB39330u, 0x06B4A3A6u, 0xE2D03605, 0xEBD70693, 0xF0DE5729, 0xF9D967BF,
        0xE3667A2E, 0xEA614AB8, 0xF1681B02, 0xF86F2B94, 0x1C0BBE37u, 0x150C8EA1u, 0x0E05DF1Bu, 0x0702EF8Du,
    };

    // Kept for any reader of g_CRC32Table / g_CRC32Ready (alchemy_common.h).
    unsigned long g_CRC32Table[256];
    unsigned char g_CRC32Ready = 0;
    char g_ResolvedName[0x100];
    char g_NodeLibraryResolvedName[0x100];
    char g_EffectResolvedName[0x100];

    void EnsureCRC32Table()
    {
        if (g_CRC32Ready != 0)
            return;
        for (unsigned long index = 0; index < 256; ++index)
            g_CRC32Table[index] = g_AlchemyCRC32Table[index];
        g_CRC32Ready = 1;
    }

    unsigned long HashNameCRC(const char* name)
    {
        // FUN_0623ef70: init 0xFFFFFFFF, table DAT_06256d68, final ~Crc. No lowercase.
        if (name == nullptr)
            return 0;
        EnsureCRC32Table();
        unsigned long crc = 0xFFFFFFFF;
        const unsigned char* bytes = reinterpret_cast<const unsigned char*>(name);
        while (*bytes != 0)
        {
            const unsigned long mix = (unsigned long)(*bytes) ^ (crc & 0xFF);
            crc = (crc >> 8) ^ g_CRC32Table[mix];
            bytes += 1;
        }
        return ~crc;
    }

    // The eleven raw slot calls left in this module all reach interfaces this port does not
    // own, and not one of them is a node: ICamera (+0x0C/+0x10/+0x40) is Common.dll's and only
    // forward-declared here, the animation object (+0x20/+0x2C) is DALib's, and the "Extra2"
    // pose pair (+0x0C/+0x10) belongs to a mesh object whose interface has not been recovered.
    // TODO: each needs its owner to publish, in the sense of docs/cross_dll_protocol.md.

    void CopyCString(char* dest, unsigned long destChars, const char* src)
    {
        if (dest == nullptr || destChars == 0)
            return;
        dest[0] = 0;
        if (src == nullptr)
            return;
        unsigned long index = 0;
        while (index + 1 < destChars && src[index] != 0)
        {
            dest[index] = src[index];
            index += 1;
        }
        dest[index] = 0;
    }

    void FixColideFieldAlias(char* name)
    {
        if (name == nullptr)
            return;
        const char* typo = g_ColideTypo;
        unsigned long index = 0;
        while (typo[index] != 0)
        {
            if (name[index] != typo[index])
                return;
            index += 1;
        }
        if (name[index] != 0)
            return;
        CopyCString(name, ALE_NAME_MAX, g_CollideFixed);
    }

    const char g_AlchemySection[] = "Alchemy";
    // FUN_062013f0 / LAB_06201330 FDUMP — EXE/alchemy.dll exact bytes.
    const char g_AlchemyCppPath[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\Alchemy.cpp";
    const char g_FdumpErrorFmt[] = "%s(%d) : ERROR:General:%s";
    const char g_FdumpWarningFmt[] = "%s(%d) : WARNING:General:%s";
    const char g_MsgAcquirePipeline[] = "Alchemy: init: unable to acquire IID_IRenderPipeline";
    const char g_MsgAcquireTexLib[] = "Alchemy: init: unable to acquire IID_ITextureLibrary";
    const char g_MsgAcquireVB[] = "Alchemy: init: unable to acquire IID_IRPVertexBuffer";
    const char g_MsgAcquireIB[] = "Alchemy: init: unable to acquire IID_IRPIndexBuffer";
    const char g_MsgAcquireDraw[] = "Alchemy: init: unable to acquire IID_IRPDraw";
    const char g_MsgCreateVB[] = "Alchemy unable to create Vertex Buffer.  Effects will not work";
    const char g_MsgDrawWithoutBegin[] =
        "You must call begin_draw method before call any draw method of Alchemy.\n";
    const char g_MsgBeginWithoutEnd[] =
        "You must call end_draw method before call beging_draw method.\n";
    const char g_MsgEndWithoutBegin[] =
        "You must call begin_draw method before call end_draw method.\n";
    const unsigned int ALCHEMY_VB_FVF = D3DFVF_XYZ | D3DFVF_DIFFUSE | D3DFVF_TEX1;
    const unsigned long ALCHEMY_VERTEX_STRIDE = 0x18; // FUN_06208aa0 pointer += 0x18
    const unsigned long BATCH_LIST_COUNT = 4; // DAT_062578b4 .. DAT_062578e4 stride 0xC
    const char g_DrawContextCpp[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\ALIL\\ImpFxDrawContext.cpp";
    const char g_MsgEndBeforeBegin[] = "End() called before Begin()\n";
    const char g_MsgMoreVerts[] =
        "MORE vertices submitted to vertex buffer, than requested at lock";
    const char g_MsgMoreIndices[] =
        "MORE indices submitted to vertex buffer, than requested at lock";
    // FUN_06240f50 0x76/0x7d — DynamicVB/IB capacity pre-checks in Begin().
    // Retail's own text names both overflow cases "vertices" (copy-paste in
    // the retail message table itself); kept byte-accurate.
    const char g_MsgMaxVerticesExceeded[] =
        "Max Vertices exceeded\n  (%d) vertices requested from DynamicVB of size %d\n";
    const char g_MsgMaxIndicesExceeded[] =
        "Max Indices exceeded\n  (%d) vertices requested from DynamicVB of size %d\n";
    const char g_MsgEndBeforeDraw[] =
        "ALDrawContext::End() must be called before ALDrawContext::Draw()";
    const unsigned long ASSOC_EMITTER_APPEARANCE = 1;
    const unsigned long ASSOC_APPEARANCE_FIELD = 2;

    // FUN_06203c20 / FUN_06203480 defaults when the key or parser is missing.
    const unsigned long DEFAULT_POOL_SIZE = 1000;
    const unsigned long DEFAULT_USE_MATERIAL_BATCHER = 1;

    // FUN_0623ebc0 element sizes (third arg) per appearance pool.
    const unsigned long STRIDE_BASIC = 0x30;
    const unsigned long STRIDE_PARTICLE = 0x74;
    const unsigned long STRIDE_RECT = 0x30;
    const unsigned long STRIDE_PERP = 0x3C;
    const unsigned long STRIDE_MESH = 0x34;
    const unsigned long STRIDE_ORIENTED = 0x30;
    const unsigned long STRIDE_DUST = 0x3C;
    const unsigned long STRIDE_BEAM = 0x34;

    const char g_CharsetValue[] = "0123456789truefalsynoxTRUEFALSYNOX+-";
    const char g_CharsetDigits[] = "0123456789+-";

    // Retail loads DACOM's FDUMP pointer and calls through it with no null test (e.g.
    // 0x06201511: MOV EAX,[->FDUMP]; CALL [EAX]); ours is statically initialised to
    // DefaultFdump (dacom.cpp), so the port calls it unconditionally too.
    void FdumpAlchemyError(int line, const char* message)
    {
        g_Fdump(FDUMP_ERROR, g_FdumpErrorFmt, g_AlchemyCppPath, line, message);
    }

    void FdumpAlchemyWarning(int line, const char* message)
    {
        g_Fdump(FDUMP_WARNING, g_FdumpWarningFmt, g_AlchemyCppPath, line, message);
    }

    void FdumpDrawContextError(int line, const char* message)
    {
        g_Fdump(FDUMP_ERROR, g_FdumpErrorFmt, g_DrawContextCpp, line, message);
    }

    // Callers pass g_Specs[] names and string literals only, so there is no null case.
    bool NameEqual(const char* left, const char* right)
    {
        return std::strcmp(left, right) == 0;
    }

    // FUN_06227710 0x0622775e..0x0622776d: the found entry's prototype (+0x10) is called
    // through its outer +0x0C -- the class's clone (IGenericFx::CloneNode) -- with Out, no
    // QueryInterface, and that result is returned as is.
    Genresult InstantiateFromNodeLibPrototype(IDAComponent* prototype, IDAComponent** out)
    {
        return AsFXNode(prototype)->CloneNode(out);
    }


    AlchemyDefaults g_Defaults = {DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  DEFAULT_POOL_SIZE,
                                  0}; // retail: off; SpaceEffectsDrawFrame sets it from BATCH_PARTICLES

    AppearancePool g_PoolBasic = {};
    AppearancePool g_PoolParticle = {};
    AppearancePool g_PoolRect = {};
    AppearancePool g_PoolPerp = {};
    AppearancePool g_PoolMesh = {};
    AppearancePool g_PoolOriented = {};
    AppearancePool g_PoolDust = {};
    AppearancePool g_PoolBeam = {};

    unsigned long g_MaxVertices = 4096; // FUN_06202260 / DAT_06255064
    unsigned long g_MaxIndices = 8192;  // FUN_06202270 / DAT_06255068
    unsigned long g_DrawMaxVertices = 0; // DAT_06257bd8
    unsigned long g_DrawMaxIndices = 0;  // DAT_06257bdc

    bool g_InDraw = false;              // DAT_06257918
    IAlchemy* g_EffectAlchemy = nullptr;             // DAT_06257a3c
    IFxNodeLibrary* g_EffectNodeLibrary = nullptr;    // DAT_06257a38
    // DAT_06257b9c: IFxRuntime +0x24 LAB_0623b6a0 store / +0x28 LAB_0623b740 get+AddRef.
    // Client FUN_004f70d0 writes DAT_00674cdc = FUN_004f67e0 (8-byte, vtable 005d98bc).
    // Not IEngine. Mesh Extra2 is the OUT of factory+0x0C = FUN_004f6810, not this pointer.
    IFxMeshFactory* g_FXMeshFactory = nullptr;
    IAlchemy* g_RuntimeAlchemy = nullptr;       // DAT_06257b98
    void* g_RuntimeUnknown = nullptr;       // DAT_06257b94
    IFxEffectLibrary* g_RuntimeEffectLibrary = nullptr; // DAT_06257b90
    CI3DMathEngine* g_G3DMath = nullptr;    // DAT_06257a6c via FUN_0623e830
    IDAComponent* g_RootNode = nullptr;  // DAT_062578b0 — GetRootNode / Detach root
    IDAComponent* g_PipelineOuter = nullptr;   // DAT_0625790c desc+8
    IRenderPipeline* g_RenderPipeline = nullptr;  // DAT_06257bc0
    ITextureLibrary2* g_TextureLibrary = nullptr;  // DAT_06257bbc
    IRPVertexBuffer* g_RpVertexBuffer = nullptr;  // DAT_06257bc4
    IRPIndexBuffer* g_RpIndexBuffer = nullptr;   // DAT_06257bc8
    IRPDraw* g_RpDraw = nullptr;          // DAT_06257bcc
    void* g_VBHandle = nullptr;                // DAT_0625791c
    void* g_IBHandle = nullptr;
    // DAT_06257908: the camera, stored from IAlchemy::DrawNodes's first argument
    // (LAB_06201910) before the node walk. Retail dereferences it as a COM object
    // (vt+0xc position, +0x10, +0x40; see DrawCameraFromCookie), e.g. in the dust fade
    // (FUN_0620fcb0) and rect's camera-facing axis (FUN_06238a70). Kept as an integer;
    // the pointer round-trips on the Win32 target.
    unsigned long g_DrawCookie = 0;            // DAT_06257908
    unsigned long g_DrawCounters[9] = {};      // DAT_062578e4
    unsigned char g_DrawFlagA = 1;             // DAT_06255060
    unsigned char g_DrawFlagB = 1;             // DAT_06255061


    BatchList g_BatchLists[BATCH_LIST_COUNT] = {};


    // Zero-initialised .data, then FUN_06240f40 from the __xc table (0x06204ec5 beam,
    // 0x0620f5d5 dust, 0x06215d55 basic, 0x0622bb95 oriented, 0x062329d5 perp, 0x06238025
    // rect) zeroes +8 / +0xa / +0xc again -- no observable difference on zeroed storage.
    AlDrawContext g_BeamDrawContext = {};     // DAT_0625792c
    AlDrawContext g_DustDrawContext = {};     // DAT_0625797c
    AlDrawContext g_BasicDrawContext = {};    // DAT_062579dc
    AlDrawContext g_OrientedDrawContext = {}; // DAT_06257a74
    AlDrawContext g_PerpDrawContext = {};     // DAT_06257aec
    AlDrawContext g_RectDrawContext = {};     // DAT_06257b40
    void* g_DrawVBHandle = nullptr;            // DAT_06257bd4


    // Field descriptor ramp defaults, from the descriptor builders and named by each
    // field's inner ramp getter:
    //   gravity 0x06223408: inner +0x4c = 9.8 (0x411ccccd), GravityField_Gravity
    //     0xE02B8BD4 (getter LAB_06223310);
    //   air 0x062140c2 / 0x062140f6: +0x4c = 1.0 AirField_Approach 0x10423CEB,
    //     +0x50 = 1.0 AirField_Magnitude 0xE5E3524C (getter LAB_06213fd0).
    const float DEFAULT_GRAVITY = 9.8f;
    const float DEFAULT_AIR_APPROACH = 1.0f;
    const float DEFAULT_AIR_MAGNITUDE = 1.0f;
    // Radial FUN_06235f50 (three FxAnimatedSingleRamps, FUN_06206ce0 + FUN_06209ad0),
    // named by the property table .data 0x062569c8: +0x4c RadialField_Magnitude 10.0,
    // +0x50 RadialField_Approach 0.3, +0x54 RadialField_Radius 50.0.
    const float DEFAULT_RADIAL_MAGNITUDE = 10.0f;
    const float DEFAULT_RADIAL_APPROACH = 0.3f;
    const float DEFAULT_RADIAL_RADIUS = 50.0f;
    // Turbulence 0x0623d547: +0x4c TurbulenceField_Approach 1.0 (0x1B970B9A), +0x50
    // TurbulenceField_Magnitude 10.0 (0x1CEAC6D1) (getter LAB_0623d470, property table
    // .data 0x06256ccc).
    const float DEFAULT_TURBULENCE_APPROACH = 1.0f;
    const float DEFAULT_TURBULENCE_MAGNITUDE = 10.0f;
    // Collide FUN_06219a30: reflect 0x3f333333 = 0.7f (.text:06219aec); +0x50
    // CollideField_Width and +0x54 CollideField_Height 10.0 (0x06219b92, 0x06219c38).
    const float DEFAULT_COLLIDE_REFLECT = 0.7f;
    const float DEFAULT_COLLIDE_WIDTH = 10.0f;
    const float DEFAULT_COLLIDE_HEIGHT = 10.0f;
    // FUN_0623f1f0's state (DAT_06257bac) and call counter (DAT_06257bb0).
    unsigned long g_AlchemyRandState = 0;
    unsigned long g_AlchemyRandCounter = 0;
    // DAT_0624bc98 (0x3b808081 = 1/255).
    const float ALCHEMY_RAND_SCALE = 0.003921568859368563f;

    void UnlinkPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node)
    {
        PoolLink* prev = node->prev;
        PoolLink* next = node->next;
        if (prev != nullptr)
            prev->next = next;
        else
            *head = next;
        if (next != nullptr)
            next->prev = prev;
        else
            *tail = prev;
        node->next = nullptr;
        node->prev = nullptr;
    }

    void AppendPoolNode(PoolLink** head, PoolLink** tail, PoolLink* node)
    {
        node->next = nullptr;
        node->prev = *tail;
        if (*tail != nullptr)
            (*tail)->next = node;
        else
            *head = node;
        *tail = node;
    }

    // As UnlinkPoolNode/AppendPoolNode, on PooledParticle's own Next/Prev (the per-node
    // particle list).
    void UnlinkParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        PooledParticle* prev = node->prev;
        PooledParticle* next = node->next;
        if (prev != nullptr)
            prev->next = next;
        else
            *head = next;
        if (next != nullptr)
            next->prev = prev;
        else
            *tail = prev;
        node->next = nullptr;
        node->prev = nullptr;
    }

    void AppendParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        node->next = nullptr;
        node->prev = *tail;
        if (*tail != nullptr)
            (*tail)->next = node;
        else
            *head = node;
        *tail = node;
    }

    // The link-in half of FUN_0620be90 (0x0620bee4..0x0620bf04): Prev = 0,
    // Next = head, old head's Prev = node, head = node, and tail = node when the
    // tail was empty. The beam spawn prepends; everything else appends.
    void PrependParticleNode(PooledParticle** head, PooledParticle** tail, PooledParticle* node)
    {
        node->prev = nullptr;
        node->next = *head;
        if (*head != nullptr)
            (*head)->prev = node;
        PooledParticle* oldTail = *tail;
        *head = node;
        if (oldTail == nullptr)
            *tail = node;
    }

    void ResetAppearancePoolLists(AppearancePool* pool)
    {
        pool->freeCount = 0;
        pool->usedHead = nullptr;
        pool->usedTail = nullptr;
        pool->freeHead = nullptr;
        pool->freeTail = nullptr;
    }

    void ReleaseComPtr(IDAComponent** slot);

    void FreeAppearancePool(AppearancePool* pool)
    {
        if (pool == nullptr)
            return;
        // FUN_0623eb40 (and the same prologue of FUN_0623ebc0): unlink every node of the
        // used (+0x14/+0x18) and free (+0x1c/+0x20) chains, free the item and node buffers,
        // zero the counters. No COM release of any live item -- the per-item teardown
        // (IFxMesh slot 7, the particle record's child effects) belongs to the erasers.
        // On the perp/dust pools +0x30 is a float triple, not a COM pointer.
        ::operator delete(pool->items);
        ::operator delete(pool->freeNodes);
        pool->items = nullptr;
        pool->freeNodes = nullptr;
        pool->stride = 0;
        pool->capacity = 0;
        ResetAppearancePoolLists(pool);
    }

    AppearancePool* PoolForAppearanceFactory(const char* factory)
    {
        if (factory == nullptr)
            return nullptr;
        if (_stricmp(factory, "FxBasicAppearance") == 0)
            return &g_PoolBasic;
        if (_stricmp(factory, "FxParticleAppearance") == 0)
            return &g_PoolParticle;
        if (_stricmp(factory, "FxRectAppearance") == 0)
            return &g_PoolRect;
        if (_stricmp(factory, "FxPerpAppearance") == 0)
            return &g_PoolPerp;
        if (_stricmp(factory, "FxMeshAppearance") == 0)
            return &g_PoolMesh;
        if (_stricmp(factory, "FxOrientedAppearance") == 0)
            return &g_PoolOriented;
        if (_stricmp(factory, "FLDustAppearance") == 0)
            return &g_PoolDust;
        if (_stricmp(factory, "FLBeamAppearance") == 0)
            return &g_PoolBeam;
        return nullptr;
    }

    void* AllocPoolItem(AppearancePool* pool);
    void FreePoolItem(AppearancePool* pool, void* item);

    // FUN_062257b0 thiscall RET 4: *slot = value; if value: AddRef (+4). No QI,
    // no Release of the previous pointer (listing 062257b0–062257c6).
    IDAComponent** AssignComPtr(IDAComponent** slot, IDAComponent* value)
    {
        *slot = value;
        if (value != nullptr)
            value->AddRef();
        return slot;
    }

    // FUN_062257d0 thiscall RET 0: if *slot: Release (+8); *slot = 0.
    // XREF unwind 06248e06 / 06248e11 / 06248ed6 / 06248f06 and item+0x30.
    void ReleaseComPtr(IDAComponent** slot)
    {
        if (*slot == nullptr)
            return;
        (*slot)->Release();
        *slot = nullptr;
    }

    PooledParticle* ParticleFromUsedLink(AppearancePool* pool, PoolLink* link)
    {
        if (pool == nullptr || link == nullptr || pool->items == nullptr ||
            pool->freeNodes == nullptr || pool->stride < 0x30)
            return nullptr;
        const unsigned long index = (unsigned long)(link - pool->freeNodes);
        if (index >= pool->capacity)
            return nullptr;
        return reinterpret_cast<PooledParticle*>(static_cast<unsigned char*>(pool->items) +
                                                  index * pool->stride);
    }

    // FUN_0620be90 / FUN_06215f40: AllocPoolItem + 6 floats + 1/duration. Not poolSize loop.
    void* EmitOneParticle(AppearancePool* pool, CGenericFXObjectBase* appearance, const float* six, float age,
                          float duration)
    {
        if (pool == nullptr || six == nullptr || duration == 0.0f)
            return nullptr;
        unsigned char* item = static_cast<unsigned char*>(AllocPoolItem(pool));
        if (item == nullptr)
            return nullptr;
        PooledParticle* particle = reinterpret_cast<PooledParticle*>(item);
        particle->appearance = appearance;
        particle->pos = {six[0], six[1], six[2]};
        particle->vel = {six[3], six[4], six[5]};
        particle->age = age;
        particle->duration = duration;
        particle->invDuration = 1.0f / duration;
        // Mesh particles never come through here: CFXMeshAppearance overrides EmitOne with
        // FUN_06224c20 (alchemy_appearances.cpp), which asks the mesh factory and fills
        // Extra2 +0x30 itself. Particle (0x74) records never come through here either:
        // CFXParticleAppearance::SpawnParticle (FUN_0622f6a0) allocates and fills them itself.
        //
        // Perp and dust (stride 0x3C, STRIDE_DUST == STRIDE_PERP) keep three floats at
        // +0x30 (perp's persisted billboard axis, FUN_06233330; dust's previous
        // view-space position), not a COM pointer, so they are zeroed instead -- pool
        // storage is a raw new[], and the first frame reads them.
        if (pool->stride == STRIDE_PERP)
        {
            Vector* axis = &reinterpret_cast<PooledPerpParticle*>(item)->axis;
            *axis = {0.0f, 0.0f, 0.0f};
        }
        else if (pool->stride >= 0x34)
            AssignComPtr(&reinterpret_cast<PooledBeamParticle*>(item)->Field_0x30, nullptr);
        return particle;
    }

    // FUN_06206c70: identity 3x3 at [0,4,8]=1. FUN_0622ff00 then copies pos
    // to translation and, if extra+0x6c != 0, calls extra+0x0C. flags&1 quat
    // from vel is leftover (long acos/sincos). Mesh 0x34 has no extra+0x6c.
    void FillIdentity3X3(Matrix* out)
    {
        if (out == nullptr)
            return;
        MatrixSetIdentity(*out);
    }

    // The lerp every retail field Apply inlines (e.g. radial 0x062366c8): one rounding
    // per axis, at the float store. Callers never pass null.
    void LerpVel3(float* vel, const float* target, float alpha)
    {
        LerpVel3(vel, (double)target[0], target[1], target[2], alpha);
    }

    // The same lerp when the x target never left the FPU (radial 0x062366a9 / turbulence
    // 0x0623e427): x stays double; y and z were rounded to float.
    void LerpVel3(float* vel, double targetX, float targetY, float targetZ, float alpha)
    {
        vel[0] = (float)((targetX - vel[0]) * alpha + vel[0]);
        vel[1] = (float)(((double)targetY - vel[1]) * alpha + vel[1]);
        vel[2] = (float)(((double)targetZ - vel[2]) * alpha + vel[2]);
    }


    // FUN_0623f1f0: the module's shift-register generator. State S = DAT_06257bac,
    // call counter C = DAT_06257bb0 (both 0 at load).
    //   Mixed = ((S & 0xff) << 8) ^ (S & 0xff00) | ((C ^ S) & 0xff)
    //   Bit   = ((S >> 14) & 1) ^ (S & 1);  C += 1
    //   S     = Bit + Mixed * 2
    //   return ((S & 0xff) ^ ((S >> 8) & 0xff)) * DAT_0624bc98 (1/255), in [0, 1].
    // The product (0x0623f250) is left unrounded on the x87 stack, so it is returned as
    // double; an 8-bit integer times a 24-bit mantissa is exact in double.
    double AlchemyRand01()
    {
        const unsigned long state = g_AlchemyRandState;
        unsigned long mixed = ((state & 0xFF) << 8) ^ (state & 0xFF00);
        mixed |= (g_AlchemyRandCounter ^ state) & 0xFF;
        const unsigned long bit = ((state >> 14) & 1) ^ (state & 1);
        g_AlchemyRandCounter = g_AlchemyRandCounter + 1;
        const unsigned long next = bit + mixed * 2;
        g_AlchemyRandState = next;
        const unsigned long byte = (next & 0xFF) ^ ((next >> 8) & 0xFF);
        return (double)(long)byte *
               (double)ALCHEMY_RAND_SCALE;
    }

    // FUN_062188c0 (basic; perp FUN_06234c70, rect FUN_0623a4a0, oriented FUN_0622de40 are
    // the same instructions; beam FUN_0620bda0) over Owner's own particle list: Age = Dt +
    // Age; not greater than Duration (or unordered) integrates pos += vel * Dt, greater
    // erases through FUN_06217ae0 -- unlink, decrement the owning appearance's live count
    // ([item+8] + 0xe4, only when [item+8] is non-null), free the slot (FUN_0623ecf0).
    // No Dt, pool or count guards. Only the billboard and beam pools come here; the
    // particle appearance has its own (FUN_06230370 / FUN_0622ff00).
#pragma optimize("", off)
#pragma float_control(except, on, push)
    __declspec(noinline) void IntegratePool(CGenericFXObjectBase* owner, AppearancePool* pool,
                                           const float& dt)
    {
        PooledParticle* particle = owner->m_InstanceListHead;
        while (particle != nullptr)
        {
            particle->age = (float)((double)dt + particle->age);
            if (particle->age > particle->duration)
            {
                PooledParticle* const next = particle->next;
                UnlinkParticleNode(&owner->m_InstanceListHead, &owner->m_InstanceListTail, particle);
                CGenericFXObjectBase* const itemAppearance =
                    particle->appearance;
                if (itemAppearance != nullptr)
                    --itemAppearance->m_LiveInstanceCount;
                ReleaseAppearancePoolItem(pool, particle);
                particle = next;
            }
            else
            {
                // Retail rounds only the Z product before the three additions.
                const double deltaX = (double)dt * particle->vel.x;
                const double deltaY = (double)dt * particle->vel.y;
                const float deltaZ = (float)((double)dt * particle->vel.z);
                particle->pos.x = (float)(deltaX + particle->pos.x);
                particle->pos.y = (float)(deltaY + particle->pos.y);
                particle->pos.z = (float)((double)deltaZ + particle->pos.z);
                particle = particle->next;
            }
        }
    }
#pragma float_control(pop)
#pragma optimize("", on)

    // FUN_0623e830 creates the service; its callers retain their own lazy caches.
    CI3DMathEngine* Create3DMath()
    {
        MathDesc descriptor;
        descriptor.size = sizeof(descriptor);
        descriptor.interfaceName = "3DMathEngine";
        descriptor.implementation = nullptr;
        CI3DMathEngine* instance = nullptr;
        DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&descriptor),
                                        reinterpret_cast<void**>(&instance));
        return instance;
    }

    // Deviation from retail (docs/deviations.md): retail keeps one lazily filled engine pointer
    // per source file, each filled by its own Create3DMath call the first time that file needs
    // it, and every user inlines the fetch. The port keeps one.
    CI3DMathEngine* Shared3DMath()
    {
        static CI3DMathEngine* engine = nullptr;
        if (engine == nullptr)
            engine = Create3DMath();
        return engine;
    }

    CI3DMathEngine* Acquire3DMath()
    {
        if (g_G3DMath != nullptr)
            return g_G3DMath;
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
            return nullptr;
        struct MathDesc12
        {
            unsigned long size;
            const char* nameAt4;
            const char* implementation;
        };
        MathDesc12 desc;
        desc.size = 0xC;
        desc.nameAt4 = "3DMathEngine";
        desc.implementation = nullptr;
        void* instance = nullptr;
        if (manager->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &instance) != GR_OK)
            return nullptr;
        g_G3DMath = static_cast<CI3DMathEngine*>(instance);
        return g_G3DMath;
    }

    // DrawNodes forwards the caller's canonical camera through the draw cookie.
    ICamera* DrawCameraFromCookie()
    {
        return reinterpret_cast<ICamera*>(g_DrawCookie);
    }

    const Transform* GetDrawCameraTransform()
    {
        ICamera* camera = DrawCameraFromCookie();
        if (camera == nullptr)
            return nullptr;
        return camera->GetViewTransform();
    }

    Vector* TransformPerpBoundsCenter(const Transform& xform, Vector& out,
                                       const Vector& input)
    {
        Vector temporary;
        Shared3DMath()->TransformXform(temporary, xform, input);
        out = temporary;
        return &out;
    }

    Vector* TransformOrientedBoundsCenter(const Transform& xform, Vector& out,
                                           const Vector& input)
    {
        Shared3DMath()->TransformXform(out, xform, input);
        return &out;
    }

    Transform* ComputeGeneralInverseTransform(const Transform& source,
                                              Transform& out, float& outW)
    {
        Transform temporary;
        Shared3DMath()->GeneralInverse(temporary, outW, source);
        out = temporary;
        return &out;
    }

    void* AllocPoolItem(AppearancePool* pool)
    {
        // FUN_0623ec90. Retail XREF only from emit-one (FUN_0620be90 / FUN_06211440 /
        // FUN_06215f40 / FUN_06234ab0 / FUN_0623a2e0): copy 6 floats + lifetime.
        // Not IAlchemy::Initialize / BeginDraw / IFxEffect+0x48. No poolSize one-shot.
        if (pool->freeHead == nullptr)
            return nullptr;
        PoolLink* node = pool->freeHead;
        pool->freeCount -= 1;
        UnlinkPoolNode(&pool->freeHead, &pool->freeTail, node);
        AppendPoolNode(&pool->usedHead, &pool->usedTail, node);
        const unsigned long linkOffset = (unsigned long)(
            reinterpret_cast<std::uintptr_t>(node) -
            reinterpret_cast<std::uintptr_t>(pool->freeNodes));
        const unsigned long itemOffset = (linkOffset >> 3) * pool->stride;
        return reinterpret_cast<void*>(reinterpret_cast<std::uintptr_t>(pool->items) +
                                       itemOffset);
    }

    void FreePoolItem(AppearancePool* pool, void* item)
    {
        const unsigned long offset = (unsigned long)(
            reinterpret_cast<std::uintptr_t>(item) -
            reinterpret_cast<std::uintptr_t>(pool->items));
        const unsigned long index = offset / pool->stride;
        PoolLink* const node = &pool->freeNodes[index];
        UnlinkPoolNode(&pool->usedHead, &pool->usedTail, node);
        AppendPoolNode(&pool->freeHead, &pool->freeTail, node);
        ++pool->freeCount;
    }

    template <typename ComponentType> struct PoolComponentSlotOwner
    {
        ComponentType** m_Slot;

        void Release()
        {
            ComponentType** const current = m_Slot;
            m_Slot = nullptr;
            if (*current != nullptr)
            {
                (*current)->Release();
                *current = nullptr;
            }
        }

        ~PoolComponentSlotOwner() noexcept(false)
        {
            if (m_Slot != nullptr)
                Release();
        }
    };

    void ReleaseAppearancePoolItem(AppearancePool* pool, void* item)
    {
        unsigned char* const bytes = static_cast<unsigned char*>(item);
        if (pool == &g_PoolMesh)
        {
            IFxMesh** const meshSlot = &reinterpret_cast<PooledMeshParticle*>(bytes)->mesh;
            PoolComponentSlotOwner<IFxMesh> meshOwner = {meshSlot};
            if (*meshSlot != nullptr)
                (*meshSlot)->Destroy();
            meshOwner.Release();
        }
        else if (pool->stride != STRIDE_PERP && pool->stride >= 0x34 &&
                 pool != &g_PoolParticle)
        {
            ReleaseComPtr(&reinterpret_cast<PooledBeamParticle*>(bytes)->Field_0x30);
        }
        if (pool == &g_PoolParticle)
        {
            ParticleAppRecord* const record = reinterpret_cast<ParticleAppRecord*>(bytes);
            IFxEffect** const life = &record->lifeEffect;
            IFxEffect** const death = &record->deathEffect;
            PoolComponentSlotOwner<IFxEffect> lifeOwner = {life};
            PoolComponentSlotOwner<IFxEffect> deathOwner = {death};
            if (*life != nullptr)
                (*life)->DestroyNodes(reinterpret_cast<void*>(7));
            if (*death != nullptr)
                (*death)->DestroyNodes(reinterpret_cast<void*>(7));
            deathOwner.Release();
            lifeOwner.Release();
        }
        FreePoolItem(pool, item);
    }


    void AllocateAppearancePool(AppearancePool* pool, unsigned long count, unsigned long stride)
    {
        while (pool->usedHead != nullptr)
        {
            PoolLink* const node = pool->usedHead;
            pool->usedHead = node->next;
            node->next = nullptr;
            node->prev = nullptr;
        }
        pool->usedHead = nullptr;
        pool->usedTail = nullptr;
        while (pool->freeHead != nullptr)
        {
            PoolLink* const node = pool->freeHead;
            pool->freeHead = node->next;
            node->next = nullptr;
            node->prev = nullptr;
        }
        pool->freeHead = nullptr;
        pool->freeTail = nullptr;
        if (pool->items != nullptr)
            ::operator delete(pool->items);
        pool->items = nullptr;
        if (pool->freeNodes != nullptr)
            ::operator delete(pool->freeNodes);
        pool->freeNodes = nullptr;
        pool->stride = stride;
        pool->capacity = count;
        pool->freeCount = count;
        const unsigned long itemBytes = count * stride;
        pool->items = ::operator new(itemBytes);
        const unsigned long linkBytes = count * sizeof(PoolLink);
        pool->freeNodes = static_cast<PoolLink*>(::operator new(linkBytes));
        unsigned long index = 0;
        for (index = 0; index < pool->capacity; ++index)
            AppendPoolNode(&pool->freeHead, &pool->freeTail, &pool->freeNodes[index]);
    }

    void FreeAllAppearancePools()
    {
        FreeAppearancePool(&g_PoolOriented);
        FreeAppearancePool(&g_PoolMesh);
        FreeAppearancePool(&g_PoolRect);
        FreeAppearancePool(&g_PoolPerp);
        FreeAppearancePool(&g_PoolParticle);
        FreeAppearancePool(&g_PoolBasic);
        FreeAppearancePool(&g_PoolDust);
        FreeAppearancePool(&g_PoolBeam);
    }

    static unsigned long MaxSignedDword(unsigned long left, unsigned long right)
    {
        return (long)left > (long)right ? left : right;
    }

    // FUN_06202260: the VB hint and draw-context limit have distinct initial values.
    static void SetAlchemyMaxVertices(unsigned long value)
    {
        g_MaxVertices = value;
        g_DrawMaxVertices = value;
    }

    // FUN_06202270: the IB hint and draw-context limit have distinct initial values.
    static void SetAlchemyMaxIndices(unsigned long value)
    {
        g_MaxIndices = value;
        g_DrawMaxIndices = value;
    }

    // FUN_06203480: products wrap to 32 bits before the signed JLE/JG comparisons.
    // Basic/Rect/Perp/Oriented/Dust use *4/*6; Beam uses *5/*0x18.
    void ComputeDrawBufferHints()
    {
        unsigned long vertices = g_Defaults.basicPoolSize * 4;
        unsigned long indices = g_Defaults.basicPoolSize * 6;
        vertices = MaxSignedDword(vertices, g_Defaults.rectPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.rectPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.perpPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.perpPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.orientedPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.orientedPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.dustPoolSize * 4);
        indices = MaxSignedDword(indices, g_Defaults.dustPoolSize * 6);
        vertices = MaxSignedDword(vertices, g_Defaults.beamPoolSize * 5);
        indices = MaxSignedDword(indices, g_Defaults.beamPoolSize * 0x18);
        SetAlchemyMaxVertices(vertices);
        SetAlchemyMaxIndices(indices);
    }


    Genresult CallSelectVB(IRPVertexBuffer* vb, void* handle)
    {
        if (vb == nullptr)
            return GR_GENERIC;
        return vb->SelectVB(handle);
    }

    Genresult CallGetRenderState(IRenderPipeline* pipeline, int state, int* out)
    {
        if (pipeline == nullptr)
            return GR_GENERIC;
        return pipeline->GetRenderState((D3DRENDERSTATETYPE)state, out);
    }

    Genresult CallSetRenderState(IRenderPipeline* pipeline, int state, int value)
    {
        if (pipeline == nullptr)
            return GR_GENERIC;
        return pipeline->SetRenderState((D3DRENDERSTATETYPE)state, value);
    }

    Genresult CallUnlockVB(IRPVertexBuffer* vb, void* handle)
    {
        if (vb == nullptr)
            return GR_GENERIC;
        return vb->UnlockVB(handle);
    }

    Genresult CallUnlockIB(IRPIndexBuffer* ib, void* handle)
    {
        if (ib == nullptr)
            return GR_GENERIC;
        return ib->UnlockIB(handle);
    }

    // FUN_06241180 0x062411ee pushes (-1, [ctx+0x20], 0, 0): the base vertex index is the
    // offset the VB Lock returned.
    Genresult CallSelectIB(IRPIndexBuffer* ib, void* handle, unsigned int baseVertexIndex)
    {
        if (ib == nullptr)
            return GR_GENERIC;
        return ib->SelectIB(handle, baseVertexIndex, 0, 0);
    }

    Genresult CallDrawIndexed(IRPDraw* draw, unsigned long prim, unsigned int minIndex,
                              unsigned int numVerts, unsigned int startIndex, unsigned int count)
    {
        if (draw == nullptr)
            return GR_GENERIC;
        return draw->DrawIndexedPrimitive(prim, minIndex, numVerts,
                                                                  startIndex, count);
    }

    // FUN_06208640, __thiscall with this = A, RET 8 (Out, B): MulTransform (math engine
    // vt+0x1c, lazily cached in DAT_06257978 -- the same engine Acquire3DMath hands out)
    // into a stack local, then a 12-dword copy to Out. Callers: beam 0x0620592d, dust
    // 0x0620fd3f, basic 0x06216629, mesh 0x062253a9, oriented 0x0622d079.
    void ComposeTransform(Transform* out, const Transform* a, const Transform& b)
    {
        Transform result;
        Shared3DMath()->MulTransform(result, *a, b);
        *out = result;
    }

    // FUN_06244f30 (the frame lookup the draws make) is FXTextureWrapper::LookupFrame
    // (alchemy_genericfx.cpp).

    // FUN_06208aa0 (thiscall on a draw context, RET 0x18), 0x06208aa0..0x06208af4:
    //   (u16 count at +4, zero-extended) > [+0x18] (signed JG) -> return (u16)[+0x18], nothing
    //   written; else the 6 dwords go to [+0x10], [+0x10] += 0x18, [+4] += 1, return the count
    //   before the increment. No null test on the write pointer.
    unsigned short AlSubmitVertex(AlDrawContext& context, float x, float y, float z,
                                  unsigned long diffuse, float u, float v)
    {
        const long count = context.vertCount;
        if (count > (long)context.requestedVerts)
            return (unsigned short)context.requestedVerts;
        AlchemyVertex* const vert = context.lockedVerts;
        vert->x = x;
        vert->y = y;
        vert->z = z;
        vert->diffuse = diffuse;
        vert->u = u;
        vert->v = v;
        context.lockedVerts = vert + 1;
        context.vertCount = (unsigned short)(count + 1);
        return (unsigned short)count;
    }

    // FUN_06208b50 (thiscall, RET 0x10), 0x06208b50..0x06208bb2: (u16 [+6]) + 5 > [+0x1c]
    // (signed JG) -> nothing; else indices I0, I1, I2, I2, I1, I3 at [+0x14], [+6] += 6,
    // [+0xc] += 2, [+0x14] += 12.
    void AlSubmitQuadIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                             unsigned short i2, unsigned short i3)
    {
        if ((long)context.indexCount + 5 > (long)context.requestedIndices)
            return;
        unsigned short* const index = context.lockedIndices;
        index[0] = i0;
        index[1] = i1;
        index[2] = i2;
        index[3] = i2;
        index[4] = i1;
        index[5] = i3;
        context.indexCount = (unsigned short)(context.indexCount + 6);
        context.primCount = (unsigned short)(context.primCount + 2);
        context.lockedIndices = index + 6;
    }

    // FUN_06208b00 (thiscall, RET 0xc), 0x06208b00..0x06208b45: (u16 [+6]) + 2 > [+0x1c]
    // (signed JG) -> nothing; else indices I0, I1, I2 at [+0x14], [+6] += 3, [+0xc] += 1,
    // [+0x14] += 6.
    void AlSubmitTriangleIndices(AlDrawContext& context, unsigned short i0, unsigned short i1,
                                 unsigned short i2)
    {
        if ((long)context.indexCount + 2 > (long)context.requestedIndices)
            return;
        unsigned short* const index = context.lockedIndices;
        index[0] = i0;
        index[1] = i1;
        index[2] = i2;
        context.indexCount = (unsigned short)(context.indexCount + 3);
        context.primCount = (unsigned short)(context.primCount + 1);
        context.lockedIndices = index + 3;
    }

    // FUN_0623f590. Scalar SSE intrinsics preserve each MULSS/ADDSS store
    // precision and CVTTSS2SI's indefinite result, without C++ conversion UB.
    static void ComputeSinCosSse(float angleRadians, float* out)
    {
        const unsigned long angleBits = BitCast<unsigned long>(angleRadians);
        const unsigned long absBits = angleBits & 0x7FFFFFFF;
        const float absAngle = BitCast<float>(absBits);
        __m128 cosValue = _mm_load_ss(&absAngle);
        cosValue = _mm_mul_ss(cosValue, _mm_set_ss(BitCast<float>(0x3F22F983u)));
        __m128 sinValue = cosValue;
        cosValue = _mm_add_ss(cosValue, _mm_set_ss(1.0f));
        const int cosQuadrant = _mm_cvtt_ss2si(cosValue);
        const int sinQuadrant = _mm_cvtt_ss2si(sinValue);
        const unsigned long cosSign =
            ((unsigned long)cosQuadrant << 30) & 0x80000000;
        const unsigned long sinSign = (angleBits & 0x80000000) ^
            (((unsigned long)sinQuadrant << 30) & 0x80000000);
        const __m128 cosQuadrantFloat = _mm_cvtsi32_ss(_mm_setzero_ps(), cosQuadrant);
        const __m128 sinQuadrantFloat = _mm_cvtsi32_ss(_mm_setzero_ps(), sinQuadrant);
        cosValue = _mm_sub_ss(cosValue, cosQuadrantFloat);
        if ((cosQuadrant & 1) != 0)
            cosValue = _mm_sub_ss(_mm_set_ss(1.0f), cosValue);
        sinValue = _mm_sub_ss(sinValue, sinQuadrantFloat);
        if ((sinQuadrant & 1) != 0)
            sinValue = _mm_sub_ss(_mm_set_ss(1.0f), sinValue);

        __m128 cosFactor = cosValue;
        cosValue = _mm_mul_ss(cosValue, cosValue);
        __m128 sinFactor = sinValue;
        sinValue = _mm_mul_ss(sinValue, sinValue);
        BitCopy(out[0], cosSign);
        const __m128 cosSquare = cosValue;
        cosValue = _mm_mul_ss(cosValue, _mm_set_ss(BitCast<float>(0xBB996966)));
        const __m128 sinSquare = sinValue;
        sinValue = _mm_mul_ss(sinValue, _mm_set_ss(BitCast<float>(0xBB996966)));
        cosValue = _mm_add_ss(cosValue, _mm_set_ss(BitCast<float>(0x3DA335E3u)));
        BitCopy(out[1], sinSign);
        sinValue = _mm_add_ss(sinValue, _mm_set_ss(BitCast<float>(0x3DA335E3u)));
        cosValue = _mm_mul_ss(cosValue, cosSquare);
        const __m128 cosSignValue = _mm_load_ss(&out[0]);
        sinValue = _mm_mul_ss(sinValue, sinSquare);
        const __m128 sinSignValue = _mm_load_ss(&out[1]);
        cosValue = _mm_add_ss(cosValue, _mm_set_ss(BitCast<float>(0xBF255DE7)));
        sinValue = _mm_add_ss(sinValue, _mm_set_ss(BitCast<float>(0xBF255DE7)));
        cosValue = _mm_mul_ss(cosValue, cosSquare);
        cosFactor = _mm_or_ps(cosFactor, cosSignValue);
        sinValue = _mm_mul_ss(sinValue, sinSquare);
        sinFactor = _mm_or_ps(sinFactor, sinSignValue);
        cosValue = _mm_add_ss(cosValue, _mm_set_ss(BitCast<float>(0x3FC90FDBu)));
        sinValue = _mm_add_ss(sinValue, _mm_set_ss(BitCast<float>(0x3FC90FDBu)));
        cosValue = _mm_mul_ss(cosValue, cosFactor);
        sinValue = _mm_mul_ss(sinValue, sinFactor);
        _mm_store_ss(&out[0], cosValue);
        _mm_store_ss(&out[1], sinValue);
    }

    // FUN_0623f6b0: cos to Output[0], sin to Output[1]. Retail uses FCOS and FSIN;
    // the CRT functions can differ in the last bit and for |AngleRadians| >= 2^63
    // (docs/deviations.md, "alchemy.dll: sine and cosine of the particle angle on
    // CPUs without SSE come from the CRT").
    static void ComputeSinCosFpu(float angleRadians, float* output)
    {
        output[0] = std::cos(angleRadians);
        output[1] = std::sin(angleRadians);
    }

    FnAlchemySinCosFn g_AlchemySinCos = ComputeSinCosFpu; // PTR_FUN_062572a0

    // CPUID leaf 1, EDX bit 25: SSE.
    const int CPUID_FEATURE_SSE = 0x02000000;

    void SelectAlchemyMathImplementation()
    {
        int cpuInfo[4];
        __cpuid(cpuInfo, 1);
        if ((cpuInfo[3] & CPUID_FEATURE_SSE) != 0)
            g_AlchemySinCos = ComputeSinCosSse;
    }

    // FUN_06240f50 (thiscall on a draw context):
    //   [+0x18] = verts, [+0x1c] = indices -- stored before the capacity checks;
    //   DAT_06257bd8 (max verts) < verts -> FDUMP 0x76 "Max Vertices exceeded", false;
    //   DAT_06257bdc (max indices) < indices -> FDUMP 0x7d, false (signed JGE both);
    //   [+8] = 1; DAT_06257bd4 = VB handle ([DAT_06257bb8] IAlchemy vt+0x88, whose body
    //     LAB_062024e0 returns DAT_0625791c = g_VBHandle; DAT_06257bd4 is ONE module global
    //     shared by the six contexts, g_DrawVBHandle);
    //   [+0] = prim, [+4] = [+6] = 0, [+0x20] = [+0x24] = 0;
    //   VB vt+0x1c Lock(DAT_06257bd4, &[+0x20], &[+0x10], verts);
    //   IB vt+0x1c Lock(-1, &[+0x24], &[+0x14], indices) -- both always called;
    //   true (AL = 1) only when both results are >= 0, else false.
    // Both overflow returns leave the counters and the locked pointers as they were.
    bool AlDrawContextBegin(AlDrawContext& context, unsigned long prim, unsigned long vertCount,
                            unsigned long indexCount)
    {
        context.requestedVerts = vertCount;
        context.requestedIndices = indexCount;
        if ((long)g_DrawMaxVertices < (long)vertCount)
        {
            char message[256];
            _snprintf(message, sizeof(message), g_MsgMaxVerticesExceeded, vertCount,
                      g_DrawMaxVertices);
            message[sizeof(message) - 1] = '\0';
            FdumpDrawContextError(0x76, message);
            return false;
        }
        if ((long)g_DrawMaxIndices < (long)indexCount)
        {
            char message[256];
            _snprintf(message, sizeof(message), g_MsgMaxIndicesExceeded, indexCount,
                      g_DrawMaxIndices);
            message[sizeof(message) - 1] = '\0';
            FdumpDrawContextError(0x7D, message);
            return false;
        }

        context.inBegin = 1;
        g_DrawVBHandle = g_InitializedAlchemy->GetVertexBufferHandle();
        context.prim = prim;
        context.indexCount = 0;
        context.vertCount = 0;
        context.vbOffset = 0;
        context.ibOffset = 0;
        const Genresult vbLock = g_RpVertexBuffer->LockVB(
            g_DrawVBHandle, &context.vbOffset, reinterpret_cast<void**>(&context.lockedVerts), vertCount);
        const Genresult ibLock =
            g_RpIndexBuffer
                ->LockIB(reinterpret_cast<void*>((unsigned int)(-1)),
                         &context.ibOffset, reinterpret_cast<void**>(&context.lockedIndices), indexCount);
        return vbLock >= 0 && ibLock >= 0;
    }

    // FUN_06241070 (thiscall):
    //   [+8] == 0 -> FDUMP 0x9e "End() called before Begin()", return 0;
    //   VB vt+0x20 Unlock(DAT_06257bd4); IB vt+0x20 Unlock(-1);
    //   requested verts < [+4] -> FDUMP 0xa9, [+6] = 0;
    //   requested indices < [+6] -> FDUMP 0xb1, [+6] = 0 (signed JGE both);
    //   [+8] = 0; return [+6].
    unsigned long AlDrawContextEnd(AlDrawContext& context)
    {
        if (context.inBegin == 0)
        {
            FdumpDrawContextError(0x9E, g_MsgEndBeforeBegin);
            return 0;
        }
        CallUnlockVB(g_RpVertexBuffer, g_DrawVBHandle);
        CallUnlockIB(g_RpIndexBuffer, reinterpret_cast<void*>((unsigned int)(-1)));
        if ((long)context.requestedVerts < (long)context.vertCount)
        {
            FdumpDrawContextError(0xA9, g_MsgMoreVerts);
            context.indexCount = 0;
        }
        if ((long)context.requestedIndices < (long)context.indexCount)
        {
            FdumpDrawContextError(0xB1, g_MsgMoreIndices);
            context.indexCount = 0;
        }
        context.inBegin = 0;
        return context.indexCount;
    }

    // FUN_06241180 (thiscall):
    //   [+8] != 0 -> FDUMP 0xc2 "End() must be called before Draw()", return -1;
    //   VB vt+0x28 Select(DAT_06257bd4) < 0 -> return 0;
    //   IB vt+0x24 Select(-1, [+0x20], 0, 0) < 0 -> return 0 (the VB offset is the base
    //     vertex index);
    //   Draw vt+0xc DrawIndexedPrimitive([+0], 0, [+4], [+0x24], [+6]); return 0.
    Genresult AlDrawContextDraw(AlDrawContext& context)
    {
        if (context.inBegin != 0)
        {
            FdumpDrawContextError(0xC2, g_MsgEndBeforeDraw);
            return GR_GENERIC;
        }
        if (CallSelectVB(g_RpVertexBuffer, g_DrawVBHandle) < 0)
            return GR_OK;
        if (CallSelectIB(g_RpIndexBuffer, reinterpret_cast<void*>((unsigned int)(-1)),
                         context.vbOffset) < 0)
            return GR_OK;
        CallDrawIndexed(g_RpDraw, context.prim, 0, context.vertCount, context.ibOffset,
                        context.indexCount);
        return GR_OK;
    }

    // The four records zeroed, as LAB_06201030 (load) and BeginDraw 0x06201abf do. The list
    // holds no references (FUN_06201c70 does not AddRef), so there is nothing to release.
    void ClearBatchLists()
    {
        unsigned long list = 0;
        for (list = 0; list < BATCH_LIST_COUNT; ++list)
        {
            g_BatchLists[list].head = nullptr;
            g_BatchLists[list].tail = nullptr;
            g_BatchLists[list].count = 0;
        }
    }

    namespace
    {
        CGenericFXObjectBase* BatchLinksOf(IGenericFx* appearance)
        {
            return static_cast<CGenericFXObjectBase*>(appearance);
        }
    } // namespace

    // FUN_06201c70 (and the IAlchemy slot LAB_06202480, the same body): append to
    // list[ListIndex] through the appearance's own links.
    //   list.Tail = A;
    //   empty (old tail 0): list.Head = A, A.next = 0, A.prev = 0;
    //   else: oldTail.next = A, A.next = 0, A.prev = oldTail;
    //   ++list.Count; return 0.
    // No bounds check, no null check, no AddRef.
    Genresult EnqueueAppearanceToList(unsigned long listIndex, IDAComponent* appearance)
    {
        BatchList& list = g_BatchLists[listIndex];
        IGenericFx* node = AsFXNode(appearance);
        IGenericFx* oldTail = list.tail;
        list.tail = node;
        if (oldTail == nullptr)
            list.head = node;
        else
            BatchLinksOf(oldTail)->m_BatchNext = node;
        BatchLinksOf(node)->m_BatchNext = nullptr;
        BatchLinksOf(node)->m_BatchPrev = oldTail;
        list.count += 1;
        return GR_OK;
    }

    // FUN_06201cc0, called from EndDraw (0x06201bea) when the batcher is on. For each of
    // the four lists with a head:
    //   0x06201ce2: sum +0xd0 / +0xd4 (queued vertex / index counts, locals zeroed before
    //     each call) over the list, following [outer+8];
    //   0x06201d21: head->+0x9C(verts, indices) -- result ignored;
    //   0x06201d27: +0xA4 on every member, head first;
    //   0x06201d3b: head->+0xA0.
    // The lists are not cleared here; BeginDraw clears them.
    void FlushAppearanceBatches()
    {
        unsigned long list = 0;
        for (list = 0; list < BATCH_LIST_COUNT; ++list)
        {
            IGenericFx* head = g_BatchLists[list].head;
            if (head == nullptr)
                continue;
            unsigned long totalVerts = 0;
            unsigned long totalIndices = 0;
            IGenericFx* member = head;
            while (member != nullptr)
            {
                unsigned long verts = 0;
                unsigned long indices = 0;
                member->GetQueuedVertCount(&verts);
                member->GetQueuedIndexCount(&indices);
                totalVerts += verts;
                totalIndices += indices;
                member = BatchLinksOf(member)->m_BatchNext;
            }
            head->BeginBatchedDraw(totalVerts, totalIndices);
            member = head;
            while (member != nullptr)
            {
                member->FillBatchedGeometry();
                member = BatchLinksOf(member)->m_BatchNext;
            }
            head->EndBatchedDraw();
        }
    }

    // FUN_06203c20 value parse: strspn charset, then "true"/"yes"/"false"/"no", else atoi/strtoul.
    unsigned long ParseAlchemyINIValue(char* buffer, unsigned long /*Default*/)
    {
        const size_t span = strspn(buffer, g_CharsetValue);
        if (span != 0)
            buffer[span] = '\0';

        if (_stricmp(buffer, "true") == 0 || _stricmp(buffer, "yes") == 0)
            return 1;
        if (_stricmp(buffer, "false") == 0 || _stricmp(buffer, "no") == 0)
            return 0;

        if (strchr(buffer, 'x') != nullptr || strchr(buffer, 'X') != nullptr)
            return strtoul(buffer, nullptr, 16);

        strspn(buffer, g_CharsetDigits);
        return (unsigned long)MsvcrtAtoi(buffer);
    }

    // FUN_06203c20 owns only the parser across exceptions; an open section is
    // closed on the normal GetString path. DAT_06257f80 is shared across reads.
    char g_AlchemyINIBuffer[0x400] = {};

    struct AlchemyINIParserRef
    {
        IProfileParser* parser = nullptr;

        ~AlchemyINIParserRef()
        {
            if (parser != nullptr)
                parser->Release();
        }
    };

    unsigned long ReadAlchemyINIValue(ICOManager* manager, IProfileParser* parser,
                                     const char* sectionName, const char* key,
                                     unsigned long defaultValue, unsigned long* out)
    {
        unsigned long localResult =
            (unsigned long)reinterpret_cast<uintptr_t>(parser);
        if (out == nullptr)
            out = &localResult;

        AlchemyINIParserRef owned;
        owned.parser = parser;
        if (owned.parser != nullptr)
            owned.parser->AddRef();
        if (owned.parser == nullptr &&
            manager->QueryInterface(Iids::g_ProfileParser,
                                    reinterpret_cast<void**>(&owned.parser)) != GR_OK)
            return *out;

        *out = defaultValue;
        void* section = owned.parser->OpenSection(sectionName, 3);
        if (section == nullptr)
            return *out;

        const int got = owned.parser->GetString(section, key, g_AlchemyINIBuffer, 0x400);
        if (got != 0)
            *out = ParseAlchemyINIValue(g_AlchemyINIBuffer, defaultValue);
        owned.parser->CloseSection(section);
        // Capture the value before Owned releases the parser, as 06203dfe does.
        return *out;
    }

    // RTC stack poisoning would otherwise seed the two intentionally untouched
    // retail words with a compiler-defined value before either parser QI.
#pragma runtime_checks("", off)
    void ApplyAlchemyINIAndPools(ICOManager* manager)
    {
        // The two inline retail reads seed their defaults only after parser QI.
        // A QI failure leaves these stack words untouched; there is no fallback.
        unsigned long basicPoolSize;
        unsigned long particlePoolSize;
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "FxBasicAppearance.poolSize",
                            DEFAULT_POOL_SIZE, &basicPoolSize);
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "FxParticleAppearance.poolSize",
                            DEFAULT_POOL_SIZE, &particlePoolSize);
        g_Defaults.basicPoolSize = basicPoolSize;
        g_Defaults.particlePoolSize = particlePoolSize;
        g_Defaults.rectPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxRectAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.perpPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxPerpAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.meshPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxMeshAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.orientedPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FxOrientedAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.dustPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FLDustAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        g_Defaults.beamPoolSize = ReadAlchemyINIValue(
            manager, nullptr, g_AlchemySection, "FLBeamAppearance.poolSize", DEFAULT_POOL_SIZE, nullptr);
        // Retail reads this key but discards its value (0620398c onward).
        ReadAlchemyINIValue(manager, nullptr, g_AlchemySection, "Alchemy.useMaterialBatcher",
                            DEFAULT_USE_MATERIAL_BATCHER, nullptr);

        AllocateAppearancePool(&g_PoolBasic, g_Defaults.basicPoolSize, STRIDE_BASIC);
        AllocateAppearancePool(&g_PoolParticle, g_Defaults.particlePoolSize, STRIDE_PARTICLE);
        AllocateAppearancePool(&g_PoolRect, g_Defaults.rectPoolSize, STRIDE_RECT);
        AllocateAppearancePool(&g_PoolPerp, g_Defaults.perpPoolSize, STRIDE_PERP);
        AllocateAppearancePool(&g_PoolMesh, g_Defaults.meshPoolSize, STRIDE_MESH);
        AllocateAppearancePool(&g_PoolOriented, g_Defaults.orientedPoolSize, STRIDE_ORIENTED);
        AllocateAppearancePool(&g_PoolDust, g_Defaults.dustPoolSize, STRIDE_DUST);
        AllocateAppearancePool(&g_PoolBeam, g_Defaults.beamPoolSize, STRIDE_BEAM);
        ComputeDrawBufferHints();
    }
#pragma runtime_checks("", restore)

    static_assert(sizeof(AlchemyVertex) == ALCHEMY_VERTEX_STRIDE,
                  "FAlchemyVertex must match FUN_06208aa0 stride 0x18");

    // Field pointers are borrowed from the captured vector range. Alive callbacks
    // reload the slot; only an erase refreshes the loop end. Particle arguments alias
    // the stored position/velocity and age directly, including on exception paths.
    void ApplyFieldsToPool(CGenericFXObjectBase* owner, bool liveItemsOnly)
    {
        IDAComponent** position = owner->m_AssociatedFields;
        IDAComponent** loopEnd = position;
        if (owner->m_FieldCount != 0)
            loopEnd += owner->m_FieldCount;
        if (position == loopEnd)
            return;
        do
        {
            if ((unsigned char)AsFXNode(*position)->IsNodeDead() != 0)
            {
                owner->EraseAssociatedField(position);
                loopEnd = owner->m_AssociatedFields + owner->m_FieldCount;
            }
            else
            {
                AsFXNode(*position)->BeginField(owner);
                PooledParticle* particle = owner->m_InstanceListHead;
                while (particle != nullptr)
                {
                    if (!liveItemsOnly || particle->age < particle->duration)
                        AsFXNode(*position)->ApplyFieldToVel(&particle->pos.x, &particle->age);
                    particle = particle->next;
                }
                AsFXNode(*position)->EndField();
                ++position;
            }
        } while (position != loopEnd);
    }

    template <typename InterfaceType>
    struct AlchemyReaderRef
    {
        InterfaceType* m_Pointer;

        explicit AlchemyReaderRef(InterfaceType* inPointer = nullptr) : m_Pointer(inPointer) {}
        AlchemyReaderRef(const AlchemyReaderRef&) = delete;
        AlchemyReaderRef& operator=(const AlchemyReaderRef&) = delete;
        ~AlchemyReaderRef() { ReleaseDescriptorSlot(m_Pointer); }

        InterfaceType* Detach()
        {
            InterfaceType* result = m_Pointer;
            m_Pointer = nullptr;
            return result;
        }
    };

    // FUN_0622ae40: target mutations are interleaved with the chunk reads.
    int ReadRampSingleBlock(ALEChunk* chunk, IRampSingle* target)
    {
        if (target == nullptr)
            return -1;
        target->Reset();
        unsigned char mode;
        if (chunk->ReadBytes(&mode, 1) < 0)
            return -6;
        target->SetMode(mode);
        unsigned char count;
        int result = chunk->ReadBytes(&count, 1);
        if (result < 0)
            return -6;
        for (unsigned char index = 0; index < count; ++index)
        {
            float time;
            if (chunk->ReadBytes(&time, 4) < 0)
                return -6;
            float value;
            result = chunk->ReadBytes(&value, 4);
            if (result < 0)
                return -6;
            target->AddKey(time, &value);
        }
        return result;
    }

    // FUN_0622af10: mode/count bytes followed by time and three-float colour.
    int ReadRampColorBlock(ALEChunk* chunk, IRampColor* target)
    {
        if (target == nullptr)
            return -1;
        target->Reset();
        unsigned char mode;
        if (chunk->ReadBytes(&mode, 1) < 0)
            return -6;
        target->SetMode(mode);
        unsigned char count;
        int result = chunk->ReadBytes(&count, 1);
        if (result < 0)
            return -6;
        for (unsigned char index = 0; index < count; ++index)
        {
            float time;
            if (chunk->ReadBytes(&time, 4) < 0)
                return -6;
            float rgb[3];
            result = chunk->ReadBytes(rgb, 0xC);
            if (result < 0)
                return -6;
            target->AddKey(time, rgb);
        }
        return result;
    }

    static void DumpUnknownRampVersion(int line)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp",
              line, "Unknown version");
    }

    // FUN_06227a20: Reset, header, SetWeight, keys, then SetLoopType.
    int ReadAnimatedSingleBlock(ALEChunk* chunk, IFxAnimatedSingle* target)
    {
        if (target == nullptr)
            return -1;
        target->Reset();
        float weight;
        if (chunk->ReadBytes(&weight, 4) < 0)
            return -6;
        unsigned short loopType;
        if (chunk->ReadBytes(&loopType, 2) < 0)
            return -6;
        unsigned short keyCount;
        int result = chunk->ReadBytes(&keyCount, 2);
        if (result < 0)
            return -6;
        target->SetWeight(weight);
        for (unsigned short index = 0; index < keyCount; ++index)
        {
            float time;
            float value[3] = {0.0f, 0.0f, 0.0f};
            if (chunk->ReadBytes(&time, 4) < 0)
                return -6;
            result = chunk->ReadBytes(value, 0xC);
            if (result < 0)
                return -6;
            target->AddKey(time, value);
        }
        if (target->SetLoopType(loopType) == GR_OK || loopType == 0)
            return result;

        g_Fdump(FDUMP_WARNING, g_FdumpWarningFmt,
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp",
              0x150, "Failed to set non-zero loop type for animated single on load.\n");
        return -1;
    }

    // FUN_06227c70: the temporary child exists before its time is read.
    int ReadAnimatedSingleRamp(ALEChunk* chunk, INestedSingleRamp* outer,
                               unsigned long versionBits)
    {
        if (outer == nullptr)
            return -1;
        outer->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IFxAnimatedSingle> child(new CFXAnimatedSingle());
            const int result = ReadAnimatedSingleBlock(chunk, child.m_Pointer);
            if (result < 0)
                return -6;
            outer->AddKey(0.0f, child.m_Pointer);
            return result;
        }
        if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, 1) < 0)
                return -6;
            outer->SetMode(mode);
            unsigned char count;
            int result = chunk->ReadBytes(&count, 1);
            if (result < 0)
                return -6;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IFxAnimatedSingle> child(new CFXAnimatedSingle());
                float time;
                if (chunk->ReadBytes(&time, 4) < 0)
                    return -6;
                result = ReadAnimatedSingleBlock(chunk, child.m_Pointer);
                if (result < 0)
                    return -6;
                outer->AddKey(time, child.m_Pointer);
            }
            return result;
        }
        DumpUnknownRampVersion(0x198);
        return -1;
    }

    // FUN_062280a0: packed modes and, under the header sign gate, nine channels.
    int ReadAnimatedTransform(ALEChunk* chunk, IAnimatedTransform* anim,
                              unsigned long versionBits)
    {
        if (anim == nullptr)
            return -1;
        signed char header[4];
        int result = chunk->ReadBytes(header, 4);
        if (result < 0)
            return -6;
        anim->SetPackedModes((unsigned long)(long)header[0],
                             (unsigned long)(long)header[1],
                             (unsigned long)(long)header[2]);
        if (header[3] >= 0)
            return result;
        for (unsigned long channel = 0; channel < 9; ++channel)
        {
            AlchemyReaderRef<IDAComponent> child;
            anim->GetChild(channel, &child.m_Pointer);
            result = ReadAnimatedSingleRamp(chunk,
                                            static_cast<INestedSingleRamp*>(child.m_Pointer),
                                            versionBits);
            if (result < 0)
                return -6;
        }
        anim->UpdateChannelFlags();
        return result;
    }

    // FUN_062291a0 case 0x200. Empty children receive a zero key only after
    // the version-specific read completed; every getter reloads the live key count.
    static void ReadNestedSingleRamp(ALEChunk* chunk, INestedSingleRamp* ramp,
                                      unsigned long versionBits)
    {
        ramp->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IRampSingle> child(new CRampSingle());
            if (ReadRampSingleBlock(chunk, child.m_Pointer) < 0)
                return;
            ramp->AddKey(0.0f, child.m_Pointer);
        }
        else if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, 1) < 0)
                return;
            ramp->SetMode(mode);
            unsigned char count;
            if (chunk->ReadBytes(&count, 1) < 0)
                return;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IRampSingle> child(new CRampSingle());
                float time;
                if (chunk->ReadBytes(&time, 4) < 0)
                    return;
                if (ReadRampSingleBlock(chunk, child.m_Pointer) < 0)
                    return;
                ramp->AddKey(time, child.m_Pointer);
            }
        }
        else
        {
            DumpUnknownRampVersion(0x104);
            return;
        }
        for (int index = 0; index < ramp->GetKeyCount(); ++index)
        {
            AlchemyReaderRef<IDAComponent> child;
            ramp->GetKeyValue(index, &child.m_Pointer);
            IRampSingle* track = static_cast<IRampSingle*>(child.m_Pointer);
            if (track->GetKeyCount() == 0)
            {
                const float zero = 0.0f;
                track->AddKey(0.0f, &zero);
            }
        }
    }

    // FUN_062291a0 case 0x201, with the retail grey default for empty colour tracks.
    static void ReadNestedColorRamp(ALEChunk* chunk, IRampColorRamp* ramp,
                                     unsigned long versionBits)
    {
        ramp->Reset();
        if (versionBits == ALE_VERSION10_BITS)
        {
            AlchemyReaderRef<IRampColor> child(new CRampColor());
            if (ReadRampColorBlock(chunk, child.m_Pointer) < 0)
                return;
            ramp->AddKey(0.0f, child.m_Pointer);
        }
        else if (versionBits == ALE_VERSION11_BITS)
        {
            unsigned char mode;
            if (chunk->ReadBytes(&mode, 1) < 0)
                return;
            ramp->SetMode(mode);
            unsigned char count;
            if (chunk->ReadBytes(&count, 1) < 0)
                return;
            for (unsigned char index = 0; index < count; ++index)
            {
                AlchemyReaderRef<IRampColor> child(new CRampColor());
                float time;
                if (chunk->ReadBytes(&time, 4) < 0)
                    return;
                if (ReadRampColorBlock(chunk, child.m_Pointer) < 0)
                    return;
                ramp->AddKey(time, child.m_Pointer);
            }
        }
        else
        {
            DumpUnknownRampVersion(0x104);
            return;
        }
        for (int index = 0; index < ramp->GetKeyCount(); ++index)
        {
            AlchemyReaderRef<IRampColor> child;
            ramp->GetKeyValue(index, &child.m_Pointer);
            if (child.m_Pointer->GetKeyCount() == 0)
            {
                const float grey[3] = {0.8f, 0.8f, 0.8f};
                child.m_Pointer->AddKey(0.0f, grey);
            }
        }
    }


    // The helpers below call IGenericFx (alchemy_types.h) on the stored node pointer with
    // no QueryInterface, as retail does (0x0621f537 calls [node+0x2c] directly).
    IGenericFx* AsFXNode(void* node)
    {
        return static_cast<IGenericFx*>(node);
    }

    // FUN_06201e90: PUSH child; CALL [child+0x28]; TEST EAX.
    IDAComponent* CallGetAttachParent(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetAttachParent() : nullptr;
    }

    IDAComponent* CallGetFirstChild(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetFirstChild() : nullptr;
    }

    IDAComponent* CallGetNextSibling(void* node)
    {
        return (node != nullptr) ? AsFXNode(node)->GetNextSibling() : nullptr;
    }

    // FUN_06201e00: node-tree link (sort-key ordered), not a particle update.
    void LinkNodeTree(IDAComponent* parent, IDAComponent* child)
    {
        IGenericFx* const parentNode = AsFXNode(parent);
        IGenericFx* const childNode = AsFXNode(child);
        childNode->SetParent(parent);
        IDAComponent* const first = parentNode->GetFirstChild();
        if (first == nullptr)
        {
            parentNode->SetFirstChild(child);
            return;
        }
        const int childKey = childNode->GetSortKey();
        IDAComponent* cursor = parentNode->GetFirstChild();
        IDAComponent* prev = nullptr;
        while (cursor != nullptr)
        {
            if (AsFXNode(cursor)->GetSortKey() > childKey)
                break;
            prev = cursor;
            cursor = AsFXNode(cursor)->GetNextSibling();
        }
        if (prev != nullptr)
            AsFXNode(prev)->SetNextSibling(child);
        else
            parentNode->SetFirstChild(child);
        if (cursor != nullptr)
            AsFXNode(cursor)->SetPrevSibling(child);
        childNode->SetPrevSibling(prev);
        childNode->SetNextSibling(cursor);
    }

    // The type word of a property in an ALE node-library stream: the FXPropKind in the low
    // 15 bits, and for a bool its value in bit 15.
    const unsigned long NODE_LIB_TYPE_KIND_MASK = 0x7FFF;
    const unsigned long NODE_LIB_TYPE_BOOL_SET = 0x8000;

    // LAB_06228d74: DAT_062563a8 pairs until key==0.
    unsigned long RemapNodeLibHash(unsigned long hash)
    {
        if (hash == 0xEE1429BA)
            return 0xFE077E05;
        if (hash == 0xF0382D6B)
            return 0x0C53B008;
        return hash;
    }

    // LAB_06228da0: version==1.0 remaps 0x100/101/102 → 0x200/201/202 (DAT_06256390).
    unsigned long RemapNodeLibKind(unsigned long kind, unsigned long versionBits)
    {
        if (versionBits != ALE_VERSION10_BITS)
            return kind;
        if (kind == FX_PROP_SINGLE_RAMP)
            return FX_PROP_SINGLE_RAMP_RAMP;
        if (kind == FX_PROP_COLOR_RAMP)
            return FX_PROP_COLOR_RAMP_RAMP;
        if (kind == FX_PROP_ANIMATED_SINGLE)
            return FX_PROP_ANIMATED_SINGLE_RAMP;
        return kind;
    }

    static const char g_FXNodeLibraryCppPath[] =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Alchemy\\FxNodeLibrary.cpp";

    // FUN_062291a0: one property; its caller ignores EAX and continues the stream.
    static void ReadNodeLibProperty(ALEChunk* chunk, IFxNodePropertySet* set,
                                    unsigned long hash, unsigned long type,
                                    unsigned long versionBits)
    {
        const unsigned long kind = type & NODE_LIB_TYPE_KIND_MASK;
        if (kind == FX_PROP_BOOL)
        {
            set->SetPropBool(hash, (type & NODE_LIB_TYPE_BOOL_SET) == NODE_LIB_TYPE_BOOL_SET ? 1 : 0);
        }
        else if (kind == FX_PROP_INT || kind == FX_PROP_FLOAT)
        {
            unsigned long value;
            if (chunk->ReadBytes(&value, 4) < 0)
                return;
            if (kind == FX_PROP_INT)
            {
                set->SetPropInt(hash, value);
            }
            else
            {
                float floatValue;
                BitCopy(floatValue, value); // a file dword, passed on unchanged
                set->SetPropFloat(hash, floatValue);
            }
        }
        else if (kind == FX_PROP_NAME)
        {
            char name[ALE_NAME_MAX];
            if (chunk->ReadString(name, ALE_NAME_MAX) < 0)
                return;
            set->SetPropName(hash, name);
        }
        else if (kind == FX_PROP_PAIR)
        {
            unsigned long pair[2];
            if (chunk->ReadBytes(pair, 8) < 0)
                return;
            set->SetPropPair(hash, pair);
        }
        else if (kind == FX_PROP_SINGLE_RAMP)
        {
            AlchemyReaderRef<IRampSingle> ramp;
            set->GetPropSingleRamp(hash, &ramp.m_Pointer);
            ReadRampSingleBlock(chunk, ramp.m_Pointer);
        }
        else if (kind == FX_PROP_COLOR_RAMP)
        {
            AlchemyReaderRef<IRampColor> ramp;
            set->GetPropColorRamp(hash, &ramp.m_Pointer);
            ReadRampColorBlock(chunk, ramp.m_Pointer);
        }
        else if (kind == FX_PROP_ANIMATED_SINGLE)
        {
            AlchemyReaderRef<IFxAnimatedSingle> single;
            set->GetPropAnimatedSingle(hash, &single.m_Pointer);
            ReadAnimatedSingleBlock(chunk, single.m_Pointer);
        }
        else if (kind == FX_PROP_TRANSFORM)
        {
            AlchemyReaderRef<IAnimatedTransform> anim;
            set->GetPropTransform(hash, &anim.m_Pointer);
            ReadAnimatedTransform(chunk, anim.m_Pointer, versionBits);
        }
        else if (kind == FX_PROP_SINGLE_RAMP_RAMP)
        {
            AlchemyReaderRef<INestedSingleRamp> ramp;
            if (set->GetPropSingleRampRamp(hash, &ramp.m_Pointer) < 0)
            {
                ReleaseDescriptorSlot(ramp.m_Pointer);
                AlchemyReaderRef<IDAComponent> created;
                CreateRampKeyValue("FxRampSingleRamp", &created.m_Pointer);
                ramp.m_Pointer = static_cast<INestedSingleRamp*>(created.Detach());
            }
            if (ramp.m_Pointer != nullptr)
                ReadNestedSingleRamp(chunk, ramp.m_Pointer, versionBits);
        }
        else if (kind == FX_PROP_COLOR_RAMP_RAMP)
        {
            AlchemyReaderRef<IRampColorRamp> ramp;
            set->GetPropColorRampRamp(hash, &ramp.m_Pointer);
            if (ramp.m_Pointer != nullptr)
                ReadNestedColorRamp(chunk, ramp.m_Pointer, versionBits);
        }
        else if (kind == FX_PROP_ANIMATED_SINGLE_RAMP)
        {
            AlchemyReaderRef<INestedSingleRamp> ramp;
            if (set->GetPropAnimatedSingleRamp(hash, &ramp.m_Pointer) < 0)
            {
                ReleaseDescriptorSlot(ramp.m_Pointer);
                AlchemyReaderRef<IDAComponent> created;
                CreateRampKeyValue("FxAnimatedSingleRamp", &created.m_Pointer);
                ramp.m_Pointer = static_cast<INestedSingleRamp*>(created.Detach());
            }
            ReadAnimatedSingleRamp(chunk, ramp.m_Pointer, versionBits);
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_FXNodeLibraryCppPath, 0x345,
                  "Unknown type of property");
        }
    }


    // The node library loader's property loop (0x06228d44..0x06228dfd), using its
    // already-acquired set: {Type u16 (0 or a short read ends it), Hash (a short read ends
    // it), the hash remap table 0x062563a8, for a 1.0 file the type remap 0x06256390 on
    // the whole 16-bit type, FUN_062291a0}. Nothing a property does ends the loop.
    // Returns 0 when a zero type ended it, -1 on a short read.
    int ReadNodeLibProperties(ALEChunk* chunk, IFxNodePropertySet* set, unsigned long versionBits)
    {
        int result = 0;
        for (;;)
        {
            unsigned short type = 0;
            if (chunk->ReadBytes(&type, 2) < 0)
            {
                result = -1;
                break;
            }
            if (type == 0)
                break;
            unsigned long hash = 0;
            if (chunk->ReadBytes(&hash, 4) < 0)
            {
                result = -1;
                break;
            }
            hash = RemapNodeLibHash(hash);
            const unsigned long remappedType =
                RemapNodeLibKind((unsigned long)type, versionBits);
            ReadNodeLibProperty(chunk, set, hash, remappedType, versionBits);
        }
        return result;
    }

    namespace
    {
        // The context FUN_062281c0 hands LAB_06228350 ([ESP+0x24] = {0, &chunk, set}).
        struct NodeWriteContext
        {
            ALEChunk* chunk;
            IFxNodePropertySet* set;
        };

        // FUN_0622ace0 (Chunk, Ramp; cdecl): Mode (+0x30) and key count (+0x38) as one
        // byte each, then per key GetKeyTime (+0x20) and GetKeyValue (+0x24), four bytes
        // each. Write results are ignored throughout the writer.
        void WriteRampSingleBlock(ALEChunk* chunk, IRampSingle* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                float value = 0.0f;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &value);
                chunk->WriteBytes(&time, 4);
                chunk->WriteBytes(&value, 4);
            }
        }

        // FUN_0622ad90: the same over FxRampColor -- Mode +0x34, count +0x3c, GetKeyTime
        // +0x24, GetKeyRGB +0x28 (twelve bytes).
        void WriteRampColorBlock(ALEChunk* chunk, IRampColor* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                float rgb[3];
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyRGB(index, rgb);
                chunk->WriteBytes(&time, 4);
                chunk->WriteBytes(rgb, 0xC);
            }
        }

        // FUN_06227950 (Chunk, Single; cdecl): GetWeight (+0x1c), GetKeyCount (+0x14),
        // GetLoopType (+0x40); the weight (4), the loop type's low word and the count's
        // low word; per key (u16 index) a zeroed triple, GetKeyTime (+0x2c) and
        // GetKeyValue (+0x30), then the time (4) and the triple (12).
        void WriteAnimatedSingleBlock(ALEChunk* chunk, IFxAnimatedSingle* single)
        {
            float weight = 0.0f;
            single->GetWeight(&weight);
            const unsigned long keyCount = (unsigned long)single->GetKeyCount();
            unsigned long loopType = 0;
            single->GetLoopType(&loopType);
            chunk->WriteBytes(&weight, 4);
            chunk->WriteBytes(&loopType, 2);
            chunk->WriteBytes(&keyCount, 2);
            const unsigned short count = (unsigned short)keyCount;
            for (unsigned short index = 0; index < count; ++index)
            {
                float value[3] = {0.0f, 0.0f, 0.0f};
                float time = 0.0f;
                single->GetKeyTime(index, &time);
                single->GetKeyValue(index, value);
                chunk->WriteBytes(&time, 4);
                chunk->WriteBytes(value, 0xC);
            }
        }

        // The nested writers LAB_06228350 inlines for kinds 0x200 / 0x202 and FUN_06227ef0
        // for each channel: Mode (+0x30) and count (+0x38) bytes, then per key GetKeyTime
        // (+0x20), GetKeyValue (+0x24, AddRef'd) -> the time and the child block, and the
        // child released.
        void WriteRampSingleRampBlock(ALEChunk* chunk, INestedSingleRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IDAComponent* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, 4);
                WriteRampSingleBlock(chunk, static_cast<IRampSingle*>(child));
                if (child != nullptr)
                    child->Release();
            }
        }

        void WriteAnimatedSingleRampBlock(ALEChunk* chunk, INestedSingleRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IDAComponent* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, 4);
                WriteAnimatedSingleBlock(chunk, static_cast<IFxAnimatedSingle*>(child));
                if (child != nullptr)
                    child->Release();
            }
        }

        // Kind 0x201 inline (0x06228767): Mode +0x34, count +0x3c, GetKeyTime +0x24,
        // GetKeyValue +0x28 (AddRef'd), FUN_0622ad90 per child.
        void WriteRampColorRampBlock(ALEChunk* chunk, IRampColorRamp* ramp)
        {
            const unsigned char mode = (unsigned char)ramp->GetMode();
            const unsigned char count = (unsigned char)ramp->GetKeyCount();
            chunk->WriteBytes(&mode, 1);
            chunk->WriteBytes(&count, 1);
            for (unsigned char index = 0; index < count; ++index)
            {
                float time = 0.0f;
                IRampColor* child = nullptr;
                ramp->GetKeyTime(index, &time);
                ramp->GetKeyValue(index, &child);
                chunk->WriteBytes(&time, 4);
                WriteRampColorBlock(chunk, child);
                if (child != nullptr)
                    child->Release();
            }
        }

        // FUN_06227ef0 (Chunk, Anim; cdecl): GetPackedModes (+0x28) into header bytes 0..2,
        // UpdateChannelFlags (+0x18), GetChannelFlags (+0x1c); byte 3 = 0 when the flags
        // are 0x1ff, else 0x80 (`SETE; DEC; AND 0x80`); the four bytes; then unless the
        // flags are 0x1ff each of the nine channels (GetChild +0x14, AddRef'd) as a nested
        // animated-single ramp, released.
        void WriteAnimatedTransformBlock(ALEChunk* chunk, IAnimatedTransform* anim)
        {
            unsigned long modes[3] = {0, 0, 0};
            anim->GetPackedModes(&modes[0], &modes[1], &modes[2]);
            unsigned char header[4];
            header[0] = (unsigned char)modes[0];
            header[1] = (unsigned char)modes[1];
            header[2] = (unsigned char)modes[2];
            anim->UpdateChannelFlags();
            unsigned long flags = 0;
            anim->GetChannelFlags(&flags);
            header[3] = flags == CHANNEL_ALL_IDENTITY ? 0 : 0x80;
            chunk->WriteBytes(header, 4);
            if (flags == CHANNEL_ALL_IDENTITY)
                return;
            for (unsigned long channel = 0; channel < 9; ++channel)
            {
                IDAComponent* childObject = nullptr;
                anim->GetChild(channel, &childObject);
                INestedSingleRamp* const child = static_cast<INestedSingleRamp*>(childObject);
                WriteAnimatedSingleRampBlock(chunk, child);
                if (child != nullptr)
                    child->Release();
            }
        }

        // LAB_06228350 (Row, Context; cdecl), the save's enumeration callback: Node_ClassName
        // (0xF54EF296) is skipped (the save writes it before the list); the type is the
        // row's kind (low word), with 0x8000 when a bool reads non-zero (+0x1c); the type
        // (2) and hash (4); then per kind the getter and its bytes. Getter results are not
        // tested and no ramp is null-checked (every row a set enumerates is one its own
        // getters serve). Always returns 0, so the walk visits every row.
        int WriteNodeProperty(const NodePropertyRow* row, void* contextRaw)
        {
            if (row->hash == NODE_CLASS_NAME_HASH)
                return 0;
            NodeWriteContext* const context = static_cast<NodeWriteContext*>(contextRaw);
            ALEChunk* const chunk = context->chunk;
            IFxNodePropertySet* const set = context->set;
            const unsigned long hash = row->hash;
            const unsigned long kind = row->kind;

            unsigned short type = (unsigned short)kind;
            if (kind == FX_PROP_BOOL)
            {
                unsigned char value = 0;
                set->GetPropBool(hash, &value);
                if (value != 0)
                    type = (unsigned short)(type | NODE_LIB_TYPE_BOOL_SET);
            }
            chunk->WriteBytes(&type, 2);
            chunk->WriteBytes(&hash, 4);

            if (kind == FX_PROP_BOOL)
            {
            }
            else if (kind == FX_PROP_INT)
            {
                unsigned long value = 0;
                set->GetPropInt(hash, &value);
                chunk->WriteBytes(&value, 4);
            }
            else if (kind == FX_PROP_FLOAT)
            {
                float value = 0.0f;
                set->GetPropFloat(hash, &value);
                chunk->WriteBytes(&value, 4);
            }
            else if (kind == FX_PROP_SINGLE_RAMP)
            {
                IRampSingle* ramp = nullptr;
                set->GetPropSingleRamp(hash, &ramp);
                WriteRampSingleBlock(chunk, ramp);
                ramp->Release();
            }
            else if (kind == FX_PROP_COLOR_RAMP)
            {
                IRampColor* ramp = nullptr;
                set->GetPropColorRamp(hash, &ramp);
                WriteRampColorBlock(chunk, ramp);
                ramp->Release();
            }
            else if (kind == FX_PROP_ANIMATED_SINGLE)
            {
                IFxAnimatedSingle* single = nullptr;
                set->GetPropAnimatedSingle(hash, &single);
                WriteAnimatedSingleBlock(chunk, single);
                if (single != nullptr)
                    single->Release();
            }
            else if (kind == FX_PROP_NAME)
            {
                const char* name = nullptr;
                set->GetPropName(hash, &name);
                chunk->WriteString(name);
            }
            else if (kind == FX_PROP_PAIR)
            {
                unsigned long pair[2];
                set->GetPropPair(hash, pair);
                chunk->WriteBytes(pair, 8);
            }
            else if (kind == FX_PROP_TRANSFORM)
            {
                IAnimatedTransform* anim = nullptr;
                set->GetPropTransform(hash, &anim);
                WriteAnimatedTransformBlock(chunk, anim);
                if (anim != nullptr)
                    anim->Release();
            }
            else if (kind == FX_PROP_SINGLE_RAMP_RAMP)
            {
                INestedSingleRamp* ramp = nullptr;
                set->GetPropSingleRampRamp(hash, &ramp);
                WriteRampSingleRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else if (kind == FX_PROP_COLOR_RAMP_RAMP)
            {
                IRampColorRamp* ramp = nullptr;
                set->GetPropColorRampRamp(hash, &ramp);
                WriteRampColorRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else if (kind == FX_PROP_ANIMATED_SINGLE_RAMP)
            {
                INestedSingleRamp* ramp = nullptr;
                set->GetPropAnimatedSingleRamp(hash, &ramp);
                WriteAnimatedSingleRampBlock(chunk, ramp);
                if (ramp != nullptr)
                    ramp->Release();
            }
            else
            {
                // 0x062289a7.
                g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_FXNodeLibraryCppPath, 0x257,
                      "Unknown type of property");
            }
            return 0;
        }
    } // namespace

    // FUN_062281c0's per-node body (0x0622826f..0x062282f7): the node's set (outer +0x80),
    // its Node_ClassName (+0x48) as a string, the set's rows through LAB_06228350
    // (+0x5c), a zero u16, the set released. Write results are ignored; returns 0.
    int WriteNodeLibProperties(ALEChunk* chunk, IDAComponent* node)
    {
        struct PropertySetReference
        {
            PropertySetReference() : set(nullptr) {}
            ~PropertySetReference()
            {
                if (set != nullptr)
                    set->Release();
            }
            IFxNodePropertySet* set;
        } owner;
        AsFXNode(node)->GetPropertySet(&owner.set); // 0x06228280
        const char* className = nullptr;
        owner.set->GetPropName(NODE_CLASS_NAME_HASH, &className);
        chunk->WriteString(className);
        NodeWriteContext context;
        context.chunk = chunk;
        context.set = owner.set;
        owner.set->EnumerateProps(&WriteNodeProperty, &context);
        const unsigned short end = 0;
        chunk->WriteBytes(&end, 2);
        return 0;
    }

} // namespace AlchemyImpl

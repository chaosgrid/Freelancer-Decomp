// Shared helpers of the effects module: the names, name CRC, FDUMP reporting, node-library
// prototypes, field defaults, the module's component pointers and the 3D-math engine.
// Declared in Shared.h.
//
// Retail: alchemy.dll, Src\Alchemy\Alchemy.cpp and FxNodeLibrary.cpp.

#include "Shared.h"
#include "AlDrawContext.h"
#include "Port/BitCast.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

// CGenericFXObjectBase's definition, for IntegratePool / ApplyFieldsToPool (its friends);
// included here rather than in Shared.h to avoid an include cycle.
#include "GenericFXObjectBase.h"
#include "Appearances.h" // ParticleAppRecord (the g_PoolParticle record)

// The concrete ramp classes the node-lib readers construct with `new`, as retail does
// (FUN_06229eb0 / FUN_06229f00 children, the FUN_06227c70 IAnimatedSingle children).
#include "Ramp.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <intrin.h>
#include <xmmintrin.h>

// alchemy.dll shared helpers, and the definitions of the globals declared in
// Shared.h.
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

    // Kept for any reader of g_CRC32Table / g_CRC32Ready (Shared.h).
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
    const unsigned long ASSOC_EMITTER_APPEARANCE = 1;
    const unsigned long ASSOC_APPEARANCE_FIELD = 2;

    // Retail loads DACOM's FDUMP pointer and calls through it with no null test (e.g.
    // 0x06201511: MOV EAX,[->FDUMP]; CALL [EAX]); ours is statically initialised to
    // DefaultFdump (DACOM.cpp), so the port calls it unconditionally too.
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

} // namespace AlchemyImpl

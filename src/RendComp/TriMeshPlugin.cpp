// The TriMesh render plugin: FTriMeshAnim, the animated instance of a TriMesh archetype with its
// material and UV animation, FTriMeshPlugin, the plugin that creates and draws them, and the
// TriMesh factory's CreateInstance.
//
// FRenderPlugin, the base class, is declared in RenderPlugin.h and its instance-map methods are
// defined here. The TriMesh archetype data is declared in TriMesh.h and loaded in
// TriMeshArchetype.cpp.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMesh.cpp.

#include "RendComp.h"
#include "RenderPlugin.h"
#include "TriMesh.h"         // the TriMesh archetype (FTriMeshArch)
#include "msvcrt_compat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "common_misc.h"     // ICamera (the sphere draw reads the camera)
#include "render/shading.h" // IMaterialLibrary, FShadingPropertyValue (the sphere archetype)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <string>
#include <vector>

class FTriMeshAnim;

// DAT_06c37cac (five dwords): the archetype's
// texcoord-0 stream (+0x5C) saved while a TriMesh instance with a UV0 track draws.
static FRpVertexStream G_TriMeshSavedUv0;

static GENRESULT TriMeshAnimQueryInterface(FTriMeshAnim* Anim, const char* Iid, void** Out);

// DAT_06c37d80: the 0x400-byte buffer FUN_06c211a0 reads the "Tristrips" value into.
static char G_TriMeshProfileValue[0x400];

static GENRESULT TriMeshPluginReadProfile(int* Flag, const FRenderPluginDesc* Desc)
{
    if (Desc->Parent == nullptr || Desc->Engine == nullptr)
        return GR_INVALID_PARMS;
    ICOManager* Dacom = DACOM_Acquire();
    IProfileParser* First = nullptr;
    if (Dacom->QueryInterface(Iids::ProfileParser, (void**)(&First)) < 0)
    {
        if (First != nullptr)
            First->Release();
        return GR_OK;
    }
    IProfileParser* Parser = nullptr;
    if (First != nullptr)
    {
        Parser = First;
        Parser->AddRef();
    }
    if (Parser != nullptr ||
        Dacom->QueryInterface(Iids::ProfileParser, (void**)(&Parser)) == 0)
    {
        *Flag = 1;
        void* Section = Parser->OpenSection(G_NameTriMesh, 3);
        if (Section != nullptr)
        {
            if (Parser->GetString(Section, "Tristrips", G_TriMeshProfileValue,
                                  sizeof(G_TriMeshProfileValue)) != 0)
            {
                const char TokenChars[] = "0123456789truefalsynoxTRUEFALSYNOX+-";
                const size_t Span = std::strspn(G_TriMeshProfileValue, TokenChars);
                if (Span != 0)
                    G_TriMeshProfileValue[Span] = '\0';
                if (_stricmp(G_TriMeshProfileValue, "true") == 0)
                    *Flag = 1;
                else if (_stricmp(G_TriMeshProfileValue, "yes") == 0)
                    *Flag = 1;
                else if (_stricmp(G_TriMeshProfileValue, "false") == 0)
                    *Flag = 0;
                else if (_stricmp(G_TriMeshProfileValue, "no") == 0)
                    *Flag = 0;
                else if (std::strchr(G_TriMeshProfileValue, 'x') != nullptr ||
                         std::strchr(G_TriMeshProfileValue, 'X') != nullptr)
                    *Flag = (int)(std::strtoul(G_TriMeshProfileValue, nullptr, 16));
                else
                    *Flag = MsvcrtAtoi(G_TriMeshProfileValue);
            }
            Parser->CloseSection(Section);
        }
    }
    if (Parser != nullptr)
        Parser->Release();
    if (First != nullptr)
        First->Release();
    return GR_OK;
}

// MSVCRT _ftol: truncation towards zero into a 64-bit integer; the callers keep EAX.
static unsigned long TriMeshFtol(double Value)
{
    return (unsigned long)((long long)Value);
}

// Animated TriMesh instance with material and UV-animation facets.
class FTriMeshAnim : public IMesh
{
public:
    class FHookFacet : public IMatHookUp
    {
    public:
        FTriMeshAnim* Owner;

        explicit FHookFacet(FTriMeshAnim* InOwner)
            : Owner(InOwner)
        {
        }

        // LAB_06c29ac0 (this - 4, then LAB_06c29a00).
        GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
        {
            return Owner->QueryInterface(Iid, Out);
        }

        // LAB_06c27670 -> FUN_06c2b100, which returns 1.
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }

        unsigned long DACOM_API Release() override
        {
            return 1;
        }

        // LAB_06c29830: tail-jumps to the live archetype's (+0x10) IMatHookUp facet, slot 3.
        int DACOM_API HookUpMaterials() override
        {
            return Owner->MeshLive->HookFacet.HookUpMaterials();
        }
    };

    class FAnimFacet : public ITriMeshAnim
    {
    public:
        FTriMeshAnim* Owner;

        explicit FAnimFacet(FTriMeshAnim* InOwner)
            : Owner(InOwner)
        {
        }

        // LAB_06c29ad0 (this - 8, then LAB_06c29a00).
        GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
        {
            return Owner->QueryInterface(Iid, Out);
        }

        // LAB_06c27690 -> FUN_06c2b100, which returns 1.
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }

        unsigned long DACOM_API Release() override
        {
            return 1;
        }

        void AdvanceUvAnimation(float Dt) override
        {
            FTriMeshAnim* Anim = Owner;
            if (Anim->UvTrack == nullptr)
                return;
            const FTriMeshUvAnim* Uv = &Anim->MeshLive->UvAnim;
            float* Dest = (float*)((unsigned char*)Anim->UvTrack->Base);
            if (Uv->LookupCount == 0)
                return;
            const double Sum = (double)Dt + (double)Anim->Clock;
            Anim->Clock = (float)Sum;
            if (Sum >= (double)Uv->Period)
                Anim->Clock = (float)(Sum - (double)Uv->Period);
            const double Position = (double)Anim->Clock * (double)Uv->Fps;
            const unsigned long Frame = TriMeshFtol(Position) % (Uv->FrameCount - 1);
            const float T = (float)(Position - (double)((long)Frame));
            const unsigned long Count = Uv->LookupCount;
            if (Uv->Interpolate != 0)
            {
                const float* A = Uv->Frames + Count * Frame * 2;
                const float* B = Uv->Frames + (Count * Frame + Count) * 2;
                for (unsigned long Index = 0; Index < Count; ++Index)
                {
                    const long Slot = Uv->Lookup[Index];
                    if (Slot == -1)
                        continue;
                    const float U = (float)(
                        ((double)B[Index * 2] - A[Index * 2]) * T + A[Index * 2]);
                    const float V = (float)(
                        ((double)B[Index * 2 + 1] - A[Index * 2 + 1]) * T + A[Index * 2 + 1]);
                    Dest[Slot * 2] = U;
                    Dest[Slot * 2 + 1] = V;
                }
                return;
            }
            const unsigned long Previous = TriMeshFtol(
                ((double)Anim->Clock - (double)Dt) * (double)Uv->Fps);
            if (Frame == Previous)
                return;
            const float* A = Uv->Frames + Count * Frame * 2;
            for (unsigned long Index = 0; Index < Count; ++Index)
            {
                const long Slot = Uv->Lookup[Index];
                if (Slot == -1)
                    continue;
                Dest[Slot * 2] = A[Index * 2];
                Dest[Slot * 2 + 1] = A[Index * 2 + 1];
            }
        }
    };

    FHookFacet HookFacet;         // +0x04
    FAnimFacet AnimFacet;         // +0x08
    FTriMeshArch* Mesh;           // +0x0C
    FTriMeshArch* MeshLive;       // +0x10
    FRpVertexStream* UvTrack;     // +0x14 operator new(0x14), FUN_06c24c60 copy of the UV0 stream
    float Clock;                  // +0x18 UV0_anim clock (LAB_06c293a0)
    InstanceIndex InstId;                 // +0x1C

    // FUN_06c292b0.
    FTriMeshAnim()
        : HookFacet(this)
        , AnimFacet(this)
        , Mesh(nullptr)
        , MeshLive(nullptr)
        , UvTrack(nullptr)
        , Clock(0.0f)
        , InstId(InvalidInstanceIndex)
    {
    }

    // FUN_06c29310: an archetype with UV0_anim lookup entries (+0x8C) also gets a 0x14 track
    // copied from its texcoord-0 stream (+0x5C) with SrcCount (+0x88) indices (FUN_06c24c60).
    int Init(FTriMeshArch* InMesh, InstanceIndex InInstId)
    {
        MeshLive = InMesh;
        Mesh = InMesh;
        InstId = InInstId;
        if (InMesh->UvAnim.LookupCount > 0)
        {
            UvTrack = new FRpVertexStream;
            TriMeshStreamCopy(&InMesh->Vertices.Tex[0], UvTrack, InMesh->Vertices.SrcCount);
        }
        return 0;
    }

    // FUN_06c29360; a track is freed with FUN_06c23dc0.
    int Reset()
    {
        MeshLive = nullptr;
        Mesh = nullptr;
        InstId = InvalidInstanceIndex;
        if (UvTrack != nullptr)
        {
            TriMeshStreamFree(UvTrack);
            delete UvTrack;
            UvTrack = nullptr;
        }
        return 0;
    }

    int Draw(ICamera* Camera, unsigned long Flags, const void* ExtraXform, IMaterial* Extra)
    {
        if (MeshLive == nullptr || InstId == InvalidInstanceIndex)
            return 0;
        const Transform* CameraView = nullptr;
        const Transform* World = nullptr;
        PipelineApplySubmit(Camera, InstId, ExtraXform, &CameraView, &World);

        FTriMeshArch* Arch = MeshLive;
        FRpVertexSrcDesc* Desc = &Arch->Vertices;
        unsigned long DrawFlags = Flags | 0xC;
        if (UvTrack != nullptr)
        {
            G_TriMeshSavedUv0 = Desc->Tex[0];
            Desc->Tex[0] = *UvTrack;
            DrawFlags &= ~0x4ul;
        }

        FVertexMemoryLock Lock;
        std::memset(&Lock, 0, sizeof(Lock));
        if (Desc->Flags != 0 && (DrawFlags & 0x80) == 0)
        {
            if (!Arch->GetPrebuiltListing(&Lock.Listing.VertexBuffer))
            {
                IVertexBufferManager* Manager = G_VbManager;
                if (Manager->LockVertexMemory(Desc->SrcFvf, Desc->SrcCount, &Lock) >= 0)
                {
                    Manager->CopyVertexData(Lock.Vertices, Lock.Listing.Fvf, Desc, 0, Desc->SrcCount);
                    Manager->UnlockVertexMemory(&Lock);
                }
            }
        }

        FMaterialSubmitContext Context;
        std::memset(&Context, 0, sizeof(Context));
        Context.Inst = InstId;
        Context.World = World;
        Context.View = CameraView;
        Context.VbListing = &Lock.Listing;
        for (size_t Index = 0; Index < Arch->Groups.size(); ++Index)
        {
            FTriMeshGroup* Group = Arch->Groups[Index];
            if (Group->Vertices != Group->SharedVertices)
                Context.VbListing = nullptr;
            Context.SourceVertices = Group->Vertices;
            Context.Indices = Group->Indices;
            IMaterial* Material = Group->Material;
            Context.MaterialContext = Group->MaterialContext;
            Context.ReplacedMaterial = nullptr;
            if (Extra != nullptr)
            {
                Context.ReplacedMaterial = Material;
                Context.MaterialContext = Group->MaterialContext;
                Material = Extra;
            }
            if (Group->IndexCount == 0 || Material == nullptr)
                continue;
            Material->Bind(&Context);
            Material->Submit(&Context, Group->Type, Group->MinIndex, Group->MaxIndex - Group->MinIndex + 1, 0,
                             Group->IndexCount, DrawFlags);
            Material->Teardown(&Context);
            if ((long)Group->Bucket >= 2)
                Context.VbListing = nullptr;
        }

        if (UvTrack != nullptr)
            Desc->Tex[0] = G_TriMeshSavedUv0;
        return 1;
    }

    // FUN_06c292f0: the vtables reset, then FUN_06c29360.
    virtual ~FTriMeshAnim()
    {
        Reset();
    }

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
    {
        if (Iids::Equal(Iid, Iids::Mesh))
        {
            *Out = static_cast<IMesh*>(this);
            return GR_OK;
        }
        if (Iids::Equal(Iid, Iids::MatHookUp))
        {
            *Out = static_cast<IMatHookUp*>(&HookFacet);
            return GR_OK;
        }
        if (Iids::Equal(Iid, Iids::DAComponent))
        {
            *Out = static_cast<IMesh*>(this);
            return GR_OK;
        }
        if (Iids::Equal(Iid, Iids::TriMeshAnim))
        {
            *Out = static_cast<ITriMeshAnim*>(&AnimFacet);
            return GR_OK;
        }
        return (GENRESULT)-1;
    }

    // FUN_06c2b100: returns 1.
    unsigned long DACOM_API AddRef() override
    {
        return 1;
    }

    unsigned long DACOM_API Release() override
    {
        return 1;
    }

    // LAB_06c29850..LAB_06c299f0: each tail-jumps to the same IMesh slot of the live archetype
    // (+0x10).
    int DACOM_API ResetMesh() override
    {
        return MeshLive->ResetMesh();
    }
    int DACOM_API NoOp() override
    {
        return MeshLive->NoOp();
    }
    int DACOM_API RefreshMaterials(unsigned long Flags) override
    {
        return MeshLive->RefreshMaterials(Flags);
    }
    // LAB_06c29880.
    int DACOM_API RejectOperation(void*) override
    {
        return -7;
    }
    // LAB_06c29890.
    int DACOM_API RejectOperation() override
    {
        return -7;
    }
    int DACOM_API GetFaceGroupCount(int* Out) override
    {
        return MeshLive->GetFaceGroupCount(Out);
    }
    int DACOM_API OpenFaceGroup(int Index, int Mode) override
    {
        return MeshLive->OpenFaceGroup(Index, Mode);
    }
    int DACOM_API CloseFaceGroup() override
    {
        return MeshLive->CloseFaceGroup();
    }
    int DACOM_API AddFaceGroup(void* A) override
    {
        return MeshLive->AddFaceGroup(A);
    }
    int DACOM_API RemoveFaceGroup(int Index) override
    {
        return MeshLive->RemoveFaceGroup(Index);
    }
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* Out) override
    {
        return MeshLive->GetFaceGroupPrimitiveType(Out);
    }
    int DACOM_API GetFaceGroupMaterial(IMaterial** Out) override
    {
        return MeshLive->GetFaceGroupMaterial(Out);
    }
    int DACOM_API SetFaceGroupMaterial(IMaterial* Material) override
    {
        return MeshLive->SetFaceGroupMaterial(Material);
    }
    int DACOM_API GetFaceGroupMaterialContext(void** Out) override
    {
        return MeshLive->GetFaceGroupMaterialContext(Out);
    }
    int DACOM_API SetFaceGroupMaterialContext(void* A) override
    {
        return MeshLive->SetFaceGroupMaterialContext(A);
    }
    int DACOM_API OpenFaceGroupChannels(unsigned long Flags) override
    {
        return MeshLive->OpenFaceGroupChannels(Flags);
    }
    int DACOM_API CloseFaceGroupChannels() override
    {
        return MeshLive->CloseFaceGroupChannels();
    }
    int DACOM_API LockFaceGroupChannels(unsigned long Mask) override
    {
        return MeshLive->LockFaceGroupChannels(Mask);
    }
    int DACOM_API UnlockFaceGroupChannels() override
    {
        return MeshLive->UnlockFaceGroupChannels();
    }
    int DACOM_API GetFaceGroupData(int Channel, void** A, void** B, void** C, void** D) override
    {
        return MeshLive->GetFaceGroupData(Channel, A, B, C, D);
    }
    int DACOM_API SetFaceGroupData(int Channel, void* A, void* B, void* C, void* D) override
    {
        return MeshLive->SetFaceGroupData(Channel, A, B, C, D);
    }
    int DACOM_API GetFaceGroupIndices(int Channel, void** A, void** B) override
    {
        return MeshLive->GetFaceGroupIndices(Channel, A, B);
    }
    int DACOM_API SetFaceGroupIndices(int Channel, void* Src, int Count) override
    {
        return MeshLive->SetFaceGroupIndices(Channel, Src, Count);
    }
    int DACOM_API GetFaceGroupIndexCount(int Selector, void** Out) override
    {
        return MeshLive->GetFaceGroupIndexCount(Selector, Out);
    }
    int DACOM_API SetFaceGroupIndexCount(int Selector, int Count) override
    {
        return MeshLive->SetFaceGroupIndexCount(Selector, Count);
    }
    int DACOM_API AddFaceGroupChannels(unsigned long Flags) override
    {
        return MeshLive->AddFaceGroupChannels(Flags);
    }
    int DACOM_API RemoveFaceGroupChannels(unsigned long Flags) override
    {
        return MeshLive->RemoveFaceGroupChannels(Flags);
    }
};

static GENRESULT TriMeshAnimQueryInterface(FTriMeshAnim* Anim, const char* Iid, void** Out)
{
    return Anim->QueryInterface(Iid, Out);
}

// The IRenderComponent tick argument is a float passed in a dword stack slot.
static float TickArgAsFloat(void* Arg)
{
    const unsigned long Bits =
        (unsigned long)((uintptr_t)Arg);
    float Value = 0.0f;
    std::memcpy(&Value, &Bits, sizeof(Value));
    return Value;
}

// FUN_06c25730 (thiscall on the archetype): operator new(0x20). A failed init returns -1
// without freeing the instance.
int FTriMeshArch::CreateInstance(InstanceIndex InstId, FTriMeshAnim** Out)
{
    *Out = nullptr;
    FTriMeshAnim* Anim = new FTriMeshAnim();
    if (Anim->Init(this, InstId) < 0)
        return -1;
    *Out = Anim;
    return 0;
}

FTriMeshAnim* FRenderPlugin::FindInstance(void* InstId)
{
    if (bLastHit != 0 && LastHitKey == InstId)
    {
        HitCount += 1;
        return LastHitAnim;
    }
    std::map<long, FTriMeshAnim*>::iterator Found = InstanceMap.find(reinterpret_cast<long>(InstId));
    if (Found == InstanceMap.end())
        return nullptr;
    LastHitKey = InstId;
    LastHitAnim = Found->second;
    bLastHit = 1;
    return LastHitAnim;
}

void FRenderPlugin::ClearLastHit(void* InstId)
{
    if (bLastHit != 0 && LastHitKey == InstId)
    {
        bLastHit = 0;
        LastHitKey = nullptr;
        LastHitAnim = nullptr;
    }
}

void FRenderPlugin::DropInstance(void* InstId)
{
    LookupCount += 1;
    FTriMeshAnim* Anim = FindInstance(InstId);
    if (Anim == nullptr)
        return;
    Anim->Reset();
    delete Anim;
    ClearLastHit(InstId);
    InstanceMap.erase(reinterpret_cast<long>(InstId));
}

void FRenderPlugin::TickInstance(void* InstId, void* Arg)
{
    LookupCount += 1;
    FTriMeshAnim* Anim = FindInstance(InstId);
    if (Anim == nullptr)
        return;
    // FUN_06c21940: the instance's ITriMeshAnim facet (+8), slot 3.
    Anim->AnimFacet.AdvanceUvAnimation(TickArgAsFloat(Arg));
}

void FRenderPlugin::TickAllInstances(void* Arg)
{
    std::map<long, FTriMeshAnim*>::iterator Walk = InstanceMap.begin();
    for (; Walk != InstanceMap.end(); ++Walk)
    {
        FTriMeshAnim* Anim = Walk->second;
        if (Anim != nullptr)
            Anim->AnimFacet.AdvanceUvAnimation(TickArgAsFloat(Arg));
    }
}

void FRenderPlugin::DestroyInstanceMap()
{
    InstanceMap.clear();
}

FRenderPlugin::~FRenderPlugin()
{
    DestroyInstanceMap();
}

int DACOM_API FRenderPlugin::BindMeshInstance(InstanceIndex InstId, void* Handle)
{
    if (Handle == (void*)((intptr_t)-1) || Handle == nullptr)
        return -1;
    LookupCount += 1;
    FTriMeshAnim* Anim = FindInstance((void*)InstId);
    if (Anim == nullptr)
        return -1;
    if (Anim->MeshLive != Anim->Mesh)
        return -1;
    Anim->Mesh = static_cast<FTriMeshArch*>(Handle);
    Anim->MeshLive = static_cast<FTriMeshArch*>(Handle);
    return 0;
}

int DACOM_API FRenderPlugin::QueryMeshInstance(InstanceIndex InstId, void* /*Handle*/, const char* Iid, void** Out)
{
    LookupCount += 1;
    FTriMeshAnim* Anim = FindInstance((void*)InstId);
    if (Anim == nullptr)
        return -1;
    return (TriMeshAnimQueryInterface(Anim, Iid, Out) >= 0) ? 0 : -1;
}

class FTriMeshPlugin : public FRenderPlugin
{
public:
    int Tristrips; // retail +0x30: FUN_06c211a0 fills it, Claim LAB_06c21450 passes it on

    FTriMeshPlugin()
        : Tristrips(1)
    {
    }

    ~FTriMeshPlugin()
    {
        std::map<long, FTriMeshAnim*>::iterator Walk = InstanceMap.begin();
        for (; Walk != InstanceMap.end(); ++Walk)
        {
            char Line[0x2000];
            _snprintf(Line, sizeof(Line), "TriMesh: dtor: instance %d dangling\n",
                      (int)Walk->first);
            RendCompFdumpAt(kFdumpNotice, G_FileTriMesh, 0x86, Line);
        }
    }

    // FUN_06c211a0, see TriMeshPluginReadProfile.
    GENRESULT Initialize(const FRenderPluginDesc* Desc)
    {
        return TriMeshPluginReadProfile(&Tristrips, Desc);
    }

    // LAB_06c214d0; the clone is FUN_06c24aa0.
    int DACOM_API CloneHandle(void* Handle) override
    {
        if (Handle == (void*)G_HandleFail || Handle == nullptr)
            return (int)G_HandleFail;
        FTriMeshArch* Clone = nullptr;
        if (static_cast<FTriMeshArch*>(Handle)->Clone(&Clone) < 0 || Clone == nullptr)
            return (int)G_HandleFail;
        return (int)((intptr_t)Clone);
    }

    int DACOM_API CreateMeshInstance(InstanceIndex InstId, void* Handle) override
    {
        if (IrcHandleOk(Handle) == 0)
            return 0;
        LookupCount += 1;
        if (FindInstance((void*)InstId) != nullptr)
            return 1;
        FTriMeshArch* Arch = static_cast<FTriMeshArch*>(Handle);
        FTriMeshAnim* Anim = nullptr;
        if (Arch->CreateInstance(InstId, &Anim) < 0)
            return 0;
        InstanceMap[InstId] = Anim;
        LastHitKey = (void*)InstId;
        LastHitAnim = Anim;
        bLastHit = 1;
        Vector Center;
        Center.x = 0.0f;
        Center.y = 0.0f;
        Center.z = 0.0f;
        float Radius = 0.0f;
        Arch->GetSphere(&Center, &Radius);
        G_Engine->SetInstanceExtent(InstId, 1, Radius, &Center);
        return 1;
    }

    int DACOM_API UpdateMeshInstance(InstanceIndex InstId, void* Arg) override
    {
        TickInstance((void*)InstId, Arg);
        return 0;
    }

    int DACOM_API UpdateMeshInstances(void* InstId) override
    {
        TickAllInstances(InstId);
        return 0;
    }

    int DACOM_API Claim(IFileSystem* File) override
    {
        FTriMeshArch* Arch = new FTriMeshArch();
        if (Arch->ResetMesh() >= 0 &&
            Arch->Load(File, G_Pipeline, G_VbManager,
                       G_MaterialLibrary, Tristrips) >= 0)
            return (int)((intptr_t)Arch);
        delete Arch;
        return (int)G_HandleFail;
    }

    // FUN_06c21510: the dtor FUN_06c22550 and free -- no reference count. Retail leaves EAX
    // unset; the port returns 0.
    int DACOM_API DestroyHandle(void* Handle) override
    {
        if (Handle == (void*)G_HandleFail || Handle == nullptr)
            return 0;
        delete (FTriMeshArch*)Handle;
        return 0;
    }

    // LAB_06c215a0: mode 0 / 2 = triangle count (FUN_06c26220), 3 = vertex count (FUN_06c26260).
    int DACOM_API QueryGeometry(void* Handle, int /*Lod*/, void* A, void* B, void* /*C*/, int* Out,
                         void* /*E*/) override
    {
        if (IrcHandleOk(Handle) == 0)
            return 0;
        const int QueryMode = (int)((intptr_t)A);
        const unsigned long Flags = (unsigned long)((uintptr_t)B);
        if (QueryGeometryCanWrite(QueryMode, Flags, Out) == 0)
            return 0;
        FTriMeshArch* Mesh = static_cast<FTriMeshArch*>(Handle);
        int* CountOut = Out;
        if (QueryMode == 3)
            *CountOut = Mesh->VertexCount();
        else
            *CountOut = Mesh->TriangleCount();
        return 1;
    }

    // LAB_06c21620; the FUN_06c25790 result is not checked.
    int DACOM_API GetBounds(void* Handle, float /*Lod*/, float* Out) override
    {
        if (IrcHandleOk(Handle) == 0)
            return 0;
        static_cast<FTriMeshArch*>(Handle)->GetBox(Out);
        return 1;
    }

    // LAB_06c219a0; the FUN_06c25d40 result is not checked.
    int DACOM_API GetCentroid(void* Handle, float /*Lod*/, void* Out) override
    {
        if (IrcHandleOk(Handle) == 0)
            return 0;
        static_cast<FTriMeshArch*>(Handle)->GetCenter(static_cast<Vector*>(Out));
        return 1;
    }

    int DACOM_API SplitByPlane(void* Handle, float* A, void* B, void** C, void** D, void* E, void* /*F*/) override
    {
        if (IrcHandleOk(Handle) == 0)
            return 0;
        FTriMeshArch* Mesh = static_cast<FTriMeshArch*>(Handle);
        float PlaneD = 0.0f;
        std::memcpy(&PlaneD, &B, sizeof(PlaneD));
        const unsigned char SplitFlags = (unsigned char)((uintptr_t)E);
        FTriMeshArch* Front = nullptr;
        FTriMeshArch* Back = nullptr;
        if (Mesh->SplitByPlane((const float*)A, PlaneD, SplitFlags, &Front, &Back) < 0)
            return 0;
        void* FrontValue = Front;
        if (FrontValue == nullptr)
            FrontValue = (void*)((intptr_t)-1);
        *C = FrontValue;
        void* BackValue = Back;
        if (BackValue == nullptr)
            BackValue = (void*)((intptr_t)-1);
        *D = BackValue;
        return 1;
    }

    int DACOM_API RenderInstance(ICamera* Camera, void* /*Handle*/, InstanceIndex Inst, unsigned long Flags,
                         const Transform* Xform, void* Extra) override
    {
        LookupCount += 1;
        FTriMeshAnim* Anim = FindInstance((void*)Inst);
        if (Anim == nullptr)
            return 0;
        unsigned long Remapped = 0;
        if ((Flags & 0x4000) == 0)
            Remapped = 0x40;
        if ((Flags & 0x1000) != 0)
            Remapped |= 0x2;
        if ((Flags & 0x8000) != 0)
            Remapped |= 0x80;
        return Anim->Draw(Camera, Remapped, Xform, static_cast<IMaterial*>(Extra));
    }
};

// LAB_06c22210 (factory table 06c360b0 slot 3). Only a 0x10 AGGDESC whose name matches the
// factory's (else *Out = 0, -3); then calloc(1, 0x38), the ctor and FUN_06c211a0; a failure
// runs the dtor FUN_06c21080 and frees the plugin.
GENRESULT DACOM_API CTriMeshFactory::CreateInstance(AGGDESC* Desc, void** Out)
{
    FRenderPluginDesc* Extended = reinterpret_cast<FRenderPluginDesc*>(Desc);
    if (Extended->Size != 0x10 || std::strcmp(Extended->Name, Name) != 0)
    {
        *Out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    FTriMeshPlugin* Plugin = new (std::nothrow) FTriMeshPlugin();
    if (Plugin == nullptr)
    {
        *Out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    const GENRESULT Result = Plugin->Initialize(Extended);
    if (Result != GR_OK)
    {
        delete Plugin;
        *Out = nullptr;
        return Result;
    }
    *Out = static_cast<IRenderComponent*>(Plugin);
    return Result;
}

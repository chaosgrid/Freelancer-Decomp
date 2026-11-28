// The VMesh part archetype (IVMeshPart: claim, hook-up to materials, prepare, draw).
//
// The classes are declared in VMeshPart.h; the VMesh render plugin that creates and draws the part
// is in VMeshPlugin.cpp.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMPartArch.cpp (06c308c0..06c31e35).

#include "VMeshPart.h"
#include "RendComp.h"
#include "common_misc.h"
#include "render/shading.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

// FUN_06c30920: vtables, Data 0, UseCount 0, Cursor -1, Ref 0, then the no-op FUN_06c2f5e0.
// The vertex descriptor is left as allocated.
FVMeshPart::FVMeshPart()
    : Cursor(-1)
    , UseCount(0)
    , Data(nullptr)
    , Ref(nullptr)
{
    Mesh.Owner = this;
    Hook.Owner = this;
    Renderable.Owner = this;
}

FVMeshPart::~FVMeshPart()
{
    Mesh.CloseFaceGroup();
    if (Data != nullptr)
    {
        for (unsigned int Index = 0; Index < Ref->FacegroupCount; ++Index)
        {
            IMaterial** Slot = &Data->Materials[Ref->FacegroupStart + Index];
            if (*Slot != nullptr)
            {
                (*Slot)->Release();
                *Slot = nullptr;
            }
        }
        if (Data != nullptr)
        {
            Data->Release();
            Data = nullptr;
        }
    }
    delete[] (const unsigned char*)Ref;
    Ref = nullptr;
    if (Data != nullptr)
    {
        Data->Release();
        Data = nullptr;
    }
}

// LAB_06c31d10: exact compares, no AddRef. "1.11_IVMeshLibrary" -> this; IMesh -> +4;
// IMatHookUp -> +8; IRenderableMesh -> +0xC; IDAComponent -> +4. A miss returns -1 and leaves
// Out alone. (Retail also writes 0 and returns 0 for a null this, which C++ cannot reach.)
GENRESULT DACOM_API FVMeshPart::QueryInterface(const char* Iid, void** Out)
{
    if (std::strcmp(Iid, Iids::VMeshLibrary) == 0)
    {
        *Out = static_cast<IVMeshPart*>(this);
        return 0;
    }
    if (std::strcmp(Iid, Iids::Mesh) == 0)
    {
        *Out = static_cast<IMesh*>(&Mesh);
        return 0;
    }
    if (std::strcmp(Iid, Iids::MatHookUp) == 0)
    {
        *Out = static_cast<IMatHookUp*>(&Hook);
        return 0;
    }
    if (std::strcmp(Iid, Iids::RenderableMesh) == 0)
    {
        *Out = static_cast<IRenderableMesh*>(&Renderable);
        return 0;
    }
    if (std::strcmp(Iid, Iids::DAComponent) == 0)
    {
        *Out = static_cast<IMesh*>(&Mesh);
        return 0;
    }
    return -1;
}

// FUN_06c2b100: the part is not reference counted.
unsigned long DACOM_API FVMeshPart::AddRef()
{
    return 1;
}

unsigned long DACOM_API FVMeshPart::Release()
{
    return 1;
}

// FUN_06c30900.
FVmeshRef* DACOM_API FVMeshPart::GetRef()
{
    return Ref;
}

// FUN_06c30910.
FVmeshDataHeader* DACOM_API FVMeshPart::GetHeader()
{
    if (Data == nullptr)
        return nullptr;
    return Data->Header;
}

const FVmeshFacegroup* FVMeshPart::Facegroups() const
{
    return reinterpret_cast<const FVmeshFacegroup*>(
        Data->Header + 1);
}

// FUN_06c31160: the channel test on the VMeshData header FVF.
bool FVMeshPart::ChannelPresent(unsigned int ChannelId) const
{
    return VMeshChannelPresent(Data->Header->Fvf, ChannelId);
}

// FUN_06c31110: sum of IndexCount / 3 (signed division) over the part's facegroups.
int FVMeshPart::TriangleCount() const
{
    int Total = 0;
    const FVmeshFacegroup* Facegroup = Facegroups() + Ref->FacegroupStart;
    for (int Remaining = Ref->FacegroupCount; Remaining > 0; --Remaining)
    {
        Total += (int)Facegroup->IndexCount / 3;
        Facegroup += 1;
    }
    return Total;
}

int FVMeshPart::Claim(IFileSystem* File)
{
    FFileSystemDesc Desc;
    std::memset(&Desc, 0, sizeof(Desc));
    Desc.ComponentName = "FileSystem";
    Desc.Access = GENERIC_READ;
    Desc.ShareMode = FILE_SHARE_READ;
    Desc.Creation = OPEN_EXISTING;
    Desc.Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    Desc.Path = "VMeshRef";
    Desc.Size = offsetof(FFileSystemDesc, MemBuffer);
    Desc.FindHandle = 0xFFFFFFFF;
    const int Handle = File->OpenByDesc(&Desc);
    if (Handle != -1)
    {
        const unsigned long Size = File->GetSize((unsigned long)Handle, 0);
        FVmeshRef* Buffer = reinterpret_cast<FVmeshRef*>(new unsigned char[(Size / sizeof(FVmeshRef)) * sizeof(FVmeshRef)]);
        unsigned long ReadCount = 0;
        if (File->Read((unsigned long)Handle, Buffer, Size, &ReadCount, 0) != 0)
            Ref = Buffer;
        else
            delete[] (const unsigned char*)Buffer;
        File->CloseFile((unsigned long)Handle);
    }
    Hook.HookUpMaterials();
    return 0;
}

int FVMeshPart::HookUp()
{
    unsigned char bFailed = 0;
    if (Data == nullptr)
    {
        FVmeshKey Key;
        Key.Name = nullptr;
        Key.Crc = Ref->Crc;
        FVmeshData* Found = VMeshDataFind(&Key);
        if (Data != Found)
        {
            if (Data != nullptr)
            {
                Data->Release();
                Data = nullptr;
            }
            Data = Found;
            if (Found != nullptr)
                VMeshDataAddRef(Found);
        }
        if (Data == nullptr)
            return -1;
        VMeshBuildVertexDesc(Data->Header, Ref->VertexStart, Ref->VertexCount, &VertexDesc);
    }
    if (G_MaterialLibrary == nullptr)
        return -1;

    IMaterialLibrary* Library = G_MaterialLibrary;
    for (unsigned int Index = 0; Index < Ref->FacegroupCount; ++Index)
    {
        const unsigned int GroupIndex = Ref->FacegroupStart + Index;
        const FVmeshFacegroup* Facegroup = Facegroups() + GroupIndex;
        IMaterial** Slot = &Data->Materials[GroupIndex];
        IMaterial* Previous = *Slot;
        const unsigned long Crc = Facegroup->MaterialCrc;
        bool bFound = false;
        if (Crc != 0)
        {
            unsigned long Query[2];
            Query[0] = 0;
            Query[1] = Crc;
            bFound = Library->FindMaterialByCrc(Query, Slot) >= 0;
        }
        if (bFound)
        {
            if (Previous != nullptr)
                Previous->Release();
        }
        else
        {
            char Message[0x2000];
            std::sprintf(Message, " VMESH: couldnt find material %u", Facegroup->MaterialCrc);
            RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0x2B9, Message);
            *Slot = Previous;
            bFailed = 1;
        }
    }
    if (bFailed != 0)
        return (int)0xFFFFFFF8;
    return 0;
}

// FUN_06c31950 (thiscall, RET 8) -> AL. The group's VB must select (FUN_06c2d4a0); the
// listing gets {VB, FVF, base vertex + VMeshRef.VertexStart}; the IB is made current with
// that base vertex (FUN_06c2d5a0) and the scratch gets {IB, start index + IndexStart}.
bool DACOM_API FVMeshPart::Prepare(FVbListing* ListingArg, FIbScratch* ScratchArg)
{
    FVbListing* Listing = ListingArg;
    FIbScratch* Scratch = ScratchArg;
    int Result = -1;
    if (Data == nullptr || Data->Group == nullptr)
        return Result >= 0;
    FVmeshGroup* Group = Data->Group;
    if (Group->EnsureVb() < 0)
        return false;
    Listing->VertexBuffer = Data->VertexBuffer;
    Listing->Fvf = Data->Fvf;
    Listing->BaseVertex = Data->BaseVertex;
    Listing->BaseVertex += Ref->VertexStart;
    Result = Group->EnsureIb(Listing->BaseVertex);
    if (Result >= 0)
    {
        Scratch->IndexBuffer = Data->IndexBuffer;
        Scratch->Bias = Data->StartIndex;
        Scratch->Bias += Ref->IndexStart;
    }
    return Result >= 0;
}

bool DACOM_API FVMeshPart::Draw(ICamera* Camera, InstanceIndex Inst, unsigned long Flags,
                                const Transform* Xform, IMaterial* Override)
{
    if (Data == nullptr)
        return false;
    const Transform* View = (Camera->GetViewTransform());
    const Transform* World = static_cast<const Transform*>(G_Engine->GetInstanceTransform(Inst));
    if ((Flags & 0x200) == 0)
    {
        int State = 1;
        G_Pipeline->GetPipelineState(Render::PipelineStateViewspaceLights, &State);
        if (State != 0)
        {
            Transform Product;
            if (Xform != nullptr)
            {
                Transform Local;
                MathEngineCached(G_MathVMesh)->MulTransform(Local, *Xform, *World);
                const Transform LocalCopy = Local;
                MathEngineCached(G_MathVMesh)->MulTransform(Product, *View, LocalCopy);
            }
            else
                MathEngineCached(G_MathVMesh)->MulTransform(Product, *View, *World);
            const Transform ProductCopy = Product;
            const Transform Modelview = ProductCopy;
            G_Pipeline->SetModelview(&Modelview);
        }
        else if (Xform != nullptr)
        {
            Transform Local;
            MathEngineCached(G_MathVMesh)->MulTransform(Local, *Xform, *World);
            const Transform Unused = Local;
            (void)Unused;
            G_Pipeline->SetWorld(World);
        }
        else
        {
            G_Pipeline->SetWorld(World);
            G_Pipeline->SetView(View);
        }
    }
    Flags |= kMaterialSubmitKeepVertices | kMaterialSubmitKeepIndices | kMaterialSubmitUseBuffers;

    const FVmeshDataHeader* Header = Data->Header;
    FVbListing Listing;
    FIbScratch Scratch;
    FMaterialSubmitContext Context;
    Context.Inst = Inst;
    Context.World = World;
    Context.View = View;
    Context.SourceVertices = &VertexDesc;
    Context.Indices = (unsigned short*)(
        (unsigned char*)((const unsigned char*)Header) + 0x10 +
        (unsigned long)Header->FaceGroups * 0xC +
        (unsigned long)Ref->IndexStart * 2);
    Context.VbListing = &Listing;
    Context.IbScratch = &Scratch;
    Context.MaterialContext = 0;

    unsigned long IndexStart = 0;
    const unsigned int FacegroupCount = Ref->FacegroupCount;
    for (unsigned int Index = 0; Index < FacegroupCount; ++Index)
    {
        const unsigned int GroupIndex = Ref->FacegroupStart + Index;
        const FVmeshFacegroup* Facegroup = Facegroups() + GroupIndex;
        IMaterial* Material = Data->Materials[GroupIndex];
        Context.ReplacedMaterial = nullptr;
        if (Override != nullptr)
        {
            Context.ReplacedMaterial = Material;
            Material = Override;
        }
        if (Material != nullptr)
        {
            if (!Prepare(&Listing, &Scratch))
                return false;
            Material->Bind(&Context);
            const unsigned short VertexCount =
                (unsigned short)(Facegroup->VertexEnd - Facegroup->VertexBegin + 1);
            Material->Submit(&Context, Header->PrimitiveType, Facegroup->VertexBegin, VertexCount,
                             IndexStart, Facegroup->IndexCount, Flags);
            Material->Teardown(&Context);
        }
        IndexStart += Facegroup->IndexCount;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// IMesh face. Every body reaches the part through Owner (retail: this - 4).
// ---------------------------------------------------------------------------------------

// LAB_06c31e00: this-adjust thunk to LAB_06c31d10.
GENRESULT DACOM_API FVMeshPartMesh::QueryInterface(const char* Iid, void** Out)
{
    return Owner->QueryInterface(Iid, Out);
}

// LAB_06c27670 -> FUN_06c2b100.
unsigned long DACOM_API FVMeshPartMesh::AddRef()
{
    return Owner->AddRef();
}

unsigned long DACOM_API FVMeshPartMesh::Release()
{
    return Owner->Release();
}

// FUN_06c2f5e0 (slots 3 and 4).
int DACOM_API FVMeshPartMesh::ResetMesh()
{
    return 0;
}

int DACOM_API FVMeshPartMesh::NoOp()
{
    return 0;
}

// LAB_06c2c2d0.
int DACOM_API FVMeshPartMesh::RefreshMaterials(unsigned long /*Flags*/)
{
    return 0;
}

// LAB_06c22650.
int DACOM_API FVMeshPartMesh::RejectOperation(void* /*A*/)
{
    return -1;
}

// LAB_06c22660.
int DACOM_API FVMeshPartMesh::RejectOperation()
{
    return -1;
}

// LAB_06c30a00: facegroup count of the part.
int DACOM_API FVMeshPartMesh::GetFaceGroupCount(int* Out)
{
    *Out = Owner->Ref->FacegroupCount;
    return 0;
}

// LAB_06c30a20: select a facegroup; a selection already open, or an index past the part's
// count (unsigned), -> -1.
int DACOM_API FVMeshPartMesh::OpenFaceGroup(int Index, int /*Mode*/)
{
    if (Owner->Cursor >= 0)
        return -1;
    if ((unsigned int)Index >= Owner->Ref->FacegroupCount)
        return -1;
    Owner->Cursor = Index;
    return 0;
}

// LAB_06c30a50: close the selection through the own vtable's slots 19 and 21.
int DACOM_API FVMeshPartMesh::CloseFaceGroup()
{
    if (Owner->Cursor < 0)
        return -1;
    CloseFaceGroupChannels();
    UnlockFaceGroupChannels();
    Owner->Cursor = -1;
    return 0;
}

// LAB_06c30a80.
int DACOM_API FVMeshPartMesh::AddFaceGroup(void* /*A*/)
{
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0x9E,
                    "VMPartArch add_facegroup: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30ab0.
int DACOM_API FVMeshPartMesh::RemoveFaceGroup(int /*Index*/)
{
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0xA5,
                    "VMPartArch remove_facegroup: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30ae0: the dword at VMeshData header +4.
int DACOM_API FVMeshPartMesh::GetFaceGroupPrimitiveType(unsigned int* Out)
{
    if (Owner->Cursor < 0)
        return -1;
    *Out = Owner->Data->Header->PrimitiveType;
    return 0;
}

// LAB_06c30b10: the selected facegroup's material, AddRef'd when present.
int DACOM_API FVMeshPartMesh::GetFaceGroupMaterial(IMaterial** Out)
{
    if (Owner->Cursor < 0)
        return -1;
    IMaterial* Material =
        Owner->Data->Materials[Owner->Ref->FacegroupStart + (unsigned int)Owner->Cursor];
    *Out = Material;
    if (Material != nullptr)
    {
        Material->AddRef();
        return 0;
    }
    *Out = nullptr;
    return 0;
}

// LAB_06c30b60.
int DACOM_API FVMeshPartMesh::SetFaceGroupMaterial(IMaterial* /*Material*/)
{
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0xD2,
                    "VMPartArch set_facegroup_material: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30b90.
int DACOM_API FVMeshPartMesh::GetFaceGroupMaterialContext(void** /*Out*/)
{
    if (Owner->Cursor < 0)
        return -1;
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0xE0,
                    "VMPartArch get_facegroup_material_context: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30bd0.
int DACOM_API FVMeshPartMesh::SetFaceGroupMaterialContext(void* /*A*/)
{
    if (Owner->Cursor < 0)
        return -1;
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0xEE,
                    "VMPartArch set_facegroup_material_context: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30c10 (slots 18 and 20): channel present -> 0, absent -> -8.
int DACOM_API FVMeshPartMesh::OpenFaceGroupChannels(unsigned long Flags)
{
    if (Owner->Cursor < 0)
        return -1;
    return Owner->ChannelPresent((unsigned int)Flags) ? 0 : -8;
}

// LAB_06c30c40 (slots 19 and 21).
int DACOM_API FVMeshPartMesh::CloseFaceGroupChannels()
{
    return Owner->Cursor >= 0 ? 0 : -1;
}

int DACOM_API FVMeshPartMesh::LockFaceGroupChannels(unsigned long Mask)
{
    if (Owner->Cursor < 0)
        return -1;
    return Owner->ChannelPresent((unsigned int)Mask) ? 0 : -8;
}

int DACOM_API FVMeshPartMesh::UnlockFaceGroupChannels()
{
    return Owner->Cursor >= 0 ? 0 : -1;
}

// LAB_06c30c60: FUN_06c31500 record over the part's vertex range -> *A pointer, *B stride,
// *C element size, *D vertex count.
int DACOM_API FVMeshPartMesh::GetFaceGroupData(int Channel, void** A, void** B, void** C, void** D)
{
    if (Owner->Cursor < 0)
        return -1;
    const unsigned int ChannelId = (unsigned int)Channel;
    if (!Owner->ChannelPresent(ChannelId))
        return -1;
    FVmeshChannelRecord Record;
    VMeshFillChannelRecord(Owner->Data->Header, Owner->Ref->VertexStart, Owner->Ref->VertexCount,
                           ChannelId, &Record);
    *A = Record.Pointer;
    *B = (void*)((intptr_t)Record.Stride);
    *D = (void*)((intptr_t)Record.VertexCount);
    *C = (void*)((intptr_t)Record.ElemBytes);
    return 0;
}

// LAB_06c30ce0.
int DACOM_API FVMeshPartMesh::SetFaceGroupData(int /*Channel*/, void* /*A*/, void* /*B*/, void* /*C*/,
                                     void* /*D*/)
{
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0x13F,
                    "VMPartArch set_facegroup_data: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30d90: *B = the selected facegroup's IndexCount; *A = header + 0x10 + 12 * FaceGroups
// + 6 * (FacegroupStart + Cursor) -- retail scales the facegroup index by 6 bytes here.
int DACOM_API FVMeshPartMesh::GetFaceGroupIndices(int /*Channel*/, void** A, void** B)
{
    if (Owner->Cursor < 0)
        return -1;
    const unsigned int GroupIndex =
        Owner->Ref->FacegroupStart + (unsigned int)Owner->Cursor;
    const FVmeshDataHeader* Header = Owner->Data->Header;
    *B = (void*)((uintptr_t)(Owner->Facegroups()[GroupIndex].IndexCount));
    const unsigned int Scaled =
        Owner->Ref->FacegroupStart + (unsigned int)Header->FaceGroups * 2 +
        (unsigned int)Owner->Cursor;
    *A = (unsigned char*)((const unsigned char*)Header) + 0x10 +
         Scaled * 6;
    return 0;
}

// LAB_06c30df0.
int DACOM_API FVMeshPartMesh::SetFaceGroupIndices(int /*Channel*/, void* /*Src*/, int /*Count*/)
{
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0x188,
                    "VMPartArch set_facegroup_indices: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30d10: selector 1 only -> the selected facegroup's IndexCount.
int DACOM_API FVMeshPartMesh::GetFaceGroupIndexCount(int Selector, void** Out)
{
    if (Owner->Cursor < 0)
        return -1;
    if (Selector != 1)
        return -1;
    const unsigned int GroupIndex =
        Owner->Ref->FacegroupStart + (unsigned int)Owner->Cursor;
    *Out = (void*)((uintptr_t)(Owner->Facegroups()[GroupIndex].IndexCount));
    return 0;
}

// LAB_06c30d60.
int DACOM_API FVMeshPartMesh::SetFaceGroupIndexCount(int /*Selector*/, int /*Count*/)
{
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0x165,
                    "VMPartArch set_facegroup_indices_count: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30e20.
int DACOM_API FVMeshPartMesh::AddFaceGroupChannels(unsigned long /*Flags*/)
{
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0x18F,
                    "VMPartArch add_elements: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30e50.
int DACOM_API FVMeshPartMesh::RemoveFaceGroupChannels(unsigned long /*Flags*/)
{
    RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0x196,
                    "VMPartArch remove_elements: not implemented");
    return (int)0xFFFFFFF9;
}

// ---------------------------------------------------------------------------------------
// IMatHookUp face.
// ---------------------------------------------------------------------------------------

// LAB_06c31e10: this-adjust thunk to LAB_06c31d10.
GENRESULT DACOM_API FVMeshPartHook::QueryInterface(const char* Iid, void** Out)
{
    return Owner->QueryInterface(Iid, Out);
}

// LAB_06c27690 -> FUN_06c2b100.
unsigned long DACOM_API FVMeshPartHook::AddRef()
{
    return Owner->AddRef();
}

unsigned long DACOM_API FVMeshPartHook::Release()
{
    return Owner->Release();
}

// LAB_06c317b0.
int DACOM_API FVMeshPartHook::HookUpMaterials()
{
    return Owner->HookUp();
}

// ---------------------------------------------------------------------------------------
// IRenderableMesh face.
// ---------------------------------------------------------------------------------------

// LAB_06c31e20: this-adjust thunk to LAB_06c31d10.
GENRESULT DACOM_API FVMeshPartRenderable::QueryInterface(const char* Iid, void** Out)
{
    return Owner->QueryInterface(Iid, Out);
}

// LAB_06c31e30 -> FUN_06c2b100.
unsigned long DACOM_API FVMeshPartRenderable::AddRef()
{
    return Owner->AddRef();
}

unsigned long DACOM_API FVMeshPartRenderable::Release()
{
    return Owner->Release();
}

// LAB_06c30e80: VMeshRef.VertexCount.
int DACOM_API FVMeshPartRenderable::GetVertexCount(int* Out)
{
    *Out = Owner->Ref->VertexCount;
    return 0;
}

int DACOM_API FVMeshPartRenderable::CopyVertexData(void* Dest, unsigned int Fvf, unsigned int StartVertex, unsigned int VertexCount)
{
    IVertexBufferManager* Manager = nullptr;
    int Result = -1;
    if (G_Pipeline->QueryInterface(Iids::VertexBufferManager,
                                   (void**)(&Manager)) >= 0)
        Result = Manager->CopyVertexData(Dest, Fvf, &Owner->VertexDesc, StartVertex, VertexCount);
    if (Manager != nullptr)
        Manager->Release();
    return Result;
}

// LAB_06c30f70: VMeshRef +0x0E.
int DACOM_API FVMeshPartRenderable::GetIndexCount(int* Out)
{
    *Out = Owner->Ref->IndexCount;
    return 0;
}

// LAB_06c30f10: copies from header + 0x10 + 6 * (FacegroupStart + 2 * FaceGroups). Retail
// scales the facegroup index by 6 bytes, as in GetFaceGroupIndices, not IndexStart * 2.
int DACOM_API FVMeshPartRenderable::CopyIndices(unsigned short** Dest, int Count)
{
    const unsigned int Expected = Owner->Ref->IndexCount;
    if ((unsigned int)Count != Expected)
        return -1;
    const FVmeshDataHeader* Header = Owner->Data->Header;
    const unsigned int Scaled =
        Owner->Ref->FacegroupStart + (unsigned int)Header->FaceGroups * 2;
    const unsigned char* Source = (const unsigned char*)Header + 0x10 + Scaled * 6;
    std::memcpy(*Dest, Source, (size_t)Expected * 2);
    return 0;
}

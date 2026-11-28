// The VMesh part archetype class FVMeshPart and its three interface faces (IMesh, IMatHookUp,
// IRenderableMesh), shared by the part code and the VMesh render plugin.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMPartArch.cpp.

#pragma once

#include "RendComp.h"
#include "common_misc.h"
#include "render/shading.h"

class FVMeshPart;

// +0x04: IMesh face (PTR_LAB_06c36638, 30 slots).
class FVMeshPartMesh : public IMesh
{
public:
    FVMeshPart* Owner;

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API ResetMesh() override;
    int DACOM_API NoOp() override;
    int DACOM_API RefreshMaterials(unsigned long Flags) override;
    int DACOM_API RejectOperation(void* A) override;
    int DACOM_API RejectOperation() override;
    int DACOM_API GetFaceGroupCount(int* Out) override;
    int DACOM_API OpenFaceGroup(int Index, int Mode) override;
    int DACOM_API CloseFaceGroup() override;
    int DACOM_API AddFaceGroup(void* A) override;
    int DACOM_API RemoveFaceGroup(int Index) override;
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* Out) override;
    int DACOM_API GetFaceGroupMaterial(IMaterial** Out) override;
    int DACOM_API SetFaceGroupMaterial(IMaterial* Material) override;
    int DACOM_API GetFaceGroupMaterialContext(void** Out) override;
    int DACOM_API SetFaceGroupMaterialContext(void* A) override;
    int DACOM_API OpenFaceGroupChannels(unsigned long Flags) override;
    int DACOM_API CloseFaceGroupChannels() override;
    int DACOM_API LockFaceGroupChannels(unsigned long Mask) override;
    int DACOM_API UnlockFaceGroupChannels() override;
    int DACOM_API GetFaceGroupData(int Channel, void** A, void** B, void** C, void** D) override;
    int DACOM_API SetFaceGroupData(int Channel, void* A, void* B, void* C, void* D) override;
    int DACOM_API GetFaceGroupIndices(int Channel, void** A, void** B) override;
    int DACOM_API SetFaceGroupIndices(int Channel, void* Src, int Count) override;
    int DACOM_API GetFaceGroupIndexCount(int Selector, void** Out) override;
    int DACOM_API SetFaceGroupIndexCount(int Selector, int Count) override;
    int DACOM_API AddFaceGroupChannels(unsigned long Flags) override;
    int DACOM_API RemoveFaceGroupChannels(unsigned long Flags) override;
};

// +0x08: IMatHookUp face (PTR_LAB_06c36628, four entries).
class FVMeshPartHook : public IMatHookUp
{
public:
    FVMeshPart* Owner;

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API HookUpMaterials() override;
};

// +0x0C: IRenderableMesh face (PTR_LAB_06c3660c).
class FVMeshPartRenderable : public IRenderableMesh
{
public:
    FVMeshPart* Owner;

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API GetVertexCount(int* Out) override;
    int DACOM_API CopyVertexData(void* Dest, unsigned int Fvf, unsigned int StartVertex, unsigned int VertexCount) override;
    int DACOM_API GetIndexCount(int* Out) override;
    int DACOM_API CopyIndices(unsigned short** Dest, int Count) override;
};

// The VMesh part archetype (retail 0x90: four vtables, Cursor +0x10, UseCount +0x14,
// Data +0x18, Ref +0x1C, 0x70 vertex descriptor +0x20). The plugin hands its address out as
// the LOD handle.
class FVMeshPart : public IVMeshPart
{
public:
    FVMeshPartMesh Mesh;
    FVMeshPartHook Hook;
    FVMeshPartRenderable Renderable;
    int Cursor;                 // +0x10 selected facegroup, -1 = none
    int UseCount;               // +0x14 Create/DestroyMeshInstance
    FVmeshData* Data;           // +0x18
    FVmeshRef* Ref;             // +0x1C the VMeshRef leaf, owned
    FRpVertexSrcDesc VertexDesc;       // +0x20 FUN_06c31730, built by the first HookUp

    FVMeshPart();
    ~FVMeshPart();

    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    bool DACOM_API Draw(ICamera* Camera, InstanceIndex Inst, unsigned long Flags, const Transform* Xform,
                        IMaterial* Override) override;
    bool DACOM_API Prepare(FVbListing* Listing, FIbScratch* Scratch) override;
    FVmeshRef* DACOM_API GetRef() override;
    FVmeshDataHeader* DACOM_API GetHeader() override;

    int Claim(IFileSystem* File);
    int HookUp();
    bool ChannelPresent(unsigned int ChannelId) const;
    const FVmeshFacegroup* Facegroups() const;
    int TriangleCount() const;
};

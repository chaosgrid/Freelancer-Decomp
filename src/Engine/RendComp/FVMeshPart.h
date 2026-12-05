// The VMesh part archetype class CFVMeshPart and its three interface faces (IMesh, IMatHookUp,
// IRenderableMesh), shared by the part code and the VMesh render plugin.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMPartArch.cpp.

#pragma once

#include "RendCompInternal.h"
#include "Render/IMesh.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

class CFVMeshPart;

// +0x04: IMesh face (PTR_LAB_06c36638, 30 slots).
class CFVMeshPartMesh : public IMesh
{
public:
    void SetOwner(CFVMeshPart* value) { m_Owner = value; }

private:
    CFVMeshPart* m_Owner;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API ResetMesh() override;
    int DACOM_API NoOp() override;
    int DACOM_API RefreshMaterials(unsigned long flags) override;
    int DACOM_API RejectOperation(void* a) override;
    int DACOM_API RejectOperation() override;
    int DACOM_API GetFaceGroupCount(int* out) override;
    int DACOM_API OpenFaceGroup(int index, int mode) override;
    int DACOM_API CloseFaceGroup() override;
    int DACOM_API AddFaceGroup(void* a) override;
    int DACOM_API RemoveFaceGroup(int index) override;
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) override;
    int DACOM_API GetFaceGroupMaterial(IMaterial** out) override;
    int DACOM_API SetFaceGroupMaterial(IMaterial* material) override;
    int DACOM_API GetFaceGroupMaterialContext(void** out) override;
    int DACOM_API SetFaceGroupMaterialContext(void* a) override;
    int DACOM_API OpenFaceGroupChannels(unsigned long flags) override;
    int DACOM_API CloseFaceGroupChannels() override;
    int DACOM_API LockFaceGroupChannels(unsigned long mask) override;
    int DACOM_API UnlockFaceGroupChannels() override;
    int DACOM_API GetFaceGroupData(int channel, void** a, void** b, void** c, void** d) override;
    int DACOM_API SetFaceGroupData(int channel, void* a, void* b, void* c, void* d) override;
    int DACOM_API GetFaceGroupIndices(int channel, void** a, void** b) override;
    int DACOM_API SetFaceGroupIndices(int channel, void* src, int count) override;
    int DACOM_API GetFaceGroupIndexCount(int selector, void** out) override;
    int DACOM_API SetFaceGroupIndexCount(int selector, int count) override;
    int DACOM_API AddFaceGroupChannels(unsigned long flags) override;
    int DACOM_API RemoveFaceGroupChannels(unsigned long flags) override;
};

// +0x08: IMatHookUp face (PTR_LAB_06c36628, four entries).
class CFVMeshPartHook : public IMatHookUp
{
public:
    void SetOwner(CFVMeshPart* value) { m_Owner = value; }

private:
    CFVMeshPart* m_Owner;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API HookUpMaterials() override;
};

// +0x0C: IRenderableMesh face (PTR_LAB_06c3660c).
class CFVMeshPartRenderable : public IRenderableMesh
{
public:
    void SetOwner(CFVMeshPart* value) { m_Owner = value; }

private:
    CFVMeshPart* m_Owner;

public:
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    int DACOM_API GetVertexCount(int* out) override;
    int DACOM_API CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount) override;
    int DACOM_API GetIndexCount(int* out) override;
    int DACOM_API CopyIndices(unsigned short** dest, int count) override;
};

// The VMesh part archetype (retail 0x90: four vtables, Cursor +0x10, UseCount +0x14,
// Data +0x18, Ref +0x1C, 0x70 vertex descriptor +0x20). The plugin hands its address out as
// the LOD handle.
class CFVMeshPart : public IVMeshPart
{
public:
    int GetUseCount() const { return m_UseCount; }
    void IncrementUseCount() { m_UseCount += 1; }
    void DecrementUseCount() { m_UseCount -= 1; }
    VmeshData* GetData() const { return m_Data; }

private:
    // The three interface faces work on the part's own state.
    friend class CFVMeshPartMesh;
    friend class CFVMeshPartHook;
    friend class CFVMeshPartRenderable;

    CFVMeshPartMesh m_Mesh;
    CFVMeshPartHook m_Hook;
    CFVMeshPartRenderable m_Renderable;
    int m_Cursor;                 // +0x10 selected facegroup, -1 = none
    int m_UseCount;               // +0x14 Create/DestroyMeshInstance
    VmeshData* m_Data;           // +0x18
    VmeshRef* m_Ref;             // +0x1C the VMeshRef leaf, owned
    RpVertexSrcDesc m_VertexDesc;       // +0x20 FUN_06c31730, built by the first HookUp

public:
    CFVMeshPart();
    ~CFVMeshPart();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    bool DACOM_API Draw(ICamera* camera, InstanceIndex inst, unsigned long flags, const Transform* xform,
                        IMaterial* override) override;
    bool DACOM_API Prepare(VBListing* listing, IBScratch* scratch) override;
    VmeshRef* DACOM_API GetRef() override;
    VmeshDataHeader* DACOM_API GetHeader() override;

    int Claim(IFileSystem* file);
    int HookUp();
    bool ChannelPresent(unsigned int channelID) const;
    const VmeshFacegroup* Facegroups() const;
    int TriangleCount() const;
};

// Declarations of the material library service: CMaterialLibrary (IMaterialLibrary), its
// controller and aggregate facets, and the global material record helpers.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialLibrary.cpp.

#pragma once

#include "ShadingInternal.h"

#include <map>

unsigned long GetMaterialGlobalRecordValue(unsigned long index);
void ActivateMaterialGlobalRecord(unsigned long index);

class CMaterialLibrary;

class CMaterialLibraryController final : public IDAComponent
{
public:
    explicit CMaterialLibraryController(CMaterialLibrary* inOwner);
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

private:
    CMaterialLibrary* m_Owner;
};

class CFLibraryAggregate final : public IAggregateComponent
{
public:
    CFLibraryAggregate();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API Initialize() override;

    void SetOwner(class CMaterialLibrary* value) { m_Owner = value; }

private:
    class CMaterialLibrary* m_Owner;
};

class CMaterialLibrary final : public IMaterialLibrary
{
public:
    CMaterialLibrary();
    ~CMaterialLibrary();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API AddMapRule(int unused, const char* pattern, const char* typeName) override;
    Genresult DACOM_API FindMapRule(int key, const char* pattern, void* unused,
                                    char* outType) override;
    Genresult DACOM_API RemapType(const char* name, const char* type, void* unused,
                                  char* outType) override;
    Genresult DACOM_API RemoveMapRule(int key, const char* pattern) override;
    Genresult DACOM_API AllocateGroup(unsigned long* outID) override;
    Genresult DACOM_API LoadFromFileSystem(IFileSystem* fileSystem, void* extra) override;
    Genresult DACOM_API UnsupportedOperation(void* arg1, void* arg2) override;
    Genresult DACOM_API DeleteGroup(int groupID) override;
    Genresult DACOM_API ApplyVerifyGroup(int groupID, void* context, float extra) override;
    Genresult DACOM_API ResolveTexturesGroup(int groupID, float delta) override;
    Genresult DACOM_API SetGroupName(int groupID, const char* name) override;
    Genresult DACOM_API GetGroupName(int groupID, char* buffer, unsigned long size) override;
    Genresult DACOM_API FindOrCreate(const char* name, const char* type, IDAComponent* aggregateOuter,
                                     IMaterial** out) override;
    Genresult DACOM_API FindMaterialByCRC(const NameKey* query, IMaterial** out) override;
    Genresult DACOM_API AddMaterial(int groupID, const NameKey* record, IMaterial* material) override;
    Genresult DACOM_API RemoveMaterial(unsigned long groupID, const NameKey* record) override;
    Genresult DACOM_API GetGroupCount(unsigned long* outCount) override;
    Genresult DACOM_API EnumGroup(unsigned long index, unsigned long* outID) override;
    Genresult DACOM_API GetGroupMaterialCount(unsigned long groupID, int* outCount) override;
    Genresult DACOM_API EnumGroupMaterial(unsigned long groupID, unsigned long index,
                                           IMaterial** out) override;
    Genresult DACOM_API SetGlobalRecord(unsigned long index,
                                         const unsigned long* value) override;
    Genresult DACOM_API SetGlobalRecordValue(unsigned long index,
                                              const unsigned long* value) override;
    Genresult DACOM_API GetGlobalRecordValue(unsigned long index,
                                              unsigned long* outValue) override;
    MaterialLibraryRecord* DACOM_API CreateAfterMap(const char* name, const char* type,
                                       unsigned char remap, IDAComponent* aggregateOuter) override;
    MaterialLibraryRecord* CreateGenericRecord(const char* name, const char* type,
                                       unsigned char remap, IDAComponent* aggregateOuter);

    // The batcher that embeds the library hands out its aggregate face.
    CFLibraryAggregate const& GetAggregate() const { return m_Aggregate; }
    CFLibraryAggregate& GetAggregate() { return m_Aggregate; }
    void SetOwnerBatcher(class CMaterialBatcher* value) { m_OwnerBatcher = value; }
    void SetControllingUnknown(IDAComponent* value) { m_ControllingUnknown = value; }
    // The aggregate wiring: the controlling unknown is the outer, else the non-delegating
    // unknown; with an outer, the outer receives the non-delegating unknown.
    void AttachOuter(IDAComponent* outer, IDAComponent** innerOut);

private:
    // The aggregate face and the non-delegating unknown work on the library's own state.
    friend class CFLibraryAggregate;
    friend class CMaterialLibraryController;

    CFLibraryAggregate m_Aggregate;
    unsigned long m_RefCount;
    IDAComponent* m_Outer;
    class CMaterialBatcher* m_OwnerBatcher;
    std::vector<MaterialMapRule> m_MapRules;
    std::map<unsigned long, CRCSlot> m_CRCMap;
    std::map<unsigned long, MaterialGroup> m_Groups;
    unsigned long m_NextGroupID;
    char m_RemapScratch[64];
    CMaterialLibraryController m_Controller;
    IDAComponent* m_ControllingUnknown; // the outer or the owning batcher, else m_Controller; separate from m_Outer

public:
    Genresult ClearRuntime();
    Genresult InitializeBase(IDAComponent* inOuter);
    Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc);
    Genresult ParseMaterialMap();
    CRCSlot* FindByCRC(unsigned long crc);
    MaterialGroup* FindGroup(unsigned long id);
    void StoreCRC(unsigned long crc, IMaterial* material);
};

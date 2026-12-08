// Declarations of the material batcher: queued batch records, the two bins and the
// CMaterialBatcher component (IMaterialBatcher2) with the material library nested in it.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialBatcher.cpp.

#pragma once

#include "MaterialLibrary.h"
#include "ShadingInternal.h"

#include <list>
#include <map>
#include <memory>

// Retail size 0xf0.
struct BatchRecord
{
    unsigned long InternalFlags; // +0x00
    MaterialSubmitContext Context; // +0x04, borrowed views into this queued record
    Transform MatrixDataA;       // +0x28
    Transform MatrixDataB;       // +0x58
    Transform Combined;          // +0x88
    unsigned long PrimType;                // +0xB8
    unsigned long Start;         // +0xBC
    unsigned long Count;         // +0xC0
    unsigned long IBStart;          // +0xC4
    unsigned long IndexSpan;         // +0xC8
    VBListing VertexBufferListing; // +0xCC
    IBScratch IndexBufferScratch;  // +0xD8
    unsigned long Flags;         // +0xE0
    void* RecordTag;               // +0xE4
    void* RecordTagContext;               // +0xE8
    void* SortDepth;             // +0xEC float bits, used when MATERIAL_SUBMIT_SORT_DEPTH is set

    BatchRecord();
};

static_assert(sizeof(MaterialSubmitContext) == 0x24, "queued context is nine words");
static_assert(offsetof(BatchRecord, Context) + offsetof(MaterialSubmitContext, VertexListing) == 0x18, "queued VB view +0x18");
static_assert(offsetof(BatchRecord, Context) + offsetof(MaterialSubmitContext, IndexScratch) == 0x1C, "queued IB view +0x1C");

struct BatchQueuedRecord
{
    BatchRecord Record;
    std::vector<unsigned short> OwnedIndices;
};

struct BatchBin
{
    long OrderKey;
    unsigned long SortKind; // +4
    std::map<IMaterial*, std::list<BatchQueuedRecord>> Queue;
    unsigned long RecordCount;

    BatchBin();
};

class CMaterialBatcher;
struct BatchDispatch;

class CMaterialBatcherController final : public IDAComponent
{
public:
    explicit CMaterialBatcherController(CMaterialBatcher* inOwner);

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

private:
    CMaterialBatcher* m_Owner;
};

class CMaterialBatcher final : public IMaterialBatcher2
{
public:
    CMaterialBatcher();
    ~CMaterialBatcher();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API ClearRules() override;
    Genresult DACOM_API AddRule(unsigned long kind, const char* pattern) override;
    Genresult DACOM_API RemoveRule(unsigned long kind, const char* pattern) override;
    Genresult DACOM_API SelectBin(unsigned long index) override;
    Genresult DACOM_API SetBinSortKind(unsigned long index, void* value) override;
    Genresult DACOM_API SetBinOrder(unsigned long index, long key) override;
    Genresult DACOM_API FlushBin(unsigned long index, unsigned char clear) override;
    Genresult DACOM_API FlushAll(unsigned char clear) override;
    Genresult DACOM_API Submit(IMaterial* material, MaterialSubmitContext* context, unsigned long primType,
                               unsigned long start, unsigned long count,
                               unsigned long ibStart, unsigned long indexSpan,
                               void* sortDepth, unsigned long flags) override;
    Genresult DACOM_API ClearBins() override;
    Genresult DACOM_API NoOp(void* arg) override;
    Genresult DACOM_API SetEvents(void* newValue) override;
    Genresult DACOM_API GetEvents(void* arg) override;
    Genresult DACOM_API SetRecordTag(void* value) override;
    Genresult DACOM_API GetRecordTag(void* arg) override;
    Genresult DACOM_API SetRecordTagContext(void* value) override;
    Genresult DACOM_API GetRecordTagContext(void* arg) override;

    const std::vector<BatchRule>& GetRuleList() const { return m_RuleList; }
    // The aggregate wiring: the controlling unknown is the outer, else the non-delegating
    // unknown; with an outer, the outer receives the non-delegating unknown.
    void AttachOuter(IDAComponent* outer, IDAComponent** innerOut);

private:
    // The non-delegating unknown works on the batcher's own state.
    friend class CMaterialBatcherController;

    CMaterialLibrary m_Library; // +4  QI 1.11_IMaterialLibrary
    std::vector<BatchRule> m_RuleList; // retail this+0x58/+0x5C, slots 3/4/5
    unsigned long m_RefCount;
    IDAComponent* m_Outer;
    IRenderPipeline* m_Pipeline;
    IRPVertexBuffer* m_RpVertexBuffer;
    IRPIndexBuffer* m_RpIndexBuffer;
    unsigned char* m_ScratchBuffer; // Owned byte arena for copied streams.
    unsigned long m_BufferSize;      // retail owner +0x84 capacity
    unsigned long m_Bin1SortOrder;
    std::unique_ptr<BatchBin> m_Bins[2];
    unsigned long m_BinOrder[2];     // retail this+0x60/+0x64
    BatchBin* m_SelectedBin;        // retail this+0x70, slots 6/7
    IMaterialBatcherEvents* m_CachedInterface; // retail this+0x74, slots 14/15 (AddRef/Release-managed)
    void* m_RecordTag;                 // retail this+0x78, slots 16/17 (plain)
    void* m_RecordTagContext;                 // retail this+0x7C, slots 18/19 (plain)
    unsigned long m_FrameValue;      // retail this+0x88
    unsigned long m_PendingFrameValue; // retail this+0x8C
    CMaterialBatcherController m_Controller; // retail nondelegating unknown @ +0x94
    IDAComponent* m_ControllingUnknown; // retail +90, distinct from initialized Outer+50

public:
    Genresult InitializeFromDescriptor(const AggregatedComponentDesc* desc);
    Genresult StartupFromOuter();
    void ResetScratch();
    void InitializeScratch(unsigned long size);
    void* AllocateScratch(unsigned long size);
    unsigned short* CloneIndices(const unsigned short* source, unsigned long count);
    void CloneVertexStream(const RpVertexStream& source, RpVertexStream& dest, unsigned long indexCount);
    void CopyVertexSource(const RpVertexSrcDesc& source, RpVertexSrcDesc& dest);
    RpVertexSrcDesc* CloneVertexSource(const RpVertexSrcDesc& source);
    void ParseBatchedMaterials();
    void FlushOne(BatchBin* bin, unsigned char clear);
    void ProcessQueuedBin(BatchBin* bin);
    void BuildBatchDispatch(BatchBin* bin, BatchDispatch* dispatch);
    void ClearBin(BatchBin* bin);
};

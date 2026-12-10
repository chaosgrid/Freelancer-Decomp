// The material batcher: reads the [BatchedMaterials] rules, queues submits of matching
// materials into two bins, sorts them on flush and draws them as merged batches. Declared in
// MaterialBatcher.h.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialBatcher.cpp.

#include "MaterialBatcher.h"
#include "Port/BitCast.h"
#include "Render/Slots.h"
#include "Port/MsvcrtCompat.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

// Retail: 0x06eca5d0
void CMaterialBatcher::ResetScratch()
{
    // Release the scratch arena and reset its cursors.
    delete[] m_ScratchBuffer;
    m_ScratchBuffer = nullptr;
    m_BufferSize = 0;
    m_FrameValue = 0;
    m_PendingFrameValue = 0;
}

// Retail: 0x06eca560
void CMaterialBatcher::InitializeScratch(unsigned long size)
{
    // Queue nodes live in standard containers; this arena owns the stream copies.
    ResetScratch();
    if (size != 0)
    {
        m_ScratchBuffer = new unsigned char[size];
        m_BufferSize = size;
    }
    m_FrameValue = 0;
    m_PendingFrameValue = 0;
}

// Retail: 0x06eca620
void* CMaterialBatcher::AllocateScratch(unsigned long size)
{
    // Integer pointer arithmetic; the cursor wraps at 32 bits.
    const uintptr_t address = (uintptr_t)m_ScratchBuffer + m_FrameValue;
    m_FrameValue += size;
    return (void*)address;
}

// Retail: 0x06eca3d0
unsigned short* CMaterialBatcher::CloneIndices(const unsigned short* source, unsigned long count)
{
    // The byte count wraps at 32 bits; every byte is copied.
    const unsigned long bytes = count * 2;
    unsigned short* dest = (unsigned short*)AllocateScratch(bytes);
    // A zero-byte copy touches neither pointer.
    if (bytes != 0)
        std::memcpy(dest, source, bytes);
    return dest;
}

// Retail: 0x06eca400
void CMaterialBatcher::CloneVertexStream(const RpVertexStream& source, RpVertexStream& dest,
                                         unsigned long indexCount)
{
    // Only the pointers are tested; a non-null array of length zero stays non-null.
    dest.ByteSize = source.ByteSize;
    dest.Stride = source.Stride;
    dest.Count = source.Count;
    if (source.Base != nullptr)
    {
        const unsigned long bytes = source.Count * source.Stride;
        unsigned char* copy = (unsigned char*)AllocateScratch(bytes);
        dest.Base = copy;
        std::memcpy(copy, source.Base, bytes);
    }
    else
        dest.Base = nullptr;
    if (source.IndexArray != nullptr)
    {
        const unsigned long bytes = indexCount * sizeof(unsigned long);
        unsigned long* copy = (unsigned long*)AllocateScratch(bytes);
        dest.IndexArray = copy;
        std::memcpy(copy, source.IndexArray, bytes);
    }
    else
        dest.IndexArray = nullptr;
}

// Retail: 0x06eca4a0
void CMaterialBatcher::CopyVertexSource(const RpVertexSrcDesc& source, RpVertexSrcDesc& dest)
{
    // The header, then Position, Normal, Diffuse, Tex[0], Tex[1].
    dest.Flags = source.Flags;
    dest.SrcFvf = source.SrcFvf;
    dest.SrcCount = source.SrcCount;
    CloneVertexStream(source.Position, dest.Position, source.SrcCount);
    CloneVertexStream(source.Normal, dest.Normal, source.SrcCount);
    CloneVertexStream(source.Diffuse, dest.Diffuse, source.SrcCount);
    CloneVertexStream(source.Tex[0], dest.Tex[0], source.SrcCount);
    CloneVertexStream(source.Tex[1], dest.Tex[1], source.SrcCount);
}

RpVertexSrcDesc* CMaterialBatcher::CloneVertexSource(const RpVertexSrcDesc& source)
{
    // Descriptor and arrays share the scratch arena lifetime; only raw array bytes are copied.
    void* storage = AllocateScratch(sizeof(RpVertexSrcDesc));
    RpVertexSrcDesc* dest = new (storage) RpVertexSrcDesc();
    CopyVertexSource(source, *dest);
    return dest;
}

BatchRecord::BatchRecord()
    : InternalFlags(0), Context(), World(), View(), Combined(), PrimType(0), Start(0),
      Count(0), IBStart(0), IndexSpan(0), VertexBufferListing(), IndexBufferScratch(), Flags(0),
      RecordTag(nullptr), RecordTagContext(nullptr), SortDepth(nullptr)
{
    Context.World = &World;
    Context.View = &View;
}

BatchBin::BatchBin() : OrderKey(0), SortKind(0), RecordCount(0) {}

// One entry per queued record, as ProcessQueuedBin() consumes them; Batched is borrowed once
// BuildBatchDispatch() has released its reference.
struct BatchDispatch
{
    unsigned long MaterialFlags;
    float Key;
    BatchRecord* Record;
    IBatchedMaterial* Batched;
    IMaterial* Material;
};

struct BatchTriangle
{
    float Key;
    unsigned long PositionIndices[3];
    unsigned short Indices[3];
};

// Helpers local to this file.
namespace
{
    int CompareBatchKeys(float a, float b, bool ascending)
    {
        // -1 only for ordered less (ascending) / greater (descending), 0 for equal,
        // +1 otherwise, including unordered.
        if (ascending ? a < b : a > b)
            return -1;
        return a == b ? 0 : 1;
    }

    int __cdecl CompareBatchDispatchAscending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchDispatch*>(a))->Key,
                                (static_cast<const BatchDispatch*>(b))->Key, true);
    }

    int __cdecl CompareBatchDispatchDescending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchDispatch*>(a))->Key,
                                (static_cast<const BatchDispatch*>(b))->Key, false);
    }

    int __cdecl CompareBatchTriangleAscending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchTriangle*>(a))->Key,
                                (static_cast<const BatchTriangle*>(b))->Key, true);
    }

    int __cdecl CompareBatchTriangleDescending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchTriangle*>(a))->Key,
                                (static_cast<const BatchTriangle*>(b))->Key, false);
    }

    double ComputeBatchPositionDepth(const BatchRecord& record, const float* position)
    {
        // Summed Z, Y, X, then translation, all in double.
        double depth = (double)record.Combined.rotation.e[2][2] * position[2];
        depth += (double)record.Combined.rotation.e[1][2] * position[1];
        depth += (double)record.Combined.rotation.e[0][2] * position[0];
        depth += record.Combined.translation.z;
        return depth;
    }

    float ComputeBatchDepth(const BatchRecord& record)
    {
        if ((record.Flags & MATERIAL_SUBMIT_SORT_DEPTH) != 0)
        {
            const float depth = BitCast<float>((unsigned long)record.SortDepth);
            return -depth;
        }
        const RpVertexSrcDesc& source = *record.Context.SourceVertices;
        const unsigned char* cursor = source.Position.Base;
        const uintptr_t end = (uintptr_t)cursor +
                              source.Position.Count * source.Position.Stride;
        double sum = 0.0;
        while ((uintptr_t)cursor != end)
        {
            sum = ComputeBatchPositionDepth(record, (const float*)cursor) + sum;
            cursor += source.Position.Stride;
        }
        return (float)(sum / (double)source.Position.Count);
    }
} // namespace

// Retail: 0x06ec9da0
void CMaterialBatcher::BuildBatchDispatch(BatchBin* bin, BatchDispatch* dispatch)
{
    // Query once per material group, in map order; release after the group's records.
    for (std::map<IMaterial*, std::list<BatchQueuedRecord>>::iterator group = bin->Queue.begin();
         group != bin->Queue.end(); ++group)
    {
        IMaterial* material = group->first;
        unsigned long materialFlags = 0;
        material->GetRenderFlags(&materialFlags);
        IBatchedMaterial* batched = nullptr;
        if (material->QueryInterface(Iids::g_BatchedMaterial,
                                     (void**)&batched) < 0)
            continue;

        for (std::list<BatchQueuedRecord>::iterator item = group->second.begin();
             item != group->second.end(); ++item)
        {
            dispatch->MaterialFlags = materialFlags;
            dispatch->Record = &item->Record;
            dispatch->Batched = batched;
            dispatch->Material = material;
            dispatch->Key = ComputeBatchDepth(item->Record);
            ++dispatch;
        }
        if (batched != nullptr)
            batched->Release();
    }
}

CMaterialBatcherController::CMaterialBatcherController(CMaterialBatcher* inOwner)
    : m_Owner(inOwner)
{
}

// Retail: 0x06ecba70
Genresult DACOM_API CMaterialBatcherController::QueryInterface(const char* iid, void** out)
{
    IDAComponent* face;
    if (std::strcmp(iid, Iids::g_MaterialBatcher) == 0 || std::strcmp(iid, Iids::g_MaterialBatcher2) == 0)
        face = m_Owner;
    else if (std::strcmp(iid, Iids::g_MaterialLibrary) == 0)
        face = &m_Owner->m_Library;
    else if (std::strcmp(iid, Iids::g_AggregateComponent) == 0)
        face = &m_Owner->m_Library.GetAggregate();
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CMaterialBatcherController::AddRef()
{
    return ++m_Owner->m_RefCount;
}

// Retail: 0x06ecbb30
unsigned long DACOM_API CMaterialBatcherController::Release()
{
    // Saturates at zero; the count is set back to one before the owner is destroyed.
    if (m_Owner->m_RefCount != 0)
        --m_Owner->m_RefCount;
    const unsigned long next = m_Owner->m_RefCount;
    if (next == 0)
    {
        CMaterialBatcher* deleteOwner = m_Owner;
        deleteOwner->m_RefCount = 1;
        delete deleteOwner;
    }
    return next;
}

void CMaterialBatcher::AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
{
    m_ControllingUnknown = outer != nullptr
        ? outer : static_cast<IDAComponent*>(&m_Controller);
    if (outer != nullptr)
        *innerOut = static_cast<IDAComponent*>(&m_Controller);
}

CMaterialBatcher::CMaterialBatcher()
    : m_RefCount(1),
      m_Outer(nullptr),
      m_Pipeline(nullptr),
      m_RpVertexBuffer(nullptr),
      m_RpIndexBuffer(nullptr),
      m_ScratchBuffer(nullptr),
      m_BufferSize(0),
      m_Bin1SortOrder(0),
      m_SelectedBin(nullptr),
      m_CachedInterface(nullptr),
      m_RecordTag(nullptr),
      m_RecordTagContext(nullptr),
      m_FrameValue(0),
      m_PendingFrameValue(0),
      m_Controller(this),
      m_ControllingUnknown(&m_Controller)
{
    m_Library.SetOwnerBatcher(this);
    m_Library.SetControllingUnknown(this);
    m_BinOrder[0] = (unsigned long)-1;
    m_BinOrder[1] = (unsigned long)-1;
}

CMaterialBatcher::~CMaterialBatcher()
{
    m_Library.ClearRuntime();
    for (unsigned long index = 0; index < 2; ++index)
    {
        ClearBin(m_Bins[index].get());
        m_Bins[index].reset();
    }
    ResetScratch();
    m_RuleList.clear();
    m_Outer = nullptr;
    m_Pipeline = nullptr;
    m_RpVertexBuffer = nullptr;
    m_RpIndexBuffer = nullptr;
}

Genresult DACOM_API CMaterialBatcher::QueryInterface(const char* iid, void** out)
{
    // The factory sets m_ControllingUnknown before InitializeFromDescriptor runs.
    return m_ControllingUnknown->QueryInterface(iid, out);
}

unsigned long DACOM_API CMaterialBatcher::AddRef()
{
    return m_ControllingUnknown->AddRef();
}

unsigned long DACOM_API CMaterialBatcher::Release()
{
    return m_ControllingUnknown->Release();
}

// Retail: 0x06ec85a0
Genresult CMaterialBatcher::InitializeFromDescriptor(const AggregatedComponentDesc* desc)
{
    // The embedded library is initialized before m_Outer is set.
    if (m_Library.InitializeFromDescriptor(desc) < 0)
        return GR_GENERIC;
    m_Outer = desc->Outer;
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // The two keyed reads in StartupFromOuter() share this buffer.
    char g_BatcherProfileValue[0x400];

    unsigned long ReadBatcherProfileUnsigned(ICOManager* manager, IProfileParser* initialParser,
                                            const char* key, unsigned long defaultValue)
    {
        IProfileParser* parser = initialParser;
        if (parser != nullptr)
            parser->AddRef();
        else
        {
            parser = nullptr;
            const Genresult result = manager->QueryInterface(Iids::g_ProfileParser, (void**)&parser);
            // The fallback tests exact zero, unlike the initial startup QI.
            if (result != 0)
            {
                const unsigned long value = (unsigned long)(uintptr_t)parser;
                if (parser != nullptr)
                    parser->Release();
                return value;
            }
        }
        unsigned long value = defaultValue;
        void* section = parser->OpenSection("MaterialBatcher", 3);
        if (section != nullptr)
        {
            if (parser->GetString(section, key, g_BatcherProfileValue, sizeof(g_BatcherProfileValue)) != 0)
            {
                const size_t span = std::strspn(g_BatcherProfileValue,
                    "0123456789truefalsynoxTRUEFALSYNOX+-");
                if (span != 0)
                    g_BatcherProfileValue[span] = '\0';
                if (_stricmp(g_BatcherProfileValue, "true") == 0 ||
                    _stricmp(g_BatcherProfileValue, "yes") == 0)
                    value = 1;
                else if (_stricmp(g_BatcherProfileValue, "false") == 0 ||
                         _stricmp(g_BatcherProfileValue, "no") == 0)
                    value = 0;
                else if (std::strchr(g_BatcherProfileValue, 'x') != nullptr ||
                         std::strchr(g_BatcherProfileValue, 'X') != nullptr)
                    value = std::strtoul(g_BatcherProfileValue, nullptr, 16);
                else
                {
                    // Retail calls strspn("0123456789+-") but ignores its result.
                    std::strspn(g_BatcherProfileValue, "0123456789+-");
                    // MsvcrtAtoi wraps out-of-range values mod 2^32 like the original runtime;
                    // the UCRT atoi saturates.
                    value = (unsigned long)MsvcrtAtoi(g_BatcherProfileValue);
                }
            }
            parser->CloseSection(section);
        }
        parser->Release();
        return value;
    }
} // namespace

// Retail: 0x06ec85d0
Genresult CMaterialBatcher::StartupFromOuter()
{
    IProfileParser* parser = nullptr;
    ICOManager* manager = DACOM_Acquire();
    const Genresult parserResult = manager->QueryInterface(Iids::g_ProfileParser, (void**)&parser);
    if (parserResult < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp",
              0x1AA, "Unable to acquire IID_IProfileParser, cannot continue");
        if (parser != nullptr)
            parser->Release();
        return GR_GENERIC;
    }

    // Success includes nonzero HRESULT. Each acquired dependency is borrowed:
    // the aggregate/pipeline owns it after this immediately balances the QI ref.
    const Genresult pipelineResult = m_Outer->QueryInterface(Iids::g_RenderPipeline8B,
                                                          (void**)&m_Pipeline);
    if (pipelineResult < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp",
              0x1AF, "Unable to acquire IID_IRenderPipeline, cannot continue");
        if (parser != nullptr)
            parser->Release();
        return GR_GENERIC;
    }
    m_Pipeline->Release();
    const Genresult vertexResult = m_Pipeline->QueryInterface(Iids::g_RPVertexBuffer,
                                                            (void**)&m_RpVertexBuffer);
    if (vertexResult < 0)
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp",
              0x1B5, "Unable to acquire IID_IRPVertexBuffer........");
    else
        m_RpVertexBuffer->Release();
    const Genresult indexResult = m_Pipeline->QueryInterface(Iids::g_RPIndexBuffer,
                                                           (void**)&m_RpIndexBuffer);
    if (indexResult < 0)
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp",
              0x1BC, "Unable to acquire IID_IRPIndexBuffer........");
    else
        m_RpIndexBuffer->Release();

    m_BufferSize = ReadBatcherProfileUnsigned(manager, parser, "BufferSize", 0x100000);
    InitializeScratch(m_BufferSize);
    const Genresult baseResult = m_Library.InitializeBase(m_Outer);
    if (baseResult < 0)
    {
        if (parser != nullptr)
            parser->Release();
        return GR_GENERIC;
    }
    ParseBatchedMaterials();
    m_Bin1SortOrder = ReadBatcherProfileUnsigned(manager, parser, "Bin1SortOrder", BATCH_SORT_ASCENDING);
    m_BinOrder[0] = 0;
    BatchBin* firstBin = new BatchBin();
    // The old bin pointer is overwritten without destroying it; the leak on a repeated
    // startup is kept.
    m_Bins[0].release();
    m_Bins[0].reset(firstBin);
    m_Bins[0]->RecordCount = 0;
    m_Bins[0]->OrderKey = -1;
    m_Bins[0]->SortKind = 1;
    m_BinOrder[1] = 1;
    BatchBin* secondBin = new BatchBin();
    m_Bins[1].release();
    m_Bins[1].reset(secondBin);
    m_Bins[1]->RecordCount = 0;
    m_Bins[1]->OrderKey = 1;
    m_Bins[1]->SortKind = m_Bin1SortOrder;
    m_SelectedBin = m_Bins[0].get();
    m_PendingFrameValue = m_FrameValue;
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

// Acquires and releases its own profile parser.
// Retail: 0x06ec8bd0
void CMaterialBatcher::ParseBatchedMaterials()
{
    IProfileParser* parser = nullptr;
    ICOManager* manager = DACOM_Acquire();
    const Genresult result = manager->QueryInterface(Iids::g_ProfileParser, (void**)&parser);
    if (result >= 0)
    {
        void* section = parser->OpenSection("BatchedMaterials", 3);
        if (section != nullptr)
        {
            char line[0x400];
            int lineIndex = 0;
            while (parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0)
            {
                char* eq = std::strchr(line, '=');
                if (eq != nullptr)
                {
                    char* key = line;
                    while (*key != '\0' && *key != ';' && (*key == ' ' || *key == '\t'))
                        ++key;
                    char* keyEnd = eq;
                    while (*keyEnd != '\0' &&
                           (*keyEnd == '=' || *keyEnd == ';' || *keyEnd == ' ' || *keyEnd == '\t'))
                        --keyEnd;
                    keyEnd[1] = '\0';
                    char* value = eq + 1;
                    while (*value != '\0' && *value != ';' && (*value == ' ' || *value == '\t'))
                        ++value;
                    char* valueEnd = value + std::strlen(value) - 1;
                    while (*valueEnd != '\0' &&
                           (*valueEnd == ';' || *valueEnd == ' ' || *valueEnd == '\t'))
                        --valueEnd;
                    valueEnd[1] = '\0';
                    if (_stricmp(key, "type") == 0)
                        AddRule(BATCH_RULE_TYPE, value);
                    else if (_stricmp(key, "name") == 0)
                        AddRule(BATCH_RULE_NAME, value);
                }
                ++lineIndex;
            }
            parser->CloseSection(section);
        }
    }
    if (parser != nullptr)
        parser->Release();
}

void CMaterialBatcher::ClearBin(BatchBin* bin)
{
    if (bin == nullptr)
        return;
    bin->Queue.clear();
    bin->RecordCount = 0;
}

// Helpers local to this file.
namespace
{
    // The bin is not processed.
    // Retail: 0x06eca370
    void WarnUnsupportedBatchSort()
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp", 0x5d2, "IMB_SO_PRIM_BACK_TO_FRONT/FRONT_TO_BACK sort order unimplemented, contact pbleisch\n");
    }

    // Retail: 0x06eca3a0
    void WarnMalformedBatchSort()
    {
        // The typo is in the original message.
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp", 0x5d9, "MaterialBatcher: sort statte not well implemented, contact stravis\n");
    }
} // namespace

// Retail: 0x06ec9d20
void CMaterialBatcher::FlushOne(BatchBin* bin, unsigned char clear)
{
    // Both callbacks run even for an empty bin.
    if (m_CachedInterface != nullptr)
        m_CachedInterface->BeginFlush(clear);
    switch (bin->SortKind)
    {
    case BATCH_SORT_STATE:
        WarnMalformedBatchSort();
        break;
    case BATCH_SORT_ASCENDING:
    case BATCH_SORT_DESCENDING:
    case BATCH_SORT_ASCENDING_TRIANGLES:
    case BATCH_SORT_DESCENDING_TRIANGLES:
        ProcessQueuedBin(bin);
        break;
    case BATCH_SORT_PRIM_BACK_TO_FRONT:
    case BATCH_SORT_PRIM_FRONT_TO_BACK:
        WarnUnsupportedBatchSort();
        break;
    default:
        break;
    }
    // Reload after the callback and processing: either can change this member.
    if (m_CachedInterface != nullptr)
        m_CachedInterface->EndFlush(clear);
}

// Retail: 0x06ec9f10
void CMaterialBatcher::ProcessQueuedBin(BatchBin* bin)
{
    BatchDispatch* dispatch = static_cast<BatchDispatch*>(AllocateScratch(bin->RecordCount * sizeof(BatchDispatch)));
    BuildBatchDispatch(bin, dispatch);
    const bool sortTriangles = bin->SortKind == BATCH_SORT_ASCENDING_TRIANGLES || bin->SortKind == BATCH_SORT_DESCENDING_TRIANGLES;
    if (bin->SortKind == BATCH_SORT_ASCENDING || bin->SortKind == BATCH_SORT_ASCENDING_TRIANGLES)
        std::qsort(dispatch, bin->RecordCount, sizeof(BatchDispatch), CompareBatchDispatchAscending);
    else if (bin->SortKind == BATCH_SORT_DESCENDING || bin->SortKind == BATCH_SORT_DESCENDING_TRIANGLES)
        std::qsort(dispatch, bin->RecordCount, sizeof(BatchDispatch), CompareBatchDispatchDescending);

    IBatchedMaterial* active = nullptr;
    MaterialSubmitContext* previousContext = nullptr;
    void* activeRecordTag = nullptr;
    for (unsigned long index = 0; index < bin->RecordCount; ++index)
    {
        BatchDispatch& item = dispatch[index];
        BatchRecord& record = *item.Record;
        if (sortTriangles)
        {
            const unsigned long triangleCount = record.IndexSpan / 3;
            const RpVertexSrcDesc& source = *record.Context.SourceVertices;
            const float* positions = (const float*)source.Position.Base;
            const unsigned long* remap = source.Position.IndexArray;
            BatchTriangle* triangles = static_cast<BatchTriangle*>(AllocateScratch(triangleCount * sizeof(BatchTriangle)));
            const unsigned short* indices = record.Context.Indices + record.IBStart;
            for (unsigned long triangleIndex = 0; triangleIndex < triangleCount; ++triangleIndex)
            {
                BatchTriangle& triangle = triangles[triangleIndex];
                for (unsigned long corner = 0; corner < 3; ++corner)
                {
                    triangle.Indices[corner] = indices[triangleIndex * 3 + corner];
                    triangle.PositionIndices[corner] = remap != nullptr ?
                        remap[triangle.Indices[corner]] : triangle.Indices[corner];
                }
                // Retail triangle path uses packed float3 positions regardless of stride.
                double depth = ComputeBatchPositionDepth(record, positions + triangle.PositionIndices[1] * 3);
                depth += ComputeBatchPositionDepth(record, positions + triangle.PositionIndices[2] * 3);
                depth += ComputeBatchPositionDepth(record, positions + triangle.PositionIndices[0] * 3);
                triangle.Key = (float)(depth * (double)0.3333333432674408f);
            }
            if (bin->SortKind == BATCH_SORT_ASCENDING_TRIANGLES)
                std::qsort(triangles, triangleCount, sizeof(BatchTriangle), CompareBatchTriangleAscending);
            else if (bin->SortKind == BATCH_SORT_DESCENDING_TRIANGLES)
                std::qsort(triangles, triangleCount, sizeof(BatchTriangle), CompareBatchTriangleDescending);
            if ((record.InternalFlags & 1) == 0)
            {
                record.Context.Indices = (unsigned short*)AllocateScratch(triangleCount * 6);
                record.IBStart = 0;
            }
            unsigned short* destination = record.Context.Indices + record.IBStart;
            for (unsigned long triangleIndex = 0; triangleIndex < triangleCount; ++triangleIndex)
            {
                destination[triangleIndex * 3] = triangles[triangleIndex].Indices[0];
                destination[triangleIndex * 3 + 1] = triangles[triangleIndex].Indices[1];
                destination[triangleIndex * 3 + 2] = triangles[triangleIndex].Indices[2];
            }
        }
        if ((record.Flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
        {
            if (m_RpVertexBuffer->SelectVB(record.VertexBufferListing.VertexBuffer) < 0 ||
                m_RpIndexBuffer->SelectIB(record.IndexBufferScratch.IndexBuffer,
                                        record.VertexBufferListing.BaseVertex, 0, 0) < 0)
                record.Flags &= ~(unsigned long)MATERIAL_SUBMIT_USE_BUFFERS;
        }
        int stateValue = 1;
        m_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &stateValue);
        if (stateValue != 0)
            m_Pipeline->SetModelview(&record.Combined);
        else
        {
            m_Pipeline->SetWorld(&record.World);
            m_Pipeline->SetView(&record.View);
        }
        if (active != item.Batched || (item.MaterialFlags & 0x20) != 0)
        {
            if (active != nullptr)
                active->Teardown(previousContext);
            active = item.Batched;
            active->Bind(&record.Context);
        }
        if (m_CachedInterface != nullptr && (record.RecordTag == nullptr || activeRecordTag != record.RecordTag))
        {
            m_CachedInterface->BeginRecord(item.Material, record.RecordTag, record.RecordTagContext);
            activeRecordTag = record.RecordTag;
        }
        previousContext = &record.Context;
        active->Submit(previousContext, record.PrimType, record.Start, record.Count,
                      record.IBStart, record.IndexSpan, record.Flags);
        if (m_CachedInterface != nullptr)
            m_CachedInterface->EndRecord(item.Material, record.RecordTag, record.RecordTagContext);
    }
    if (previousContext != nullptr)
        active->Teardown(previousContext);
}

// Retail: 0x06ec8f20
Genresult DACOM_API CMaterialBatcher::ClearRules()
{
    m_RuleList.clear();
    return GR_OK;
}

// Retail: 0x06ec8fa0
Genresult DACOM_API CMaterialBatcher::AddRule(unsigned long kind, const char* pattern)
{
    BatchRule rule;
    rule.Kind = kind;
    rule.Pattern.assign(pattern);
    rule.Expression = MaterialRegex::Compile(pattern);
    m_RuleList.push_back(std::move(rule));
    return GR_OK;
}

// Retail: 0x06ec9080
Genresult DACOM_API CMaterialBatcher::RemoveRule(unsigned long kind, const char* pattern)
{
    // Only the first exact match is removed; duplicates stay.
    for (size_t index = 0; index < m_RuleList.size(); ++index)
    {
        if (m_RuleList[index].Kind == kind && m_RuleList[index].Pattern == pattern)
        {
            m_RuleList.erase(m_RuleList.begin() + index);
            return GR_OK;
        }
    }
    return (Genresult)-1;
}

// Retail: 0x06ec9140
Genresult DACOM_API CMaterialBatcher::SelectBin(unsigned long index)
{
    if (index >= 2)
        return (Genresult)-1;
    m_SelectedBin = m_Bins[index].get();
    return GR_OK;
}

// Retail: 0x06ec9160
Genresult DACOM_API CMaterialBatcher::SetBinSortKind(unsigned long index, void* value)
{
    if (index >= 2)
        return (Genresult)-1;
    m_Bins[index]->SortKind = (unsigned long)(uintptr_t)value;
    return GR_OK;
}

// Retail: 0x06ec9190
Genresult DACOM_API CMaterialBatcher::SetBinOrder(unsigned long index, long key)
{
    if (index >= 2)
        return (Genresult)-1;

    m_Bins[index]->OrderKey = key;
    m_BinOrder[0] = (unsigned long)-1;
    m_BinOrder[1] = (unsigned long)-1;

    // As in the original, every candidate is compared with the key of the bin just set
    // (m_Bins[index]), and an insert moves m_BinOrder[slot + 1] down into the slot named by
    // the entry it displaces without counting the inserted bin.
    unsigned long count = 0;
    for (unsigned long candidate = 0; candidate < 2; ++candidate)
    {
        if (m_Bins[candidate]->OrderKey < 0)
            continue;
        unsigned long position = 0;
        for (; position < count; ++position)
        {
            const unsigned long slot = m_BinOrder[position];
            if (m_Bins[index]->OrderKey < m_Bins[slot]->OrderKey)
            {
                std::memmove(&m_BinOrder[slot], &m_BinOrder[slot + 1], (1 - slot) * sizeof(m_BinOrder[0]));
                m_BinOrder[slot] = candidate;
                break;
            }
        }
        if (position == count)
        {
            m_BinOrder[count] = candidate;
            ++count;
        }
    }
    return GR_OK;
}

// Retail: 0x06ec9270
Genresult DACOM_API CMaterialBatcher::FlushBin(unsigned long index, unsigned char clear)
{
    if (index >= 2)
        return (Genresult)-1;
    BatchBin* target = m_Bins[index].get();
    if (target->RecordCount == 0)
        return GR_OK;
    FlushOne(target, clear);
    if (clear != 0)
    {
        // Retail re-reads the bin after the callbacks.
        m_Bins[index]->RecordCount = 0;
        ClearBin(m_Bins[index].get());
    }
    return GR_OK;
}

// Retail: 0x06ec9350
Genresult DACOM_API CMaterialBatcher::FlushAll(unsigned char clear)
{
    // The order slots hold bin indices; -1 marks an unused slot.
    for (unsigned long position = 0; position < 2; ++position)
    {
        const unsigned long index = m_BinOrder[position];
        if (index >= 2)
            continue;
        BatchBin* bin = m_Bins[index].get();
        if (bin->RecordCount == 0)
            continue;
        FlushOne(bin, clear);
        if (clear != 0)
            ClearBin(bin);
    }
    if (clear != 0)
        m_FrameValue = m_PendingFrameValue;
    return GR_OK;
}

// Retail: 0x06ec9570
Genresult DACOM_API CMaterialBatcher::Submit(IMaterial* material, MaterialSubmitContext* context, unsigned long primType,
                                              unsigned long start, unsigned long count,
                                              unsigned long ibStart, unsigned long indexSpan,
                                              void* sortDepth, unsigned long flags)
{
    // m_SelectedBin, material and context are not tested for null.
    if (m_SelectedBin->OrderKey < 0)
    {
        IBatchedMaterial* batched = nullptr;
        if (material->QueryInterface(Iids::g_BatchedMaterial,
                                     (void**)&batched) >= 0)
        {
            batched->Bind(context);
            batched->Submit(context, primType, start, count, ibStart, indexSpan, flags);
            const Genresult result = batched->Teardown(context);
            if (batched != nullptr)
                batched->Release();
            return result;
        }
        return material->Submit(context, primType, start, count, ibStart, indexSpan, flags);
    }

    ++m_SelectedBin->RecordCount;
    std::list<BatchQueuedRecord>& records = m_SelectedBin->Queue[material];
    records.emplace_back();
    BatchQueuedRecord& queued = records.back();
    BatchRecord& record = queued.Record;
    // Construct in place: all subobject pointers remain valid for the queue lifetime.
    const MaterialSubmitContext* source = context;
    record.PrimType = primType;
    record.Flags = flags;
    record.SortDepth = sortDepth;
    record.IBStart = ibStart;
    record.IndexSpan = indexSpan;
    record.InternalFlags = 0;
    record.Start = start;
    record.Count = count;
    record.RecordTagContext = m_RecordTagContext;
    record.RecordTag = m_RecordTag;
    record.Context.Inst = source->Inst;
    record.Context.MaterialContext = source->MaterialContext;
    record.Context.ReplacedMaterial = source->ReplacedMaterial;
    const Transform* matrixA = source->World;
    const Transform* matrixB = source->View;
    static CI3DMathEngine* gBatchMathEngine = nullptr;
    if (gBatchMathEngine == nullptr)
        gBatchMathEngine = Create3DMathEngine();
    Transform combined;
    gBatchMathEngine->MulTransform(combined, *matrixB, *matrixA);
    const unsigned long queuedFlags = record.Flags;
    record.Combined = combined;
    // Retail re-reads World/View after the math call.
    record.World = *source->World;
    record.View = *source->View;
    if ((queuedFlags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        const VBListing* listing = source->VertexListing;
        const IBScratch* scratch = source->IndexScratch;
        record.VertexBufferListing = *listing;
        record.IndexBufferScratch = *scratch;
        record.Context.VertexListing = &record.VertexBufferListing;
        record.Context.IndexScratch = &record.IndexBufferScratch;
    }
    else
        record.Context.VertexListing = nullptr;
    const RpVertexSrcDesc* vertexSource = source->SourceVertices;
    if ((queuedFlags & MATERIAL_SUBMIT_KEEP_VERTICES) != 0)
        record.Context.SourceVertices = vertexSource;
    else
        record.Context.SourceVertices = CloneVertexSource(*vertexSource);
    unsigned short* indexSource = source->Indices;
    if ((record.Flags & MATERIAL_SUBMIT_KEEP_INDICES) != 0)
        record.Context.Indices = indexSource;
    else
    {
        record.Context.Indices = CloneIndices(indexSource + ibStart, indexSpan);
        record.InternalFlags |= 1;
        record.IBStart = 0;
    }
    return GR_OK;
}

// Retail: 0x06ec9480
Genresult DACOM_API CMaterialBatcher::ClearBins()
{
    for (unsigned long index = 0; index < 2; ++index)
        ClearBin(m_Bins[index].get());
    m_FrameValue = m_PendingFrameValue;
    return GR_OK;
}

// Retail: 0x06ec9560
Genresult DACOM_API CMaterialBatcher::NoOp(void* /*arg*/)
{
    return GR_OK;
}

// Retail: 0x06ec99f0
Genresult DACOM_API CMaterialBatcher::SetEvents(void* newValue)
{
    // AddRef the new value, store it, Release the old one.
    IMaterialBatcherEvents* newRef = static_cast<IMaterialBatcherEvents*>(newValue);
    IMaterialBatcherEvents* old = m_CachedInterface;
    m_CachedInterface = newRef;
    if (newRef != nullptr)
        newRef->AddRef();
    if (old != nullptr)
        old->Release();
    return GR_OK;
}

// Retail: 0x06ec9a20
Genresult DACOM_API CMaterialBatcher::GetEvents(void* arg)
{
    // Hand out the current pointer, then read the member again for AddRef.
    IMaterialBatcherEvents* initial = m_CachedInterface;
    *static_cast<IMaterialBatcherEvents**>(arg) = initial;
    if (initial != nullptr)
        m_CachedInterface->AddRef();
    return GR_OK;
}

// Retail: 0x06ec9a40
Genresult DACOM_API CMaterialBatcher::SetRecordTag(void* value)
{
    // Not reference counted.
    m_RecordTag = value;
    return GR_OK;
}

// Retail: 0x06ec9a50
Genresult DACOM_API CMaterialBatcher::GetRecordTag(void* arg)
{
    if (arg == nullptr)
        return GR_GENERIC;
    *(void**)arg = m_RecordTag;
    return GR_OK;
}

// Retail: 0x06ec9a70
Genresult DACOM_API CMaterialBatcher::SetRecordTagContext(void* value)
{
    // Not reference counted.
    m_RecordTagContext = value;
    return GR_OK;
}

// Retail: 0x06ec9a80
Genresult DACOM_API CMaterialBatcher::GetRecordTagContext(void* arg)
{
    if (arg == nullptr)
        return GR_GENERIC;
    *(void**)arg = m_RecordTagContext;
    return GR_OK;
}

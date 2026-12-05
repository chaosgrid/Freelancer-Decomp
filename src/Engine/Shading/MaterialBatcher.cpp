// The material batcher: reads the [BatchedMaterials] rules, queues submits of matching
// materials into two bins, sorts them on flush and draws them as merged batches. Declared in
// MaterialBatcher.h.
//
// Retail: Shading.dll, Src\Shading\Materials\MaterialBatcher.cpp.

#include "MaterialBatcher.h"
#include "Port/BitCast.h"
#include "Render/Slots.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include <algorithm>
#include <cmath>
#include <cstdlib>

void CMaterialBatcher::ResetScratch()
{
    // FUN_06eca5d0: release the owner stream arena and reset its cursors.
    delete[] m_ScratchBuffer;
    m_ScratchBuffer = nullptr;
    m_BufferSize = 0;
    m_FrameValue = 0;
    m_PendingFrameValue = 0;
}

void CMaterialBatcher::InitializeScratch(unsigned long size)
{
    // FUN_06eca560: queue nodes use native containers; this arena owns stream copies.
    ResetScratch();
    if (size != 0)
    {
        m_ScratchBuffer = new unsigned char[size];
        m_BufferSize = size;
    }
    m_FrameValue = 0;
    m_PendingFrameValue = 0;
}

void* CMaterialBatcher::AllocateScratch(unsigned long size)
{
    // FUN_06eca620: integer pointer arithmetic and wrapping DWORD cursor.
    const uintptr_t address = (uintptr_t)m_ScratchBuffer + m_FrameValue;
    m_FrameValue += size;
    return (void*)address;
}

unsigned short* CMaterialBatcher::CloneIndices(const unsigned short* source, unsigned long count)
{
    // FUN_06eca3d0: wrap the byte count in a DWORD, then copy every byte.
    const unsigned long bytes = count * 2;
    unsigned short* dest = (unsigned short*)AllocateScratch(bytes);
    // A zero-byte copy touches neither pointer.
    if (bytes != 0)
        std::memcpy(dest, source, bytes);
    return dest;
}

void CMaterialBatcher::CloneVertexStream(const RpVertexStream& source, RpVertexStream& dest,
                                         unsigned long indexCount)
{
    // FUN_06eca400: test pointers alone; zero-length nonnull arrays stay nonnull.
    dest.byteSize = source.byteSize;
    dest.stride = source.stride;
    dest.count = source.count;
    if (source.base != nullptr)
    {
        const unsigned long bytes = source.count * source.stride;
        unsigned char* copy = (unsigned char*)AllocateScratch(bytes);
        dest.base = copy;
        std::memcpy(copy, source.base, bytes);
    }
    else
        dest.base = nullptr;
    if (source.indexArray != nullptr)
    {
        const unsigned long bytes = indexCount * sizeof(unsigned long);
        unsigned long* copy = (unsigned long*)AllocateScratch(bytes);
        dest.indexArray = copy;
        std::memcpy(copy, source.indexArray, bytes);
    }
    else
        dest.indexArray = nullptr;
}

void CMaterialBatcher::CopyVertexSource(const RpVertexSrcDesc& source, RpVertexSrcDesc& dest)
{
    // FUN_06eca4a0: header then Position, Normal, Diffuse, Tex0, Tex1.
    dest.flags = source.flags;
    dest.srcFvf = source.srcFvf;
    dest.srcCount = source.srcCount;
    CloneVertexStream(source.position, dest.position, source.srcCount);
    CloneVertexStream(source.normal, dest.normal, source.srcCount);
    CloneVertexStream(source.diffuse, dest.diffuse, source.srcCount);
    CloneVertexStream(source.tex[0], dest.tex[0], source.srcCount);
    CloneVertexStream(source.tex[1], dest.tex[1], source.srcCount);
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
    : internalFlags(0), context(), matrixDataA(), matrixDataB(), combined(), primType(0), start(0),
      count(0), ibStart(0), indexSpan(0), vertexBufferListing(), indexBufferScratch(), flags(0),
      recordTag(nullptr), recordTagContext(nullptr), sortDepth(nullptr)
{
    context.world = &matrixDataA;
    context.view = &matrixDataB;
}

BatchBin::BatchBin() : orderKey(0), sortKind(0), recordCount(0) {}

// Dispatch layout consumed by FUN_06ec9f10; the face is borrowed after flattening.
struct BatchDispatch
{
    unsigned long materialFlags;
    float key;
    BatchRecord* record;
    IBatchedMaterial* batched;
    IMaterial* material;
};

struct BatchTriangle
{
    float key;
    unsigned long positionIndices[3];
    unsigned short indices[3];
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
        return CompareBatchKeys((static_cast<const BatchDispatch*>(a))->key,
                                (static_cast<const BatchDispatch*>(b))->key, true);
    }

    int __cdecl CompareBatchDispatchDescending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchDispatch*>(a))->key,
                                (static_cast<const BatchDispatch*>(b))->key, false);
    }

    int __cdecl CompareBatchTriangleAscending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchTriangle*>(a))->key,
                                (static_cast<const BatchTriangle*>(b))->key, true);
    }

    int __cdecl CompareBatchTriangleDescending(const void* a, const void* b)
    {
        return CompareBatchKeys((static_cast<const BatchTriangle*>(a))->key,
                                (static_cast<const BatchTriangle*>(b))->key, false);
    }

    double ComputeBatchPositionDepth(const BatchRecord& record, const float* position)
    {
        // Summed Z, Y, X, then translation, all in double.
        double depth = (double)record.combined.rotation.e[2][2] * position[2];
        depth += (double)record.combined.rotation.e[1][2] * position[1];
        depth += (double)record.combined.rotation.e[0][2] * position[0];
        depth += record.combined.translation.z;
        return depth;
    }

    float ComputeBatchDepth(const BatchRecord& record)
    {
        if ((record.flags & MATERIAL_SUBMIT_SORT_DEPTH) != 0)
        {
            const float depth = BitCast<float>((unsigned long)record.sortDepth);
            return -depth;
        }
        const RpVertexSrcDesc& source = *record.context.sourceVertices;
        const unsigned char* cursor = source.position.base;
        const uintptr_t end = (uintptr_t)cursor +
                              source.position.count * source.position.stride;
        double sum = 0.0;
        while ((uintptr_t)cursor != end)
        {
            sum = ComputeBatchPositionDepth(record, (const float*)cursor) + sum;
            cursor += source.position.stride;
        }
        return (float)(sum / (double)source.position.count);
    }
} // namespace

void CMaterialBatcher::BuildBatchDispatch(BatchBin* bin, BatchDispatch* dispatch)
{
    // FUN_06ec9da0: query once per ordered material group, release after its list.
    for (std::map<IMaterial*, std::list<BatchQueuedRecord>>::iterator group = bin->queue.begin();
         group != bin->queue.end(); ++group)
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
            dispatch->materialFlags = materialFlags;
            dispatch->record = &item->retail;
            dispatch->batched = batched;
            dispatch->material = material;
            dispatch->key = ComputeBatchDepth(item->retail);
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

Genresult DACOM_API CMaterialBatcherController::QueryInterface(const char* iid, void** out)
{
    // LAB_06ecba70: interface table DAT_06ed2e34 (batcher/batcher2 +0, library +4, aggregate +8).
    IDAComponent* face;
    if (std::strcmp(iid, Iids::g_MaterialBatcher) == 0 || std::strcmp(iid, Iids::g_MaterialBatcher2) == 0)
        face = m_Owner;
    else if (std::strcmp(iid, Iids::g_MaterialLibrary) == 0)
        face = &m_Owner->m_Library;
    else if (std::strcmp(iid, Iids::g_AggregateComponent) == 0)
        face = &m_Owner->m_Library.GetMutableAggregate();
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

unsigned long DACOM_API CMaterialBatcherController::Release()
{
    // LAB_06ecbb30: saturate at zero, restore one before owner destruction.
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
    // m_ControllingUnknown (+0x90) is set by the factory before descriptor initialization.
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

Genresult CMaterialBatcher::InitializeFromDescriptor(const AggDesc14* desc)
{
    // FUN_06ec85a0: initialize the embedded library before the batcher outer.
    if (m_Library.InitializeFromDescriptor(desc) < 0)
        return GR_GENERIC;
    m_Outer = desc->outer;
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // The two inlined keyed readers in LAB_06ec85d0 share retail DAT_06ed5860.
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
                // DAT_06ed4bb4.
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
                    value = (unsigned long)MsvcrtAtoi(g_BatcherProfileValue);
                }
            }
            parser->CloseSection(section);
        }
        parser->Release();
        return value;
    }
} // namespace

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
    // LAB_06ec8b3c overwrites the old bin pointer without destroying it; the leak on a
    // repeated Startup is kept.
    m_Bins[0].release();
    m_Bins[0].reset(firstBin);
    m_Bins[0]->recordCount = 0;
    m_Bins[0]->orderKey = -1;
    m_Bins[0]->sortKind = 1;
    m_BinOrder[1] = 1;
    BatchBin* secondBin = new BatchBin();
    m_Bins[1].release();
    m_Bins[1].reset(secondBin);
    m_Bins[1]->recordCount = 0;
    m_Bins[1]->orderKey = 1;
    m_Bins[1]->sortKind = m_Bin1SortOrder;
    m_SelectedBin = m_Bins[0].get();
    m_PendingFrameValue = m_FrameValue;
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

// FUN_06ec8bd0: acquires and releases its own profile parser.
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
    bin->queue.clear();
    bin->recordCount = 0;
}

// Helpers local to this file.
namespace
{
    void WarnUnsupportedBatchSort()
    {
        // FUN_06eca370: the bin is not processed.
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp", 0x5d2, "IMB_SO_PRIM_BACK_TO_FRONT/FRONT_TO_BACK sort order unimplemented, contact pbleisch\n");
    }

    void WarnMalformedBatchSort()
    {
        // FUN_06eca3a0: the typo is retail's.
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
            "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\MaterialBatcher.cpp", 0x5d9, "MaterialBatcher: sort statte not well implemented, contact stravis\n");
    }
} // namespace

void CMaterialBatcher::FlushOne(BatchBin* bin, unsigned char clear)
{
    // FUN_06ec9d20: both callbacks execute even for an empty bin.
    if (m_CachedInterface != nullptr)
        m_CachedInterface->BeginFlush(clear);
    switch (bin->sortKind)
    {
    case 1:
        WarnMalformedBatchSort();
        break;
    case BATCH_SORT_ASCENDING:
    case BATCH_SORT_DESCENDING:
    case BATCH_SORT_ASCENDING_TRIANGLES:
    case BATCH_SORT_DESCENDING_TRIANGLES:
        ProcessQueuedBin(bin);
        break;
    case 6:
    case 7:
        WarnUnsupportedBatchSort();
        break;
    default:
        break;
    }
    // Reload after the callback and processing: either can change this member.
    if (m_CachedInterface != nullptr)
        m_CachedInterface->EndFlush(clear);
}

void CMaterialBatcher::ProcessQueuedBin(BatchBin* bin)
{
    BatchDispatch* dispatch = static_cast<BatchDispatch*>(AllocateScratch(bin->recordCount * sizeof(BatchDispatch)));
    BuildBatchDispatch(bin, dispatch);
    const bool sortTriangles = bin->sortKind == BATCH_SORT_ASCENDING_TRIANGLES || bin->sortKind == BATCH_SORT_DESCENDING_TRIANGLES;
    if (bin->sortKind == BATCH_SORT_ASCENDING || bin->sortKind == BATCH_SORT_ASCENDING_TRIANGLES)
        std::qsort(dispatch, bin->recordCount, sizeof(BatchDispatch), CompareBatchDispatchAscending);
    else if (bin->sortKind == BATCH_SORT_DESCENDING || bin->sortKind == BATCH_SORT_DESCENDING_TRIANGLES)
        std::qsort(dispatch, bin->recordCount, sizeof(BatchDispatch), CompareBatchDispatchDescending);

    IBatchedMaterial* active = nullptr;
    MaterialSubmitContext* previousContext = nullptr;
    void* activeRecordTag = nullptr;
    for (unsigned long index = 0; index < bin->recordCount; ++index)
    {
        BatchDispatch& item = dispatch[index];
        BatchRecord& record = *item.record;
        if (sortTriangles)
        {
            const unsigned long triangleCount = record.indexSpan / 3;
            const RpVertexSrcDesc& source = *record.context.sourceVertices;
            const float* positions = (const float*)source.position.base;
            const unsigned long* remap = source.position.indexArray;
            BatchTriangle* triangles = static_cast<BatchTriangle*>(AllocateScratch(triangleCount * sizeof(BatchTriangle)));
            const unsigned short* indices = record.context.indices + record.ibStart;
            for (unsigned long triangleIndex = 0; triangleIndex < triangleCount; ++triangleIndex)
            {
                BatchTriangle& triangle = triangles[triangleIndex];
                for (unsigned long corner = 0; corner < 3; ++corner)
                {
                    triangle.indices[corner] = indices[triangleIndex * 3 + corner];
                    triangle.positionIndices[corner] = remap != nullptr ?
                        remap[triangle.indices[corner]] : triangle.indices[corner];
                }
                // Retail triangle path uses packed float3 positions regardless of stride.
                double depth = ComputeBatchPositionDepth(record, positions + triangle.positionIndices[1] * 3);
                depth += ComputeBatchPositionDepth(record, positions + triangle.positionIndices[2] * 3);
                depth += ComputeBatchPositionDepth(record, positions + triangle.positionIndices[0] * 3);
                triangle.key = (float)(depth * (double)0.3333333432674408f);
            }
            if (bin->sortKind == BATCH_SORT_ASCENDING_TRIANGLES)
                std::qsort(triangles, triangleCount, sizeof(BatchTriangle), CompareBatchTriangleAscending);
            else if (bin->sortKind == BATCH_SORT_DESCENDING_TRIANGLES)
                std::qsort(triangles, triangleCount, sizeof(BatchTriangle), CompareBatchTriangleDescending);
            if ((record.internalFlags & 1) == 0)
            {
                record.context.indices = (unsigned short*)AllocateScratch(triangleCount * 6);
                record.ibStart = 0;
            }
            unsigned short* destination = record.context.indices + record.ibStart;
            for (unsigned long triangleIndex = 0; triangleIndex < triangleCount; ++triangleIndex)
            {
                destination[triangleIndex * 3] = triangles[triangleIndex].indices[0];
                destination[triangleIndex * 3 + 1] = triangles[triangleIndex].indices[1];
                destination[triangleIndex * 3 + 2] = triangles[triangleIndex].indices[2];
            }
        }
        if ((record.flags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
        {
            if (m_RpVertexBuffer->SelectVB(record.vertexBufferListing.vertexBuffer) < 0 ||
                m_RpIndexBuffer->SelectIB(record.indexBufferScratch.indexBuffer,
                                        record.vertexBufferListing.baseVertex, 0, 0) < 0)
                record.flags &= ~(unsigned long)MATERIAL_SUBMIT_USE_BUFFERS;
        }
        int stateValue = 1;
        m_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &stateValue);
        if (stateValue != 0)
            m_Pipeline->SetModelview(&record.combined);
        else
        {
            m_Pipeline->SetWorld(&record.matrixDataA);
            m_Pipeline->SetView(&record.matrixDataB);
        }
        if (active != item.batched || (item.materialFlags & 0x20) != 0)
        {
            if (active != nullptr)
                active->Teardown(previousContext);
            active = item.batched;
            active->Bind(&record.context);
        }
        if (m_CachedInterface != nullptr && (record.recordTag == nullptr || activeRecordTag != record.recordTag))
        {
            m_CachedInterface->BeginRecord(item.material, record.recordTag, record.recordTagContext);
            activeRecordTag = record.recordTag;
        }
        previousContext = &record.context;
        active->Submit(previousContext, record.primType, record.start, record.count,
                      record.ibStart, record.indexSpan, record.flags);
        if (m_CachedInterface != nullptr)
            m_CachedInterface->EndRecord(item.material, record.recordTag, record.recordTagContext);
    }
    if (previousContext != nullptr)
        active->Teardown(previousContext);
}

Genresult DACOM_API CMaterialBatcher::ClearRules()
{
    m_RuleList.clear();
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::AddRule(unsigned long kind, const char* pattern)
{
    BatchRule rule;
    rule.kind = kind;
    rule.pattern.assign(pattern);
    rule.expression = MaterialRegex::Compile(pattern);
    m_RuleList.push_back(std::move(rule));
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::RemoveRule(unsigned long kind, const char* pattern)
{
    // Only the first exact match is removed; duplicates stay.
    for (size_t index = 0; index < m_RuleList.size(); ++index)
    {
        if (m_RuleList[index].kind == kind && m_RuleList[index].pattern == pattern)
        {
            m_RuleList.erase(m_RuleList.begin() + index);
            return GR_OK;
        }
    }
    return (Genresult)-1;
}

Genresult DACOM_API CMaterialBatcher::SelectBin(unsigned long index)
{
    if (index >= 2)
        return (Genresult)-1;
    m_SelectedBin = m_Bins[index].get();
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::SetBinSortKind(unsigned long index, void* value)
{
    if (index >= 2)
        return (Genresult)-1;
    m_Bins[index]->sortKind = (unsigned long)(uintptr_t)value;
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::SetBinOrder(unsigned long index, long key)
{
    if (index >= 2)
        return (Genresult)-1;

    m_Bins[index]->orderKey = key;
    m_BinOrder[0] = (unsigned long)-1;
    m_BinOrder[1] = (unsigned long)-1;

    // FUN_06ec9190. Retail compares every candidate with the key of the bin just
    // set (Bins[Index]), and an insert moves m_BinOrder[Slot + 1] down into the slot
    // named by the entry it displaces without counting the inserted bin.
    unsigned long count = 0;
    for (unsigned long candidate = 0; candidate < 2; ++candidate)
    {
        if (m_Bins[candidate]->orderKey < 0)
            continue;
        unsigned long position = 0;
        for (; position < count; ++position)
        {
            const unsigned long slot = m_BinOrder[position];
            if (m_Bins[index]->orderKey < m_Bins[slot]->orderKey)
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

Genresult DACOM_API CMaterialBatcher::FlushBin(unsigned long index, unsigned char clear)
{
    if (index >= 2)
        return (Genresult)-1;
    BatchBin* target = m_Bins[index].get();
    if (target->recordCount == 0)
        return GR_OK;
    FlushOne(target, clear);
    if (clear != 0)
    {
        // Retail re-reads the bin after the callbacks.
        m_Bins[index]->recordCount = 0;
        ClearBin(m_Bins[index].get());
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::FlushAll(unsigned char clear)
{
    // LAB_06ec9350: order slots carry descriptor indices, including disabled -1.
    for (unsigned long position = 0; position < 2; ++position)
    {
        const unsigned long index = m_BinOrder[position];
        if (index >= 2)
            continue;
        BatchBin* bin = m_Bins[index].get();
        if (bin->recordCount == 0)
            continue;
        FlushOne(bin, clear);
        if (clear != 0)
            ClearBin(bin);
    }
    if (clear != 0)
        m_FrameValue = m_PendingFrameValue;
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::Submit(IMaterial* material, MaterialSubmitContext* context, unsigned long primType,
                                              unsigned long start, unsigned long count,
                                              unsigned long ibStart, unsigned long indexSpan,
                                              void* sortDepth, unsigned long flags)
{
    // LAB_06ec9570: mandatory selected descriptor, material and queued context.
    if (m_SelectedBin->orderKey < 0)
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

    ++m_SelectedBin->recordCount;
    std::list<BatchQueuedRecord>& records = m_SelectedBin->queue[material];
    records.emplace_back();
    BatchQueuedRecord& queued = records.back();
    BatchRecord& record = queued.retail;
    // Construct in place: all subobject pointers remain valid for the queue lifetime.
    const MaterialSubmitContext* source = context;
    record.primType = primType;
    record.flags = flags;
    record.sortDepth = sortDepth;
    record.ibStart = ibStart;
    record.indexSpan = indexSpan;
    record.internalFlags = 0;
    record.start = start;
    record.count = count;
    record.recordTagContext = m_RecordTagContext;
    record.recordTag = m_RecordTag;
    record.context.inst = source->inst;
    record.context.materialContext = source->materialContext;
    record.context.replacedMaterial = source->replacedMaterial;
    const Transform* matrixA = source->world;
    const Transform* matrixB = source->view;
    static CI3DMathEngine* gBatchMathEngine = nullptr;
    if (gBatchMathEngine == nullptr)
        gBatchMathEngine = Create3DMathEngine();
    Transform combined;
    gBatchMathEngine->MulTransform(combined, *matrixB, *matrixA);
    const unsigned long queuedFlags = record.flags;
    record.combined = combined;
    // Retail re-reads World/View after the math call.
    record.matrixDataA = *source->world;
    record.matrixDataB = *source->view;
    if ((queuedFlags & MATERIAL_SUBMIT_USE_BUFFERS) != 0)
    {
        const VBListing* listing = source->vbListing;
        const IBScratch* scratch = source->ibScratch;
        record.vertexBufferListing = *listing;
        record.indexBufferScratch = *scratch;
        record.context.vbListing = &record.vertexBufferListing;
        record.context.ibScratch = &record.indexBufferScratch;
    }
    else
        record.context.vbListing = nullptr;
    const RpVertexSrcDesc* vertexSource = source->sourceVertices;
    if ((queuedFlags & MATERIAL_SUBMIT_KEEP_VERTICES) != 0)
        record.context.sourceVertices = vertexSource;
    else
        record.context.sourceVertices = CloneVertexSource(*vertexSource);
    unsigned short* indexSource = source->indices;
    if ((record.flags & MATERIAL_SUBMIT_KEEP_INDICES) != 0)
        record.context.indices = indexSource;
    else
    {
        record.context.indices = CloneIndices(indexSource + ibStart, indexSpan);
        record.internalFlags |= 1;
        record.ibStart = 0;
    }
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::ClearBins()
{
    for (unsigned long index = 0; index < 2; ++index)
        ClearBin(m_Bins[index].get());
    m_FrameValue = m_PendingFrameValue;
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::NoOp(void* /*Arg*/)
{
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::SetEvents(void* newValue)
{
    // LAB_06ec99f0: AddRef the new value, swap into this+0x74, Release the old.
    IMaterialBatcherEvents* newRef = static_cast<IMaterialBatcherEvents*>(newValue);
    IMaterialBatcherEvents* old = m_CachedInterface;
    m_CachedInterface = newRef;
    if (newRef != nullptr)
        newRef->AddRef();
    if (old != nullptr)
        old->Release();
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::GetEvents(void* arg)
{
    // LAB_06ec9a20: publish the initial reference, then reload it for AddRef.
    IMaterialBatcherEvents* initial = m_CachedInterface;
    *static_cast<IMaterialBatcherEvents**>(arg) = initial;
    if (initial != nullptr)
        m_CachedInterface->AddRef();
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::SetRecordTag(void* value)
{
    // LAB_06ec9a40: not reference counted.
    m_RecordTag = value;
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::GetRecordTag(void* arg)
{
    // LAB_06ec9a50.
    if (arg == nullptr)
        return GR_GENERIC;
    *(void**)arg = m_RecordTag;
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::SetRecordTagContext(void* value)
{
    // LAB_06ec9a70: not reference counted.
    m_RecordTagContext = value;
    return GR_OK;
}

Genresult DACOM_API CMaterialBatcher::GetRecordTagContext(void* arg)
{
    // LAB_06ec9a80.
    if (arg == nullptr)
        return GR_GENERIC;
    *(void**)arg = m_RecordTagContext;
    return GR_OK;
}

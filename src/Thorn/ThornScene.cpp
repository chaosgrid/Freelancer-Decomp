// The Thorn scene: construction and teardown, the entity and event lists, user properties, the
// window dispatch and the per-frame Tick that drives events and entities.
//
// ThornScene implements the scene and playback slots (19, 22, 23 and 26). The entity and event
// classes are in ThornEntity.cpp and ThornEvent.cpp, saving is in ThornSceneSave.cpp, Lua loading
// is in ThornLua.cpp, the classes are declared in ThornScene.h and the format and architecture
// are in docs/re/thorn.md.
//
// Retail: Thorn.dll, the scene class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "readfile.h"
#include "ThornControlCalls.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <malloc.h>
#include <new>
#include <memory>
#include <string>
#include <stdexcept>
#include <vector>
#include <windows.h>

#include "ThornSceneInternal.h"

namespace
{
    // FUN_06f400b0: signed event-type predicate; either null means false.
    bool ActiveEventTypePrecedes(const CThornEvent* left, const CThornEvent* right)
    {
        return left != nullptr && right != nullptr && left->m_Type < right->m_Type;
    }

    // FUN_06f400e0: the sorted first sixteen entries provide the sentinel.
    void InsertActiveEventType(CThornEvent** slot, CThornEvent* event)
    {
        while (event != nullptr)
        {
            CThornEvent* previous = slot[-1];
            if (previous == nullptr || event->m_Type >= previous->m_Type)
                break;
            *slot = previous;
            --slot;
        }
        *slot = event;
    }

    // FUN_06f40290: signed Type insertion sort, including the front shift.
    void SortActiveEventTypes(CThornEvent** begin, CThornEvent** end)
    {
        if (begin == end)
            return;
        for (CThornEvent** slot = begin + 1; slot != end; ++slot)
        {
            CThornEvent* event = *slot;
            if (event != nullptr && *begin != nullptr && event->m_Type < (*begin)->m_Type)
            {
                CThornEvent** write = slot;
                while (write != begin)
                {
                    *write = write[-1];
                    --write;
                }
                *begin = event;
            }
            else
                InsertActiveEventType(slot, event);
        }
    }

    // FUN_06f3ff10: the already sorted prefix supplies the first sentinel.
    void InsertMasterEvent(CThornEvent** slot, CThornEvent* event)
    {
        while (event != nullptr && slot[-1] != nullptr &&
               (unsigned int)event->m_StartTimeMs <
                   (unsigned int)slot[-1]->m_StartTimeMs)
        {
            *slot = slot[-1];
            --slot;
        }
        *slot = event;
    }

    // FUN_06f40120: unsigned-time insertion sort, including the front shift.
    void SortRetailNodesByKey(CThornEvent** nodes, int count)
    {
        if (count == 0)
            return;
        for (int index = 1; index < count; ++index)
        {
            CThornEvent* event = nodes[index];
            CThornEvent** slot = nodes + index;
            if (event == nullptr || nodes[0] == nullptr ||
                (unsigned int)nodes[0]->m_StartTimeMs <=
                    (unsigned int)event->m_StartTimeMs)
            {
                InsertMasterEvent(slot, event);
            }
            else
            {
                for (; slot != nodes; --slot)
                    *slot = slot[-1];
                *nodes = event;
            }
        }
    }

    // FUN_06f3fee0: AL-only unsigned event-time predicate.
    bool MasterEventPrecedes(const CThornEvent* left, const CThornEvent* right)
    {
        return left != nullptr && right != nullptr &&
               (unsigned int)left->m_StartTimeMs <
                   (unsigned int)right->m_StartTimeMs;
    }

    // FUN_06f401b0: median of three by the unsigned +0x08 key. Branch order
    // and null fallbacks follow retail.
    CThornEvent* SelectRetailMedianNode(CThornEvent* first, CThornEvent* second, CThornEvent* third)
    {
        if (first != nullptr)
        {
            if (second != nullptr)
            {
                const unsigned int firstKey = (unsigned int)first->m_StartTimeMs;
                const unsigned int secondKey = (unsigned int)second->m_StartTimeMs;
                if (firstKey < secondKey)
                {
                    if (third == nullptr)
                        return first;
                    const unsigned int thirdKey = (unsigned int)third->m_StartTimeMs;
                    if (secondKey < thirdKey)
                        return second;
                    if (thirdKey <= firstKey)
                        return first;
                    return third;
                }
            }
            if (third != nullptr)
            {
                if (MasterEventPrecedes(first, third))
                    return first;
            }
        }
        if (second != nullptr && third != nullptr)
        {
            if (MasterEventPrecedes(second, third))
                return third;
        }
        return second;
    }

    // FUN_06f40230: Hoare partition over [Begin, End) on the unsigned +0x08
    // key, with retail's null-stop branches.
    CThornEvent** PartitionRetailNodes(CThornEvent** begin, CThornEvent** end, CThornEvent* pivot)
    {
        CThornEvent** left = begin;
        CThornEvent** right = end;
        while (true)
        {
            CThornEvent* leftNode = *left;
            while (leftNode != nullptr && pivot != nullptr &&
                   (unsigned int)leftNode->m_StartTimeMs <
                   (unsigned int)pivot->m_StartTimeMs)
            {
                left = left + 1;
                leftNode = *left;
            }

            do
            {
                right = right - 1;
                if (pivot == nullptr || *right == nullptr)
                    break;
            }
            while ((unsigned int)pivot->m_StartTimeMs <
                   (unsigned int)(*right)->m_StartTimeMs);

            if (right <= left)
                return left;
            *left = *right;
            *right = leftNode;
            left = left + 1;
        }
    }

    // FUN_06f3fd80: partition only; insertion follows in the load caller.
    void SortMasterPartitions(CThornEvent** begin, CThornEvent** end)
    {
        while (end - begin > 16)
        {
            const int count = (int)(end - begin);
            CThornEvent* pivot = SelectRetailMedianNode(begin[0], begin[count / 2], end[-1]);
            CThornEvent** middle = PartitionRetailNodes(begin, end, pivot);
            if (end - middle <= middle - begin)
            {
                SortMasterPartitions(middle, end);
                end = middle;
            }
            else
            {
                SortMasterPartitions(begin, middle);
                begin = middle;
            }
        }
    }

    // Inlined in the scene load (IScriptEngine slot 4): partition the whole
    // range, sort the first 16 entries, then insert the rest.
    void SortMasterEvents(CThornEvent** events, int count)
    {
        if (count <= 16)
        {
            SortRetailNodesByKey(events, count);
            return;
        }
        SortMasterPartitions(events, events + count);
        SortRetailNodesByKey(events, 16);
        for (int index = 16; index < count; ++index)
            InsertMasterEvent(events + index, events[index]);
    }

    // FUN_06f3ff50: literal signed-Type median/Hoare partitions.
    void PartitionActiveEventTypes(CThornEvent** begin, CThornEvent** end)
    {
        while (end - begin > 16)
        {
            CThornEvent* first = begin[0];
            CThornEvent* middle = begin[(end - begin) / 2];
            CThornEvent* last = end[-1];
            CThornEvent* pivot;
            if (ActiveEventTypePrecedes(first, middle))
            {
                if (last == nullptr)
                    pivot = first;
                else if (middle->m_Type < last->m_Type)
                    pivot = middle;
                else if (first->m_Type < last->m_Type)
                    pivot = last;
                else
                    pivot = first;
            }
            else if (ActiveEventTypePrecedes(first, last))
                pivot = first;
            else if (ActiveEventTypePrecedes(middle, last))
                pivot = last;
            else
                pivot = middle;

            CThornEvent** left = begin;
            CThornEvent** right = end;
            while (true)
            {
                CThornEvent* event = *left;
                while (ActiveEventTypePrecedes(event, pivot))
                {
                    ++left;
                    event = *left;
                }
                do
                {
                    --right;
                }
                while (pivot != nullptr && *right != nullptr && pivot->m_Type < (*right)->m_Type);
                if (right <= left)
                    break;
                *left = *right;
                *right = event;
                ++left;
            }
            if (end - left <= left - begin)
            {
                PartitionActiveEventTypes(left, end);
                end = left;
            }
            else
            {
                PartitionActiveEventTypes(begin, left);
                begin = left;
            }
        }
    }

    // LAB_06f38d20: the Count gate precedes signed-map selection and traversal.
    const char* NthSortedUserPropKey(const CThornEntity* entity, int n)
    {
        if ((unsigned int)n >= entity->m_UserProps->size())
            return nullptr;
        ThornUserProps::const_iterator prop = entity->m_UserProps->begin();
        for (int step = 0; step < n; ++step)
            ++prop;
        return prop->first.c_str();
    }

    int ReadEventWord(const void* source, std::size_t index)
    {
        int word;
        std::memcpy(&word, static_cast<const unsigned char*>(source) + index * sizeof(word), sizeof(word));
        return word;
    }

    // Releases and clears Slot, then QIs straight into it (a failed QI leaves
    // whatever the callee wrote).
    template <class ControlType>
    void BindQi(void* engineObj, const char* iid, ControlType*& slot, int& result)
    {
        if (slot != nullptr)
        {
            ControlType* previous = slot;
            previous->Release();
            slot = nullptr;
        }
        IDAComponent* engineObject = static_cast<IDAComponent*>(engineObj);
        const Genresult hr = engineObject->QueryInterface(iid, reinterpret_cast<void**>(&slot));
        if (hr >= 0)
            result = 0;
    }
}


ThornScene::ThornScene()
    : m_EntityCount(0), m_Master(nullptr), m_MasterCount(0),
      m_MasterCap(0), m_Pending(nullptr), m_PendingCount(0), m_PendingCap(0), m_PendingBegin(0),
      m_Active(nullptr), m_ActiveCount(0), m_ActiveCap(0), m_StopTimes(std::in_place), m_FrameEntities(std::in_place),
      m_DurationMs(0), m_ClockMs(0), m_ClockAfterDt(0), m_PlaybackState(0), m_Loop(0),
      m_LoopCarryMs(0), m_SceneUpAxis(1), m_SceneFrontAxis(2)
{
    TransformSetIdentity(m_SceneForwardCsys);
}

// Retail sets the scene's axes (+0x98/+0x94) only from a SCENE entity, and
// binds every entity's output pointers to them after construction. Until a
// SCENE writes them retail leaves them unwritten; the 1/2 defaults are the port's.
void ThornScene::BuildInverseCsys(Transform* out12) const
{
    InvertParentCsys(out12, &m_SceneForwardCsys);
}

void ThornScene::BindEntitySceneAxes(CThornEntity* entity)
{
    if (entity->m_DescriptorOwnerType == THORN_ENTITY_SCENE)
    {
        m_SceneUpAxis = entity->m_Snap.sceneBlob[5];
        m_SceneFrontAxis = entity->m_Snap.sceneBlob[6];
    }
    // Borrows the forward frame, not the inverse cache.
    entity->m_ParentCsys = &m_SceneForwardCsys;
    entity->m_UpAxisSink = &m_SceneUpAxis;
    entity->m_FrontAxisSink = &m_SceneFrontAxis;
}

void ThornScene::RegisterFrameEntity(CThornEntity* entity)
{
    const int type = entity->m_DescriptorOwnerType;
    if (type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE ||
        type == THORN_ENTITY_SUB_SCENE || type == THORN_ENTITY_PSYS)
        m_FrameEntities->push_back(entity);
}

void ThornScene::BindEventSceneAxes(CThornEvent* event)
{
    // Event +0x20 up / +0x24 front point at the scene's fields; every event
    // borrows the same forward scene frame.
    event->m_ParentCsys = &m_SceneForwardCsys;
    event->m_OwnsParentCsys = 0;
    event->m_SceneUpAxis = &m_SceneUpAxis;
    event->m_SceneFrontAxis = &m_SceneFrontAxis;
}

ThornScene::~ThornScene()
{
    // ~CScriptEngine calls Clear first; this frees only storage.
    m_FrameEntities.reset();
    m_StopTimes.reset();
    delete[] reinterpret_cast<unsigned char*>(m_Active);
    m_Active = nullptr;
    m_ActiveCount = 0;
    m_ActiveCap = 0;
    delete[] reinterpret_cast<unsigned char*>(m_Pending);
    m_Pending = nullptr;
    m_PendingCount = 0;
    m_PendingCap = 0;
    m_PendingBegin = 0;
    delete[] reinterpret_cast<unsigned char*>(m_Master);
    m_Master = nullptr;
    m_MasterCount = 0;
    m_MasterCap = 0;
}

void ThornScene::Clear()
{
    // FUN_06f37f70: clears the ranges but keeps vector storage and the list
    // sentinel.
    StopAll();
    m_FrameEntities->clear();
    // Pending aliases are cleared before the events are deleted.
    m_PendingCount = 0;
    m_PendingBegin = 0;
    if (m_MasterCount != 0)
    {
        CThornEvent** eventSlot = m_Master;
        do
        {
            CThornEvent::DestroyNative(*eventSlot);
            *eventSlot = nullptr;
            ++eventSlot;
        } while (eventSlot != m_Master + m_MasterCount);
    }
    m_MasterCount = 0;
    for (std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
         entry != m_Entities.end(); ++entry)
    {
        DestroyEntity(entry->second);
        entry->second = nullptr;
    }
    m_Entities.clear();
    m_EntityCount = 0;
    m_DurationMs = 0;
    // Retail does not reset the clocks (+0x24/+0x28).
    m_PlaybackState = 0;
}

unsigned long ThornScene::EntityCount() const
{
    return (unsigned long)m_EntityCount;
}

unsigned long ThornScene::LiveEntityCount() const
{
    return (unsigned long)m_Entities.size();
}

bool ThornScene::EntityExists(int index) const
{
    if ((unsigned int)index >= (unsigned int)m_EntityCount)
        return false;
    return m_Entities.find(index) != m_Entities.end();
}

void ThornScene::DestroyEntity(CThornEntity* entity)
{
    // RemoveEntityAt unbinds before calling this; controls and common data
    // are released only in ~CThornEntity().
    delete entity;
}

namespace
{
    // FUN_06f40380; callers pass the common packet by value.
    void PackEntitySnapCommon(ThornEntitySnap* destination,
                              const ThornEntitySnap& snapshot)
    {
        destination->type = snapshot.type;
        destination->orient = snapshot.orient;
        destination->pos = snapshot.pos;
        destination->ltGrp = snapshot.ltGrp;
        destination->srtGrp = snapshot.srtGrp;
        destination->flags = snapshot.flags;
        destination->usrFlg = snapshot.usrFlg;
        destination->name = nullptr;
        destination->templateName = nullptr;
    }
}

void ThornScene::ApplyEntitySnap(CThornEntity* entity, const ThornEntitySnap* snap)
{
    // Retail passes a 17-dword snapshot of the common part; Name/Template are
    // reread from the input afterwards.
    ThornEntitySnap commonSnapshot;
    std::memcpy(&commonSnapshot, snap, offsetof(ThornEntitySnap, fovh));
    PackEntitySnapCommon(&entity->m_Snap, commonSnapshot);
    if (entity->m_DescriptorOwnerType != THORN_ENTITY_SOUND)
    {
        entity->m_Snap.name = entity->AssignEntityName(snap->name);
        entity->m_Snap.templateName = entity->AssignEntityTemplate(snap->templateName);
    }
    entity->InnerApplyDesc(snap);
}

bool ThornScene::EventAllowsMissingSecondary(int type)
{
    // Table at 06f3a1e8, indexed by type-2: types 2/6/8/9/11 fail when the
    // secondary is < 0; all others (type 1 included) continue.
    if (type == THORN_TYPE_SET_CAMERA || type == THORN_TYPE_PATH_ANIM ||
        type == THORN_TYPE_ATTACH_ENTITY || type == THORN_TYPE_CONNECT_HARDPOINTS ||
        type == THORN_TYPE_START_IK)
        return false;
    return true;
}

CThornEvent** ThornScene::EraseMasterEventAt(CThornEvent** slot)
{
    // Removed from MASTER before the first Stop callback.
    CThornEvent* event = *slot;
    CThornEvent** masterEnd = m_Master + m_MasterCount;
    for (CThornEvent** read = slot + 1; read != masterEnd; ++read)
        *(read - 1) = *read;
    m_MasterCount = m_MasterCount - 1;

    if (m_ActiveCount != 0)
    {
        // Retail keeps these cursors through Stop, but rereads the live end.
        CThornEvent** activeSlot = m_Active;
        CThornEvent** successor = activeSlot + 1;
        do
        {
            if (*activeSlot == event)
            {
                event->Stop(this);
                CThornEvent** activeEnd = m_Active + m_ActiveCount;
                for (CThornEvent** read = successor; read != activeEnd; ++read)
                    *(read - 1) = *read;
                m_ActiveCount = m_ActiveCount - 1;
            }
            else
            {
                ++activeSlot;
                ++successor;
            }
        } while (activeSlot != m_Active + m_ActiveCount);
    }

    // Only the first PENDING match is erased; STOPLIST is untouched.
    for (int pendingIndex = 0; pendingIndex != m_PendingCount; ++pendingIndex)
    {
        if (m_Pending[pendingIndex] != event)
            continue;
        for (int shift = pendingIndex + 1; shift != m_PendingCount; ++shift)
            m_Pending[shift - 1] = m_Pending[shift];
        m_PendingCount = m_PendingCount - 1;
        break;
    }
    CThornEvent::DestroyNative(event);
    return slot;
}

void ThornScene::FinalizeLoad(int durationMs)
{
    // Tail of the scene load (IScriptEngine slot 4): store the duration, then
    // sort MASTER only.
    m_DurationMs = durationMs;
    SortMasterEvents(m_Master, m_MasterCount);
}

CThornEntity** ThornScene::FindEntityEntry(int index)
{
    // FUN_06f4aa40 / FUN_06f4af00: signed lower_bound plus an equality test.
    // The returned address survives insertions; erasing the entry invalidates
    // it, as with retail's tree node.
    std::map<int, CThornEntity*>::iterator entry = m_Entities.lower_bound(index);
    if (entry == m_Entities.end() || index < entry->first)
        return nullptr;
    return &entry->second;
}

CThornEntity* ThornScene::EntityAt(int index)
{
    CThornEntity** entry = FindEntityEntry(index);
    return entry != nullptr ? *entry : nullptr;
}

const CThornEntity* ThornScene::EntityAt(int index) const
{
    std::map<int, CThornEntity*>::const_iterator entry = m_Entities.find(index);
    return entry != m_Entities.end() ? entry->second : nullptr;
}

void* ThornScene::EntityHandle(int index)
{
    // Slot 7 enumerates signed keys in order; Index is an unsigned ordinal.
    std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
    unsigned int seen = 0;
    const unsigned int ordinal = (unsigned int)index;
    while (seen < ordinal && entry != m_Entities.end())
    {
        ++entry;
        ++seen;
    }
    if (entry == m_Entities.end())
        return reinterpret_cast<void*>((INT_PTR)(-1));
    return reinterpret_cast<void*>((INT_PTR)entry->first);
}

ThornEntitySnap* ThornScene::EntitySnap(int index)
{
    if (!EntityExists(index))
        return nullptr;
    return &EntityAt(index)->m_Snap;
}

ThornEntitySnap* ThornScene::EntitySnapInorder(int index)
{
    if (index < 0)
        return nullptr;
    int seen = 0;
    for (std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
         entry != m_Entities.end(); ++entry)
    {
        if (seen == index)
            return &entry->second->m_Snap;
        ++seen;
    }
    return nullptr;
}

unsigned long ThornScene::UserPropCount(int index) const
{
    // LAB_06f38ca0: lookup by key, entity +0x80; a miss gives 0.
    if (!EntityExists(index))
        return 0;
    return (unsigned long)EntityAt(index)->m_UserProps->size();
}

const char* ThornScene::UserPropKey(int index, int n) const
{
    // LAB_06f38d20: slot 31, then N in-order steps from entity +0x74.
    if (!EntityExists(index))
        return nullptr;
    return NthSortedUserPropKey(EntityAt(index), n);
}

Genresult ThornScene::GetEntityPos(int index, Vector* outVec3)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    // LAB_06f38950: Index >= this+0xa0 or a missing entry -> -1; else copy
    // entity +0x38 (the ApplyDesc-time pose, not the live Snap.Pos) and, with a
    // parent Csys, math +0x28 Transform through it.
    CThornEntity* entity = EntityAt(index);
    CopyPoseWordsForward(outVec3, &entity->m_LoadPos);
    const ThornCsys* parent = entity->m_ParentCsys;
    if (parent == nullptr)
        return GR_OK;

    CI3DMathEngine* math = AcquireSceneCsysMathEngine();
    Transform parentInput;
    Vector positionInput;
    Vector world;
    parentInput.rotation = parent->rotation;
    parentInput.translation = parent->translation;
    positionInput = *outVec3;
    math->TransformXform(world, parentInput, positionInput);
    // All three result words are loaded before any is stored.
    unsigned int resultWords[3];
    std::memcpy(resultWords, &world, sizeof(resultWords));
    std::memcpy(outVec3, resultWords, sizeof(resultWords));
    return GR_OK;
}

Genresult ThornScene::GetEntityOrient(int index, Matrix* outMat9)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    // LAB_06f38a80: same lookup as slot 10, then 9 dwords from entity +0x44
    // and, with a parent Csys, math +0x20 MulMatrix by its orientation.
    CThornEntity* entity = EntityAt(index);
    CopyPoseWordsForward(outMat9, &entity->m_LoadOrient);
    const ThornCsys* parent = entity->m_ParentCsys;
    if (parent == nullptr)
        return GR_OK;

    CI3DMathEngine* math = AcquireSceneCsysMathEngine();
    Matrix parentOrientation;
    Matrix orientationInput;
    Matrix world;
    parentOrientation = parent->rotation;
    orientationInput = *outMat9;
    math->MulMatrix(world, parentOrientation, orientationInput);
    float worldWords[9];
    std::memcpy(worldWords, &world, sizeof(worldWords));
    CopyPoseWordsForward(&outMat9->e[0][0], worldWords, 9);
    return GR_OK;
}

Genresult ThornScene::Attach(int index, void* engineObj)
{
    // Slot 12 (LAB_06f392a0): lookup + entity vtable +0x20. Does not AddRef
    // EngineObj. Retail: no null test at any level; every type's bind QIs
    // EngineObj first, so a null one faults. Callers use Detach (slot 13).
    CThornEntity* entity = EntityAt(index);
    if (entity == nullptr)
        return GR_GENERIC;

    // Keyed on the constructed type, even if slot 2 changed the descriptor Type.
    const int entType = entity->m_DescriptorOwnerType;
    entity->m_BoundControlType = entType;

    int result = -1;
    if (entType == THORN_ENTITY_COMPOUND || entType == THORN_ENTITY_DEFORMABLE)
    {
        BindQi(engineObj, Iids::g_CompoundControl, entity->m_CompoundControl, result);
        BindQi(engineObj, Iids::g_IKControl, entity->m_IkControl, result);
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
        BindQi(engineObj, Iids::g_SubtitleControl, entity->m_SubtitleControl, result);
    }
    else if (entType == THORN_ENTITY_CAMERA || entType == THORN_ENTITY_MONITOR)
    {
        // FUN_06f41700: Geo, Camera, UserEvent, Subtitle, in this order.
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_CameraControl, entity->m_CameraControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
        BindQi(engineObj, Iids::g_SubtitleControl, entity->m_SubtitleControl, result);
    }
    else if (entType == THORN_ENTITY_LIGHT)
    {
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_LightControl, entity->m_LightControl, result);
        BindQi(engineObj, Iids::D3DLightControl, entity->m_D3DLightControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
    }
    else if (entType == THORN_ENTITY_SOUND)
    {
        BindQi(engineObj, Iids::g_SoundControl, entity->m_SoundControl, result);
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
        BindQi(engineObj, Iids::g_SubtitleControl, entity->m_SubtitleControl, result);
    }
    else if (entType == THORN_ENTITY_MARKER || entType == THORN_ENTITY_HARDPOINT)
    {
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
    }
    else if (entType == THORN_ENTITY_SCENE || entType == THORN_ENTITY_SUB_SCENE)
    {
        // LAB_06f43230.
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_LightControl, entity->m_LightControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
        BindQi(engineObj, Iids::g_ScriptControl, entity->m_ScriptControl, result);
        BindQi(engineObj, Iids::g_FogControl, entity->m_FogControl, result);
        BindQi(engineObj, Iids::g_ReverbControl, entity->m_ReverbControl, result);
        BindQi(engineObj, Iids::g_SubtitleControl, entity->m_SubtitleControl, result);
        // A sentinel 6 axis (FUN_06f42d70) is replaced in descriptor and live blob alike.
        if (entity->m_Snap.sceneBlob[6] == THORN_AXIS_UNSET)
        {
            entity->m_Snap.sceneBlob[6] = THORN_AXIS_NEG_Z;
            entity->m_LiveSceneBlob[6] = THORN_AXIS_NEG_Z;
        }
        if (entity->m_Snap.sceneBlob[5] == THORN_AXIS_UNSET)
        {
            entity->m_Snap.sceneBlob[5] = THORN_AXIS_Y;
            entity->m_LiveSceneBlob[5] = THORN_AXIS_Y;
        }
    }
    else if (entType == THORN_ENTITY_MOTION_PATH)
    {
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_MotionPath, entity->m_MotionPath, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
    }
    else if (entType == THORN_ENTITY_PSYS)
    {
        // FUN_06f43730.
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_PSysControl, entity->m_PsysControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
    }
    else
    {
        BindQi(engineObj, Iids::g_GeoTransformControl, entity->m_GeoControl, result);
        BindQi(engineObj, Iids::g_UserEventControl, entity->m_UserEventControl, result);
    }

    entity->m_Bound = (result == 0) ? 1 : 0;
    entity->m_BindState = 2;
    return (result == 0) ? GR_OK : GR_GENERIC;
}

Genresult ThornScene::Detach(int index)
{
    // Slot 13: entity vtable +0x24 unbind. Not Attach(index, NULL).
    // CAMERA FUN_06f417e0: FUN_06f416b0 (drop child monitors) then Release.
    CThornEntity* entity = EntityAt(index);
    if (entity == nullptr)
        return GR_GENERIC;
    entity->InnerUnbindControls();
    entity->m_Bound = 0;
    entity->m_BindState = 0;
    return GR_OK;
}


void ThornScene::PushBoundGeoFromScene(const Transform& oldInverse, bool orient)
{
    // FUN_06f3b530/06f3b6c0: the entity pointer is kept across its getters and
    // setters; the iterator advances only after them.
    for (std::map<int, CThornEntity*>::iterator entry = m_Entities.begin();
         entry != m_Entities.end(); ++entry)
    {
        CThornEntity* entity = entry->second;
        if (entity == nullptr || entity->m_GeoControl == nullptr)
            continue;
        Vector positionWords;
        Matrix orientationWords;
        entity->m_GeoControl->GetPosition(&positionWords);
        // m_GeoControl is reloaded without a second null check; orientation is
        // read before any math.
        if (orient)
            entity->m_GeoControl->GetOrientation(&orientationWords);

        CI3DMathEngine* math = AcquireSceneCsysMathEngine();
        Vector position;
        Vector positionResult;
        position = positionWords;
        math->TransformXform(positionResult, oldInverse, position);
        positionWords = positionResult;
        entity->InnerSetPos(&positionWords);

        if (!orient)
            continue;

        // The math engine is reacquired after InnerSetPos; the orientation
        // was captured before it.
        math = AcquireSceneCsysMathEngine();
        Matrix orientation;
        Matrix orientationResult;
        orientation = orientationWords;
        math->MulMatrix(orientationResult, oldInverse.rotation, orientation);
        orientationWords = orientationResult;
        entity->InnerSetOrient(&orientationWords);
    }
}

Genresult ThornScene::UserProp(void* handle, const char* key, char** out)
{
    const int index = (int)reinterpret_cast<INT_PTR>(handle);
    if (!EntityExists(index))
        return GR_GENERIC;
    ThornUserProps::iterator prop;
    {
        // The key is built only after the entity checks.
        const std::string keyOwner(key, std::strlen(key));
        prop = EntityAt(index)->m_UserProps->find(keyOwner);
    }
    // Retail destroys the temporary key before rereading the entity.
    if (prop == EntityAt(index)->m_UserProps->end())
        return GR_GENERIC;
    *out = prop->second.data();
    return GR_OK;
}

Genresult ThornScene::SetUserProp(int index, const char* key, const char* value)
{
    if (!EntityExists(index))
        return GR_GENERIC;
    ThornUserProps::iterator prop;
    {
        const std::string keyOwner(key, std::strlen(key));
        prop = EntityAt(index)->m_UserProps->find(keyOwner);
    }
    if (prop != EntityAt(index)->m_UserProps->end())
    {
        prop->second.assign(value, std::strlen(value));
        return GR_OK;
    }
    // Value string, key string, pair copy, then a unique insert.
    const std::string valueOwner(value, std::strlen(value));
    const std::string keyOwner(key, std::strlen(key));
    const std::pair<std::string, std::string> property(keyOwner, valueOwner);
    EntityAt(index)->m_UserProps->insert(property);
    return GR_OK;
}

Genresult ThornScene::AddEntityFromDesc(void* desc, int* outIndex)
{
    // LAB_06f3a3f0: write -1, construct, bind axes, insert, then write the
    // index and increment the count.
    *outIndex = -1;
    const ThornEntitySnap* snap = static_cast<const ThornEntitySnap*>(desc);
    const int type = snap->type;
    if (type < THORN_ENTITY_COMPOUND || type > THORN_ENTITY_PSYS || type == THORN_ENTITY_DELETED)
        return GR_GENERIC;
    // Throwing new; retail's VC6 operator new could return null and then crash.
    CThornEntity* entity = new CThornEntity(type, snap, this);
    // Frame list append after construction, before bindings and map insert.
    RegisterFrameEntity(entity);
    BindEntitySceneAxes(entity);
    // Unique signed-key insert; on a collision the old entity stays and the
    // new one leaks, as in retail.
    m_Entities.insert(std::make_pair(m_EntityCount, entity));
    *outIndex = m_EntityCount;
    m_EntityCount = (int)((unsigned int)m_EntityCount + 1);
    if (m_PlaybackState == 0)
        m_PlaybackState = THORN_PLAYBACK_LOADED;
    return GR_OK;
}

Genresult ThornScene::RemoveEntityAt(int index)
{
    // FUN_06f3a7e0: erase events that reference the entity, destroy it, erase
    // the map entry. m_EntityCount is not decremented.
    if (!EntityExists(index))
        return GR_GENERIC;
    // The node found here is kept through all event/unbind callbacks.
    std::map<int, CThornEntity*>::iterator entry = m_Entities.find(index);
    if (m_MasterCount != 0)
    {
        CThornEvent** eventSlot = m_Master;
        do
        {
            CThornEvent* event = *eventSlot;
            if (event->m_PrimaryIndex == index || event->m_SecondaryIndex == index)
                eventSlot = EraseMasterEventAt(eventSlot);
            else
                ++eventSlot;
        } while (eventSlot != m_Master + m_MasterCount);
    }
    std::list<CThornEntity*>::iterator frameIt = m_FrameEntities->begin();
    while (frameIt != m_FrameEntities->end())
    {
        if (*frameIt == entry->second)
            frameIt = m_FrameEntities->erase(frameIt);
        else
            ++frameIt;
    }
    // Entity vtable +0x24 unbind before the destructor and map erase.
    entry->second->InnerUnbindControls();
    DestroyEntity(entry->second);
    m_Entities.erase(entry);
    return GR_OK;
}

Genresult ThornScene::UpdateEntityFromDesc(int index, void* desc)
{
    // LAB_06f38bd0: lookup, then entity vtable +0x08 (apply desc).
    if (!EntityExists(index))
        return GR_GENERIC;
    ApplyEntitySnap(EntityAt(index), static_cast<const ThornEntitySnap*>(desc));
    return GR_OK;
}

Genresult ThornScene::AddEventFromDesc(const void* desc, int* outID)
{
    // LAB_06f39b50: *OutId = -1; the primary must exist; the secondary too,
    // unless it is < 0 and the type allows that.
    *outID = -1;
    const int primary = ReadEventWord(desc, 7);
    if (!EntityExists(primary))
        return GR_GENERIC;
    const int secondary = ReadEventWord(desc, 8);
    if (secondary < 0)
    {
        if (!EventAllowsMissingSecondary(ReadEventWord(desc, 0)))
            return GR_GENERIC;
    }
    else if (!EntityExists(secondary))
        return GR_GENERIC;

    // The type is reread after validation. An unknown type returns success
    // with *OutId still -1.
    const int type = ReadEventWord(desc, 0);
    if (type < THORN_EVENT_TYPE_MIN || type > THORN_EVENT_TYPE_MAX)
        return GR_OK;
    CThornEvent* event = new CThornEvent(type, desc);

    BindEventSceneAxes(event);
    // Insert after equal start times (unsigned compare).
    int pos = 0;
    const unsigned int startKey = (unsigned int)event->m_StartTimeMs;
    while (pos < m_MasterCount &&
           (unsigned int)m_Master[pos]->m_StartTimeMs <= startKey)
        ++pos;

    // As in retail, a failed grow leaks the event.
    if (m_MasterCount == m_MasterCap)
    {
        // Grow by max(size, 1), no minimum capacity.
        const unsigned int count = m_Master != nullptr ? (unsigned int)m_MasterCount : 0;
        const unsigned int growth = count > 1 ? count : 1;
        const unsigned int capacityBits = count + growth;
        const int newCapacity = (int)capacityBits;
        const unsigned int allocationCount = newCapacity < 0 ? 0 : capacityBits;
        CThornEvent** newMaster = reinterpret_cast<CThornEvent**>(
            new unsigned char[allocationCount * (unsigned int)sizeof(CThornEvent*)]);
        for (int index = 0; index < pos; ++index)
            newMaster[index] = m_Master[index];
        newMaster[pos] = event;
        for (int index = pos; index < m_MasterCount; ++index)
            newMaster[index + 1] = m_Master[index];
        // Free, then capacity, end and begin, in retail's order.
        delete[] reinterpret_cast<unsigned char*>(m_Master);
        m_MasterCap = newCapacity;
        m_MasterCount = (int)((m_Master != nullptr ? (unsigned int)m_MasterCount : 0) + 1u);
        m_Master = newMaster;
    }
    else
    {
        for (int index = m_MasterCount; index > pos; --index)
            m_Master[index] = m_Master[index - 1];
        m_Master[pos] = event;
        m_MasterCount = (int)((unsigned int)m_MasterCount + 1);
    }
    *outID = event->m_UniqueID;
    return GR_OK;
}

Genresult ThornScene::RemoveEventByID(int id)
{
    // LAB_06f3a330: linear search on event +0xc, then FUN_06f3a240 erase.
    for (int index = 0; index < m_MasterCount; ++index)
    {
        CThornEvent* event = m_Master[index];
        if (event->m_UniqueID != id)
            continue;
        EraseMasterEventAt(m_Master + index);
        return GR_OK;
    }
    return GR_GENERIC;
}

void* ThornScene::EventDescByIndex(int index)
{
    if (index < 0 || index >= m_MasterCount)
        return nullptr;
    CThornEvent* event = m_Master[index];
    return event->GetDesc();
}

void* ThornScene::EventDescByID(int id)
{
    for (int index = 0; index < m_MasterCount; ++index)
    {
        if (m_Master[index]->m_UniqueID == id)
            return m_Master[index]->GetDesc();
    }
    return nullptr;
}

bool ThornScene::HasEventType(int type) const
{
    for (int index = 0; index < m_MasterCount; ++index)
    {
        if (m_Master[index]->m_Type == type)
            return true;
    }
    return false;
}

void ThornScene::RebuildPending()
{
    // Clear PENDING, then copy MASTER into it unsorted.
    m_PendingCount = 0;
    m_PendingBegin = 0;
    const int sourceCount = m_Master != nullptr ? m_MasterCount : 0;
    const int capacity = m_Pending != nullptr ? m_PendingCap : 0;
    if ((unsigned int)sourceCount > (unsigned int)capacity)
    {
        // Retail releases old storage before rereading the allocation count.
        delete[] m_Pending;
        const int liveCount = m_Master != nullptr ? m_MasterCount : 0;
        const unsigned int allocationCount = liveCount < 0 ? 0 : (unsigned int)liveCount;
        m_Pending = new CThornEvent*[allocationCount];
        CThornEvent** read = m_Master;
        CThornEvent** end = m_MasterCount == 0 ? m_Master : m_Master + m_MasterCount;
        CThornEvent** write = m_Pending;
        for (; read != end; ++read, ++write)
            *write = *read;
        m_PendingCount = (int)(write - m_Pending);
        m_PendingCap = m_PendingCount;
        return;
    }
    CThornEvent** read = m_Master;
    CThornEvent** end = m_MasterCount == 0 ? m_Master : m_Master + m_MasterCount;
    CThornEvent** write = m_Pending;
    for (; read != end; ++read, ++write)
        *write = *read;
    m_PendingCount = m_Master != nullptr ? m_MasterCount : 0;
}

void ThornScene::StopAll()
{
    // STOPLIST is cleared before any Stop callback.
    m_StopTimes->clear();
    if (m_ActiveCount == 0)
        return;
    CThornEvent** activeBegin = m_Active;
    CThornEvent** successor = activeBegin + 1;
    do
    {
        // Begin is kept; the end is reread after each Stop. As in retail, a
        // Stop that reallocates or clears ACTIVE invalidates these cursors.
        (*activeBegin)->Stop(this);
        CThornEvent** activeEnd = m_Active + m_ActiveCount;
        for (CThornEvent** read = successor; read != activeEnd; ++read)
            *(read - 1) = *read;
        m_ActiveCount = m_ActiveCount - 1;
    } while (activeBegin != m_Active + m_ActiveCount);
}

void ThornScene::CompactPendingFrom(CThornEvent** selectedBegin, CThornEvent** selectedEnd)
{
    // The end is read after the callbacks.
    CThornEvent** liveEnd = m_Pending + m_PendingCount;
    CThornEvent** write = selectedBegin;
    for (CThornEvent** read = selectedEnd; read != liveEnd; ++read)
        *write++ = *read;
    m_PendingCount = (int)(write - m_Pending);
}

void ThornScene::DrainTimedStops(const int* timeMs, bool beforeStartTime,
                                 std::set<int>* updatedTimes)
{
    std::list<float>::iterator stop = m_StopTimes->begin();
    if (beforeStartTime)
    {
        // The event's unsigned start is reread on each iteration.
        while (stop != m_StopTimes->end())
        {
            if (!((double)(*stop) <
                  (double)(unsigned int)(*timeMs)))
                break;
            UpdateActive((int)(unsigned int)(
                (long long)(*stop)));
            // The same node is read again after the callbacks.
            updatedTimes->insert((int)(unsigned int)(
                (long long)(*stop)));
            stop = m_StopTimes->erase(stop);
        }
    }
    else if (stop != m_StopTimes->end())
    {
        // Tick rounds its signed clock to float once before draining.
        const float roundedTime = (float)(*timeMs);
        do
        {
            if (!(*stop < roundedTime))
                break;
            UpdateActive((int)(unsigned int)(
                (long long)(*stop)));
            // The node is erased only after UpdateActive.
            stop = m_StopTimes->erase(stop);
        } while (stop != m_StopTimes->end());
    }
}

void ThornScene::DispatchWindow(int oldTime, int newTime)
{
    // FUN_06f3a960: selects an inclusive unsigned start-time window; the
    // prefix before it is not erased.
    int takeFrom = 0;
    while (takeFrom < m_PendingCount &&
           (unsigned int)m_Pending[takeFrom]->m_StartTimeMs <
               (unsigned int)oldTime)
        ++takeFrom;
    if (takeFrom >= m_PendingCount ||
        (unsigned int)m_Pending[takeFrom]->m_StartTimeMs >
            (unsigned int)newTime)
        return;
    int takeTo = takeFrom;
    while (takeTo < m_PendingCount &&
           (unsigned int)m_Pending[takeTo]->m_StartTimeMs <=
               (unsigned int)newTime)
        ++takeTo;
    CThornEvent** selectedBegin = m_Pending + takeFrom;
    CThornEvent** selectedEnd = m_Pending + takeTo;
    {
        // FUN_06f3af50: the set records start times already updated.
        std::set<int> updatedTimes;
        for (CThornEvent** pendingSlot = selectedBegin; pendingSlot != selectedEnd; ++pendingSlot)
        {
            // Retail looks the primary up with map operator[] (FUN_06f3ba50), so a missing
            // primary leaves a null entry in the registry; the port only looks it up. Either way
            // the event is skipped.
            const int primaryID = (*pendingSlot)->m_PrimaryIndex;
            const std::map<int, CThornEntity*>::iterator primary = m_Entities.find(primaryID);
            if (primary == m_Entities.end() || primary->second == nullptr)
                continue;
            CThornEvent* event = *pendingSlot;

            DrainTimedStops(&event->m_StartTimeMs, true, &updatedTimes);
            if (updatedTimes.find(event->m_StartTimeMs) == updatedTimes.end())
            {
                UpdateActive(event->m_StartTimeMs);
                updatedTimes.insert(event->m_StartTimeMs);
            }

            // Retail rejects types outside 1..19 here, before Start. Type is
            // reloaded from the slot after UpdateActive, but Start gets the
            // event read earlier.
            const int currentType = (*pendingSlot)->m_Type;
            if (currentType < THORN_EVENT_TYPE_MIN || currentType > THORN_EVENT_TYPE_MAX)
            {
                char diagnostic[128];
                std::sprintf(diagnostic,
                    "Start attempted on event with unknown event type %d.\n", currentType);
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\Thorn.cpp",
                    0x5cf, diagnostic);
            }
            else
            {
                const unsigned char ok = event->Start(this, m_ClockAfterDt);
                if (ok != 0)
                {
                    // Into ACTIVE before EndTime is read.
                    AppendActiveGroupEvent(event);
                    if (event->m_EndTimeMs >= 0)
                    {
                        const float stopTime = (float)event->m_EndTimeMs;
                        std::list<float>::iterator stop = m_StopTimes->begin();
                        while (stop != m_StopTimes->end())
                        {
                            // Erase only on ordered equality.
                            if (*stop == stopTime)
                                stop = m_StopTimes->erase(stop);
                            else
                                ++stop;
                        }
                        m_StopTimes->push_back((float)event->m_EndTimeMs);
                        m_StopTimes->sort();
                    }
                }
            }
            // Rebuilt after every event with a live primary, even a failed Start.
            RebuildActiveGroups();
        }
    }
    CompactPendingFrom(selectedBegin, selectedEnd);
}

void ThornScene::AppendActiveGroupEvent(CThornEvent* event)
{
    // Append to ACTIVE (inlined vector insert).
    if (m_ActiveCap - m_ActiveCount >= 1)
    {
        m_Active[m_ActiveCount] = event;
        ++m_ActiveCount;
        return;
    }

    CThornEvent** position = m_ActiveCount == 0 ? m_Active : m_Active + m_ActiveCount;
    const int growth = m_Active != nullptr && (unsigned int)m_ActiveCount > 1
                           ? m_ActiveCount : 1;
    const int capacity = (int)((unsigned int)m_ActiveCount +
                                         (unsigned int)growth);
    const unsigned int allocationCount = capacity < 0 ? 0 : (unsigned int)capacity;
    std::unique_ptr<CThornEvent*[]> storage(new CThornEvent*[allocationCount]);
    CThornEvent** write = storage.get();
    // The old begin is read after the allocation; Position was saved before it.
    for (CThornEvent** read = m_Active; read != position; ++read)
        *write++ = *read;
    *write++ = event;
    CThornEvent** end = m_ActiveCount == 0 ? m_Active : m_Active + m_ActiveCount;
    for (CThornEvent** read = position; read != end; ++read)
        *write++ = *read;
    delete[] m_Active;
    m_ActiveCap = capacity;
    ++m_ActiveCount;
    m_Active = storage.release();
}

void ThornScene::EmitActiveGroup(std::map<int, ActiveGroup>& groups,
                                 std::map<int, ActiveGroup>::iterator group)
{
    // Visited is per group and set before sorting.
    if (group->second.visited)
        return;
    std::vector<CThornEvent*>& events = group->second.events;
    CThornEvent** begin = events.data();
    CThornEvent** end = events.empty() ? begin : begin + events.size();
    group->second.visited = true;
    if (events.size() <= 16)
        SortActiveEventTypes(begin, end);
    else
    {
        PartitionActiveEventTypes(begin, end);
        SortActiveEventTypes(begin, begin + 16);
        for (CThornEvent** slot = begin + 16; slot != end; ++slot)
            InsertActiveEventType(slot, *slot);
    }

    // Groups an event depends on (its secondary) are emitted first.
    CThornEvent** slot = events.data();
    while (slot != (events.empty() ? events.data() : events.data() + events.size()))
    {
        CThornEvent* event = *slot;
        if (event->m_SecondaryIndex != -1)
        {
            std::map<int, ActiveGroup>::iterator dependency =
                groups.lower_bound(event->m_SecondaryIndex);
            if (dependency != groups.end() && event->m_SecondaryIndex >= dependency->first)
                EmitActiveGroup(groups, dependency);
        }
        AppendActiveGroupEvent(event);
        ++slot;
    }
}

void ThornScene::RebuildActiveGroups()
{
    // FUN_06f3aa00: ACTIVE regrouped by primary, emitted in dependency order.
    std::map<int, ActiveGroup> groups;
    CThornEvent** slot = m_Active;
    while (slot != (m_ActiveCount == 0 ? m_Active : m_Active + m_ActiveCount))
    {
        CThornEvent* event = *slot;
        const int primary = event->m_PrimaryIndex;
        const std::pair<std::map<int, ActiveGroup>::iterator, bool> registration =
            groups.insert(std::make_pair(primary, ActiveGroup()));
        if (registration.second)
            registration.first->second.visited = false;
        registration.first->second.events.push_back(event);
        ++slot;
    }
    // ACTIVE is cleared only after all groups are collected.
    m_ActiveCount = 0;
    for (std::map<int, ActiveGroup>::iterator group = groups.begin();
         group != groups.end(); ++group)
        EmitActiveGroup(groups, group);
}

void ThornScene::FrameUpdateEntities(int timeMs)
{
    // FUN_06f3b330: by entity type, 1|2 compound +0x18, 10 IScriptControl +0x10,
    // 0xd psys +0x14, with dt = time - clock; then clock = time. The next node
    // is read after each callback, so appends stay visible.
    std::list<CThornEntity*>::iterator frameIt = m_FrameEntities->begin();
    while (frameIt != m_FrameEntities->end())
    {
        CThornEntity* entity = *frameIt;
        const int type = entity->m_Snap.type;
        if ((type == THORN_ENTITY_COMPOUND || type == THORN_ENTITY_DEFORMABLE) &&
            entity->m_CompoundControl != nullptr)
            entity->m_CompoundControl->AdvanceTime((int)((unsigned int)timeMs -
                            (unsigned int)m_ClockMs));
        else if (type == THORN_ENTITY_SUB_SCENE && entity->m_ScriptControl != nullptr)
            entity->m_ScriptControl->Tick((int)((unsigned int)timeMs -
                            (unsigned int)m_ClockMs));
        else if (type == THORN_ENTITY_PSYS && entity->m_PsysControl != nullptr)
            entity->m_PsysControl->Tick((int)((unsigned int)timeMs -
                            (unsigned int)m_ClockMs));
        ++frameIt;
    }
    m_ClockMs = timeMs;
}

void ThornScene::UpdateActive(int timeMs)
{
    FrameUpdateEntities(timeMs);
    if (m_ActiveCount == 0)
        return;

    CThornEvent** activeSlot = m_Active;
    CThornEvent** successor = activeSlot + 1;
    do
    {
        if ((*activeSlot)->StillRunning(timeMs, this) != 0)
        {
            ++activeSlot;
            ++successor;
        }
        else
        {
            // The slot is reread after StillRunning.
            (*activeSlot)->Stop(this);
            CThornEvent** activeEnd = m_Active + m_ActiveCount;
            for (CThornEvent** read = successor; read != activeEnd; ++read)
                *(read - 1) = *read;
            m_ActiveCount = m_ActiveCount - 1;
        }
    } while (activeSlot != m_Active + m_ActiveCount);
}

Genresult ThornScene::StartPlayback(int arg)
{
    // LAB_06f39460: switch on state 2..7.
    const int state = m_PlaybackState;
    if (state == THORN_PLAYBACK_LOADED || state == THORN_PLAYBACK_RESET ||
        state == THORN_PLAYBACK_DONE)
    {
        m_ClockMs = 0;
        RebuildPending();
    }
    else if (state == THORN_PLAYBACK_LOOP)
    {
        RebuildPending();
    }
    else if (state == THORN_PLAYBACK_PAUSED)
    {
        m_PlaybackState = THORN_PLAYBACK_PLAY;
        Tick(arg);
        return GR_OK;
    }

    if (m_Loop != 0)
    {
        const int delta = (int)((unsigned int)arg -
                                           (unsigned int)m_LoopCarryMs);
        m_PlaybackState = THORN_PLAYBACK_LOOP;
        Tick(delta);
        return GR_OK;
    }
    m_PlaybackState = THORN_PLAYBACK_PLAY;
    Tick(arg);
    return GR_OK;
}

Genresult ThornScene::StopPlayback()
{
    m_ClockMs = 0;
    m_PendingCount = 0;
    m_PendingBegin = 0;
    RebuildPending();
    if (m_PlaybackState == THORN_PLAYBACK_LOOP)
        m_LoopCarryMs = 0;
    StopAll();
    m_PlaybackState = THORN_PLAYBACK_RESET;
    return GR_OK;
}

Genresult ThornScene::PausePlayback()
{
    // LAB_06f397f0: state (+0x2c) 6 or 7 -> 5 and 0; else -1. No Stop, clock
    // untouched; slot 26 still ticks state 5.
    if (m_PlaybackState == THORN_PLAYBACK_PLAY || m_PlaybackState == THORN_PLAYBACK_LOOP)
    {
        m_PlaybackState = THORN_PLAYBACK_PAUSED;
        return GR_OK;
    }
    return GR_GENERIC;
}

Genresult ThornScene::Tick(int dtMs)
{
    const int oldTime = m_ClockMs;
    int newTime = (int)((unsigned int)oldTime +
                                   (unsigned int)dtMs);

    if (dtMs < 0)
    {
        if (newTime < 0)
            newTime = 0;
        StopAll();
        m_ClockMs = 0;
        RebuildPending();
    }
    // The clock is read after the reset; m_ClockAfterDt is set even when the
    // unsigned backwards test exits.
    const int windowOld = m_ClockMs;
    m_ClockAfterDt = newTime;
    if ((unsigned int)newTime < (unsigned int)windowOld)
    {
        return GR_OK;
    }

    const int state = m_PlaybackState;
    if (state != THORN_PLAYBACK_PAUSED && state != THORN_PLAYBACK_PLAY &&
        state != THORN_PLAYBACK_LOOP)
        return GR_OK;

    DispatchWindow(windowOld, newTime);

    DrainTimedStops(&newTime, false, nullptr);

    UpdateActive(newTime);

    if (m_ClockMs != 0)
        FrameUpdateEntities(m_ClockMs);

    if ((unsigned int)newTime <= (unsigned int)m_DurationMs)
        return GR_OK;

    if (m_Loop != 0)
    {
        StopPlayback();
        const int carry = m_ClockMs;
        m_LoopCarryMs = carry;
        StartPlayback(carry);
        return GR_OK;
    }
    StopAll();
    m_PlaybackState = THORN_PLAYBACK_DONE;
    return GR_OK;
}


// FUN_06f27bf0. Retail's table (DAT_06f5e1e8) lists entries 6..12 in an order that does not
// follow the kThornType* numbers (6 START_SPATIAL_PROPERTY_ANIM, 7 START_IK, 8 START_PATH_MOTION,
// 9 ATTACH_ENTITY, 10 CONNECT_ENTITY, 11 START_MOTION, 12 USER), so those types logged the wrong
// name; the port's table follows the numbers.
const char* ThornEventTypeDebugName(unsigned int type)
{
    static const char* const names[] = {
        "UNDEFINED",
        "USER_EVENT",
        "SET_MONITOR",
        "START_SOUND",
        "START_LIGHT_PROPERTY_ANIM",
        "START_CAMERA_PROPERTY_ANIM",
        "START_PATH_MOTION",
        "START_SPATIAL_PROPERTY_ANIM",
        "ATTACH_ENTITY",
        "CONNECT_ENTITY",
        "START_MOTION",
        "START_IK",
        "START_SUB_SCENE",
        "START_PSYS",
        "START_PSYS_PROPERTY_ANIM",
        "START_AUDIO_PROPERTY_ANIM",
        "START_FOG_PROPERTY_ANIM",
        "START_REVERB_PROP_ANIM",
        "START_FLR_HEIGHT_ANIM",
        "SUBTITLE",
    };
    if (type >= 20)
        return "<out of range>";
    return names[type];
}

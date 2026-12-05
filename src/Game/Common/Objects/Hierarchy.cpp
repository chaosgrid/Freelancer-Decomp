// Engine-instance helpers: the instance hierarchy and the hardpoints of an instance.
//
// Hierarchy::GetDepth, IsDescendant, GetRoot and FindChild, the CompoundInstance walkers,
// hardpoint queries (HardpointPosition[A], HardpointToObject, NumHardpoints) and
// JointEnumCallback. Engine instance handles are long (InstanceIndex, -1 = none).
//
// FindHardpoint / _OS / _PS resolve a named hardpoint of an instance (the _OS and _PS forms also
// return its frame, in object space or in the space of the instance searched from);
// HardpointToWorld and HardpointSummary list every hardpoint of an instance with its info.
//
// Retail: Common.dll.

#include "Common/Hardpoint.h"
#include "Common/Object.h"
#include "Common/Hierarchy.h"
#include "Common/CmnMisc.h"
#include "X86Math/X86Math.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <cstring>
#include <new>
#include <string.h>

int __cdecl Hierarchy::GetDepth(long parentInst, long childInst)
{
    // FUN_0630e6d0. GetInstanceParent is slot +0xd4; no null test on DALib::g_Engine.
    int depth = 0;
    while (childInst != -1)
    {
        if (childInst == parentInst)
            return depth;
        ++depth;
        childInst = DALib::g_Engine->GetInstanceParent(childInst);
    }
    return -1;
}

bool __cdecl IsDescendant(long parentInst, long childInst)
{
    // FUN_0630e710, GetDepth inlined. A child of -1 is never a descendant, even of -1.
    int depth = 0;
    while (true)
    {
        if (childInst == -1)
        {
            depth = -1;
            break;
        }
        if (childInst == parentInst)
            break;
        ++depth;
        childInst = DALib::g_Engine->GetInstanceParent(childInst);
    }
    return depth != -1;
}

bool __cdecl HardpointPosition(long instance, char const* hpName, Vector* outPos, Matrix* outOrient)
{
    // FUN_0630ef30. FindHardpoint_OS (FUN_0630e870) searches Instance and its compound
    // children; the result is moved into world space with the found instance's position
    // (Engine +0x90) and orientation (+0x98).
    long foundOn;
    HardpointInfo info;
    if (!FindHardpointOS(instance, hpName, foundOn, info))
        return false;

    const Vector* const instancePos = DALib::g_Engine->GetInstancePosition(foundOn);
    float const posX = instancePos->x;
    float const posY = instancePos->y;
    float const posZ = instancePos->z;
    Matrix const instanceOrient =
        *DALib::g_Engine->GetInstanceOrientation(foundOn);

    if (outPos != nullptr)
    {
        Vector rotated;
        Acquire3DMathEngine()->TransformMatrix(rotated, instanceOrient, info.position);
        outPos->x = rotated.x + posX;
        outPos->y = rotated.y + posY;
        outPos->z = rotated.z + posZ;
    }
    if (outOrient != nullptr)
    {
        Matrix combined;
        Acquire3DMathEngine()->MulMatrix(combined, instanceOrient, info.orient);
        *outOrient = combined;
    }
    return true;
}

// HardpointPositionA is defined after JointEnumCallback, whose list it walks.

// Helpers local to this file.
namespace
{
    // Engine slot 54 (+0xd8) with flag 1: the next child of Instance after Previous (-1 = the
    // first); -1 when there are no more.
    long NextChildInstance(long instance, long previous)
    {
        return DALib::g_Engine->GetRelatedInstance(instance, 1, previous);
    }
} // namespace

void __cdecl CompoundInstanceAnalyze(long instance, void (__cdecl* callback)(long, void*), void* context)
{
    // FUN_063034f0. Pre-order. No checks of Callback, Instance or DALib::g_Engine.
    callback(instance, context);
    long child = -1;
    do
    {
        child = NextChildInstance(instance, child);
        if (child != -1)
            CompoundInstanceAnalyze(child, callback, context);
    } while (child != -1);
}

// Helpers local to this file.
namespace
{
    // FUN_06303550
    void __cdecl CompoundInstanceCountAnalyzeCallback(long /*Instance*/, void* context)
    {
        int* const count = static_cast<int*>(context);
        ++*count;
    }
} // namespace

int __cdecl CompoundInstanceCount(long instance)
{
    // FUN_06303560
    int count = 1;
    long child = -1;
    do
    {
        child = NextChildInstance(instance, child);
        if (child != -1)
            CompoundInstanceAnalyze(child, CompoundInstanceCountAnalyzeCallback, &count);
    } while (child != -1);
    return count;
}

// Types and helpers local to this file.
namespace
{
    // FUN_063036d0. Engine slot 26 (+0x68) fills an 8-byte record whose first word is the
    // name; null reads as "" (DAT_063997b0).
    bool __cdecl CompoundInstanceNameMatches(long instance, char const* name)
    {
        NameKey info = {nullptr, 0};
        NameKey* const result = DALib::g_Engine->GetInstanceName(&info, instance);
        char const* found = result->name;
        if (found == nullptr)
            found = "";
        return CallDacomStricmp(found, name) == 0;
    }

    // CompoundInstanceFindFirstName's context: the match counter on the first walk and the
    // write cursor on the second, the predicate (always FUN_063036d0), and its Name.
    struct NameScan
    {
        union
        {
            int* matchCount;
            long* cursor;
        };
        bool (__cdecl* predicate)(long, char const*);
        char const* name;
    };

    // FUN_06303680
    void __cdecl CountMatchingName(long instance, void* context)
    {
        NameScan* const scan = static_cast<NameScan*>(context);
        if (scan->predicate(instance, scan->name))
            *scan->matchCount += 1;
    }

    // FUN_063036a0
    void __cdecl AppendMatchingName(long instance, void* context)
    {
        NameScan* const scan = static_cast<NameScan*>(context);
        if (!scan->predicate(instance, scan->name))
            return;
        *scan->cursor = instance;
        scan->cursor += 1;
    }

    // FUN_063035b0
    void __cdecl AppendInstance(long instance, void* context)
    {
        long** const cursor = static_cast<long**>(context);
        **cursor = instance;
        *cursor += 1;
    }
} // namespace

void __cdecl CompoundInstanceList(long instance, int* outCount, long** outArray)
{
    // FUN_063035c0, with CompoundInstanceCount inlined. No null checks of the outputs. The
    // caller frees the array with operator delete, hence the raw allocation.
    int count = 1;
    long child = -1;
    do
    {
        child = NextChildInstance(instance, child);
        if (child != -1)
            CompoundInstanceAnalyze(child, CompoundInstanceCountAnalyzeCallback, &count);
    } while (child != -1);

    *outCount = count;
    long* const array = (long*)::operator new((size_t)count * sizeof(long));
    *outArray = array;
    array[0] = instance;

    long* cursor = array + 1;
    child = -1;
    do
    {
        child = NextChildInstance(instance, child);
        if (child != -1)
            CompoundInstanceAnalyze(child, AppendInstance, &cursor);
    } while (child != -1);
}

long __cdecl CompoundInstanceFindFirstName(long instance, char const* name)
{
    // FUN_06303720. Counts the matches, allocates, collects them in a second walk and returns
    // the first; with none it returns the child walk's final value (-1). No null check of Name.
    NameScan scan;
    int count = 0;
    scan.matchCount = &count;
    scan.predicate = CompoundInstanceNameMatches;
    scan.name = name;
    if (CompoundInstanceNameMatches(instance, name))
        ++count;
    long child = -1;
    do
    {
        child = NextChildInstance(instance, child);
        if (child != -1)
            CompoundInstanceAnalyze(child, CountMatchingName, &scan);
    } while (child != -1);

    long* const array = new long[count];
    NameScan fill;
    fill.cursor = array;
    fill.predicate = CompoundInstanceNameMatches;
    fill.name = name;
    if (CompoundInstanceNameMatches(instance, name))
    {
        *fill.cursor = instance;
        fill.cursor += 1;
    }
    child = -1;
    do
    {
        child = NextChildInstance(instance, child);
        if (child != -1)
            CompoundInstanceAnalyze(child, AppendMatchingName, &fill);
    } while (child != -1);

    if (count == 0)
    {
        delete[] array;
        return child;
    }
    long const result = array[0];
    delete[] array;
    return result;
}

// FUN_0630e750 (export ordinal 1439). DFS for the first descendant named Name (CRT _stricmp,
// null name read as ""). Retail quirk kept: Found is tested at the top of the loop, so after a
// successful recursive find one more sibling is fetched before returning. No null test of
// DALib::g_Engine or the GetInstanceName result.
long __cdecl FindChild(long instance, char const* name)
{
    long found = -1;
    long child = DALib::g_Engine->GetRelatedInstance(instance, 1, INVALID_INSTANCE_INDEX);
    if (child == -1)
        return found;

    do
    {
        if (found != -1)
            return found;
        NameKey info = {nullptr, 0};
        char const* childName = DALib::g_Engine->GetInstanceName(&info, child)->name;
        if (childName == nullptr)
            childName = "";
        if (_stricmp(childName, name) == 0)
            return child;
        found = FindChild(child, name);
        child = DALib::g_Engine->GetRelatedInstance(instance, 1, child);
    } while (child != -1);
    return found;
}

// Slot 53 is GetInstanceParent and slot 32 GetInstanceUserData -- which is where a CObject
// rides on its engine instance.

COMMON_API long __cdecl GetRoot(long inst)
{
    long parentInst;
    do
    {
        parentInst = inst;
        inst = DALib::g_Engine->GetInstanceParent(parentInst);
    } while (inst != -1);
    return parentInst;
}

COMMON_API CObject* __cdecl GetRoot(CObject const* obj)
{
    long inst = obj->m_EngineInstanceID;
    if (inst == -1)
        return const_cast<CObject*>(obj);

    long parentInst;
    do
    {
        parentInst = inst;
        inst = DALib::g_Engine->GetInstanceParent(parentInst);
    } while (inst != -1);
    return static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(parentInst));
}

COMMON_API void __cdecl HardpointToObject(long inst, HardpointInfo& info)
{
    // FUN_0630ec40 (from the listing). The mirror of HardpointToWorld
    // (later in this file): a world-space frame into Inst's object space, through the
    // inverse of Engine +0xa0 (TransposeTransform +0x38, Matrix ctor FUN_06284f70, MulTransform
    // +0x1c). No null checks.
    Transform world;
    world.rotation = info.orient;
    world.translation = info.position;

    Transform const* const instXform =
        DALib::g_Engine->GetInstanceTransform(inst);

    CI3DMathEngine* const math = Acquire3DMathEngine();
    Vector rotated;
    math->TransposeTransform(rotated, instXform->rotation, instXform->translation);
    Matrix const& r = instXform->rotation;
    Transform inverse;
    inverse.rotation = Matrix(r.e[0][0], r.e[1][0], r.e[2][0],
                              r.e[0][1], r.e[1][1], r.e[2][1],
                              r.e[0][2], r.e[1][2], r.e[2][2]);
    inverse.translation.x = -rotated.x;
    inverse.translation.y = -rotated.y;
    inverse.translation.z = -rotated.z;

    Transform local;
    Acquire3DMathEngine()->MulTransform(local, inverse, world);
    info.position = local.translation;
    info.orient = local.rotation;
}

// Helpers local to this file.
namespace
{
    // Retail passes FUN_06303550 (which touches only its second argument) to
    // EnumerateHardpoints; this wrapper has that callback's signature.
    void __cdecl NumHardpointsCountCallback(char const* /*Name*/, void* context)
    {
        int* const count = static_cast<int*>(context);
        ++*count;
    }
} // namespace

COMMON_API int __cdecl NumHardpoints(long inst, bool flag)
{
    // FUN_0630f070 (from the listing). With bFlag, also every child from GetRelatedInstance
    // with flag 0 (not CompoundInstanceAnalyze's 1). The archetype handle (+0x64) is released
    // at once (+0x3c) but stays a valid lookup key. No null tests on DALib.
    int count = 0;
    auto const countHardpointsOn = [&](long handle)
    {
        const ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(handle);
        DALib::g_Engine->ReleaseHandle(arch);
        DALib::g_Hardpoint->EnumerateHardpoints(&NumHardpointsCountCallback, arch, &count);
    };

    countHardpointsOn(inst);

    if (!flag)
        return count;

    for (long child = DALib::g_Engine->GetRelatedInstance(inst, 0, INVALID_INSTANCE_INDEX);
         child != -1;
         child = DALib::g_Engine->GetRelatedInstance(inst, 0, child))
    {
        countHardpointsOn(child);
    }

    return count;
}

struct JointInfo;

// Types and helpers local to this file.
namespace
{
    // JointEnumCallback (FUN_0630e7f0) is push_back on a VC6 std::list of {Param1, Param2,
    // JointInfo copy} records that HardpointPositionA builds on its stack. JointInfo is never
    // read, so it stays an opaque 0x5c-byte blob (zeroes for a null Joint).
    struct JointEnumNode
    {
        JointEnumNode* next;            // +0x00
        JointEnumNode* prev;            // +0x04
        long param1;                    // +0x08  the parent handle the engine passed
        long param2;                    // +0x0c  the child handle
        unsigned char jointCopy[0x5c];  // +0x10
    };
    static_assert(sizeof(JointEnumNode) == 0x6c, "JointEnumNode sizeof 0x6c");

    struct JointEnumContext
    {
        unsigned char allocator;        // +0x00  the list's allocator byte
        JointEnumNode* head;            // +0x04  sentinel
        int count;                      // +0x08
    };
} // namespace

COMMON_API bool __cdecl JointEnumCallback(long param1, long param2, struct JointInfo const* joint, void* context)
{
    unsigned char jointCopy[0x5c];
    if (joint != nullptr)
        memcpy(jointCopy, joint, sizeof(jointCopy));
    else
        memset(jointCopy, 0, sizeof(jointCopy));

    JointEnumContext* const ctx = static_cast<JointEnumContext*>(context);
    JointEnumNode* const headNode = ctx->head;
    JointEnumNode* const oldPrev = headNode->prev;
    JointEnumNode* const newNode = new JointEnumNode;
    newNode->next = headNode;
    newNode->prev = (oldPrev != nullptr) ? oldPrev : newNode;
    headNode->prev = newNode;
    newNode->prev->next = newNode;
    newNode->param1 = param1;
    newNode->param2 = param2;
    memcpy(newNode->jointCopy, jointCopy, sizeof(jointCopy));

    ++ctx->count;
    return true;
}

bool __cdecl HardpointPositionA(long instance, char const* hpName, Vector* outPos, Matrix* outOrient)
{
    // FUN_0630eda0. A compound archetype (Engine +0x4c) recurses into its children (+0x54)
    // in order; otherwise IHardpoint +0xc on Instance. The outputs are archetype-local, with no
    // world transform.
    bool found = false;
    if (DALib::g_Engine->IsCompoundArchetype(instance) != 0)
    {
        JointEnumContext children;
        children.allocator = (unsigned char)instance;
        children.head = new JointEnumNode;
        children.head->next = children.head;
        children.head->prev = children.head;
        children.count = 0;
        // Retail passes JointEnumCallback itself; its exported signature differs from the
        // engine's callback type only in parameter and return types of the same width.
        DALib::g_Engine->EnumerateArchetypeChildren(
            instance, (int(__cdecl*)(ArchetypeIndex, ArchetypeIndex, int, void*))&JointEnumCallback, &children);

        for (JointEnumNode* node = children.head->next; node != children.head; node = node->next)
        {
            if (HardpointPositionA(node->param2, hpName, outPos, outOrient))
            {
                found = true;
                break;
            }
        }

        JointEnumNode* node = children.head->next;
        while (node != children.head)
        {
            JointEnumNode* const nextNode = node->next;
            node->prev->next = node->next;
            node->next->prev = node->prev;
            delete node;
            --children.count;
            node = nextNode;
        }
        delete children.head;
        return found;
    }

    NameKey key;
    key.name = hpName;
    key.crc = DACOM_CRC::GetCRC32(hpName);
    HardpointInfo info;
    // Retail tests AL only.
    if ((unsigned char)DALib::g_Hardpoint->GetHardpoint(instance, &key, &info) == 0)
        return false;
    if (outPos != nullptr)
        *outPos = info.position;
    if (outOrient != nullptr)
        *outOrient = info.orient;
    return true;
}

// Helpers local to this file.
namespace
{
    // The engine handle sentinel the whole hardpoint block compares against.
    long const NO_ENGINE_HANDLE = -1;

    // FUN_0630e870 — the search shared by FindHardpoint and FindHardpoint_OS. Returns the
    // handle it matched on, which for a child hit is the child's, not the caller's.
    bool FindHardpointCore(long handle, char const* name, long* outHandle, HardpointInfo* outInfo)
    {
        // No null checks on Engine, Hardpoint, Name or the out pointers, as in retail.
        IEngine* const engine = DALib::g_Engine;

        // The archetype (part) handle of the instance; -1 when there is none.
        const ArchetypeIndex part = engine->GetInstanceArchetype(handle);
        if ((long)part == NO_ENGINE_HANDLE)
            return false;

        NameKey query;
        query.name = name;
        query.crc = DACOM_CRC::GetCRC32(name);

        bool const found = DALib::g_Hardpoint->GetHardpoint(part, &query, outInfo) != 0;

        // The part is released whether or not the name matched.
        engine->ReleaseHandle(part);

        if (found)
        {
            *outHandle = handle;
            return true;
        }

        long child = NO_ENGINE_HANDLE;
        while (true)
        {
            child = engine->GetRelatedInstance(handle, 1, child);
            if (child == NO_ENGINE_HANDLE)
                return false;
            if (FindHardpointCore(child, name, outHandle, outInfo))
                return true;
        }
    }

    // Engine slot 40 (+0xa0) hands back the instance's transform: a 3x3 followed by a vector,
    // which is a Transform.
    Transform const* EngineGetTransform(long handle)
    {
        // No null gate, as in retail.
        IEngine* const engine = DALib::g_Engine;
        return engine->GetInstanceTransform(handle);
    }

    // Out = Parent * Local via the 3DMathEngine's MulTransform.
    void ComposeTransform(Transform& out, Transform const& parent, Transform const& local)
    {
        Acquire3DMathEngine()->MulTransform(out, parent, local);
    }
} // namespace

bool __cdecl FindHardpoint(long handle, char const* name, long& outHandle)
{
    // FUN_0630e940; the info goes to an uninitialised scratch that is thrown away.
    HardpointInfo scratch;
    return FindHardpointCore(handle, name, &outHandle, &scratch);
}

bool __cdecl FindHardpointOS(long handle, char const* name, long& outHandle,
                              HardpointInfo& outInfo)
{
    // 0xaeb70 — the core, unmodified.
    return FindHardpointCore(handle, name, &outHandle, &outInfo);
}

bool __cdecl FindHardpointPS(long handle, char const* name, long& outHandle,
                              HardpointInfo& outInfo)
{
    // FUN_0630e960. A hardpoint on Handle itself is returned in object space. Otherwise its
    // frame is lifted to world through the found instance's transform, then brought into
    // Handle's space with the inverse of Handle's transform built by hand (FUN_0630f140:
    // transposed rotation, minus the transposed-rotated translation). No null checks of either
    // engine transform.
    if (!FindHardpointCore(handle, name, &outHandle, &outInfo))
        return false;
    if (outHandle == handle)
        return true;

    Transform local;
    local.rotation = outInfo.orient;
    local.translation = outInfo.position;

    Transform const* const found = EngineGetTransform(outHandle);
    Transform world;
    ComposeTransform(world, *found, local);
    outInfo.position = world.translation;
    outInfo.orient = world.rotation;
    local = world;

    Transform const* const space = EngineGetTransform(handle);
    Vector rotated;
    Acquire3DMathEngine()->TransposeTransform(rotated, space->rotation, space->translation);
    Vector negRotated;
    Vec3Assign(&negRotated, -rotated.x, -rotated.y, -rotated.z);
    Matrix const& r = space->rotation;
    Matrix const transposed(r.e[0][0], r.e[1][0], r.e[2][0],
                            r.e[0][1], r.e[1][1], r.e[2][1],
                            r.e[0][2], r.e[1][2], r.e[2][2]);
    Transform inverse;
    inverse.rotation = transposed;
    inverse.translation = negRotated;

    Transform result;
    ComposeTransform(result, inverse, local);
    outInfo.position = result.translation;
    outInfo.orient = result.rotation;
    return true;
}

void __cdecl HardpointToWorld(long handle, HardpointInfo& info)
{
    // FUN_0630eba0. No null check on the engine transform.
    Transform const* const parent = EngineGetTransform(handle);

    Transform local;
    local.rotation = info.orient;
    local.translation = info.position;

    Transform world;
    ComposeTransform(world, *parent, local);
    info.position = world.translation;
    info.orient = world.rotation;
}

// ---------------------------------------------------------------------------
// HardpointSummary
// ---------------------------------------------------------------------------

// 063345c0
CHardpointSummary::CHardpointSummary()
    : m_Count(0)
    , m_Names(nullptr)
    , m_Infos(nullptr)
    , m_Instances(nullptr)
    , m_FillInstance(-1)
    , m_FillPart(INVALID_ARCHETYPE_INDEX)
    , m_FillCursor(0)
{
}

// 06273150: a shallow copy -- the three array pointers are shared, so destroying both copies
// frees them twice (retail's own hazard).
CHardpointSummary::CHardpointSummary(CHardpointSummary const& other)
    : m_Count(other.m_Count)
    , m_Names(other.m_Names)
    , m_Infos(other.m_Infos)
    , m_Instances(other.m_Instances)
    , m_FillInstance(other.m_FillInstance)
    , m_FillPart(other.m_FillPart)
    , m_FillCursor(other.m_FillCursor)
{
}

// 063345f0: destroy() inlined.
CHardpointSummary::~CHardpointSummary()
{
    Destroy();
}

// 06273190: shallow; no self test, nothing freed.
CHardpointSummary& CHardpointSummary::operator=(CHardpointSummary const& other)
{
    m_Count = other.m_Count;
    m_Names = other.m_Names;
    m_Infos = other.m_Infos;
    m_Instances = other.m_Instances;
    m_FillInstance = other.m_FillInstance;
    m_FillPart = other.m_FillPart;
    m_FillCursor = other.m_FillCursor;
    return *this;
}

// 06334660 (nothing freed).
void CHardpointSummary::Clear()
{
    m_Count = 0;
    m_Names = nullptr;
    m_Infos = nullptr;
    m_Instances = nullptr;
    m_FillInstance = -1;
    m_FillPart = INVALID_ARCHETYPE_INDEX;
    m_FillCursor = 0;
}

// 06334680. No null tests (Count > 0 implies the name array exists).
void CHardpointSummary::Destroy()
{
    int index = 0;
    for (index = 0; index < m_Count; ++index)
        MallocStrfree(const_cast<char**>(&m_Names[index]));
    delete[] m_Names;
    m_Names = nullptr;
    operator delete(m_Infos);
    m_Infos = nullptr;
    delete[] m_Instances;
    Clear();
}

int CHardpointSummary::GetCount() const
{
    return m_Count;
}

// 063346f0: Names[Index], unchecked.
char const* CHardpointSummary::GetName(int index) const
{
    return m_Names[index];
}

// 06334700: Infos + Index * 0x48, unchecked.
HardpointInfo const& CHardpointSummary::GetInfo(int index) const
{
    return m_Infos[index];
}

// 06334710: Instances[Index], unchecked.
long CHardpointSummary::GetInstance(int index) const
{
    return m_Instances[index];
}

// 06334720: whole scan with MSVCRT _stricmp, the LAST match wins; -1 when none.
int CHardpointSummary::FindName(char const* name) const
{
    int result = -1;
    int index = 0;
    for (index = 0; index < m_Count; ++index)
    {
        if (_stricmp(m_Names[index], name) == 0)
            result = index;
    }
    return result;
}

// 06334770: the same scan (MSVCRT _stricmp, last match wins); Instances[match] or -1.
long CHardpointSummary::FindNameInstance(char const* name) const
{
    int result = -1;
    int index = 0;
    for (index = 0; index < m_Count; ++index)
    {
        if (_stricmp(m_Names[index], name) == 0)
            result = index;
    }
    if (result == -1)
        return -1;
    return m_Instances[result];
}

// 063347c0: the same scan with DACOM.DLL!stricmp; &Infos[last match] or null.
HardpointInfo const* CHardpointSummary::GetInfoByName(char const* name) const
{
    HardpointInfo const* result = nullptr;
    int index = 0;
    for (index = 0; index < m_Count; ++index)
    {
        if (CallDacomStricmp(m_Names[index], name) == 0)
            result = &m_Infos[index];
    }
    return result;
}

// 06334810
void CHardpointSummary::HardpointCallback1(char const* name, void* context)
{
    (void)name;
    CHardpointSummary* const self = static_cast<CHardpointSummary*>(context);
    self->m_Count++;
}

// 06334820. No null tests.
void CHardpointSummary::CountHardpointsCallback(long instance, void* context)
{
    const ArchetypeIndex part = DALib::g_Engine->GetInstanceArchetype(instance);
    DALib::g_Hardpoint->EnumerateHardpoints(&HardpointCallback1, part, context);
    DALib::g_Engine->ReleaseHandle(part);
}

// 06334860
void CHardpointSummary::CountHardpoints(long instance)
{
    m_Count = 0;
    CompoundInstanceAnalyze(instance, CountHardpointsCallback, this);
}

// 06334880. The info is copied only when the low byte of the lookup result is non-zero. No
// bounds or null tests.
void CHardpointSummary::HardpointCallback2(char const* name, void* context)
{
    CHardpointSummary* const self = static_cast<CHardpointSummary*>(context);
    MallocStrcpy(const_cast<char**>(&self->m_Names[self->m_FillCursor]), name);

    NameKey query;
    query.name = name;
    query.crc = DACOM_CRC::GetCRC32(name);
    HardpointInfo found;
    unsigned long const hit = DALib::g_Hardpoint->GetHardpoint(self->m_FillPart, &query, &found);
    if ((unsigned char)hit != 0)
        self->m_Infos[self->m_FillCursor] = found;

    self->m_Instances[self->m_FillCursor] = self->m_FillInstance;
    self->m_FillCursor++;
}

// 06334900. No null tests.
void CHardpointSummary::FillHardpointsCallback(long instance, void* context)
{
    const ArchetypeIndex part = DALib::g_Engine->GetInstanceArchetype(instance);
    CHardpointSummary* const self = static_cast<CHardpointSummary*>(context);
    self->m_FillInstance = instance;
    self->m_FillPart = part;
    DALib::g_Hardpoint->EnumerateHardpoints(&HardpointCallback2, part, context);
    DALib::g_Engine->ReleaseHandle(part);
}

// 06334950
void CHardpointSummary::FillHardpoints(long instance)
{
    m_FillCursor = 0;
    CompoundInstanceAnalyze(instance, FillHardpointsCallback, this);
}

// 06334970 (destroy, count and fill inlined). The Infos block stays a raw allocation: retail
// leaves it uninitialised.
int CHardpointSummary::AnalyzeInstance(long instance)
{
    Destroy();

    if (instance != -1)
    {
        CountHardpoints(instance);

        m_Names = new char const*[m_Count];
        m_Infos = (HardpointInfo*)operator new((size_t)m_Count * sizeof(HardpointInfo));
        m_Instances = new long[m_Count];

        int index = 0;
        for (index = 0; index < m_Count; ++index)
        {
            m_Names[index] = nullptr;
            m_Instances[index] = -1;
        }

        FillHardpoints(instance);
    }

    m_FillCursor = 0;
    m_FillInstance = -1;
    m_FillPart = INVALID_ARCHETYPE_INDEX;
    return m_Count;
}

// 06334a60
void CHardpointSummary::ExpireInstance()
{
    int index = 0;
    for (index = 0; index < m_Count; ++index)
        m_Instances[index] = -1;
}

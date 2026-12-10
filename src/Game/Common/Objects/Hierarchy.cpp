// Engine-instance helpers: the instance hierarchy and the hardpoints of an instance.
//
// Hierarchy::GetDepth, IsDescendant, GetRoot and FindChild, the CompoundInstance walkers,
// hardpoint queries (HardpointPosition, HardpointPositionLocal, HardpointToObject,
// NumHardpoints) and JointEnumCallback. Engine instance handles are long (InstanceIndex, -1 = none).
//
// FindHardpoint, FindHardpointOS and FindHardpointPS resolve a named hardpoint of an instance
// (the OS and PS forms also return its frame, in object space or in the space of the instance
// searched from); HardpointToWorld moves a frame into world space, and CHardpointSummary lists
// every hardpoint of an instance with its info.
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

// Retail: 0x0630e6d0
int __cdecl Hierarchy::GetDepth(long parentInst, long childInst)
{
    // No null test on DALib::g_Engine.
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

// Retail: 0x0630e710
bool __cdecl IsDescendant(long parentInst, long childInst)
{
    // The GetDepth walk, inline. A child of -1 is never a descendant, even of -1.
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

// Retail: 0x0630ef30
bool __cdecl HardpointPosition(long instance, char const* hpName, Vector* outPos, Matrix* outOrient)
{
    // FindHardpointOS searches instance and its compound children; the result is moved into
    // world space with the found instance's position and orientation.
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
        Acquire3DMathEngine()->TransformMatrix(rotated, instanceOrient, info.Position);
        outPos->x = rotated.x + posX;
        outPos->y = rotated.y + posY;
        outPos->z = rotated.z + posZ;
    }
    if (outOrient != nullptr)
    {
        Matrix combined;
        Acquire3DMathEngine()->MulMatrix(combined, instanceOrient, info.Orient);
        *outOrient = combined;
    }
    return true;
}

// HardpointPositionLocal is defined after JointEnumCallback, whose list it walks.

// Helpers local to this file.
namespace
{
    // GetRelatedInstance with flag 1: the next child of instance after previous (-1 = the
    // first); -1 when there are no more.
    long NextChildInstance(long instance, long previous)
    {
        return DALib::g_Engine->GetRelatedInstance(instance, 1, previous);
    }
} // namespace

// Retail: 0x063034f0
void __cdecl CompoundInstanceAnalyze(long instance, void (__cdecl* callback)(long, void*), void* context)
{
    // Pre-order. No checks of callback, instance or DALib::g_Engine.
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
    // Retail: 0x06303550
    void __cdecl CompoundInstanceCountAnalyzeCallback(long /*Instance*/, void* context)
    {
        int* const count = static_cast<int*>(context);
        ++*count;
    }
} // namespace

// Retail: 0x06303560
int __cdecl CompoundInstanceCount(long instance)
{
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
    // GetInstanceName fills a NameKey whose first word is the name; null reads as "".
    // Retail: 0x063036d0
    bool __cdecl CompoundInstanceNameMatches(long instance, char const* name)
    {
        NameKey info = {nullptr, 0};
        NameKey* const result = DALib::g_Engine->GetInstanceName(&info, instance);
        char const* found = result->Name;
        if (found == nullptr)
            found = "";
        return CallDacomStricmp(found, name) == 0;
    }

    // CompoundInstanceFindFirstName's context: the match counter on the first walk and the
    // write cursor on the second, the predicate (always CompoundInstanceNameMatches), and its
    // name.
    struct NameScan
    {
        union
        {
            int* MatchCount;
            long* Cursor;
        };
        bool (__cdecl* Predicate)(long, char const*);
        char const* Name;
    };

    // Retail: 0x06303680
    void __cdecl CountMatchingName(long instance, void* context)
    {
        NameScan* const scan = static_cast<NameScan*>(context);
        if (scan->Predicate(instance, scan->Name))
            *scan->MatchCount += 1;
    }

    // Retail: 0x063036a0
    void __cdecl AppendMatchingName(long instance, void* context)
    {
        NameScan* const scan = static_cast<NameScan*>(context);
        if (!scan->Predicate(instance, scan->Name))
            return;
        *scan->Cursor = instance;
        scan->Cursor += 1;
    }

    // Retail: 0x063035b0
    void __cdecl AppendInstance(long instance, void* context)
    {
        long** const cursor = static_cast<long**>(context);
        **cursor = instance;
        *cursor += 1;
    }
} // namespace

// Retail: 0x063035c0
void __cdecl CompoundInstanceList(long instance, int* outCount, long** outArray)
{
    // CompoundInstanceCount's walk, inline. No null checks of the outputs. The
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

// Retail: 0x06303720
long __cdecl CompoundInstanceFindFirstName(long instance, char const* name)
{
    // Counts the matches, allocates, collects them in a second walk and returns the first;
    // with none it returns the child walk's final value (-1). No null check of name.
    NameScan scan;
    int count = 0;
    scan.MatchCount = &count;
    scan.Predicate = CompoundInstanceNameMatches;
    scan.Name = name;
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
    fill.Cursor = array;
    fill.Predicate = CompoundInstanceNameMatches;
    fill.Name = name;
    if (CompoundInstanceNameMatches(instance, name))
    {
        *fill.Cursor = instance;
        fill.Cursor += 1;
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

// Depth-first search for the first descendant named name (CRT _stricmp, null name read as
// ""). As in the original, found is tested at the top of the loop, so after a successful
// recursive find one more sibling is fetched before returning. No null test of
// DALib::g_Engine or the GetInstanceName result.
// Retail: 0x0630e750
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
        char const* childName = DALib::g_Engine->GetInstanceName(&info, child)->Name;
        if (childName == nullptr)
            childName = "";
        if (_stricmp(childName, name) == 0)
            return child;
        found = FindChild(child, name);
        child = DALib::g_Engine->GetRelatedInstance(instance, 1, child);
    } while (child != -1);
    return found;
}

// A CObject rides on its engine instance as the instance's user data (GetInstanceUserData).

// Retail: 0x0630e6a0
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

// Retail: 0x0630e660
COMMON_API CObject* __cdecl GetRoot(CObject const* obj)
{
    long inst = obj->GetIndex();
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

// Retail: 0x0630ec40
COMMON_API void __cdecl HardpointToObject(long inst, HardpointInfo& info)
{
    // The mirror of HardpointToWorld (later in this file): a world-space frame into inst's
    // object space, through the inverse of the instance transform. No null checks.
    Transform world;
    world.rotation = info.Orient;
    world.translation = info.Position;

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
    info.Position = local.translation;
    info.Orient = local.rotation;
}

// Helpers local to this file.
namespace
{
    // The original passes CompoundInstanceCountAnalyzeCallback (which touches only its second
    // argument) to EnumerateHardpoints; this wrapper has the hardpoint callback's signature.
    void __cdecl NumHardpointsCountCallback(char const* /*Name*/, void* context)
    {
        int* const count = static_cast<int*>(context);
        ++*count;
    }
} // namespace

// Retail: 0x0630f070
COMMON_API int __cdecl NumHardpoints(long inst, bool flag)
{
    // With flag, also every child from GetRelatedInstance with flag 0 (where
    // CompoundInstanceAnalyze uses 1). The archetype handle is released at once but stays a
    // valid lookup key. No null tests on DALib.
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
    // JointEnumCallback is push_back on a VC6 std::list of {Parent, Child, JointInfo copy}
    // records that HardpointPositionLocal builds on its stack. The JointInfo is the engine's
    // joint block; it is copied as bytes (zeroes for a null joint) and never read.
    struct JointEnumNode
    {
        JointEnumNode* Next;
        JointEnumNode* Prev;
        long Parent;                    // the parent handle the engine passed
        long Child;                     // the child handle
        EngineJointBlock JointCopy;
    };

    struct JointEnumContext
    {
        unsigned char Allocator;        // the list's allocator byte
        JointEnumNode* Head;            // sentinel
        int Count;
    };
} // namespace

// Retail: 0x0630e7f0
COMMON_API bool __cdecl JointEnumCallback(long parent, long child, struct JointInfo const* joint, void* context)
{
    EngineJointBlock jointCopy;
    if (joint != nullptr)
        memcpy(&jointCopy, joint, sizeof(jointCopy));
    else
        memset(&jointCopy, 0, sizeof(jointCopy));

    JointEnumContext* const ctx = static_cast<JointEnumContext*>(context);
    JointEnumNode* const headNode = ctx->Head;
    JointEnumNode* const oldPrev = headNode->Prev;
    JointEnumNode* const newNode = new JointEnumNode;
    newNode->Next = headNode;
    newNode->Prev = (oldPrev != nullptr) ? oldPrev : newNode;
    headNode->Prev = newNode;
    newNode->Prev->Next = newNode;
    newNode->Parent = parent;
    newNode->Child = child;
    memcpy(&newNode->JointCopy, &jointCopy, sizeof(jointCopy));

    ++ctx->Count;
    return true;
}

// Retail: 0x0630eda0
bool __cdecl HardpointPositionLocal(long instance, char const* hpName, Vector* outPos, Matrix* outOrient)
{
    // A compound archetype recurses into its children in order; otherwise the hardpoint is
    // looked up on instance itself. The outputs are archetype-local, with no world transform.
    bool found = false;
    if (DALib::g_Engine->IsCompoundArchetype(instance) != 0)
    {
        JointEnumContext children;
        children.Allocator = (unsigned char)instance;
        children.Head = new JointEnumNode;
        children.Head->Next = children.Head;
        children.Head->Prev = children.Head;
        children.Count = 0;
        // Retail passes JointEnumCallback itself; its exported signature differs from the
        // engine's callback type only in parameter and return types of the same width.
        DALib::g_Engine->EnumerateArchetypeChildren(
            instance, (int(__cdecl*)(ArchetypeIndex, ArchetypeIndex, int, void*))&JointEnumCallback, &children);

        for (JointEnumNode* node = children.Head->Next; node != children.Head; node = node->Next)
        {
            if (HardpointPositionLocal(node->Child, hpName, outPos, outOrient))
            {
                found = true;
                break;
            }
        }

        JointEnumNode* node = children.Head->Next;
        while (node != children.Head)
        {
            JointEnumNode* const nextNode = node->Next;
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            delete node;
            --children.Count;
            node = nextNode;
        }
        delete children.Head;
        return found;
    }

    NameKey key;
    key.Name = hpName;
    key.CRC = DACOM_CRC::GetCRC32(hpName);
    HardpointInfo info;
    // Only the low byte of the result is tested, as in the original.
    if ((unsigned char)DALib::g_Hardpoint->GetHardpoint(instance, &key, &info) == 0)
        return false;
    if (outPos != nullptr)
        *outPos = info.Position;
    if (outOrient != nullptr)
        *outOrient = info.Orient;
    return true;
}

// Helpers local to this file.
namespace
{
    // The engine handle sentinel the whole hardpoint block compares against.
    long const NO_ENGINE_HANDLE = -1;

    // The search shared by FindHardpoint and FindHardpointOS. Returns the
    // handle it matched on, which for a child hit is the child's, not the caller's.
    // Retail: 0x0630e870
    bool FindHardpointCore(long handle, char const* name, long* outHandle, HardpointInfo* outInfo)
    {
        // No null checks on Engine, Hardpoint, Name or the out pointers, as in retail.
        IEngine* const engine = DALib::g_Engine;

        // The archetype (part) handle of the instance; -1 when there is none.
        const ArchetypeIndex part = engine->GetInstanceArchetype(handle);
        if ((long)part == NO_ENGINE_HANDLE)
            return false;

        NameKey query;
        query.Name = name;
        query.CRC = DACOM_CRC::GetCRC32(name);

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

    // The engine hands back the instance's transform: a 3x3 followed by a vector, which is a
    // Transform.
    Transform const* EngineGetTransform(long handle)
    {
        // No null gate, as in retail.
        IEngine* const engine = DALib::g_Engine;
        return engine->GetInstanceTransform(handle);
    }

    // out = parent * local via the 3DMathEngine's MulTransform.
    void ComposeTransform(Transform& out, Transform const& parent, Transform const& local)
    {
        Acquire3DMathEngine()->MulTransform(out, parent, local);
    }
} // namespace

// Retail: 0x0630e940
bool __cdecl FindHardpoint(long handle, char const* name, long& outHandle)
{
    // The info goes to an uninitialised scratch that is thrown away.
    HardpointInfo scratch;
    return FindHardpointCore(handle, name, &outHandle, &scratch);
}

// The core, unmodified.
// Retail: 0x0630eb70
bool __cdecl FindHardpointOS(long handle, char const* name, long& outHandle,
                              HardpointInfo& outInfo)
{
    return FindHardpointCore(handle, name, &outHandle, &outInfo);
}

// Retail: 0x0630e960
bool __cdecl FindHardpointPS(long handle, char const* name, long& outHandle,
                              HardpointInfo& outInfo)
{
    // A hardpoint on handle itself is returned in object space. Otherwise its frame is lifted
    // to world through the found instance's transform, then brought into handle's space with
    // the inverse of handle's transform built by hand (transposed rotation, minus the
    // transposed-rotated translation). No null checks of either engine transform.
    if (!FindHardpointCore(handle, name, &outHandle, &outInfo))
        return false;
    if (outHandle == handle)
        return true;

    Transform local;
    local.rotation = outInfo.Orient;
    local.translation = outInfo.Position;

    Transform const* const found = EngineGetTransform(outHandle);
    Transform world;
    ComposeTransform(world, *found, local);
    outInfo.Position = world.translation;
    outInfo.Orient = world.rotation;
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
    outInfo.Position = result.translation;
    outInfo.Orient = result.rotation;
    return true;
}

// Retail: 0x0630eba0
void __cdecl HardpointToWorld(long handle, HardpointInfo& info)
{
    // No null check on the engine transform.
    Transform const* const parent = EngineGetTransform(handle);

    Transform local;
    local.rotation = info.Orient;
    local.translation = info.Position;

    Transform world;
    ComposeTransform(world, *parent, local);
    info.Position = world.translation;
    info.Orient = world.rotation;
}

// ---------------------------------------------------------------------------
// CHardpointSummary
// ---------------------------------------------------------------------------

// Retail: 0x063345c0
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

// A shallow copy -- the three array pointers are shared, so destroying both copies
// frees them twice (a hazard the original has too).
// Retail: 0x06273150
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

// Retail: 0x063345f0
CHardpointSummary::~CHardpointSummary()
{
    Destroy();
}

// Shallow; no self test, nothing freed.
// Retail: 0x06273190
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

// Nothing freed.
// Retail: 0x06334660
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

// No null tests (Count > 0 implies the name array exists).
// Retail: 0x06334680
void CHardpointSummary::Destroy()
{
    int index = 0;
    for (index = 0; index < m_Count; ++index)
        MallocStrfree(const_cast<char**>(&m_Names[index]));
    delete[] m_Names;
    m_Names = nullptr;
    delete[] m_Infos;
    m_Infos = nullptr;
    delete[] m_Instances;
    Clear();
}

int CHardpointSummary::GetCount() const
{
    return m_Count;
}

// m_Names[index], unchecked.
// Retail: 0x063346f0
char const* CHardpointSummary::GetName(int index) const
{
    return m_Names[index];
}

// m_Infos[index], unchecked.
// Retail: 0x06334700
HardpointInfo const& CHardpointSummary::GetInfo(int index) const
{
    return m_Infos[index];
}

// m_Instances[index], unchecked.
// Retail: 0x06334710
long CHardpointSummary::GetInstance(int index) const
{
    return m_Instances[index];
}

// Whole scan with MSVCRT _stricmp, the LAST match wins; -1 when none.
// Retail: 0x06334720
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

// The same scan (MSVCRT _stricmp, last match wins); m_Instances[match] or -1.
// Retail: 0x06334770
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

// The same scan with DACOM.DLL's stricmp; &m_Infos[last match] or null.
// Retail: 0x063347c0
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

// Retail: 0x06334810
void CHardpointSummary::CountHardpointNameCallback(char const* name, void* context)
{
    (void)name;
    CHardpointSummary* const self = static_cast<CHardpointSummary*>(context);
    self->m_Count++;
}

// No null tests.
// Retail: 0x06334820
void CHardpointSummary::CountHardpointsCallback(long instance, void* context)
{
    const ArchetypeIndex part = DALib::g_Engine->GetInstanceArchetype(instance);
    DALib::g_Hardpoint->EnumerateHardpoints(&CountHardpointNameCallback, part, context);
    DALib::g_Engine->ReleaseHandle(part);
}

// Retail: 0x06334860
void CHardpointSummary::CountHardpoints(long instance)
{
    m_Count = 0;
    CompoundInstanceAnalyze(instance, CountHardpointsCallback, this);
}

// The info is copied only when the low byte of the lookup result is non-zero. No
// bounds or null tests.
// Retail: 0x06334880
void CHardpointSummary::FillHardpointNameCallback(char const* name, void* context)
{
    CHardpointSummary* const self = static_cast<CHardpointSummary*>(context);
    MallocStrcpy(const_cast<char**>(&self->m_Names[self->m_FillCursor]), name);

    NameKey query;
    query.Name = name;
    query.CRC = DACOM_CRC::GetCRC32(name);
    HardpointInfo found;
    unsigned long const hit = DALib::g_Hardpoint->GetHardpoint(self->m_FillPart, &query, &found);
    if ((unsigned char)hit != 0)
        self->m_Infos[self->m_FillCursor] = found;

    self->m_Instances[self->m_FillCursor] = self->m_FillInstance;
    self->m_FillCursor++;
}

// No null tests.
// Retail: 0x06334900
void CHardpointSummary::FillHardpointsCallback(long instance, void* context)
{
    const ArchetypeIndex part = DALib::g_Engine->GetInstanceArchetype(instance);
    CHardpointSummary* const self = static_cast<CHardpointSummary*>(context);
    self->m_FillInstance = instance;
    self->m_FillPart = part;
    DALib::g_Hardpoint->EnumerateHardpoints(&FillHardpointNameCallback, part, context);
    DALib::g_Engine->ReleaseHandle(part);
}

// Retail: 0x06334950
void CHardpointSummary::FillHardpoints(long instance)
{
    m_FillCursor = 0;
    CompoundInstanceAnalyze(instance, FillHardpointsCallback, this);
}

// Destroy, count and fill in one. The m_Infos array is left uninitialised, as in the original.
// Retail: 0x06334970
int CHardpointSummary::AnalyzeInstance(long instance)
{
    Destroy();

    if (instance != -1)
    {
        CountHardpoints(instance);

        m_Names = new char const*[m_Count];
        m_Infos = new HardpointInfo[m_Count];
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

// Retail: 0x06334a60
void CHardpointSummary::ExpireInstance()
{
    int index = 0;
    for (index = 0; index < m_Count; ++index)
        m_Instances[index] = -1;
}

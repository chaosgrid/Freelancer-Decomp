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

#include "common_goods.h"
#include "common_cobject.h"
#include "common_misc.h"
#include "x86math.h"

#include "DALib.h"
#include "dacom.h"
#include "Core/common_dacom_stricmp.h"

#include <cstring>
#include <new>
#include <string.h>

int __cdecl Hierarchy::GetDepth(long ParentInst, long ChildInst)
{
    // FUN_0630e6d0. GetInstanceParent is slot +0xd4; no null test on DALib::g_Engine.
    int Depth = 0;
    while (ChildInst != -1)
    {
        if (ChildInst == ParentInst)
            return Depth;
        ++Depth;
        ChildInst = DALib::g_Engine->GetInstanceParent(ChildInst);
    }
    return -1;
}

bool __cdecl IsDescendant(long ParentInst, long ChildInst)
{
    // FUN_0630e710, GetDepth inlined. A child of -1 is never a descendant, even of -1.
    int Depth = 0;
    while (true)
    {
        if (ChildInst == -1)
        {
            Depth = -1;
            break;
        }
        if (ChildInst == ParentInst)
            break;
        ++Depth;
        ChildInst = DALib::g_Engine->GetInstanceParent(ChildInst);
    }
    return Depth != -1;
}

bool __cdecl HardpointPosition(long Instance, char const* HpName, Vector* OutPos, Matrix* OutOrient)
{
    // FUN_0630ef30. FindHardpoint_OS (FUN_0630e870) searches Instance and its compound
    // children; the result is moved into world space with the found instance's position
    // (Engine +0x90) and orientation (+0x98).
    long FoundOn;
    HardpointInfo Info;
    if (!FindHardpoint_OS(Instance, HpName, FoundOn, Info))
        return false;

    const Vector* const InstancePos = DALib::g_Engine->GetInstancePosition(FoundOn);
    float const PosX = InstancePos->x;
    float const PosY = InstancePos->y;
    float const PosZ = InstancePos->z;
    Matrix const InstanceOrient =
        *DALib::g_Engine->GetInstanceOrientation(FoundOn);

    if (OutPos != nullptr)
    {
        Vector Rotated;
        Acquire3DMathEngine()->TransformMatrix(Rotated, InstanceOrient, Info.Position);
        OutPos->x = Rotated.x + PosX;
        OutPos->y = Rotated.y + PosY;
        OutPos->z = Rotated.z + PosZ;
    }
    if (OutOrient != nullptr)
    {
        Matrix Combined;
        Acquire3DMathEngine()->MulMatrix(Combined, InstanceOrient, Info.Orient);
        *OutOrient = Combined;
    }
    return true;
}

// HardpointPositionA is defined after JointEnumCallback, whose list it walks.

namespace
{
    // Engine slot 54 (+0xd8) with flag 1: the next child of Instance after Previous (-1 = the
    // first); -1 when there are no more.
    long NextChildInstance(long Instance, long Previous)
    {
        return DALib::g_Engine->GetRelatedInstance(Instance, 1, Previous);
    }
}

void __cdecl CompoundInstanceAnalyze(long Instance, void (__cdecl* Callback)(long, void*), void* Context)
{
    // FUN_063034f0. Pre-order. No checks of Callback, Instance or DALib::g_Engine.
    Callback(Instance, Context);
    long Child = -1;
    do
    {
        Child = NextChildInstance(Instance, Child);
        if (Child != -1)
            CompoundInstanceAnalyze(Child, Callback, Context);
    } while (Child != -1);
}

// FUN_06303550
static void __cdecl CompoundInstanceCount_AnalyzeCallback(long /*Instance*/, void* Context)
{
    int* const Count = static_cast<int*>(Context);
    ++*Count;
}

int __cdecl CompoundInstanceCount(long Instance)
{
    // FUN_06303560
    int Count = 1;
    long Child = -1;
    do
    {
        Child = NextChildInstance(Instance, Child);
        if (Child != -1)
            CompoundInstanceAnalyze(Child, CompoundInstanceCount_AnalyzeCallback, &Count);
    } while (Child != -1);
    return Count;
}

namespace
{
    // FUN_063036d0. Engine slot 26 (+0x68) fills an 8-byte record whose first word is the
    // name; null reads as "" (DAT_063997b0).
    bool __cdecl CompoundInstanceNameMatches(long Instance, char const* Name)
    {
        FEngineName Info = {nullptr, 0};
        FEngineName* const Result = DALib::g_Engine->GetInstanceName(&Info, Instance);
        char const* Found = Result->Text;
        if (Found == nullptr)
            Found = "";
        return CallDacomStricmp(Found, Name) == 0;
    }

    // CompoundInstanceFindFirstName's context: the match counter on the first walk and the
    // write cursor on the second, the predicate (always FUN_063036d0), and its Name.
    struct FNameScan
    {
        union
        {
            int* MatchCount;
            long* Cursor;
        };
        bool (__cdecl* Predicate)(long, char const*);
        char const* Name;
    };

    // FUN_06303680
    void __cdecl CountMatchingName(long Instance, void* Context)
    {
        FNameScan* const Scan = static_cast<FNameScan*>(Context);
        if (Scan->Predicate(Instance, Scan->Name))
            *Scan->MatchCount += 1;
    }

    // FUN_063036a0
    void __cdecl AppendMatchingName(long Instance, void* Context)
    {
        FNameScan* const Scan = static_cast<FNameScan*>(Context);
        if (!Scan->Predicate(Instance, Scan->Name))
            return;
        *Scan->Cursor = Instance;
        Scan->Cursor += 1;
    }

    // FUN_063035b0
    void __cdecl AppendInstance(long Instance, void* Context)
    {
        long** const Cursor = static_cast<long**>(Context);
        **Cursor = Instance;
        *Cursor += 1;
    }
}

void __cdecl CompoundInstanceList(long Instance, int* OutCount, long** OutArray)
{
    // FUN_063035c0, with CompoundInstanceCount inlined. No null checks of the outputs. The
    // caller frees the array with operator delete, hence the raw allocation.
    int Count = 1;
    long Child = -1;
    do
    {
        Child = NextChildInstance(Instance, Child);
        if (Child != -1)
            CompoundInstanceAnalyze(Child, CompoundInstanceCount_AnalyzeCallback, &Count);
    } while (Child != -1);

    *OutCount = Count;
    long* const Array = (long*)::operator new((size_t)Count * sizeof(long));
    *OutArray = Array;
    Array[0] = Instance;

    long* Cursor = Array + 1;
    Child = -1;
    do
    {
        Child = NextChildInstance(Instance, Child);
        if (Child != -1)
            CompoundInstanceAnalyze(Child, AppendInstance, &Cursor);
    } while (Child != -1);
}

long __cdecl CompoundInstanceFindFirstName(long Instance, char const* Name)
{
    // FUN_06303720. Counts the matches, allocates, collects them in a second walk and returns
    // the first; with none it returns the child walk's final value (-1). No null check of Name.
    FNameScan Scan;
    int Count = 0;
    Scan.MatchCount = &Count;
    Scan.Predicate = CompoundInstanceNameMatches;
    Scan.Name = Name;
    if (CompoundInstanceNameMatches(Instance, Name))
        ++Count;
    long Child = -1;
    do
    {
        Child = NextChildInstance(Instance, Child);
        if (Child != -1)
            CompoundInstanceAnalyze(Child, CountMatchingName, &Scan);
    } while (Child != -1);

    long* const Array = new long[Count];
    FNameScan Fill;
    Fill.Cursor = Array;
    Fill.Predicate = CompoundInstanceNameMatches;
    Fill.Name = Name;
    if (CompoundInstanceNameMatches(Instance, Name))
    {
        *Fill.Cursor = Instance;
        Fill.Cursor += 1;
    }
    Child = -1;
    do
    {
        Child = NextChildInstance(Instance, Child);
        if (Child != -1)
            CompoundInstanceAnalyze(Child, AppendMatchingName, &Fill);
    } while (Child != -1);

    if (Count == 0)
    {
        delete[] Array;
        return Child;
    }
    long const Result = Array[0];
    delete[] Array;
    return Result;
}

// FUN_0630e750 (export ordinal 1439). DFS for the first descendant named Name (CRT _stricmp,
// null name read as ""). Retail quirk kept: Found is tested at the top of the loop, so after a
// successful recursive find one more sibling is fetched before returning. No null test of
// DALib::g_Engine or the GetInstanceName result.
long __cdecl FindChild(long Instance, char const* Name)
{
    long Found = -1;
    long Child = DALib::g_Engine->GetRelatedInstance(Instance, 1, InvalidInstanceIndex);
    if (Child != -1)
    {
        do
        {
            if (Found != -1)
                return Found;
            FEngineName Info = {nullptr, 0};
            char const* ChildName = DALib::g_Engine->GetInstanceName(&Info, Child)->Text;
            if (ChildName == nullptr)
                ChildName = "";
            if (_stricmp(ChildName, Name) == 0)
                return Child;
            Found = FindChild(Child, Name);
            Child = DALib::g_Engine->GetRelatedInstance(Instance, 1, Child);
        } while (Child != -1);
    }
    return Found;
}

// Slot 53 is GetInstanceParent and slot 32 GetInstanceUserData -- which is where a CObject
// rides on its engine instance.

COMMON_API long __cdecl GetRoot(long Inst)
{
    long ParentInst;
    do
    {
        ParentInst = Inst;
        Inst = DALib::g_Engine->GetInstanceParent(ParentInst);
    } while (Inst != -1);
    return ParentInst;
}

COMMON_API CObject* __cdecl GetRoot(CObject const* Obj)
{
    long Inst = Obj->EngineInstanceId;
    if (Inst != -1)
    {
        long ParentInst;
        do
        {
            ParentInst = Inst;
            Inst = DALib::g_Engine->GetInstanceParent(ParentInst);
        } while (Inst != -1);
        return static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(ParentInst));
    }
    return const_cast<CObject*>(Obj);
}

COMMON_API void __cdecl HardpointToObject(long Inst, HardpointInfo& Info)
{
    // FUN_0630ec40 (from the listing). The mirror of HardpointToWorld
    // (later in this file): a world-space frame into Inst's object space, through the
    // inverse of Engine +0xa0 (TransposeTransform +0x38, Matrix ctor FUN_06284f70, MulTransform
    // +0x1c). No null checks.
    Transform World;
    World.Rotation = Info.Orient;
    World.Translation = Info.Position;

    Transform const* const InstXform =
        DALib::g_Engine->GetInstanceTransform(Inst);

    I3DMathEngine* const Math = Acquire3DMathEngine();
    Vector Rotated;
    Math->TransposeTransform(Rotated, InstXform->Rotation, InstXform->Translation);
    Matrix const& R = InstXform->Rotation;
    Transform Inverse;
    Inverse.Rotation = Matrix(R.E[0][0], R.E[1][0], R.E[2][0],
                              R.E[0][1], R.E[1][1], R.E[2][1],
                              R.E[0][2], R.E[1][2], R.E[2][2]);
    Inverse.Translation.x = -Rotated.x;
    Inverse.Translation.y = -Rotated.y;
    Inverse.Translation.z = -Rotated.z;

    Transform Local;
    Acquire3DMathEngine()->MulTransform(Local, Inverse, World);
    Info.Position = Local.Translation;
    Info.Orient = Local.Rotation;
}

namespace
{
    // Retail passes FUN_06303550 (which touches only its second argument) to
    // EnumerateHardpoints; this wrapper has that callback's signature.
    void __cdecl NumHardpoints_CountCallback(char const* /*Name*/, void* Context)
    {
        int* const Count = static_cast<int*>(Context);
        ++*Count;
    }
}

COMMON_API int __cdecl NumHardpoints(long Inst, bool bFlag)
{
    // FUN_0630f070 (from the listing). With bFlag, also every child from GetRelatedInstance
    // with flag 0 (not CompoundInstanceAnalyze's 1). The archetype handle (+0x64) is released
    // at once (+0x3c) but stays a valid lookup key. No null tests on DALib.
    int Count = 0;
    auto const CountHardpointsOn = [&](long Handle)
    {
        const ArchetypeIndex Arch = DALib::g_Engine->GetInstanceArchetype(Handle);
        DALib::g_Engine->ReleaseHandle(Arch);
        DALib::g_Hardpoint->EnumerateHardpoints(&NumHardpoints_CountCallback, Arch, &Count);
    };

    CountHardpointsOn(Inst);

    if (bFlag)
    {
        for (long Child = DALib::g_Engine->GetRelatedInstance(Inst, 0, InvalidInstanceIndex);
             Child != -1;
             Child = DALib::g_Engine->GetRelatedInstance(Inst, 0, Child))
        {
            CountHardpointsOn(Child);
        }
    }

    return Count;
}

struct JointInfo;

namespace
{
    // JointEnumCallback (FUN_0630e7f0) is push_back on a VC6 std::list of {Param1, Param2,
    // JointInfo copy} records that HardpointPositionA builds on its stack. JointInfo is never
    // read, so it stays an opaque 0x5c-byte blob (zeroes for a null Joint).
    struct JointEnumNode
    {
        JointEnumNode* Next;            // +0x00
        JointEnumNode* Prev;            // +0x04
        long Param1;                    // +0x08  the parent handle the engine passed
        long Param2;                    // +0x0c  the child handle
        unsigned char JointCopy[0x5c];  // +0x10
    };
    static_assert(sizeof(JointEnumNode) == 0x6c, "JointEnumNode sizeof 0x6c");

    struct JointEnumContext
    {
        unsigned char Allocator;        // +0x00  the list's allocator byte
        JointEnumNode* Head;            // +0x04  sentinel
        int Count;                      // +0x08
    };
} // namespace

COMMON_API bool __cdecl JointEnumCallback(long Param1, long Param2, struct JointInfo const* Joint, void* Context)
{
    unsigned char JointCopy[0x5c];
    if (Joint != nullptr)
        memcpy(JointCopy, Joint, sizeof(JointCopy));
    else
        memset(JointCopy, 0, sizeof(JointCopy));

    JointEnumContext* const Ctx = static_cast<JointEnumContext*>(Context);
    JointEnumNode* const HeadNode = Ctx->Head;
    JointEnumNode* const OldPrev = HeadNode->Prev;
    JointEnumNode* const NewNode = new JointEnumNode;
    NewNode->Next = HeadNode;
    NewNode->Prev = (OldPrev != nullptr) ? OldPrev : NewNode;
    HeadNode->Prev = NewNode;
    NewNode->Prev->Next = NewNode;
    NewNode->Param1 = Param1;
    NewNode->Param2 = Param2;
    memcpy(NewNode->JointCopy, JointCopy, sizeof(JointCopy));

    ++Ctx->Count;
    return true;
}

bool __cdecl HardpointPositionA(long Instance, char const* HpName, Vector* OutPos, Matrix* OutOrient)
{
    // FUN_0630eda0. A compound archetype (Engine +0x4c) recurses into its children (+0x54)
    // in order; otherwise IHardpoint +0xc on Instance. The outputs are archetype-local, with no
    // world transform.
    bool bFound = false;
    if (DALib::g_Engine->IsCompoundArchetype(Instance) != 0)
    {
        JointEnumContext Children;
        Children.Allocator = (unsigned char)Instance;
        Children.Head = new JointEnumNode;
        Children.Head->Next = Children.Head;
        Children.Head->Prev = Children.Head;
        Children.Count = 0;
        // Retail passes JointEnumCallback itself; its exported signature differs from the
        // engine's callback type only in parameter and return types of the same width.
        DALib::g_Engine->EnumerateArchetypeChildren(
            Instance, (int(__cdecl*)(ArchetypeIndex, ArchetypeIndex, int, void*))&JointEnumCallback, &Children);

        for (JointEnumNode* Node = Children.Head->Next; Node != Children.Head; Node = Node->Next)
        {
            if (HardpointPositionA(Node->Param2, HpName, OutPos, OutOrient))
            {
                bFound = true;
                break;
            }
        }

        JointEnumNode* Node = Children.Head->Next;
        while (Node != Children.Head)
        {
            JointEnumNode* const NextNode = Node->Next;
            Node->Prev->Next = Node->Next;
            Node->Next->Prev = Node->Prev;
            delete Node;
            --Children.Count;
            Node = NextNode;
        }
        delete Children.Head;
        return bFound;
    }

    FHardpointKey Key;
    Key.Name = HpName;
    Key.Crc = DACOM_CRC::GetCRC32(HpName);
    HardpointInfo Info;
    // Retail tests AL only.
    if ((unsigned char)DALib::g_Hardpoint->GetHardpoint(Instance, &Key, &Info) == 0)
        return false;
    if (OutPos != nullptr)
        *OutPos = Info.Position;
    if (OutOrient != nullptr)
        *OutOrient = Info.Orient;
    return true;
}

namespace
{
    // The engine handle sentinel the whole hardpoint block compares against.
    long const kNoEngineHandle = -1;

    // FUN_0630e870 — the search shared by FindHardpoint and FindHardpoint_OS. Returns the
    // handle it matched on, which for a child hit is the child's, not the caller's.
    bool FindHardpointCore(long Handle, char const* Name, long* OutHandle, HardpointInfo* OutInfo)
    {
        // No null checks on Engine, Hardpoint, Name or the out pointers, as in retail.
        IEngine* const Engine = DALib::g_Engine;

        // The archetype (part) handle of the instance; -1 when there is none.
        const ArchetypeIndex Part = Engine->GetInstanceArchetype(Handle);
        if ((long)Part == kNoEngineHandle)
            return false;

        FHardpointKey Query;
        Query.Name = Name;
        Query.Crc = DACOM_CRC::GetCRC32(Name);

        bool const bFound = DALib::g_Hardpoint->GetHardpoint(Part, &Query, OutInfo) != 0;

        // The part is released whether or not the name matched.
        Engine->ReleaseHandle(Part);

        if (bFound)
        {
            *OutHandle = Handle;
            return true;
        }

        long Child = kNoEngineHandle;
        while (true)
        {
            Child = Engine->GetRelatedInstance(Handle, 1, Child);
            if (Child == kNoEngineHandle)
                return false;
            if (FindHardpointCore(Child, Name, OutHandle, OutInfo))
                return true;
        }
    }

    // Engine slot 40 (+0xa0) hands back the instance's transform: a 3x3 followed by a vector,
    // which is a Transform.
    Transform const* EngineGetTransform(long Handle)
    {
        // No null gate, as in retail.
        IEngine* const Engine = DALib::g_Engine;
        return Engine->GetInstanceTransform(Handle);
    }

    // Out = Parent * Local via the 3DMathEngine's MulTransform.
    void ComposeTransform(Transform& Out, Transform const& Parent, Transform const& Local)
    {
        Acquire3DMathEngine()->MulTransform(Out, Parent, Local);
    }
}

bool __cdecl FindHardpoint(long Handle, char const* Name, long& OutHandle)
{
    // FUN_0630e940; the info goes to an uninitialised scratch that is thrown away.
    HardpointInfo Scratch;
    return FindHardpointCore(Handle, Name, &OutHandle, &Scratch);
}

bool __cdecl FindHardpoint_OS(long Handle, char const* Name, long& OutHandle,
                              HardpointInfo& OutInfo)
{
    // 0xaeb70 — the core, unmodified.
    return FindHardpointCore(Handle, Name, &OutHandle, &OutInfo);
}

bool __cdecl FindHardpoint_PS(long Handle, char const* Name, long& OutHandle,
                              HardpointInfo& OutInfo)
{
    // FUN_0630e960. A hardpoint on Handle itself is returned in object space. Otherwise its
    // frame is lifted to world through the found instance's transform, then brought into
    // Handle's space with the inverse of Handle's transform built by hand (FUN_0630f140:
    // transposed rotation, minus the transposed-rotated translation). No null checks of either
    // engine transform.
    if (!FindHardpointCore(Handle, Name, &OutHandle, &OutInfo))
        return false;
    if (OutHandle == Handle)
        return true;

    Transform Local;
    Local.Rotation = OutInfo.Orient;
    Local.Translation = OutInfo.Position;

    Transform const* const Found = EngineGetTransform(OutHandle);
    Transform World;
    ComposeTransform(World, *Found, Local);
    OutInfo.Position = World.Translation;
    OutInfo.Orient = World.Rotation;
    Local = World;

    Transform const* const Space = EngineGetTransform(Handle);
    Vector Rotated;
    Acquire3DMathEngine()->TransposeTransform(Rotated, Space->Rotation, Space->Translation);
    Vector NegRotated;
    Vec3Assign(&NegRotated, -Rotated.x, -Rotated.y, -Rotated.z);
    Matrix const& R = Space->Rotation;
    Matrix const Transposed(R.E[0][0], R.E[1][0], R.E[2][0],
                            R.E[0][1], R.E[1][1], R.E[2][1],
                            R.E[0][2], R.E[1][2], R.E[2][2]);
    Transform Inverse;
    Inverse.Rotation = Transposed;
    Inverse.Translation = NegRotated;

    Transform Result;
    ComposeTransform(Result, Inverse, Local);
    OutInfo.Position = Result.Translation;
    OutInfo.Orient = Result.Rotation;
    return true;
}

void __cdecl HardpointToWorld(long Handle, HardpointInfo& Info)
{
    // FUN_0630eba0. No null check on the engine transform.
    Transform const* const Parent = EngineGetTransform(Handle);

    Transform Local;
    Local.Rotation = Info.Orient;
    Local.Translation = Info.Position;

    Transform World;
    ComposeTransform(World, *Parent, Local);
    Info.Position = World.Translation;
    Info.Orient = World.Rotation;
}

// ---------------------------------------------------------------------------
// HardpointSummary
// ---------------------------------------------------------------------------

// 063345c0
HardpointSummary::HardpointSummary()
    : Count(0)
    , Names(nullptr)
    , Infos(nullptr)
    , Instances(nullptr)
    , FillInstance(-1)
    , FillPart(InvalidArchetypeIndex)
    , FillCursor(0)
{
}

// 06273150: a shallow copy -- the three array pointers are shared, so destroying both copies
// frees them twice (retail's own hazard).
HardpointSummary::HardpointSummary(HardpointSummary const& Other)
    : Count(Other.Count)
    , Names(Other.Names)
    , Infos(Other.Infos)
    , Instances(Other.Instances)
    , FillInstance(Other.FillInstance)
    , FillPart(Other.FillPart)
    , FillCursor(Other.FillCursor)
{
}

// 063345f0: destroy() inlined.
HardpointSummary::~HardpointSummary()
{
    destroy();
}

// 06273190: shallow; no self test, nothing freed.
HardpointSummary& HardpointSummary::operator=(HardpointSummary const& Other)
{
    Count = Other.Count;
    Names = Other.Names;
    Infos = Other.Infos;
    Instances = Other.Instances;
    FillInstance = Other.FillInstance;
    FillPart = Other.FillPart;
    FillCursor = Other.FillCursor;
    return *this;
}

// 06334660 (nothing freed).
void HardpointSummary::clear()
{
    Count = 0;
    Names = nullptr;
    Infos = nullptr;
    Instances = nullptr;
    FillInstance = -1;
    FillPart = InvalidArchetypeIndex;
    FillCursor = 0;
}

// 06334680. No null tests (Count > 0 implies the name array exists).
void HardpointSummary::destroy()
{
    int Index = 0;
    for (Index = 0; Index < Count; ++Index)
        malloc_strfree(const_cast<char**>(&Names[Index]));
    delete[] Names;
    Names = nullptr;
    operator delete(Infos);
    Infos = nullptr;
    delete[] Instances;
    clear();
}

int HardpointSummary::get_count() const
{
    return Count;
}

// 063346f0: Names[Index], unchecked.
char const* HardpointSummary::get_name(int Index) const
{
    return Names[Index];
}

// 06334700: Infos + Index * 0x48, unchecked.
HardpointInfo const& HardpointSummary::get_info(int Index) const
{
    return Infos[Index];
}

// 06334710: Instances[Index], unchecked.
long HardpointSummary::get_instance(int Index) const
{
    return Instances[Index];
}

// 06334720: whole scan with MSVCRT _stricmp, the LAST match wins; -1 when none.
int HardpointSummary::find_name(char const* Name) const
{
    int Result = -1;
    int Index = 0;
    for (Index = 0; Index < Count; ++Index)
    {
        if (_stricmp(Names[Index], Name) == 0)
            Result = Index;
    }
    return Result;
}

// 06334770: the same scan (MSVCRT _stricmp, last match wins); Instances[match] or -1.
long HardpointSummary::find_name_instance(char const* Name) const
{
    int Result = -1;
    int Index = 0;
    for (Index = 0; Index < Count; ++Index)
    {
        if (_stricmp(Names[Index], Name) == 0)
            Result = Index;
    }
    if (Result == -1)
        return -1;
    return Instances[Result];
}

// 063347c0: the same scan with DACOM.DLL!stricmp; &Infos[last match] or null.
HardpointInfo const* HardpointSummary::get_info_by_name(char const* Name) const
{
    HardpointInfo const* Result = nullptr;
    int Index = 0;
    for (Index = 0; Index < Count; ++Index)
    {
        if (CallDacomStricmp(Names[Index], Name) == 0)
            Result = &Infos[Index];
    }
    return Result;
}

// 06334810
void HardpointSummary::hardpoint_callback1(char const* Name, void* Context)
{
    (void)Name;
    HardpointSummary* const Self = static_cast<HardpointSummary*>(Context);
    Self->Count++;
}

// 06334820. No null tests.
void HardpointSummary::count_hardpoints_callback(long Instance, void* Context)
{
    const ArchetypeIndex Part = DALib::g_Engine->GetInstanceArchetype(Instance);
    DALib::g_Hardpoint->EnumerateHardpoints(&hardpoint_callback1, Part, Context);
    DALib::g_Engine->ReleaseHandle(Part);
}

// 06334860
void HardpointSummary::count_hardpoints(long Instance)
{
    Count = 0;
    CompoundInstanceAnalyze(Instance, count_hardpoints_callback, this);
}

// 06334880. The info is copied only when the low byte of the lookup result is non-zero. No
// bounds or null tests.
void HardpointSummary::hardpoint_callback2(char const* Name, void* Context)
{
    HardpointSummary* const Self = static_cast<HardpointSummary*>(Context);
    malloc_strcpy(const_cast<char**>(&Self->Names[Self->FillCursor]), Name);

    FHardpointKey Query;
    Query.Name = Name;
    Query.Crc = DACOM_CRC::GetCRC32(Name);
    HardpointInfo Found;
    unsigned long const Hit = DALib::g_Hardpoint->GetHardpoint(Self->FillPart, &Query, &Found);
    if ((unsigned char)Hit != 0)
        memcpy(&Self->Infos[Self->FillCursor], &Found, sizeof(HardpointInfo));

    Self->Instances[Self->FillCursor] = Self->FillInstance;
    Self->FillCursor++;
}

// 06334900. No null tests.
void HardpointSummary::fill_hardpoints_callback(long Instance, void* Context)
{
    const ArchetypeIndex Part = DALib::g_Engine->GetInstanceArchetype(Instance);
    HardpointSummary* const Self = static_cast<HardpointSummary*>(Context);
    Self->FillInstance = Instance;
    Self->FillPart = Part;
    DALib::g_Hardpoint->EnumerateHardpoints(&hardpoint_callback2, Part, Context);
    DALib::g_Engine->ReleaseHandle(Part);
}

// 06334950
void HardpointSummary::fill_hardpoints(long Instance)
{
    FillCursor = 0;
    CompoundInstanceAnalyze(Instance, fill_hardpoints_callback, this);
}

// 06334970 (destroy, count and fill inlined). The Infos block stays a raw allocation: retail
// leaves it uninitialised.
int HardpointSummary::analyze_instance(long Instance)
{
    destroy();

    if (Instance != -1)
    {
        count_hardpoints(Instance);

        Names = new char const*[Count];
        Infos = (HardpointInfo*)operator new((size_t)Count * sizeof(HardpointInfo));
        Instances = new long[Count];

        int Index = 0;
        for (Index = 0; Index < Count; ++Index)
        {
            Names[Index] = nullptr;
            Instances[Index] = -1;
        }

        fill_hardpoints(Instance);
    }

    FillCursor = 0;
    FillInstance = -1;
    FillPart = InvalidArchetypeIndex;
    return Count;
}

// 06334a60
void HardpointSummary::expire_instance()
{
    int Index = 0;
    for (Index = 0; Index < Count; ++Index)
        Instances[Index] = -1;
}

// The Thorn scene: construction and teardown, the entity and event lists, user properties, the
// window dispatch and the per-frame Tick that drives events and entities.
//
// FThornScene implements the scene and playback slots (19, 22, 23 and 26). The entity and event
// classes are in ThornEntity.cpp and ThornEvent.cpp, saving is in ThornSceneSave.cpp, Lua loading
// is in ThornLua.cpp, the classes are declared in ThornScene.h and the format and architecture
// are in docs/re/thorn.md.
//
// Retail: Thorn.dll, the scene class of Src\THORN\Thorn.cpp.

#include "ThornScene.h"
#include "readfile.h"
#include "ThornModernAdapters.h"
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
    bool ActiveEventTypePrecedes(const FThornEvent* Left, const FThornEvent* Right)
    {
        return Left != nullptr && Right != nullptr && Left->Type < Right->Type;
    }

    // FUN_06f400e0: the sorted first sixteen entries provide the sentinel.
    void InsertActiveEventType(FThornEvent** Slot, FThornEvent* Event)
    {
        while (Event != nullptr)
        {
            FThornEvent* Previous = Slot[-1];
            if (Previous == nullptr || Event->Type >= Previous->Type)
                break;
            *Slot = Previous;
            --Slot;
        }
        *Slot = Event;
    }

    // FUN_06f40290: signed Type insertion sort, including the front shift.
    void SortActiveEventTypes(FThornEvent** Begin, FThornEvent** End)
    {
        if (Begin == End)
            return;
        for (FThornEvent** Slot = Begin + 1; Slot != End; ++Slot)
        {
            FThornEvent* Event = *Slot;
            if (Event != nullptr && *Begin != nullptr && Event->Type < (*Begin)->Type)
            {
                FThornEvent** Write = Slot;
                while (Write != Begin)
                {
                    *Write = Write[-1];
                    --Write;
                }
                *Begin = Event;
            }
            else
                InsertActiveEventType(Slot, Event);
        }
    }

    // FUN_06f3ff10: the already sorted prefix supplies the first sentinel.
    void InsertMasterEvent(FThornEvent** Slot, FThornEvent* Event)
    {
        while (Event != nullptr && Slot[-1] != nullptr &&
               static_cast<unsigned int>(Event->StartTimeMs) <
                   static_cast<unsigned int>(Slot[-1]->StartTimeMs))
        {
            *Slot = Slot[-1];
            --Slot;
        }
        *Slot = Event;
    }

    // FUN_06f40120: unsigned-time insertion sort, including the front shift.
    void SortRetailNodesByKey(FThornEvent** Nodes, int Count)
    {
        if (Count == 0)
            return;
        for (int Index = 1; Index < Count; ++Index)
        {
            FThornEvent* Event = Nodes[Index];
            FThornEvent** Slot = Nodes + Index;
            if (Event == nullptr || Nodes[0] == nullptr ||
                static_cast<unsigned int>(Nodes[0]->StartTimeMs) <=
                    static_cast<unsigned int>(Event->StartTimeMs))
            {
                InsertMasterEvent(Slot, Event);
            }
            else
            {
                for (; Slot != Nodes; --Slot)
                    *Slot = Slot[-1];
                *Nodes = Event;
            }
        }
    }

    // FUN_06f3fee0: AL-only unsigned event-time predicate.
    bool MasterEventPrecedes(const FThornEvent* Left, const FThornEvent* Right)
    {
        return Left != nullptr && Right != nullptr &&
               static_cast<unsigned int>(Left->StartTimeMs) <
                   static_cast<unsigned int>(Right->StartTimeMs);
    }

    // FUN_06f401b0: median of three by the unsigned +0x08 key. Branch order
    // and null fallbacks follow retail.
    FThornEvent* SelectRetailMedianNode(FThornEvent* First, FThornEvent* Second, FThornEvent* Third)
    {
        if (First != nullptr)
        {
            if (Second != nullptr)
            {
                const unsigned int FirstKey = static_cast<unsigned int>(First->StartTimeMs);
                const unsigned int SecondKey = static_cast<unsigned int>(Second->StartTimeMs);
                if (FirstKey < SecondKey)
                {
                    if (Third == nullptr)
                        return First;
                    const unsigned int ThirdKey = static_cast<unsigned int>(Third->StartTimeMs);
                    if (SecondKey < ThirdKey)
                        return Second;
                    if (ThirdKey <= FirstKey)
                        return First;
                    return Third;
                }
            }
            if (Third != nullptr)
            {
                if (MasterEventPrecedes(First, Third))
                    return First;
            }
        }
        if (Second != nullptr && Third != nullptr)
        {
            if (MasterEventPrecedes(Second, Third))
                return Third;
        }
        return Second;
    }

    // FUN_06f40230: Hoare partition over [Begin, End) on the unsigned +0x08
    // key, with retail's null-stop branches.
    FThornEvent** PartitionRetailNodes(FThornEvent** Begin, FThornEvent** End, FThornEvent* Pivot)
    {
        FThornEvent** Left = Begin;
        FThornEvent** Right = End;
        while (true)
        {
            FThornEvent* LeftNode = *Left;
            while (LeftNode != nullptr && Pivot != nullptr &&
                   static_cast<unsigned int>(LeftNode->StartTimeMs) <
                   static_cast<unsigned int>(Pivot->StartTimeMs))
            {
                Left = Left + 1;
                LeftNode = *Left;
            }

            do
            {
                Right = Right - 1;
                if (Pivot == nullptr || *Right == nullptr)
                    break;
            }
            while (static_cast<unsigned int>(Pivot->StartTimeMs) <
                   static_cast<unsigned int>((*Right)->StartTimeMs));

            if (Right <= Left)
                return Left;
            *Left = *Right;
            *Right = LeftNode;
            Left = Left + 1;
        }
    }

    // FUN_06f3fd80: partition only; insertion follows in the load caller.
    void SortMasterPartitions(FThornEvent** Begin, FThornEvent** End)
    {
        while (End - Begin > 16)
        {
            const int Count = static_cast<int>(End - Begin);
            FThornEvent* Pivot = SelectRetailMedianNode(Begin[0], Begin[Count / 2], End[-1]);
            FThornEvent** Middle = PartitionRetailNodes(Begin, End, Pivot);
            if (End - Middle <= Middle - Begin)
            {
                SortMasterPartitions(Middle, End);
                End = Middle;
            }
            else
            {
                SortMasterPartitions(Begin, Middle);
                Begin = Middle;
            }
        }
    }

    // Inlined in the scene load (IScriptEngine slot 4): partition the whole
    // range, sort the first 16 entries, then insert the rest.
    void SortMasterEvents(FThornEvent** Events, int Count)
    {
        if (Count <= 16)
        {
            SortRetailNodesByKey(Events, Count);
            return;
        }
        SortMasterPartitions(Events, Events + Count);
        SortRetailNodesByKey(Events, 16);
        for (int Index = 16; Index < Count; ++Index)
            InsertMasterEvent(Events + Index, Events[Index]);
    }

    // FUN_06f3ff50: literal signed-Type median/Hoare partitions.
    void PartitionActiveEventTypes(FThornEvent** Begin, FThornEvent** End)
    {
        while (End - Begin > 16)
        {
            FThornEvent* First = Begin[0];
            FThornEvent* Middle = Begin[(End - Begin) / 2];
            FThornEvent* Last = End[-1];
            FThornEvent* Pivot;
            if (ActiveEventTypePrecedes(First, Middle))
            {
                if (Last == nullptr)
                    Pivot = First;
                else if (Middle->Type < Last->Type)
                    Pivot = Middle;
                else if (First->Type < Last->Type)
                    Pivot = Last;
                else
                    Pivot = First;
            }
            else if (ActiveEventTypePrecedes(First, Last))
                Pivot = First;
            else if (ActiveEventTypePrecedes(Middle, Last))
                Pivot = Last;
            else
                Pivot = Middle;

            FThornEvent** Left = Begin;
            FThornEvent** Right = End;
            while (true)
            {
                FThornEvent* Event = *Left;
                while (ActiveEventTypePrecedes(Event, Pivot))
                {
                    ++Left;
                    Event = *Left;
                }
                do
                {
                    --Right;
                }
                while (Pivot != nullptr && *Right != nullptr && Pivot->Type < (*Right)->Type);
                if (Right <= Left)
                    break;
                *Left = *Right;
                *Right = Event;
                ++Left;
            }
            if (End - Left <= Left - Begin)
            {
                PartitionActiveEventTypes(Left, End);
                End = Left;
            }
            else
            {
                PartitionActiveEventTypes(Begin, Left);
                Begin = Left;
            }
        }
    }

    // LAB_06f38d20: the Count gate precedes signed-map selection and traversal.
    const char* NthSortedUserPropKey(const FThornEntity* Entity, int N)
    {
        if (static_cast<unsigned int>(N) >= Entity->UserProps->size())
            return nullptr;
        FThornUserProps::const_iterator Prop = Entity->UserProps->begin();
        for (int Step = 0; Step < N; ++Step)
            ++Prop;
        return Prop->first.c_str();
    }

    int ReadEventWord(const void* Source, std::size_t Index)
    {
        int Word;
        std::memcpy(&Word, static_cast<const unsigned char*>(Source) + Index * sizeof(Word), sizeof(Word));
        return Word;
    }

    // Releases and clears Slot, then QIs straight into it (a failed QI leaves
    // whatever the callee wrote).
    template <class TControl>
    void BindQi(void* EngineObj, const char* Iid, TControl*& Slot, int& Result)
    {
        if (Slot != nullptr)
        {
            TControl* Previous = Slot;
            Previous->Release();
            Slot = nullptr;
        }
        IDAComponent* EngineObject = static_cast<IDAComponent*>(EngineObj);
        const GENRESULT Hr = EngineObject->QueryInterface(Iid, reinterpret_cast<void**>(&Slot));
        if (Hr >= 0)
            Result = 0;
    }

    bool GrowPointerArray(void*** Array, int* Cap, int Needed, int ElemSize)
    {
        if (Needed <= *Cap)
            return true;
        int NewCap = (*Cap == 0) ? 8 : (*Cap * 2);
        while (NewCap < Needed)
            NewCap = NewCap * 2;
        unsigned char* NewBuf = new (std::nothrow) unsigned char[static_cast<unsigned int>(NewCap) *
                                                                 static_cast<unsigned int>(ElemSize)];
        if (NewBuf == nullptr)
            return false;
        if (*Array != nullptr)
        {
            std::memcpy(NewBuf, *Array,
                        static_cast<unsigned int>(*Cap) * static_cast<unsigned int>(ElemSize));
            delete[] reinterpret_cast<unsigned char*>(*Array);
        }
        *Array = reinterpret_cast<void**>(NewBuf);
        *Cap = NewCap;
        return true;
    }
}


FThornScene::FThornScene()
    : EntityCount_(0), Master_(nullptr), MasterCount_(0),
      MasterCap_(0), Pending_(nullptr), PendingCount_(0), PendingCap_(0), PendingBegin_(0),
      Active_(nullptr), ActiveCount_(0), ActiveCap_(0), StopTimes_(std::in_place), FrameEntities_(std::in_place),
      DurationMs_(0), ClockMs_(0), ClockAfterDt_(0), PlaybackState_(0), bLoop_(0),
      LoopCarryMs_(0), SceneUpAxis_(1), SceneFrontAxis_(2)
{
    IdentityOrient(&SceneForwardCsys_.Rotation);
    SceneForwardCsys_.Translation.x = 0.0f;
    SceneForwardCsys_.Translation.y = 0.0f;
    SceneForwardCsys_.Translation.z = 0.0f;
}

// Retail sets the scene's axes (+0x98/+0x94) only from a SCENE entity, and
// binds every entity's output pointers to them after construction. Until a
// SCENE writes them retail leaves them unwritten; the 1/2 defaults are the port's.
void FThornScene::BuildInverseCsys(Transform* Out12) const
{
    InvertParentCsys(Out12, &SceneForwardCsys_);
}

void FThornScene::BindEntitySceneAxes(FThornEntity* Entity)
{
    if (Entity->DescriptorOwnerType == kThornEntityScene)
    {
        SceneUpAxis_ = Entity->Snap.SceneBlob[5];
        SceneFrontAxis_ = Entity->Snap.SceneBlob[6];
    }
    // Borrows the forward frame, not the inverse cache.
    Entity->ParentCsys = &SceneForwardCsys_;
    Entity->UpAxisSink = &SceneUpAxis_;
    Entity->FrontAxisSink = &SceneFrontAxis_;
}

void FThornScene::RegisterFrameEntity(FThornEntity* Entity)
{
    const int Type = Entity->DescriptorOwnerType;
    if (Type == kThornEntityCompound || Type == kThornEntityDeformable ||
        Type == kThornEntitySubScene || Type == kThornEntityPsys)
        FrameEntities_->push_back(Entity);
}

void FThornScene::BindEventSceneAxes(FThornEvent* Event)
{
    // Event +0x20 up / +0x24 front point at the scene's fields; every event
    // borrows the same forward scene frame.
    Event->ParentCsys = &SceneForwardCsys_;
    Event->bOwnsParentCsys = 0;
    Event->SceneUpAxis = &SceneUpAxis_;
    Event->SceneFrontAxis = &SceneFrontAxis_;
}

FThornScene::~FThornScene()
{
    // ~FScriptEngine calls Clear first; this frees only storage.
    FrameEntities_.reset();
    StopTimes_.reset();
    delete[] reinterpret_cast<unsigned char*>(Active_);
    Active_ = nullptr;
    ActiveCount_ = 0;
    ActiveCap_ = 0;
    delete[] reinterpret_cast<unsigned char*>(Pending_);
    Pending_ = nullptr;
    PendingCount_ = 0;
    PendingCap_ = 0;
    PendingBegin_ = 0;
    delete[] reinterpret_cast<unsigned char*>(Master_);
    Master_ = nullptr;
    MasterCount_ = 0;
    MasterCap_ = 0;
}

void FThornScene::Clear()
{
    // FUN_06f37f70: clears the ranges but keeps vector storage and the list
    // sentinel.
    StopAll();
    FrameEntities_->clear();
    // Pending aliases are cleared before the events are deleted.
    PendingCount_ = 0;
    PendingBegin_ = 0;
    if (MasterCount_ != 0)
    {
        FThornEvent** EventSlot = Master_;
        do
        {
            FThornEvent::DestroyNative(*EventSlot);
            *EventSlot = nullptr;
            ++EventSlot;
        } while (EventSlot != Master_ + MasterCount_);
    }
    MasterCount_ = 0;
    for (std::map<int, FThornEntity*>::iterator Entry = Entities_.begin();
         Entry != Entities_.end(); ++Entry)
    {
        DestroyEntity(Entry->second);
        Entry->second = nullptr;
    }
    Entities_.clear();
    EntityCount_ = 0;
    DurationMs_ = 0;
    // Retail does not reset the clocks (+0x24/+0x28).
    PlaybackState_ = 0;
}

void FThornScene::GrowMaster()
{
    GrowPointerArray(reinterpret_cast<void***>(&Master_), &MasterCap_, MasterCount_ + 1,
                     static_cast<int>(sizeof(FThornEvent*)));
}

void FThornScene::GrowPending()
{
    GrowPointerArray(reinterpret_cast<void***>(&Pending_), &PendingCap_, PendingCount_ + 1,
                     static_cast<int>(sizeof(FThornEvent*)));
}

void FThornScene::GrowActive()
{
    GrowPointerArray(reinterpret_cast<void***>(&Active_), &ActiveCap_, ActiveCount_ + 1,
                     static_cast<int>(sizeof(FThornEvent*)));
}


FThornEntity* FThornScene::AddEntity()
{
    FThornEntity* Entity = new (std::nothrow) FThornEntity();
    if (Entity == nullptr)
        return nullptr;
    // A key collision keeps the existing entity.
    Entities_.insert(std::make_pair(EntityCount_, Entity));
    EntityCount_ = static_cast<int>(static_cast<unsigned int>(EntityCount_) + 1u);
    return Entity;
}

FThornEvent* FThornScene::AddEvent(int DescriptorStorageType)
{
    GrowMaster();
    if (Master_ == nullptr || MasterCount_ >= MasterCap_)
        return nullptr;
    FThornEvent* Event = new (std::nothrow) FThornEvent(DescriptorStorageType);
    if (Event == nullptr)
        return nullptr;
    BindEventSceneAxes(Event);
    Master_[MasterCount_] = Event;
    MasterCount_ = MasterCount_ + 1;
    return Event;
}

unsigned long FThornScene::EntityCount() const
{
    return static_cast<unsigned long>(EntityCount_);
}

unsigned long FThornScene::LiveEntityCount() const
{
    return static_cast<unsigned long>(Entities_.size());
}

bool FThornScene::EntityExists(int Index) const
{
    if (static_cast<unsigned int>(Index) >= static_cast<unsigned int>(EntityCount_))
        return false;
    return Entities_.find(Index) != Entities_.end();
}

void FThornScene::DestroyEntity(FThornEntity* Entity)
{
    // RemoveEntityAt unbinds before calling this; controls and common data
    // are released only in ~FThornEntity().
    delete Entity;
}

namespace
{
    // FUN_06f40380; callers pass the common packet by value.
    void PackEntitySnapCommon(FThornEntitySnap* Destination,
                              const FThornEntitySnap& Snapshot)
    {
        Destination->Type = Snapshot.Type;
        std::memcpy(&Destination->Orient, &Snapshot.Orient, sizeof(Destination->Orient));
        std::memcpy(&Destination->Pos, &Snapshot.Pos, sizeof(Destination->Pos));
        Destination->LtGrp = Snapshot.LtGrp;
        Destination->SrtGrp = Snapshot.SrtGrp;
        Destination->Flags = Snapshot.Flags;
        Destination->UsrFlg = Snapshot.UsrFlg;
        Destination->Name = nullptr;
        Destination->TemplateName = nullptr;
    }
}

void FThornScene::ApplyEntitySnap(FThornEntity* Entity, const FThornEntitySnap* Snap)
{
    // Retail passes a 17-dword snapshot of the common part; Name/Template are
    // reread from the input afterwards.
    FThornEntitySnap CommonSnapshot;
    std::memcpy(&CommonSnapshot, Snap, offsetof(FThornEntitySnap, Fovh));
    PackEntitySnapCommon(&Entity->Snap, CommonSnapshot);
    if (Entity->DescriptorOwnerType != kThornEntitySound)
    {
        Entity->Snap.Name = Entity->AssignEntityName(Snap->Name);
        Entity->Snap.TemplateName = Entity->AssignEntityTemplate(Snap->TemplateName);
    }
    Entity->InnerApplyDesc(Snap);
}

bool FThornScene::EventAllowsMissingSecondary(int Type)
{
    // Table at 06f3a1e8, indexed by type-2: types 2/6/8/9/11 fail when the
    // secondary is < 0; all others (type 1 included) continue.
    if (Type == kThornTypeSetCamera || Type == kThornTypePathAnim ||
        Type == kThornTypeAttachEntity || Type == kThornTypeConnectHardpoints ||
        Type == kThornTypeStartIk)
        return false;
    return true;
}

FThornEvent** FThornScene::EraseMasterEventAt(FThornEvent** Slot)
{
    // Removed from MASTER before the first Stop callback.
    FThornEvent* Event = *Slot;
    FThornEvent** MasterEnd = Master_ + MasterCount_;
    for (FThornEvent** Read = Slot + 1; Read != MasterEnd; ++Read)
        *(Read - 1) = *Read;
    MasterCount_ = MasterCount_ - 1;

    if (ActiveCount_ != 0)
    {
        // Retail keeps these cursors through Stop, but rereads the live end.
        FThornEvent** ActiveSlot = Active_;
        FThornEvent** Successor = ActiveSlot + 1;
        do
        {
            if (*ActiveSlot == Event)
            {
                Event->Stop(this);
                FThornEvent** ActiveEnd = Active_ + ActiveCount_;
                for (FThornEvent** Read = Successor; Read != ActiveEnd; ++Read)
                    *(Read - 1) = *Read;
                ActiveCount_ = ActiveCount_ - 1;
            }
            else
            {
                ++ActiveSlot;
                ++Successor;
            }
        } while (ActiveSlot != Active_ + ActiveCount_);
    }

    // Only the first PENDING match is erased; STOPLIST is untouched.
    for (int PendingIndex = 0; PendingIndex != PendingCount_; ++PendingIndex)
    {
        if (Pending_[PendingIndex] != Event)
            continue;
        for (int Shift = PendingIndex + 1; Shift != PendingCount_; ++Shift)
            Pending_[Shift - 1] = Pending_[Shift];
        PendingCount_ = PendingCount_ - 1;
        break;
    }
    FThornEvent::DestroyNative(Event);
    return Slot;
}

void FThornScene::FinalizeLoad(int DurationMs)
{
    // Tail of the scene load (IScriptEngine slot 4): store the duration, then
    // sort MASTER only.
    DurationMs_ = DurationMs;
    SortMasterEvents(Master_, MasterCount_);
}

int FThornScene::FindEntityByName(const char* Name) const
{
    if (Name == nullptr)
        return -1;
    for (std::map<int, FThornEntity*>::const_iterator Entry = Entities_.begin();
         Entry != Entities_.end(); ++Entry)
    {
        FThornEntity* Entity = Entry->second;
        if (Entity == nullptr)
            continue;
        const char* EntityName = Entity->Snap.Name;
        if (EntityName != nullptr && std::strcmp(EntityName, Name) == 0)
            return Entry->first;
    }
    return -1;
}

FThornEntity** FThornScene::FindEntityEntry(int Index)
{
    // FUN_06f4aa40 / FUN_06f4af00: signed lower_bound plus an equality test.
    // The returned address survives insertions; erasing the entry invalidates
    // it, as with retail's tree node.
    std::map<int, FThornEntity*>::iterator Entry = Entities_.lower_bound(Index);
    if (Entry == Entities_.end() || Index < Entry->first)
        return nullptr;
    return &Entry->second;
}

FThornEntity* FThornScene::EntityAt(int Index)
{
    FThornEntity** Entry = FindEntityEntry(Index);
    return Entry != nullptr ? *Entry : nullptr;
}

const FThornEntity* FThornScene::EntityAt(int Index) const
{
    std::map<int, FThornEntity*>::const_iterator Entry = Entities_.find(Index);
    return Entry != Entities_.end() ? Entry->second : nullptr;
}

void* FThornScene::EntityHandle(int Index)
{
    // Slot 7 enumerates signed keys in order; Index is an unsigned ordinal.
    std::map<int, FThornEntity*>::iterator Entry = Entities_.begin();
    unsigned int Seen = 0;
    const unsigned int Ordinal = static_cast<unsigned int>(Index);
    while (Seen < Ordinal && Entry != Entities_.end())
    {
        ++Entry;
        ++Seen;
    }
    if (Entry == Entities_.end())
        return reinterpret_cast<void*>(static_cast<INT_PTR>(-1));
    return reinterpret_cast<void*>(static_cast<INT_PTR>(Entry->first));
}

FThornEntitySnap* FThornScene::EntitySnap(int Index)
{
    if (!EntityExists(Index))
        return nullptr;
    return &EntityAt(Index)->Snap;
}

FThornEntitySnap* FThornScene::EntitySnapInorder(int Index)
{
    if (Index < 0)
        return nullptr;
    int Seen = 0;
    for (std::map<int, FThornEntity*>::iterator Entry = Entities_.begin();
         Entry != Entities_.end(); ++Entry)
    {
        if (Seen == Index)
            return &Entry->second->Snap;
        ++Seen;
    }
    return nullptr;
}

unsigned long FThornScene::UserPropCount(int Index) const
{
    // LAB_06f38ca0: lookup by key, entity +0x80; a miss gives 0.
    if (!EntityExists(Index))
        return 0;
    return static_cast<unsigned long>(EntityAt(Index)->UserProps->size());
}

const char* FThornScene::UserPropKey(int Index, int N) const
{
    // LAB_06f38d20: slot 31, then N in-order steps from entity +0x74.
    if (!EntityExists(Index))
        return nullptr;
    return NthSortedUserPropKey(EntityAt(Index), N);
}

GENRESULT FThornScene::GetEntityPos(int Index, Vector* OutVec3)
{
    if (!EntityExists(Index))
        return GR_GENERIC;
    // LAB_06f38950: Index >= this+0xa0 or a missing entry -> -1; else copy
    // entity +0x38 (the ApplyDesc-time pose, not the live Snap.Pos) and, with a
    // parent Csys, math +0x28 Transform through it.
    FThornEntity* Entity = EntityAt(Index);
    CopyPoseWordsForward(OutVec3, &Entity->LoadPos);
    const FThornCsys* Parent = Entity->ParentCsys;
    if (Parent != nullptr)
    {
        I3DMathEngine* Math = AcquireSceneCsysMathEngine();
        Transform ParentInput;
        Vector PositionInput;
        Vector World;
        std::memcpy(&ParentInput.Rotation, &Parent->Rotation, sizeof(ParentInput.Rotation));
        std::memcpy(&ParentInput.Translation, &Parent->Translation, sizeof(ParentInput.Translation));
        std::memcpy(&PositionInput, OutVec3, sizeof(PositionInput));
        Math->TransformXform(World, ParentInput, PositionInput);
        // All three result words are loaded before any is stored.
        unsigned int ResultWords[3];
        std::memcpy(ResultWords, &World, sizeof(ResultWords));
        std::memcpy(OutVec3, ResultWords, sizeof(ResultWords));
    }
    return GR_OK;
}

GENRESULT FThornScene::GetEntityOrient(int Index, Matrix* OutMat9)
{
    if (!EntityExists(Index))
        return GR_GENERIC;
    // LAB_06f38a80: same lookup as slot 10, then 9 dwords from entity +0x44
    // and, with a parent Csys, math +0x20 MulMatrix by its orientation.
    FThornEntity* Entity = EntityAt(Index);
    CopyPoseWordsForward(OutMat9, &Entity->LoadOrient);
    const FThornCsys* Parent = Entity->ParentCsys;
    if (Parent != nullptr)
    {
        I3DMathEngine* Math = AcquireSceneCsysMathEngine();
        Matrix ParentOrientation;
        Matrix OrientationInput;
        Matrix World;
        std::memcpy(&ParentOrientation, &Parent->Rotation, sizeof(ParentOrientation));
        std::memcpy(&OrientationInput, OutMat9, sizeof(OrientationInput));
        Math->MulMatrix(World, ParentOrientation, OrientationInput);
        float WorldWords[9];
        std::memcpy(WorldWords, &World, sizeof(WorldWords));
        CopyPoseWordsForward(&OutMat9->E[0][0], WorldWords, 9);
    }
    return GR_OK;
}

GENRESULT FThornScene::Attach(int Index, void* EngineObj)
{
    // Slot 12 (LAB_06f392a0): lookup + entity vtable +0x20. Does not AddRef
    // EngineObj. Retail: no null test at any level; every type's bind QIs
    // EngineObj first, so a null one faults. Callers use Detach (slot 13).
    FThornEntity* Entity = EntityAt(Index);
    if (Entity == nullptr)
        return GR_GENERIC;

    // Keyed on the constructed type, even if slot 2 changed the descriptor Type.
    const int EntType = Entity->DescriptorOwnerType;
    Entity->BoundControlType = EntType;

    int Result = -1;
    if (EntType == kThornEntityCompound || EntType == kThornEntityDeformable)
    {
        BindQi(EngineObj, Iids::CompoundControl, Entity->CompoundControl, Result);
        BindQi(EngineObj, Iids::IKControl, Entity->IkControl, Result);
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
        BindQi(EngineObj, Iids::SubtitleControl, Entity->SubtitleControl, Result);
    }
    else if (EntType == kThornEntityCamera || EntType == kThornEntityMonitor)
    {
        // FUN_06f41700: Geo, Camera, UserEvent, Subtitle, in this order.
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::CameraControl, Entity->CameraControl, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
        BindQi(EngineObj, Iids::SubtitleControl, Entity->SubtitleControl, Result);
    }
    else if (EntType == kThornEntityLight)
    {
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::LightControl, Entity->LightControl, Result);
        BindQi(EngineObj, Iids::D3DLightControl, Entity->D3dLightControl, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
    }
    else if (EntType == kThornEntitySound)
    {
        BindQi(EngineObj, Iids::SoundControl, Entity->SoundControl, Result);
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
        BindQi(EngineObj, Iids::SubtitleControl, Entity->SubtitleControl, Result);
    }
    else if (EntType == kThornEntityMarker || EntType == kThornEntityHardpoint)
    {
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
    }
    else if (EntType == kThornEntityScene || EntType == kThornEntitySubScene)
    {
        // LAB_06f43230.
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::LightControl, Entity->LightControl, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
        BindQi(EngineObj, Iids::ScriptControl, Entity->ScriptControl, Result);
        BindQi(EngineObj, Iids::FogControl, Entity->FogControl, Result);
        BindQi(EngineObj, Iids::ReverbControl, Entity->ReverbControl, Result);
        BindQi(EngineObj, Iids::SubtitleControl, Entity->SubtitleControl, Result);
        // A sentinel 6 axis (FUN_06f42d70) is replaced in descriptor and live blob alike.
        if (Entity->Snap.SceneBlob[6] == kThornAxisUnset)
        {
            Entity->Snap.SceneBlob[6] = kThornAxisNegZ;
            Entity->LiveSceneBlob[6] = kThornAxisNegZ;
        }
        if (Entity->Snap.SceneBlob[5] == kThornAxisUnset)
        {
            Entity->Snap.SceneBlob[5] = kThornAxisY;
            Entity->LiveSceneBlob[5] = kThornAxisY;
        }
    }
    else if (EntType == kThornEntityMotionPath)
    {
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::MotionPath, Entity->MotionPath, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
    }
    else if (EntType == kThornEntityPsys)
    {
        // FUN_06f43730.
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::PSysControl, Entity->PsysControl, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
    }
    else
    {
        BindQi(EngineObj, Iids::GeoTransformControl, Entity->GeoControl, Result);
        BindQi(EngineObj, Iids::UserEventControl, Entity->UserEventControl, Result);
    }

    Entity->bBound = (Result == 0) ? 1 : 0;
    Entity->BindState = 2;
    return (Result == 0) ? GR_OK : GR_GENERIC;
}

GENRESULT FThornScene::Detach(int Index)
{
    // Slot 13: entity vtable +0x24 unbind. Not Attach(index, NULL).
    // CAMERA FUN_06f417e0: FUN_06f416b0 (drop child monitors) then Release.
    FThornEntity* Entity = EntityAt(Index);
    if (Entity == nullptr)
        return GR_GENERIC;
    Entity->InnerUnbindControls();
    Entity->bBound = 0;
    Entity->BindState = 0;
    return GR_OK;
}


void FThornScene::PushBoundGeoFromScene(const Transform& OldInverse, bool bOrient)
{
    // FUN_06f3b530/06f3b6c0: the entity pointer is kept across its getters and
    // setters; the iterator advances only after them.
    for (std::map<int, FThornEntity*>::iterator Entry = Entities_.begin();
         Entry != Entities_.end(); ++Entry)
    {
        FThornEntity* Entity = Entry->second;
        if (Entity == nullptr || Entity->GeoControl == nullptr)
            continue;
        Vector PositionWords;
        Matrix OrientationWords;
        Entity->GeoControl->GetPosition(&PositionWords);
        // GeoControl is reloaded without a second null check; orientation is
        // read before any math.
        if (bOrient)
            Entity->GeoControl->GetOrientation(&OrientationWords);

        I3DMathEngine* Math = AcquireSceneCsysMathEngine();
        Vector Position;
        Vector PositionResult;
        std::memcpy(&Position, &PositionWords, sizeof(Position));
        Math->TransformXform(PositionResult, OldInverse, Position);
        std::memcpy(&PositionWords, &PositionResult, sizeof(PositionWords));
        Entity->InnerSetPos(&PositionWords);

        if (!bOrient)
            continue;

        // The math engine is reacquired after InnerSetPos; the orientation
        // was captured before it.
        Math = AcquireSceneCsysMathEngine();
        Matrix Orientation;
        Matrix OrientationResult;
        std::memcpy(&Orientation, &OrientationWords, sizeof(Orientation));
        Math->MulMatrix(OrientationResult, OldInverse.Rotation, Orientation);
        std::memcpy(&OrientationWords, &OrientationResult, sizeof(OrientationWords));
        Entity->InnerSetOrient(&OrientationWords);
    }
}

GENRESULT FThornScene::UserProp(void* Handle, const char* Key, char** Out)
{
    const int Index = static_cast<int>(reinterpret_cast<INT_PTR>(Handle));
    if (!EntityExists(Index))
        return GR_GENERIC;
    FThornUserProps::iterator Prop;
    {
        // The key is built only after the entity checks.
        const std::string KeyOwner(Key, std::strlen(Key));
        Prop = EntityAt(Index)->UserProps->find(KeyOwner);
    }
    // Retail destroys the temporary key before rereading the entity.
    if (Prop == EntityAt(Index)->UserProps->end())
        return GR_GENERIC;
    *Out = Prop->second.data();
    return GR_OK;
}

GENRESULT FThornScene::SetUserProp(int Index, const char* Key, const char* Value)
{
    if (!EntityExists(Index))
        return GR_GENERIC;
    FThornUserProps::iterator Prop;
    {
        const std::string KeyOwner(Key, std::strlen(Key));
        Prop = EntityAt(Index)->UserProps->find(KeyOwner);
    }
    if (Prop != EntityAt(Index)->UserProps->end())
    {
        Prop->second.assign(Value, std::strlen(Value));
        return GR_OK;
    }
    // Value string, key string, pair copy, then a unique insert.
    const std::string ValueOwner(Value, std::strlen(Value));
    const std::string KeyOwner(Key, std::strlen(Key));
    const std::pair<std::string, std::string> Property(KeyOwner, ValueOwner);
    EntityAt(Index)->UserProps->insert(Property);
    return GR_OK;
}

GENRESULT FThornScene::AddEntityFromDesc(void* Desc, int* OutIndex)
{
    // LAB_06f3a3f0: write -1, construct, bind axes, insert, then write the
    // index and increment the count.
    *OutIndex = -1;
    const FThornEntitySnap* Snap = static_cast<const FThornEntitySnap*>(Desc);
    const int Type = Snap->Type;
    if (Type < kThornEntityCompound || Type > kThornEntityPsys || Type == kThornEntityDeleted)
        return GR_GENERIC;
    // Throwing new; retail's VC6 operator new could return null and then crash.
    FThornEntity* Entity = new FThornEntity(Type, Snap, this);
    // Frame list append after construction, before bindings and map insert.
    RegisterFrameEntity(Entity);
    BindEntitySceneAxes(Entity);
    // Unique signed-key insert; on a collision the old entity stays and the
    // new one leaks, as in retail.
    Entities_.insert(std::make_pair(EntityCount_, Entity));
    *OutIndex = EntityCount_;
    EntityCount_ = static_cast<int>(static_cast<unsigned int>(EntityCount_) + 1u);
    if (PlaybackState_ == 0)
        PlaybackState_ = kThornPlaybackLoaded;
    return GR_OK;
}

GENRESULT FThornScene::RemoveEntityAt(int Index)
{
    // FUN_06f3a7e0: erase events that reference the entity, destroy it, erase
    // the map entry. EntityCount_ is not decremented.
    if (!EntityExists(Index))
        return GR_GENERIC;
    // The node found here is kept through all event/unbind callbacks.
    std::map<int, FThornEntity*>::iterator Entry = Entities_.find(Index);
    if (MasterCount_ != 0)
    {
        FThornEvent** EventSlot = Master_;
        do
        {
            FThornEvent* Event = *EventSlot;
            if (Event->PrimaryIndex == Index || Event->SecondaryIndex == Index)
                EventSlot = EraseMasterEventAt(EventSlot);
            else
                ++EventSlot;
        } while (EventSlot != Master_ + MasterCount_);
    }
    std::list<FThornEntity*>::iterator FrameIt = FrameEntities_->begin();
    while (FrameIt != FrameEntities_->end())
    {
        if (*FrameIt == Entry->second)
            FrameIt = FrameEntities_->erase(FrameIt);
        else
            ++FrameIt;
    }
    // Entity vtable +0x24 unbind before the destructor and map erase.
    Entry->second->InnerUnbindControls();
    DestroyEntity(Entry->second);
    Entities_.erase(Entry);
    return GR_OK;
}

GENRESULT FThornScene::UpdateEntityFromDesc(int Index, void* Desc)
{
    // LAB_06f38bd0: lookup, then entity vtable +0x08 (apply desc).
    if (!EntityExists(Index))
        return GR_GENERIC;
    ApplyEntitySnap(EntityAt(Index), static_cast<const FThornEntitySnap*>(Desc));
    return GR_OK;
}

GENRESULT FThornScene::AddEventFromDesc(const void* Desc, int* OutId)
{
    // LAB_06f39b50: *OutId = -1; the primary must exist; the secondary too,
    // unless it is < 0 and the type allows that.
    *OutId = -1;
    const int Primary = ReadEventWord(Desc, 7);
    if (!EntityExists(Primary))
        return GR_GENERIC;
    const int Secondary = ReadEventWord(Desc, 8);
    if (Secondary < 0)
    {
        if (!EventAllowsMissingSecondary(ReadEventWord(Desc, 0)))
            return GR_GENERIC;
    }
    else if (!EntityExists(Secondary))
        return GR_GENERIC;

    // The type is reread after validation. An unknown type returns success
    // with *OutId still -1.
    const int Type = ReadEventWord(Desc, 0);
    if (Type < kThornEventTypeMin || Type > kThornEventTypeMax)
        return GR_OK;
    FThornEvent* Event = new FThornEvent(Type, Desc);

    BindEventSceneAxes(Event);
    // Insert after equal start times (unsigned compare).
    int Pos = 0;
    const unsigned int StartKey = static_cast<unsigned int>(Event->StartTimeMs);
    while (Pos < MasterCount_ &&
           static_cast<unsigned int>(Master_[Pos]->StartTimeMs) <= StartKey)
        ++Pos;

    // As in retail, a failed grow leaks the event.
    if (MasterCount_ == MasterCap_)
    {
        // Grow by max(size, 1), no minimum capacity.
        const unsigned int Count = Master_ != nullptr ? static_cast<unsigned int>(MasterCount_) : 0u;
        const unsigned int Growth = Count > 1u ? Count : 1u;
        const unsigned int CapacityBits = Count + Growth;
        const int NewCapacity = static_cast<int>(CapacityBits);
        const unsigned int AllocationCount = NewCapacity < 0 ? 0u : CapacityBits;
        FThornEvent** NewMaster = reinterpret_cast<FThornEvent**>(
            new unsigned char[AllocationCount * static_cast<unsigned int>(sizeof(FThornEvent*))]);
        for (int Index = 0; Index < Pos; ++Index)
            NewMaster[Index] = Master_[Index];
        NewMaster[Pos] = Event;
        for (int Index = Pos; Index < MasterCount_; ++Index)
            NewMaster[Index + 1] = Master_[Index];
        // Free, then capacity, end and begin, in retail's order.
        delete[] reinterpret_cast<unsigned char*>(Master_);
        MasterCap_ = NewCapacity;
        MasterCount_ = static_cast<int>((Master_ != nullptr ? static_cast<unsigned int>(MasterCount_) : 0u) + 1u);
        Master_ = NewMaster;
    }
    else
    {
        for (int Index = MasterCount_; Index > Pos; --Index)
            Master_[Index] = Master_[Index - 1];
        Master_[Pos] = Event;
        MasterCount_ = static_cast<int>(static_cast<unsigned int>(MasterCount_) + 1u);
    }
    *OutId = Event->UniqueId;
    return GR_OK;
}

GENRESULT FThornScene::RemoveEventById(int Id)
{
    // LAB_06f3a330: linear search on event +0xc, then FUN_06f3a240 erase.
    for (int Index = 0; Index < MasterCount_; ++Index)
    {
        FThornEvent* Event = Master_[Index];
        if (Event->UniqueId != Id)
            continue;
        EraseMasterEventAt(Master_ + Index);
        return GR_OK;
    }
    return GR_GENERIC;
}

void* FThornScene::EventDescByIndex(int Index)
{
    if (Index < 0 || Index >= MasterCount_)
        return nullptr;
    FThornEvent* Event = Master_[Index];
    return Event->GetDesc();
}

void* FThornScene::EventDescById(int Id)
{
    for (int Index = 0; Index < MasterCount_; ++Index)
    {
        if (Master_[Index]->UniqueId == Id)
            return Master_[Index]->GetDesc();
    }
    return nullptr;
}

bool FThornScene::HasEventType(int Type) const
{
    for (int Index = 0; Index < MasterCount_; ++Index)
    {
        if (Master_[Index]->Type == Type)
            return true;
    }
    return false;
}

int FThornScene::CompareEventStart(const void* Left, const void* Right)
{
    const FThornEvent* EventLeft = *reinterpret_cast<FThornEvent* const*>(Left);
    const FThornEvent* EventRight = *reinterpret_cast<FThornEvent* const*>(Right);
    if (EventLeft->StartTimeMs < EventRight->StartTimeMs)
        return -1;
    if (EventLeft->StartTimeMs > EventRight->StartTimeMs)
        return 1;
    return 0;
}

void FThornScene::RebuildPending()
{
    // Clear PENDING, then copy MASTER into it unsorted.
    PendingCount_ = 0;
    PendingBegin_ = 0;
    const int SourceCount = Master_ != nullptr ? MasterCount_ : 0;
    const int Capacity = Pending_ != nullptr ? PendingCap_ : 0;
    if (static_cast<unsigned int>(SourceCount) > static_cast<unsigned int>(Capacity))
    {
        // Retail releases old storage before rereading the allocation count.
        delete[] Pending_;
        const int LiveCount = Master_ != nullptr ? MasterCount_ : 0;
        const unsigned int AllocationCount = LiveCount < 0 ? 0u : static_cast<unsigned int>(LiveCount);
        Pending_ = new FThornEvent*[AllocationCount];
        FThornEvent** Read = Master_;
        FThornEvent** End = MasterCount_ == 0 ? Master_ : Master_ + MasterCount_;
        FThornEvent** Write = Pending_;
        for (; Read != End; ++Read, ++Write)
            *Write = *Read;
        PendingCount_ = static_cast<int>(Write - Pending_);
        PendingCap_ = PendingCount_;
        return;
    }
    FThornEvent** Read = Master_;
    FThornEvent** End = MasterCount_ == 0 ? Master_ : Master_ + MasterCount_;
    FThornEvent** Write = Pending_;
    for (; Read != End; ++Read, ++Write)
        *Write = *Read;
    PendingCount_ = Master_ != nullptr ? MasterCount_ : 0;
}

void FThornScene::StopAll()
{
    // STOPLIST is cleared before any Stop callback.
    StopTimes_->clear();
    if (ActiveCount_ == 0)
        return;
    FThornEvent** ActiveBegin = Active_;
    FThornEvent** Successor = ActiveBegin + 1;
    do
    {
        // Begin is kept; the end is reread after each Stop. As in retail, a
        // Stop that reallocates or clears ACTIVE invalidates these cursors.
        (*ActiveBegin)->Stop(this);
        FThornEvent** ActiveEnd = Active_ + ActiveCount_;
        for (FThornEvent** Read = Successor; Read != ActiveEnd; ++Read)
            *(Read - 1) = *Read;
        ActiveCount_ = ActiveCount_ - 1;
    } while (ActiveBegin != Active_ + ActiveCount_);
}

void FThornScene::CompactPendingFrom(FThornEvent** SelectedBegin, FThornEvent** SelectedEnd)
{
    // The end is read after the callbacks.
    FThornEvent** LiveEnd = Pending_ + PendingCount_;
    FThornEvent** Write = SelectedBegin;
    for (FThornEvent** Read = SelectedEnd; Read != LiveEnd; ++Read)
        *Write++ = *Read;
    PendingCount_ = static_cast<int>(Write - Pending_);
}

void FThornScene::DrainTimedStops(const int* TimeMs, bool bBeforeStartTime,
                                 std::set<int>* UpdatedTimes)
{
    std::list<float>::iterator Stop = StopTimes_->begin();
    if (bBeforeStartTime)
    {
        // The event's unsigned start is reread on each iteration.
        while (Stop != StopTimes_->end())
        {
            if (!(static_cast<double>(*Stop) <
                  static_cast<double>(static_cast<unsigned int>(*TimeMs))))
                break;
            UpdateActive(static_cast<int>(static_cast<unsigned int>(
                static_cast<long long>(*Stop))));
            // The same node is read again after the callbacks.
            UpdatedTimes->insert(static_cast<int>(static_cast<unsigned int>(
                static_cast<long long>(*Stop))));
            Stop = StopTimes_->erase(Stop);
        }
    }
    else if (Stop != StopTimes_->end())
    {
        // Tick rounds its signed clock to float once before draining.
        const float RoundedTime = static_cast<float>(*TimeMs);
        do
        {
            if (!(*Stop < RoundedTime))
                break;
            UpdateActive(static_cast<int>(static_cast<unsigned int>(
                static_cast<long long>(*Stop))));
            // The node is erased only after UpdateActive.
            Stop = StopTimes_->erase(Stop);
        } while (Stop != StopTimes_->end());
    }
}

void FThornScene::DispatchWindow(int OldTime, int NewTime)
{
    // FUN_06f3a960: selects an inclusive unsigned start-time window; the
    // prefix before it is not erased.
    int TakeFrom = 0;
    while (TakeFrom < PendingCount_ &&
           static_cast<unsigned int>(Pending_[TakeFrom]->StartTimeMs) <
               static_cast<unsigned int>(OldTime))
        ++TakeFrom;
    if (TakeFrom >= PendingCount_ ||
        static_cast<unsigned int>(Pending_[TakeFrom]->StartTimeMs) >
            static_cast<unsigned int>(NewTime))
        return;
    int TakeTo = TakeFrom;
    while (TakeTo < PendingCount_ &&
           static_cast<unsigned int>(Pending_[TakeTo]->StartTimeMs) <=
               static_cast<unsigned int>(NewTime))
        ++TakeTo;
    FThornEvent** SelectedBegin = Pending_ + TakeFrom;
    FThornEvent** SelectedEnd = Pending_ + TakeTo;
    {
        // FUN_06f3af50: the set records start times already updated.
        std::set<int> UpdatedTimes;
        for (FThornEvent** PendingSlot = SelectedBegin; PendingSlot != SelectedEnd; ++PendingSlot)
        {
            // Retail looks the primary up with map operator[] (FUN_06f3ba50), so a missing
            // primary leaves a null entry in the registry; the port only looks it up. Either way
            // the event is skipped.
            const int PrimaryId = (*PendingSlot)->PrimaryIndex;
            const std::map<int, FThornEntity*>::iterator Primary = Entities_.find(PrimaryId);
            if (Primary == Entities_.end() || Primary->second == nullptr)
                continue;
            FThornEvent* Event = *PendingSlot;

            DrainTimedStops(&Event->StartTimeMs, true, &UpdatedTimes);
            if (UpdatedTimes.find(Event->StartTimeMs) == UpdatedTimes.end())
            {
                UpdateActive(Event->StartTimeMs);
                UpdatedTimes.insert(Event->StartTimeMs);
            }

            // Retail rejects types outside 1..19 here, before Start. Type is
            // reloaded from the slot after UpdateActive, but Start gets the
            // event read earlier.
            const int CurrentType = (*PendingSlot)->Type;
            if (CurrentType < kThornEventTypeMin || CurrentType > kThornEventTypeMax)
            {
                char Diagnostic[128];
                std::sprintf(Diagnostic,
                    "Start attempted on event with unknown event type %d.\n", CurrentType);
                FDUMP(kFdumpWarning, "%s(%d) : WARNING:General:%s",
                    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\THORN\\Thorn.cpp",
                    0x5cf, Diagnostic);
            }
            else
            {
                const unsigned char Ok = Event->Start(this, ClockAfterDt_);
                if (Ok != 0)
                {
                    // Into ACTIVE before EndTime is read.
                    AppendActiveGroupEvent(Event);
                    if (Event->EndTimeMs >= 0)
                    {
                        const float StopTime = static_cast<float>(Event->EndTimeMs);
                        std::list<float>::iterator Stop = StopTimes_->begin();
                        while (Stop != StopTimes_->end())
                        {
                            // Erase only on ordered equality.
                            if (*Stop == StopTime)
                                Stop = StopTimes_->erase(Stop);
                            else
                                ++Stop;
                        }
                        StopTimes_->push_back(static_cast<float>(Event->EndTimeMs));
                        StopTimes_->sort();
                    }
                }
            }
            // Rebuilt after every event with a live primary, even a failed Start.
            RebuildActiveGroups();
        }
    }
    CompactPendingFrom(SelectedBegin, SelectedEnd);
}

void FThornScene::AppendActiveGroupEvent(FThornEvent* Event)
{
    // Append to ACTIVE (inlined vector insert).
    if (ActiveCap_ - ActiveCount_ >= 1)
    {
        Active_[ActiveCount_] = Event;
        ++ActiveCount_;
        return;
    }

    FThornEvent** Position = ActiveCount_ == 0 ? Active_ : Active_ + ActiveCount_;
    const int Growth = Active_ != nullptr && static_cast<unsigned int>(ActiveCount_) > 1
                           ? ActiveCount_ : 1;
    const int Capacity = static_cast<int>(static_cast<unsigned int>(ActiveCount_) +
                                         static_cast<unsigned int>(Growth));
    const unsigned int AllocationCount = Capacity < 0 ? 0 : static_cast<unsigned int>(Capacity);
    std::unique_ptr<FThornEvent*[]> Storage(new FThornEvent*[AllocationCount]);
    FThornEvent** Write = Storage.get();
    // The old begin is read after the allocation; Position was saved before it.
    for (FThornEvent** Read = Active_; Read != Position; ++Read)
        *Write++ = *Read;
    *Write++ = Event;
    FThornEvent** End = ActiveCount_ == 0 ? Active_ : Active_ + ActiveCount_;
    for (FThornEvent** Read = Position; Read != End; ++Read)
        *Write++ = *Read;
    delete[] Active_;
    ActiveCap_ = Capacity;
    ++ActiveCount_;
    Active_ = Storage.release();
}

void FThornScene::EmitActiveGroup(std::map<int, FActiveGroup>& Groups,
                                 std::map<int, FActiveGroup>::iterator Group)
{
    // Visited is per group and set before sorting.
    if (Group->second.bVisited)
        return;
    std::vector<FThornEvent*>& Events = Group->second.Events;
    FThornEvent** Begin = Events.data();
    FThornEvent** End = Events.empty() ? Begin : Begin + Events.size();
    Group->second.bVisited = true;
    if (Events.size() <= 16)
        SortActiveEventTypes(Begin, End);
    else
    {
        PartitionActiveEventTypes(Begin, End);
        SortActiveEventTypes(Begin, Begin + 16);
        for (FThornEvent** Slot = Begin + 16; Slot != End; ++Slot)
            InsertActiveEventType(Slot, *Slot);
    }

    // Groups an event depends on (its secondary) are emitted first.
    FThornEvent** Slot = Events.data();
    while (Slot != (Events.empty() ? Events.data() : Events.data() + Events.size()))
    {
        FThornEvent* Event = *Slot;
        if (Event->SecondaryIndex != -1)
        {
            std::map<int, FActiveGroup>::iterator Dependency =
                Groups.lower_bound(Event->SecondaryIndex);
            if (Dependency != Groups.end() && Event->SecondaryIndex >= Dependency->first)
                EmitActiveGroup(Groups, Dependency);
        }
        AppendActiveGroupEvent(Event);
        ++Slot;
    }
}

void FThornScene::RebuildActiveGroups()
{
    // FUN_06f3aa00: ACTIVE regrouped by primary, emitted in dependency order.
    std::map<int, FActiveGroup> Groups;
    FThornEvent** Slot = Active_;
    while (Slot != (ActiveCount_ == 0 ? Active_ : Active_ + ActiveCount_))
    {
        FThornEvent* Event = *Slot;
        const int Primary = Event->PrimaryIndex;
        const std::pair<std::map<int, FActiveGroup>::iterator, bool> Registration =
            Groups.insert(std::make_pair(Primary, FActiveGroup()));
        if (Registration.second)
            Registration.first->second.bVisited = false;
        Registration.first->second.Events.push_back(Event);
        ++Slot;
    }
    // ACTIVE is cleared only after all groups are collected.
    ActiveCount_ = 0;
    for (std::map<int, FActiveGroup>::iterator Group = Groups.begin();
         Group != Groups.end(); ++Group)
        EmitActiveGroup(Groups, Group);
}

void FThornScene::FrameUpdateEntities(int TimeMs)
{
    // FUN_06f3b330: by entity type, 1|2 compound +0x18, 10 IScriptControl +0x10,
    // 0xd psys +0x14, with dt = time - clock; then clock = time. The next node
    // is read after each callback, so appends stay visible.
    std::list<FThornEntity*>::iterator FrameIt = FrameEntities_->begin();
    while (FrameIt != FrameEntities_->end())
    {
        FThornEntity* Entity = *FrameIt;
        const int Type = Entity->Snap.Type;
        if ((Type == kThornEntityCompound || Type == kThornEntityDeformable) &&
            Entity->CompoundControl != nullptr)
            Entity->CompoundControl->AdvanceTime(static_cast<int>(static_cast<unsigned int>(TimeMs) -
                            static_cast<unsigned int>(ClockMs_)));
        else if (Type == kThornEntitySubScene && Entity->ScriptControl != nullptr)
            Entity->ScriptControl->Tick(static_cast<int>(static_cast<unsigned int>(TimeMs) -
                            static_cast<unsigned int>(ClockMs_)));
        else if (Type == kThornEntityPsys && Entity->PsysControl != nullptr)
            Entity->PsysControl->Tick(static_cast<int>(static_cast<unsigned int>(TimeMs) -
                            static_cast<unsigned int>(ClockMs_)));
        ++FrameIt;
    }
    ClockMs_ = TimeMs;
}

void FThornScene::UpdateActive(int TimeMs)
{
    FrameUpdateEntities(TimeMs);
    if (ActiveCount_ == 0)
        return;

    FThornEvent** ActiveSlot = Active_;
    FThornEvent** Successor = ActiveSlot + 1;
    do
    {
        if ((*ActiveSlot)->StillRunning(TimeMs, this) != 0)
        {
            ++ActiveSlot;
            ++Successor;
        }
        else
        {
            // The slot is reread after StillRunning.
            (*ActiveSlot)->Stop(this);
            FThornEvent** ActiveEnd = Active_ + ActiveCount_;
            for (FThornEvent** Read = Successor; Read != ActiveEnd; ++Read)
                *(Read - 1) = *Read;
            ActiveCount_ = ActiveCount_ - 1;
        }
    } while (ActiveSlot != Active_ + ActiveCount_);
}

GENRESULT FThornScene::StartPlayback(int Arg)
{
    // LAB_06f39460: switch on state 2..7.
    const int State = PlaybackState_;
    if (State == kThornPlaybackLoaded || State == kThornPlaybackReset ||
        State == kThornPlaybackDone)
    {
        ClockMs_ = 0;
        RebuildPending();
    }
    else if (State == kThornPlaybackLoop)
    {
        RebuildPending();
    }
    else if (State == kThornPlaybackPaused)
    {
        PlaybackState_ = kThornPlaybackPlay;
        Tick(Arg);
        return GR_OK;
    }

    if (bLoop_ != 0)
    {
        const int Delta = static_cast<int>(static_cast<unsigned int>(Arg) -
                                           static_cast<unsigned int>(LoopCarryMs_));
        PlaybackState_ = kThornPlaybackLoop;
        Tick(Delta);
        return GR_OK;
    }
    PlaybackState_ = kThornPlaybackPlay;
    Tick(Arg);
    return GR_OK;
}

GENRESULT FThornScene::StopPlayback()
{
    ClockMs_ = 0;
    PendingCount_ = 0;
    PendingBegin_ = 0;
    RebuildPending();
    if (PlaybackState_ == kThornPlaybackLoop)
        LoopCarryMs_ = 0;
    StopAll();
    PlaybackState_ = kThornPlaybackReset;
    return GR_OK;
}

GENRESULT FThornScene::PausePlayback()
{
    // LAB_06f397f0: state (+0x2c) 6 or 7 -> 5 and 0; else -1. No Stop, clock
    // untouched; slot 26 still ticks state 5.
    if (PlaybackState_ == kThornPlaybackPlay || PlaybackState_ == kThornPlaybackLoop)
    {
        PlaybackState_ = kThornPlaybackPaused;
        return GR_OK;
    }
    return GR_GENERIC;
}

GENRESULT FThornScene::Tick(int DtMs)
{
    const int OldTime = ClockMs_;
    int NewTime = static_cast<int>(static_cast<unsigned int>(OldTime) +
                                   static_cast<unsigned int>(DtMs));

    if (DtMs < 0)
    {
        if (NewTime < 0)
            NewTime = 0;
        StopAll();
        ClockMs_ = 0;
        RebuildPending();
    }
    // The clock is read after the reset; ClockAfterDt_ is set even when the
    // unsigned backwards test exits.
    const int WindowOld = ClockMs_;
    ClockAfterDt_ = NewTime;
    if (static_cast<unsigned int>(NewTime) < static_cast<unsigned int>(WindowOld))
    {
        return GR_OK;
    }

    const int State = PlaybackState_;
    if (State != kThornPlaybackPaused && State != kThornPlaybackPlay &&
        State != kThornPlaybackLoop)
        return GR_OK;

    DispatchWindow(WindowOld, NewTime);

    DrainTimedStops(&NewTime, false, nullptr);

    UpdateActive(NewTime);

    if (ClockMs_ != 0)
        FrameUpdateEntities(ClockMs_);

    if (static_cast<unsigned int>(NewTime) > static_cast<unsigned int>(DurationMs_))
    {
        if (bLoop_ != 0)
        {
            StopPlayback();
            const int Carry = ClockMs_;
            LoopCarryMs_ = Carry;
            StartPlayback(Carry);
            return GR_OK;
        }
        StopAll();
        PlaybackState_ = kThornPlaybackDone;
    }
    return GR_OK;
}


// FUN_06f27bf0. Retail's table (DAT_06f5e1e8) lists entries 6..12 in an order that does not
// follow the kThornType* numbers (6 START_SPATIAL_PROPERTY_ANIM, 7 START_IK, 8 START_PATH_MOTION,
// 9 ATTACH_ENTITY, 10 CONNECT_ENTITY, 11 START_MOTION, 12 USER), so those types logged the wrong
// name; the port's table follows the numbers.
const char* ThornEventTypeDebugName(unsigned int Type)
{
    static const char* const Names[] = {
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
    if (Type >= 20)
        return "<out of range>";
    return Names[Type];
}

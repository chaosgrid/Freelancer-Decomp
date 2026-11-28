// Fuses: Fuse and FuseAction (lifetime, timed actions with per sub-object triggers, burn and
// unburn) and FuseDB, which remembers the fuse INI paths.
//
// The petal and weapon modifier databases that used to share this file are in common_petaldb.cpp
// and common_weaponmoddb.cpp.
//
// Retail: Common.dll, the Fuse classes.

#include "common_fuses.h"

#include "common_ini.h"
#include "common_misc.h" // GetFileSysPath
#include "DALib.h"
#include "Core/common_dacom_stricmp.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

namespace
{
    // FuseAction's "no range" AtTEnd and Fuse's default lifetime.
    float const kMinusOne = -1.0f;
    // .rdata:063997d0 = 2^-15, the rand() scale in FuseAction::Randomize.
    float const kRandScale = 3.0517578125e-05f;
}

// ?m_FuseINIFiles@FuseDB@@1V?$list@U?$TString@$0BAE@@@...@std@@A (.data:063fc4c4; its
// dynamic initializer at .text:062be350 allocates the list head and registers the dtor).
std::list<TString<260>> FuseDB::m_FuseINIFiles;

void __cdecl FuseDB::AddFuseINIFile(char const* Path)
{
    // .text:062be260. Nothing is opened or parsed here: the consumer modules read these files
    // themselves (freelancer.exe FUN_0052a7a0, Server.dll FUN_06cfd4b0).
    TString<260> Stored;
    Stored = Path;
    m_FuseINIFiles.push_back(Stored);
}

void __cdecl FuseDB::Shutdown()
{
    // .text:062be310
    m_FuseINIFiles.clear();
}

// ---------------------------------------------------------------------------
// FuseAction -- Common.dll .text:062bd3d0-062bd790 / 062bee90-062bef64.
// ---------------------------------------------------------------------------

FuseAction::FuseAction()
    : AtT(kMinusOne)
    , AtTEnd(kMinusOne)
    , RefCount(0)
    , bTriggered(false)
{
    // .text:062bd3d0
}

FuseAction::FuseAction(FuseAction const& Other)
    : AtT(Other.AtT)
    , AtTEnd(Other.AtTEnd)
    , RefCount(Other.RefCount)
    , bTriggered(Other.bTriggered)
    , TriggeredSubObjs(Other.TriggeredSubObjs)
{
    // .text:062bd460
}

FuseAction::~FuseAction()
{
    // .text:062bd400
}

FuseAction& FuseAction::operator=(FuseAction const& Other)
{
    // .text:062bd4e0: scalars unconditionally, the vector only when it is a different object.
    AtT = Other.AtT;
    AtTEnd = Other.AtTEnd;
    RefCount = Other.RefCount;
    bTriggered = Other.bTriggered;
    if (&TriggeredSubObjs != &Other.TriggeredSubObjs)
        TriggeredSubObjs = Other.TriggeredSubObjs;
    return *this;
}

int FuseAction::Load()
{
    // .text:062bee90
    RefCount = RefCount + 1;
    return RefCount;
}

int FuseAction::UnLoad()
{
    // .text:062beea0
    RefCount = RefCount - 1;
    return RefCount;
}

bool FuseAction::IsTriggered() const
{
    // .text:06286e60 (ICF-shared with CEquip::IsActive).
    return bTriggered;
}

bool FuseAction::IsTriggered(unsigned short SubObjId) const
{
    // .text:062bd6f0
    if (!bTriggered)
        return false;
    std::vector<unsigned short>::const_iterator It =
        std::find(TriggeredSubObjs.begin(), TriggeredSubObjs.end(), SubObjId);
    return It != TriggeredSubObjs.end();
}

void FuseAction::Trigger(unsigned SourceId, unsigned short SubObjId)
{
    // .text:062bd730. The source id is not used by the base class. The second find retail runs
    // after the insert has no side effect.
    (void)SourceId;
    bTriggered = true;
    std::vector<unsigned short>::iterator It =
        std::find(TriggeredSubObjs.begin(), TriggeredSubObjs.end(), SubObjId);
    if (It == TriggeredSubObjs.end())
        TriggeredSubObjs.insert(TriggeredSubObjs.end(), 1, SubObjId);
}

void FuseAction::UnTrigger(unsigned short SubObjId)
{
    // .text:062bd790. The flag at +0x10 is left alone.
    std::vector<unsigned short>::iterator It =
        std::find(TriggeredSubObjs.begin(), TriggeredSubObjs.end(), SubObjId);
    if (It != TriggeredSubObjs.end())
        TriggeredSubObjs.erase(It);
}

bool FuseAction::ShouldRandomize() const
{
    // .text:062bd430: a bit-pattern compare with -1.0f.
    return AtTEnd != kMinusOne;
}

float FuseAction::Randomize()
{
    // .text:062bef20. Unrounded until the final store.
    float const Begin = AtT;
    float const End = AtTEnd;
    int const Roll = rand();
    AtTEnd = kMinusOne;
    double const Scaled = (double)Roll * kRandScale;
    double const Span = (double)End - Begin;
    AtT = (float)(Scaled * Span + Begin);
    return AtT;
}

float FuseAction::GetTriggerTime() const
{
    // .text:062bd450
    return AtT;
}

void FuseAction::CopyArchProperties(FuseAction const& Other)
{
    // .text:062beeb0: copies the archetype part only -- +0x04 AtT and +0x08 AtTEnd.
    AtT = Other.AtT;
    AtTEnd = Other.AtTEnd;
}

bool FuseAction::ReadFuseActionValue(INI_Reader& Reader)
{
    // .text:062beed0: consumes only "at_t"; a non-empty value 1 makes it a random range.
    // Anything else -> false so the subclass handles it.
    if (!Reader.is_value("at_t"))
        return false;
    AtT = Reader.get_value_float(0);
    if (!Reader.is_value_empty(1))
        AtTEnd = Reader.get_value_float(1);
    return true;
}

// ---------------------------------------------------------------------------
// Fuse -- Common.dll .text:062bd020-062be255.
// ---------------------------------------------------------------------------

Fuse::Fuse(ID_String const& NicknameIn, float LifetimeIn)
    : Nickname(NicknameIn)
    , LifetimeSec(LifetimeIn)
    , bDeathFuse(false)
    , bNeedsRandomize(false)
{
    // .text:062bd020
}

Fuse::Fuse(Fuse const& Other)
    : Nickname(Other.Nickname)
    , LifetimeSec(Other.LifetimeSec)
    , bDeathFuse(Other.bDeathFuse)
    , bNeedsRandomize(Other.bNeedsRandomize)
{
    // .text:062bd960. Ignitions are never copied. Retail's inlined FreeActions over the fresh
    // tree does nothing. Every action is cloned (no null check) and inserted under Other's key,
    // not the clone's trigger time.
    for (std::multimap<float, FuseAction*>::const_iterator It = Other.Actions.begin();
         It != Other.Actions.end(); ++It)
    {
        FuseAction* Clone = It->second->Clone();
        Actions.insert(std::pair<float const, FuseAction*>(It->first, Clone));
    }
}

Fuse::~Fuse()
{
    // .text:062bd7e0
    for (std::multimap<float, FuseAction*>::iterator It = Actions.begin(); It != Actions.end();
         ++It)
    {
        if (It->second != nullptr)
            delete It->second;
    }
    Actions.clear();
    Burns.clear();
}

Fuse& Fuse::operator=(Fuse const& Other)
{
    // .text:062bd100, the compiler's memberwise assignment: the FuseAction pointers are shared,
    // not cloned (FUN_062be950).
    Nickname = Other.Nickname;
    LifetimeSec = Other.LifetimeSec;
    bDeathFuse = Other.bDeathFuse;
    if (&Actions != &Other.Actions)
        Actions = Other.Actions;
    bNeedsRandomize = Other.bNeedsRandomize;
    if (&Burns != &Other.Burns)
        Burns = Other.Burns;
    return *this;
}

void Fuse::FreeActions()
{
    // .text:062bdb80
    for (std::multimap<float, FuseAction*>::iterator It = Actions.begin(); It != Actions.end();
         ++It)
    {
        if (It->second != nullptr)
            delete It->second;
    }
    Actions.clear();
}

bool Fuse::ReadFuseValues(INI_Reader& Reader)
{
    // .text:062bdc50 (FreeActions through the vftable). Always true; +0x24 and the burn list
    // are not touched.
    FreeActions();
    Nickname.clear();
    LifetimeSec = kMinusOne;
    bDeathFuse = false;
    while (Reader.read_value())
    {
        if (Reader.is_value("name"))
            Nickname.Id = CreateID(Reader.get_value_string());
        else if (Reader.is_value("lifetime"))
            LifetimeSec = Reader.get_value_float(0);
        else if (Reader.is_value("death_fuse"))
            bDeathFuse = Reader.get_value_bool(0);
    }
    return true;
}

bool Fuse::IsBurning() const
{
    // .text:062bd0f0
    return !Burns.empty();
}

bool Fuse::IsSpent() const
{
    // .text:062bdcf0: true for the first burn whose window is fully open (NaN fails).
    for (std::list<FFuseBurn>::const_iterator It = Burns.begin(); It != Burns.end(); ++It)
    {
        if (It->Lower <= 0.0f && It->Upper >= 1.0f)
            return true;
    }
    return false;
}

bool Fuse::IsSpentAt(float T) const
{
    // .text:062bdd30: false for T outside [0, 1] or NaN; then true for the first burn whose
    // window holds T.
    if (!(T >= 0.0f))
        return false;
    if (!(T <= 1.0f))
        return false;
    for (std::list<FFuseBurn>::const_iterator It = Burns.begin(); It != Burns.end(); ++It)
    {
        if (It->Lower <= T && T <= It->Upper)
            return true;
    }
    return false;
}

bool Fuse::IgniteAt(unsigned SourceId, unsigned short SubObjId, float AtTIn)
{
    // .text:062bdd90: an existing burn with the same sub-object and ignition time refuses.
    for (std::list<FFuseBurn>::const_iterator It = Burns.begin(); It != Burns.end(); ++It)
    {
        if (It->SubObjId == SubObjId && It->IgniteT == AtTIn)
            return false;
    }
    FFuseBurn NewBurn;
    NewBurn.SourceId = SourceId;
    NewBurn.SubObjId = SubObjId;
    NewBurn.IgniteT = AtTIn;
    NewBurn.Lower = AtTIn;
    NewBurn.Upper = AtTIn;
    Burns.push_back(NewBurn);
    return true;
}

void Fuse::Burn(float Dt)
{
    // .text:062bde40. Step is rounded to float. The first pass widens every window, clamped to
    // [0, 1] (unrounded compares). The second triggers every action keyed in [Lower, Upper]
    // (FUN_062becd0 / FUN_062bed30) not yet triggered for the burn's sub-object.
    if (Burns.empty())
        return;
    float const Step = (float)((double)Dt / LifetimeSec);

    for (std::list<FFuseBurn>::iterator It = Burns.begin(); It != Burns.end(); ++It)
    {
        double const LowerX = (double)It->Lower - Step;
        It->Lower = (LowerX < 0.0) ? 0.0f : (float)LowerX;
        double const UpperX = (double)Step + It->Upper;
        It->Upper = (UpperX > 1.0) ? 1.0f : (float)UpperX;
    }

    for (std::list<FFuseBurn>::iterator It = Burns.begin(); It != Burns.end(); ++It)
    {
        std::multimap<float, FuseAction*>::iterator First = Actions.lower_bound(It->Lower);
        std::multimap<float, FuseAction*>::iterator Last = Actions.upper_bound(It->Upper);
        for (std::multimap<float, FuseAction*>::iterator ActionIt = First; ActionIt != Last;
             ++ActionIt)
        {
            FuseAction* Action = ActionIt->second;
            if (!Action->IsTriggered(It->SubObjId))
                Action->Trigger(It->SourceId, It->SubObjId);
        }
    }
}

bool Fuse::UnBurn(unsigned short SubObjId, float AtTIn)
{
    // .text:062bdf50. Every action in the window that reports itself triggered at all (the
    // no-argument IsTriggered) is untriggered for SubObjId, then the burn is removed.
    for (std::list<FFuseBurn>::iterator It = Burns.begin(); It != Burns.end(); ++It)
    {
        if (It->SubObjId != SubObjId || !(It->IgniteT == AtTIn))
            continue;

        std::multimap<float, FuseAction*>::iterator First = Actions.lower_bound(It->Lower);
        std::multimap<float, FuseAction*>::iterator Last = Actions.upper_bound(It->Upper);
        for (std::multimap<float, FuseAction*>::iterator ActionIt = First; ActionIt != Last;
             ++ActionIt)
        {
            FuseAction* Action = ActionIt->second;
            if (Action->IsTriggered())
                Action->UnTrigger(It->SubObjId);
        }

        Burns.erase(It);
        return true;
    }
    return false;
}

void Fuse::Load() const
{
    // .text:062be040, no null check.
    for (std::multimap<float, FuseAction*>::const_iterator It = Actions.begin();
         It != Actions.end(); ++It)
        It->second->Load();
}

void Fuse::UnLoad() const
{
    // .text:062be070, no null check.
    for (std::multimap<float, FuseAction*>::const_iterator It = Actions.begin();
         It != Actions.end(); ++It)
        It->second->UnLoad();
}

void Fuse::RandomizeActions()
{
    // .text:062be0a0: a randomizable action is erased (FUN_062be400 returns the successor),
    // randomized and re-inserted under its new trigger time.
    if (!bNeedsRandomize)
        return;

    std::multimap<float, FuseAction*>::iterator It = Actions.begin();
    while (It != Actions.end())
    {
        FuseAction* Action = It->second;
        if (Action->ShouldRandomize())
        {
            It = Actions.erase(It);
            Action->Randomize();
            Actions.insert(std::pair<float const, FuseAction*>(Action->GetTriggerTime(), Action));
        }
        else
        {
            ++It;
        }
    }
    bNeedsRandomize = false;
}

bool Fuse::OverrideLifetime(float NewLifetime)
{
    // .text:062be240: only while no burn is live.
    if (!Burns.empty())
        return false;
    LifetimeSec = NewLifetime;
    return true;
}

// ===========================================================================
// Explicit STL instantiation exported like retail's. Retail Common.dll exports all 47
// members of its VC6 std::vector<unsigned short>, the type of FuseAction's
// sub-object id list (copy ctor 0x5d460, operator= 0x5d4e0). The element is a real
// unsigned short, not a VC6 wide character. Importing declaration: common_fuses.h.
// ===========================================================================
template class COMMON_API std::vector<unsigned short>;

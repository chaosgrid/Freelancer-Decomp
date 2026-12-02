// Declarations of the fuse database of Common.dll: Fuse, FuseAction and FuseDB, and the umbrella
// over common_petaldb.h and common_weaponmoddb.h.
//
// Linked into freelancer.exe; not MSVCP60 STL. Server.dll keeps its own subclasses of the Fuse and
// FuseAction bases (server_fuse.h). See docs/re/common.md (Fuse, Petal, WeaponMod).
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"

// Common.dll FuseDB + PetalDB + WeaponModDB.
// Linked into freelancer.exe. Not a Common.dll project. Not MSVCP60 STL.
// See docs/re/common.md (Fuse, Petal, WeaponMod).

#include "common_id.h"
#include "common_reputation.h" // TString<N> (FuseDB::m_FuseINIFiles)

#include <list>
#include <map>
#include <string>
#include <vector>

// Retail Common.dll exports every member of this STL instantiation (VC6 std::vector, 47
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). The port
// exports the modern MSVC instantiation instead: the definition is in common_fuses.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits right after
// the includes. Retail's user is FuseAction::m_TriggeredSubObjs (sub-object ids, copied by
// FuseAction's copy ctor 0x5d460 and operator= 0x5d4e0), so the element stays unsigned
// short: it is not a VC6 wide string.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<unsigned short>;
#endif

class INIReader;

// ---------------------------------------------------------------------------
// FuseAction / Fuse / FuseDB -- retail Common.dll .text:062bd020-062bef64.
//
// Common.dll owns only the shared base classes and the list of fuse INI paths. Retail never
// parses a fuse file here: FuseDB::AddFuseINIFile (.text:062be260) just remembers the path,
// and each consumer module builds its own fuse database from FuseDB::m_FuseINIFiles with its
// own FuseAction subclasses -- freelancer.exe FUN_0052a7a0 (ClientFuse / StartEffectAction /
// StartExplosionAction / ...), Server.dll FUN_06cfd4b0. Those subclasses read their INI
// sections through the protected helpers Fuse::ReadFuseValues and
// FuseAction::ReadFuseActionValue, and clone themselves through the pure virtual at
// FuseAction vftable slot 1, which copies the shared fields with CopyArchProperties.
//
// Layout (retail offsets; the port uses modern std containers, see "No retail ABI"):
//   FuseAction (sizeof 0x24): +0x00 vptr, +0x04 float AtT, +0x08 float m_AtTEnd (-1 = not a
//     range), +0x0c int RefCount, +0x10 bool m_Triggered, +0x14 std::vector<unsigned short>
//     m_TriggeredSubObjs.
//   Fuse (sizeof 0x34): +0x00 vptr, +0x04 ID_String Nickname, +0x08 float Lifetime,
//     +0x0c bool m_DeathFuse, +0x10 std::multimap<float, FuseAction*> Actions (keyed by the
//     action's trigger time; _Multi byte = 1 at 062bd064), +0x24 bool m_NeedsRandomize,
//     +0x28 std::list<FuseBurn> Burns (node value 0x14 bytes, MOVSD count 5 at 062bde0b).
// ---------------------------------------------------------------------------

// One live ignition of a Fuse: the std::list value at Fuse+0x28 (node+0x08 .. node+0x1c).
// Written by Fuse::IgniteAt (.text:062bdd90): {SourceId, SubObjId, AtT, AtT, AtT}. Burn
// widens the [Lower, Upper] window by Dt/Lifetime each tick (Lower clamped at 0, Upper at 1).
struct FuseBurn
{
    unsigned sourceID;       // +0x00 (node+0x08)
    unsigned short subObjID; // +0x04 (node+0x0c)
    float igniteT;           // +0x08 (node+0x10) -- the AtT the burn was lit at
    float lower;             // +0x0c (node+0x14)
    float upper;             // +0x10 (node+0x18)
};

// ??_7FuseAction@@6B@ (.rdata:0639ef0c), 12 slots:
//   0 scalar deleting dtor (062bd690)   6 IsTriggered() const (06286e60, ICF)
//   1 pure (_purecall)                  7 Trigger(unsigned, unsigned short)
//   2 pure (_purecall)                  8 UnTrigger(unsigned short)
//   3 Load                              9 ShouldRandomize() const
//   4 UnLoad                           10 Randomize()
//   5 IsTriggered(unsigned short) const 11 CopyArchProperties(FuseAction const&)
class COMMON_API CFuseAction  // retail: FuseAction
{
public:
    CFuseAction();
    CFuseAction(CFuseAction const& other);
    virtual ~CFuseAction();

    CFuseAction& operator=(CFuseAction const& other);

    // Slot 1 (+0x04): pure. Called with no arguments by the Fuse copy constructor
    // (.text:062bda55 CALL [EAX+0x4]) and its result stored as the clone's action pointer; every
    // freelancer.exe override (FUN_0052a0f0 / 0052a1b0 / 0052a280 / 0052a360 / 0052a430) is
    // `new <same class>` + slot-12 copy of *this. Retail name unknown.
    virtual CFuseAction* Clone() const = 0;
    // Slot 2 (+0x08): pure. Called by freelancer.exe FUN_00529e10 (.text:0052a071 CALL
    // [EDX+0x8], one INI_Reader& argument, bool result) right after the action object is
    // created for its section header; every override loops read_value and calls
    // ReadFuseActionValue first. Retail name unknown.
    virtual bool Read(INIReader& reader) = 0;

    virtual int Load();
    virtual int UnLoad();

    // MSVC lays overloaded virtuals out in reverse declaration order: declaring the no-argument
    // overload first puts IsTriggered(unsigned short) in slot 5 and IsTriggered() in slot 6, as
    // in ??_7FuseAction@@6B@.
    virtual bool IsTriggered() const;
    virtual bool IsTriggered(unsigned short subObjID) const;
    virtual void Trigger(unsigned sourceID, unsigned short subObjID);
    virtual void UnTrigger(unsigned short subObjID);

    virtual bool ShouldRandomize() const;
    virtual float Randomize();

    float GetTriggerTime() const;

protected:
    virtual void CopyArchProperties(CFuseAction const& other);
    bool ReadFuseActionValue(INIReader& reader);

    float m_AtT;                                   // +0x04
    float m_AtTEnd;                                // +0x08
    int m_RefCount;                                // +0x0c
    bool m_Triggered;                             // +0x10
    std::vector<unsigned short> m_TriggeredSubObjs; // +0x14
};

// ??_7Fuse@@6B@ (.rdata:0639ef00): scalar deleting dtor, FreeActions.
class COMMON_API CFuse  // retail: Fuse
{
public:
    // Retail has no separate default ctor: ??_FFuse@@QAEXXZ (.text:062bd280) is the default
    // constructor closure, which calls this ctor with ID_String{CreateID("")} (.rdata:063997b0
    // is an empty string) and 0xbf800000 = -1.0f.
    CFuse(IDString const& nickname = IDString{CreateID("")}, float lifetime = -1.0f);
    CFuse(CFuse const& other);
    virtual ~CFuse();

    virtual void FreeActions();

    CFuse& operator=(CFuse const& other);

    void Load() const;
    void UnLoad() const;

    bool IgniteAt(unsigned sourceID, unsigned short subObjID, float atT);
    void Burn(float dt);
    bool UnBurn(unsigned short subObjID, float atT);

    void RandomizeActions();
    bool OverrideLifetime(float newLifetime);

    bool IsBurning() const;
    bool IsSpent() const;
    bool IsSpentAt(float t) const;

    // Inline getters retail exports from ICF-shared one-instruction bodies.
    // ?IsDeathFuse@Fuse@@QBE_NXZ .text:06263b90 `MOV AL,[ECX+0xc]`.
    bool IsDeathFuse() const { return m_DeathFuse; }
    // ?Lifetime@Fuse@@QBEMXZ .text:06261da0 `FLD [ECX+0x8]`.
    float Lifetime() const { return m_LifetimeSec; }
    // ?ActionCount@Fuse@@QBEHXZ .text:0629d880 `MOV EAX,[ECX+0x20]` (the action tree's size).
    int ActionCount() const { return (int)m_Actions.size(); }
    // ?Name@Fuse@@QBEABUID_String@@XZ .text:0632e7a0 `LEA EAX,[ECX+4]`.
    IDString const& Name() const { return m_Nickname; }

protected:
    bool ReadFuseValues(INIReader& reader);

    IDString m_Nickname;                          // +0x04
    float m_LifetimeSec;                           // +0x08
    bool m_DeathFuse;                             // +0x0c
    std::multimap<float, CFuseAction*> m_Actions;   // +0x10
    bool m_NeedsRandomize;                        // +0x24
    std::list<FuseBurn> m_Burns;                  // +0x28
};

// Retail FuseDB is a class, not a namespace: ?AddFuseINIFile@FuseDB@@SAXPBD@Z and
// ?Shutdown@FuseDB@@SAXXZ are public static members, ??4FuseDB@@QAEAAV0@ABV0@@Z is its
// (implicit) copy assignment, and the INI path list is a protected static data member,
// ?m_FuseINIFiles@FuseDB@@1V?$list@U?$TString@$0BAE@@@...@std@@A (.data:063fc4c4). Consumer
// modules read the list from a class derived from FuseDB (freelancer.exe FUN_0052a7a0 walks it
// directly).
class COMMON_API FuseDB
{
public:
    // User-declared so that no implicit move members are generated and exported: VC6 had
    // none, and retail exports exactly the copy assignment.
    FuseDB& operator=(FuseDB const&) = default;

    static void __cdecl AddFuseINIFile(char const* path);
    static void __cdecl Shutdown();

protected:
    static std::list<FixedString<260>> s_FuseINIFiles;  // retail: m_FuseINIFiles
};

#include "common_petaldb.h"
#include "common_weaponmoddb.h"

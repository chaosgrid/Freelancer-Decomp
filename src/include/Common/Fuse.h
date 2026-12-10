// Declarations of the fuse database of Common.dll: CFuse, CFuseAction and FuseDB, and the
// umbrella over PetalInterfaceDatabase.h and WeaponModDB.h.
//
// Linked into freelancer.exe; not MSVCP60 STL. Server.dll keeps its own subclasses of the CFuse
// and CFuseAction bases (ServerFuse.h). See docs/re/common.md (Fuse, Petal, WeaponMod).
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"

#include "FLIDMaker.h"
#include "FixedString.h"

#include <list>
#include <map>
#include <string>
#include <vector>

// Retail Common.dll exports every member of this STL instantiation (VC6 std::vector, 47
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). The port
// exports the modern MSVC instantiation instead: the definition is in Fuse.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits right after
// the includes. Its user is CFuseAction::m_TriggeredSubObjs (sub-object ids), so the element
// stays unsigned short: it is not a VC6 wide string.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::vector<unsigned short>;
#endif

class INIReader;

// ---------------------------------------------------------------------------
// CFuseAction / CFuse / FuseDB.
//
// Common.dll owns only the shared base classes and the list of fuse INI paths. No fuse file is
// parsed here: FuseDB::AddFuseINIFile just remembers the path, and each consumer module
// (freelancer.exe, Server.dll) builds its own fuse database from FuseDB::s_FuseINIFiles with its
// own CFuseAction subclasses. Those subclasses read their INI sections through the protected
// helpers CFuse::ReadFuseValues and CFuseAction::ReadFuseActionValue, and clone themselves
// through CFuseAction::Clone, which copies the shared fields with CopyArchProperties.
//
// CFuseAction::m_AtTEnd is -1 when the trigger time is not a range; CFuse::m_Actions is keyed
// by each action's trigger time.
// ---------------------------------------------------------------------------

// One live ignition of a CFuse (an element of m_Burns). CFuse::IgniteAt writes {sourceID,
// subObjID, atT, atT, atT}; Burn widens the [Lower, Upper] window by dt / lifetime each tick
// (Lower clamped at 0, Upper at 1).
struct FuseBurn
{
    unsigned SourceID;
    unsigned short SubObjID;
    float IgniteT;           // the trigger time the burn was lit at
    float Lower;
    float Upper;
};

// Base of the fuse actions: a trigger time (or a random range for it), a load reference count
// and the sub-objects it has been triggered for.
class COMMON_API CFuseAction  // retail: FuseAction
{
public:
    CFuseAction();
    CFuseAction(CFuseAction const& other);
    virtual ~CFuseAction();

    CFuseAction& operator=(CFuseAction const& other);

    // Called by the CFuse copy constructor; the result becomes the clone's action. Every
    // freelancer.exe override is `new <same class>` plus CopyArchProperties from *this. The name
    // is the port's.
    virtual CFuseAction* Clone() const = 0;
    // Called by the freelancer.exe fuse loader right after the action object is created for its
    // section header; every override loops ReadValue and calls ReadFuseActionValue first. The
    // name is the port's.
    virtual bool Read(INIReader& reader) = 0;

    virtual int Load();
    virtual int UnLoad();

    // MSVC lays overloaded virtuals out in reverse declaration order: declaring the no-argument
    // overload first keeps the original's order of the two overloads.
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

    float m_AtT;
    float m_AtTEnd;
    int m_RefCount;
    bool m_Triggered;
    std::vector<unsigned short> m_TriggeredSubObjs;
};

// A fuse: nickname, lifetime, the timed actions and the live burns.
class COMMON_API CFuse  // retail: Fuse
{
public:
    // The original has no separate default constructor: its default constructor closure calls
    // this one with IDString{CreateID("")} and -1.0f.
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

    // Inline getters the original exports.
    bool IsDeathFuse() const { return m_DeathFuse; }
    float Lifetime() const { return m_LifetimeSec; }
    // The size of the action map.
    int ActionCount() const { return (int)m_Actions.size(); }
    IDString const& Name() const { return m_Nickname; }

protected:
    bool ReadFuseValues(INIReader& reader);

    IDString m_Nickname;
    float m_LifetimeSec;
    bool m_DeathFuse;
    std::multimap<float, CFuseAction*> m_Actions;
    bool m_NeedsRandomize;
    std::list<FuseBurn> m_Burns;
};

// The list of fuse INI paths. A class in the original, with public static members, an implicit
// copy assignment and the path list as a protected static member; consumer modules read the list
// from a class derived from FuseDB.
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

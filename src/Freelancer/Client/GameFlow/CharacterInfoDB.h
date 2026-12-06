// The character animation script database: knows every script named in the costume
// descriptions' "[Animations] anim =" files and loads it into one shared IAnimation2 script the
// first time somebody acquires it, reference-counted.
//
// Retail: freelancer.exe, Client\gf\CharacterInfo.cpp.

#pragma once

// The source path string is at 0x005caddc.
//
// One object, DAT_00668660 (0x30 bytes, static init LAB_004354b0 -> FUN_004349f0, atexit
// LAB_004354d0 -> FUN_00434b90). It knows every script named in the costume descriptions'
// "[Animations] anim =" files (bodyparts.ini, CostumeDescriptions +0x00) and loads a script into
// one shared IAnimation2 script (+0x2c) the first time somebody acquires it, reference-counted.
// Users hand the returned script to IDeformable::Play -- HUD_Comm's portrait (FUN_004cb250) and
// the Gf character code.
//
// The class has no vtable and no RTTI, so its name is the port's.

#include <list>
#include <map>
#include <string>

class CostumeDescriptions;

// The map value (node +0x10), built by FUN_00434f40.
struct CharacterScript
{
    std::string name;         // +0x00 the script (a directory under Animation\Script)
    unsigned id;              // +0x10 CreateID(Name), the map key again
    int refCount;             // +0x14 users; the script is loaded while this is non-zero
    std::string const* file;  // +0x18 the .utf the script lives in (an element of m_ScriptFiles)
};

class CharacterInfoDB
{
public:
    // FUN_004349f0: three empty containers, m_AnimScript -1.
    CharacterInfoDB();
    // FUN_00434b90: the three containers emptied, m_AnimScript closed (IAnimation2 slot 4) when
    // it is not -1, then the containers themselves.
    ~CharacterInfoDB();

    // FUN_00434d10 (thiscall, RET 4). Unknown id -> -1. Otherwise, on the first reference the
    // script is added to m_AnimScript (IAnimation2 slot 30) out of its .utf ("Failed to open"
    // FDUMP, line 0x92, when the file does not open -- the reference is counted anyway).
    // Returns m_AnimScript.
    void* AcquireScript(unsigned id);
    // FUN_00434e20 (thiscall, RET 4): a known id loses a reference; at zero the script leaves
    // m_AnimScript (IAnimation2 slot 31).
    void ReleaseScript(unsigned id);
    // FUN_00434e90 (thiscall, RET 4): AcquireScript(CreateID(Name)).
    void* AcquireScriptByName(char const* name);
    // FUN_00434eb0 (thiscall, RET 4): ReleaseScript(CreateID(Name)), inlined.
    void ReleaseScriptByName(char const* name);
    // FUN_00434f40 (thiscall, RET 8): insert {CreateID(Name) -> {Name, id, 0, File}}; an id that
    // is already there keeps its first entry.
    void AddScript(char const* name, std::string const* file);
    // FUN_00435100 (thiscall, RET 4): m_AnimScript = IAnimation2 slot 29 (a new empty script), then
    // every not-yet-seen file of Descs +0x00 is remembered in m_ScriptFiles and its
    // Animation\Script directories enumerated into AddScript (IAnimation2 slot 32 with the
    // callback LAB_00434f20); "Failed to open" FDUMP (line 0x149) when the file does not open.
    void Load(CostumeDescriptions const* descs);
    // FUN_00435320 (thiscall, RET 4): a known name is queued for FlushQueuedScripts.
    void QueueScript(char const* name);
    // FUN_004353a0: the queue in rounds -- per round every queued script of the first entry's
    // file (at most 0x100) takes a reference and leaves the queue, and the ones that were not
    // loaded yet are added to m_AnimScript in one IAnimation2 slot 30 call ("Failed to open"
    // FDUMP, line 0x1c2).
    void FlushQueuedScripts();

private:
    // The shutdown and the script reset empty and recreate the database's containers and
    // m_AnimScript.
    friend void ShutdownCharacterInfo();
    friend void ResetCharacterScripts();

    std::list<std::string> m_ScriptFiles;           // +0x00 each "anim =" file once
    std::map<unsigned, CharacterScript> m_Scripts; // +0x0c by CreateID(name)
    std::list<CharacterScript*> m_Queued;          // +0x20 QueueScript's entries
    void* m_AnimScript;                             // +0x2c IAnimation2 script, -1 = none

private:
    CharacterInfoDB(CharacterInfoDB const&) = delete;
    CharacterInfoDB& operator=(CharacterInfoDB const&) = delete;
};

// FUN_004356c0: &DAT_00668660.
CharacterInfoDB* GetCharacterInfoDB();
// FUN_004354e0: Load(GetCostumeDescriptions()). Caller: FUN_00558850.
void LoadCharacterInfo();
// FUN_00435500: the three containers emptied and m_AnimScript closed. Callers: FUN_00558870 and
// WinMain's teardown.
void ShutdownCharacterInfo();
// FUN_004355e0: AcquireScript for every "preload =" name (CostumeDescriptions +0x0c). Caller:
// FUN_00558850's tail.
void PreloadCharacterScripts();
// FUN_00435630: every reference count back to 0 and, with an IAnimation2, m_AnimScript replaced by
// a new empty script. Callers: FUN_0054aec0 and FUN_00558a50.
void ResetCharacterScripts();

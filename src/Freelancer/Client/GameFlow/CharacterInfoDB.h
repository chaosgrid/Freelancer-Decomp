// The character animation script database: knows every script named in the costume
// descriptions' "[Animations] anim =" files and loads it into one shared IAnimation2 script the
// first time somebody acquires it, reference-counted.
//
// Retail: freelancer.exe, Client\gf\CharacterInfo.cpp.

#pragma once

// One global object. The "anim =" files come from bodyparts.ini through the
// CostumeDescriptions. Users hand the returned script to IDeformable::Play: the HUD comm
// portrait and the GameFlow character code. The class name is the port's.

#include <list>
#include <map>
#include <string>

class CostumeDescriptions;

// The map value, built by AddScript.
struct CharacterScript
{
    std::string Name;         // the script (a directory under Animation\Script)
    unsigned ID;              // CreateID(Name), the map key again
    int RefCount;             // users; the script is loaded while this is non-zero
    std::string const* File;  // the .utf the script lives in (an element of m_ScriptFiles)
};

class CharacterInfoDB
{
public:
    // Three empty containers, m_AnimScript -1.
    CharacterInfoDB();
    // The three containers emptied, m_AnimScript closed when it is not -1, then the containers
    // themselves.
    ~CharacterInfoDB();

    // Unknown id -> -1. Otherwise, on the first reference the script is added to m_AnimScript
    // out of its .utf (a warning to the debug log when the file does not open; the reference is
    // counted anyway). Returns m_AnimScript.
    void* AcquireScript(unsigned id);
    // A known id loses a reference; at zero the script leaves m_AnimScript.
    void ReleaseScript(unsigned id);
    // AcquireScript(CreateID(name)).
    void* AcquireScriptByName(char const* name);
    // ReleaseScript(CreateID(name)).
    void ReleaseScriptByName(char const* name);
    // Inserts {CreateID(name) -> {name, id, 0, file}}; an id that is already there keeps its
    // first entry.
    void AddScript(char const* name, std::string const* file);
    // m_AnimScript = a new empty script, then every not-yet-seen "anim =" file of descs is
    // remembered in m_ScriptFiles and its Animation\Script directories enumerated into
    // AddScript; a warning to the debug log when the file does not open.
    void Load(CostumeDescriptions const* descs);
    // A known name is queued for FlushQueuedScripts.
    void QueueScript(char const* name);
    // The queue in rounds -- per round every queued script of the first entry's
    // file (at most 0x100) takes a reference and leaves the queue, and the ones that were not
    // loaded yet are added to m_AnimScript in one AddScriptNames call (a warning to the debug
    // log when the file does not open).
    void FlushQueuedScripts();

    // The three containers of g_CharacterInfoDB emptied and m_AnimScript closed. Callers:
    // ShutdownGameflow and WinMain's teardown.
    static void Shutdown();
    // Every reference count of g_CharacterInfoDB back to 0 and, with an animation interface,
    // m_AnimScript replaced by a new empty script. Callers: the space exit and
    // LeaveGameflowBase.
    static void ResetScripts();

private:
    std::list<std::string> m_ScriptFiles;           // each "anim =" file once
    std::map<unsigned, CharacterScript> m_Scripts; // by CreateID(name)
    std::list<CharacterScript*> m_Queued;          // QueueScript's entries
    void* m_AnimScript;                             // the shared animation script, -1 = none

private:
    CharacterInfoDB(CharacterInfoDB const&) = delete;
    CharacterInfoDB& operator=(CharacterInfoDB const&) = delete;
};

// The one database.
CharacterInfoDB* GetCharacterInfoDB();
// Load(GetCostumeDescriptions()). Caller: InitGameflowData.
void LoadCharacterInfo();
// AcquireScript for every "preload =" name of the costume descriptions. Caller:
// InitGameflowData's tail.
void PreloadCharacterScripts();

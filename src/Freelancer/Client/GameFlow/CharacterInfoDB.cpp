// The character animation script database: reads the "[Animations] anim =" files named by the
// costume descriptions and loads a script into the shared IAnimation2 script on first acquire.
// The class is declared in CharacterInfoDB.h.
//
// Retail: freelancer.exe, Client\gf\CharacterInfo.cpp.

#include "CharacterInfoDB.h"

#include "DALib/DALib.h"
#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Costume.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"     // IAnimation2
#include "ReadFile/ReadFile.h"

#include <cstdint>
#include <string.h>

// Types and helpers local to this file.
namespace
{
    char const g_CharacterInfoCpp[] = "E:\\FL\\Scratch\\Source\\Client\\gf\\CharacterInfo.cpp";
    char const g_FailedToOpen[] = "%s(%d) : *** WARNING: Failed to open %s\n";                 // 0x005cadb0

    // The "no script" value of +0x2c.
    void* NoAnimScript()
    {
        return reinterpret_cast<void*>((intptr_t)(-1));
    }

    // FUN_00435100's stack record for the enumeration callback: the database at +0, the
    // remembered file name at +4.
    struct ScriptEnumContext
    {
        CharacterInfoDB* DB;
        std::string const* File;
    };

    // One Animation\Script directory -> AddScript(Name, Ctx->File).
    // Retail: 0x00434f20
    void __cdecl AddEnumeratedScript(char const* name, void* context)
    {
        ScriptEnumContext* const ctx = static_cast<ScriptEnumContext*>(context);
        ctx->DB->AddScript(name, ctx->File);
    }

    CharacterInfoDB g_CharacterInfoDB;
} // namespace

// Retail: 0x004349f0
CharacterInfoDB::CharacterInfoDB()
    : m_AnimScript(NoAnimScript())
{
}

CharacterInfoDB::~CharacterInfoDB()
{
    // FUN_00434b90. No test of DALib::g_Anim, as retail.
    m_ScriptFiles.clear();
    m_Scripts.clear();
    m_Queued.clear();
    if (m_AnimScript != NoAnimScript())
    {
        DALib::g_Anim->CloseScript(m_AnimScript);
        m_AnimScript = NoAnimScript();
    }
}

void* CharacterInfoDB::AcquireScript(unsigned id)
{
    // FUN_00434d10. The lookup is FUN_00432240.
    std::map<unsigned, CharacterScript>::iterator const it = m_Scripts.find(id);
    if (it == m_Scripts.end())
    {
        return NoAnimScript();
    }
    CharacterScript& script = it->second;
    if (script.RefCount == 0)
    {
        char const* const path = script.File->c_str();
        IFileSystem* file = nullptr;
        DAEngineCreateFilesystem(path, &file, nullptr);
        if (file != nullptr)
        {
            char const* names[1];
            names[0] = script.Name.c_str();
            DALib::g_Anim->AddScriptNames(m_AnimScript, file, names, 1);
            DAEngineReleaseFilesystem(&file);
        }
        else
        {
            g_Fdump(FDUMP_WARNING, g_FailedToOpen, g_CharacterInfoCpp, 0x92, path);
        }
    }
    // Counted on both paths.
    ++script.RefCount;
    return m_AnimScript;
}

// Retail: 0x00434e20
void CharacterInfoDB::ReleaseScript(unsigned id)
{
    std::map<unsigned, CharacterScript>::iterator const it = m_Scripts.find(id);
    if (it == m_Scripts.end())
    {
        return;
    }
    CharacterScript& script = it->second;
    // Only the reference that reaches zero unloads.
    --script.RefCount;
    if (script.RefCount != 0)
    {
        return;
    }
    char const* names[1];
    names[0] = script.Name.c_str();
    DALib::g_Anim->RemoveScriptNames(m_AnimScript, names, 1);
}

// Retail: 0x00434e90
void* CharacterInfoDB::AcquireScriptByName(char const* name)
{
    return AcquireScript(CreateID(name));
}

void CharacterInfoDB::ReleaseScriptByName(char const* name)
{
    ReleaseScript(CreateID(name));
}

void CharacterInfoDB::AddScript(char const* name, std::string const* file)
{
    // FUN_00434f40. The unique insert (FUN_004360e0) result is not looked at.
    unsigned const id = CreateID(name);
    CharacterScript script;
    script.Name = name;
    script.ID = id;
    script.RefCount = 0;
    script.File = file;
    m_Scripts.insert(std::map<unsigned, CharacterScript>::value_type(id, script));
}

void CharacterInfoDB::Load(CostumeDescriptions const* descs)
{
    // FUN_00435100. No test of DALib::g_Anim and no release of a script already there.
    m_AnimScript = DALib::g_Anim->CreateEmptyScript();

    // Every "anim =" file of CostumeDescriptions +0x00.
    for (std::list<std::string>::const_iterator fileIt = descs->AnimationNames.begin();
         fileIt != descs->AnimationNames.end(); ++fileIt)
    {
        char const* const fileName = fileIt->c_str();

        // A file already in m_ScriptFiles is skipped.
        bool known = false;
        for (std::list<std::string>::const_iterator knownIt = m_ScriptFiles.begin();
             knownIt != m_ScriptFiles.end(); ++knownIt)
        {
            if (strcmp(fileName, knownIt->c_str()) == 0)
            {
                known = true;
                break;
            }
        }
        if (known)
        {
            continue;
        }

        // The scripts keep a pointer to this element (list nodes never move).
        m_ScriptFiles.push_back(std::string(fileName));
        std::string const* const stored = &m_ScriptFiles.back();

        IFileSystem* file = nullptr;
        DAEngineCreateFilesystem(fileName, &file, nullptr);
        if (file != nullptr)
        {
            // IAnimation2 slot 32 with LAB_00434f20.
            ScriptEnumContext context;
            context.DB = this;
            context.File = stored;
            DALib::g_Anim->EnumFsScripts(&AddEnumeratedScript, file,
                                       &context);
            DAEngineReleaseFilesystem(&file);
        }
        else
        {
            g_Fdump(FDUMP_WARNING, g_FailedToOpen, g_CharacterInfoCpp, 0x149, fileName);
        }
    }
}

// Retail: 0x00435320
void CharacterInfoDB::QueueScript(char const* name)
{
    std::map<unsigned, CharacterScript>::iterator const it = m_Scripts.find(CreateID(name));
    if (it == m_Scripts.end())
    {
        return;
    }
    m_Queued.push_back(&it->second);
}

// Retail: 0x004353a0
void CharacterInfoDB::FlushQueuedScripts()
{
    for (;;)
    {
        if (m_Queued.empty())
        {
            return;
        }

        // One pass. The first entry picks the file; entries of another file stay. Up to 0x100
        // matching entries leave the queue with a reference each, and the names of the ones
        // nobody held yet are collected.
        std::string const* file = nullptr;
        char const* names[0x100];
        int count = 0;
        std::list<CharacterScript*>::iterator it = m_Queued.begin();
        while (it != m_Queued.end())
        {
            CharacterScript* const script = *it;
            if (file == nullptr)
            {
                file = script->File;
            }
            if (file != script->File)
            {
                ++it;
                continue;
            }
            if (count >= 0x100)
            {
                break;
            }
            if (script->RefCount == 0)
            {
                names[count] = script->Name.c_str();
                ++count;
            }
            ++script->RefCount;
            it = m_Queued.erase(it);
        }

        // Nothing new to load -> the next round.
        if (count <= 0)
        {
            continue;
        }

        // One IAnimation2 slot 30 call for the whole round.
        char const* const path = file->c_str();
        IFileSystem* fs = nullptr;
        DAEngineCreateFilesystem(path, &fs, nullptr);
        if (fs != nullptr)
        {
            DALib::g_Anim->AddScriptNames(m_AnimScript, fs, names, count);
            DAEngineReleaseFilesystem(&fs);
        }
        else
        {
            g_Fdump(FDUMP_WARNING, g_FailedToOpen, g_CharacterInfoCpp, 0x1c2, path);
        }
    }
}

// Retail: 0x004356c0
CharacterInfoDB* GetCharacterInfoDB()
{
    return &g_CharacterInfoDB;
}

// Retail: 0x004354e0
void LoadCharacterInfo()
{
    g_CharacterInfoDB.Load(GetCostumeDescriptions());
}

void CharacterInfoDB::Shutdown()
{
    // FUN_00435500. No test of DALib::g_Anim.
    g_CharacterInfoDB.m_ScriptFiles.clear();
    g_CharacterInfoDB.m_Scripts.clear();
    g_CharacterInfoDB.m_Queued.clear();
    if (g_CharacterInfoDB.m_AnimScript != NoAnimScript())
    {
        DALib::g_Anim->CloseScript(g_CharacterInfoDB.m_AnimScript);
        g_CharacterInfoDB.m_AnimScript = NoAnimScript();
    }
}

// Retail: 0x004355e0
void PreloadCharacterScripts()
{
    CostumeDescriptions const* const descs = GetCostumeDescriptions();
    for (std::list<std::string>::const_iterator it = descs->PreloadNames.begin();
         it != descs->PreloadNames.end(); ++it)
    {
        g_CharacterInfoDB.AcquireScript(CreateID(it->c_str()));
    }
}

// Retail: 0x00435630
void CharacterInfoDB::ResetScripts()
{
    for (std::map<unsigned, CharacterScript>::iterator it = g_CharacterInfoDB.m_Scripts.begin();
         it != g_CharacterInfoDB.m_Scripts.end(); ++it)
    {
        it->second.RefCount = 0;
    }
    if (DALib::g_Anim == nullptr)
    {
        return;
    }
    if (g_CharacterInfoDB.m_AnimScript != NoAnimScript())
    {
        DALib::g_Anim->CloseScript(g_CharacterInfoDB.m_AnimScript);
        g_CharacterInfoDB.m_AnimScript = NoAnimScript();
    }
    g_CharacterInfoDB.m_AnimScript = DALib::g_Anim->CreateEmptyScript();
}

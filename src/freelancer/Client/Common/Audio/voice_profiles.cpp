// Loader for the voice archetypes (the voices= files of freelancer.ini [Data]), the registry of
// profiles by nickname, and the lookup of the voice lines a character speaks.
//
// The classes are declared in voice_profiles.h.
//
// Retail: freelancer.exe, Client\cmn\Voice.cpp.

#include "Common/Audio/voice_profiles.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // GetFileSysPath, File
#include "DACOM/DACOM.h"
#include "Core/globals.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "Common/Audio/sound_arch.h"
#include "GameFlow/location_controller.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <windows.h>

namespace
{
    // FDUMP call sites in FUN_00430b00 (s_E:\FL\Scratch\Source\Client\cmn\Voice.cpp @ 005cacac).
    char const* const g_VoiceSource = "E:\\FL\\Scratch\\Source\\Client\\cmn\\Voice.cpp";

    // Retail registry: VC6 std::map at DAT_00667e18 (head DAT_00667e1c, size DAT_00667e28).
    std::map<unsigned int, CVoiceProfile> g_VoiceProfiles;

    // LAB_004314e0 formats the message id into the static buffer DAT_0067eda0 with "0x%X"
    // (DAT_005cad38) and returns it; the caller must copy before the next call.
    char g_VoiceFileScratch[32];

    void ReleaseFileSystem(IFileSystem* component)
    {
        if (component == nullptr)
            return;
        component->Release();
    }
}

CVoiceMsg::CVoiceMsg()
    : m_SmArchID(-1), m_Owner(nullptr), m_Priority(0), m_Attenuation(0), m_RefCount(0)
{
    // FUN_004311d0.
    m_ID.Clear();
}

char const* CVoiceMsg::GetFileName()
{
    // LAB_00431200. No null test in retail: every message is built by the [Sound] reader with
    // Owner already set.
    return m_Owner->GetSoundFile(m_ID.m_ID);
}

unsigned char CVoiceMsg::Acquire()
{
    // FUN_00431220.
    if (m_SmArchID == -1)
    {
        // The wav is read out of the profile .utf when there is one.
        IFileSystem* scriptFs = m_Owner->OpenScriptFileSystem();
        m_SmArchID = CreateSoundArchWav(this, scriptFs);
        if (scriptFs != nullptr)
            ReleaseFileSystem(scriptFs);
    }
    ++m_RefCount;
    return m_SmArchID != -1 ? 1 : 0;
}

int CVoiceMsg::Release()
{
    // FUN_00431260. Signed word compare.
    if (m_RefCount != 0)
        --m_RefCount;
    if (m_RefCount < 1 && m_SmArchID != -1)
    {
        DestroyClientSoundWav(m_SmArchID);
        m_SmArchID = -1;
    }
    return m_RefCount;
}

CVoiceProfile::CVoiceProfile() : m_Name(nullptr)
{
    m_ID.Clear();
}

void CVoiceProfile::SetSoundFile(unsigned int msgID, char const* file)
{
    // LAB_00431410: a resolved .utf wins over per-message `file =`.
    if (!m_UTFPath.empty())
        return;
    // Retail assigns straight from the INI pointer, with no null test.
    m_SoundFiles[msgID] = file;
}

char const* CVoiceProfile::GetSoundFile(unsigned int msgID)
{
    // LAB_004314e0.
    if (!m_UTFPath.empty())
    {
        CVoiceMsg const* msg = FindMessage(msgID);
        if (msg == nullptr)
            return "";
        // Unbounded as retail (at most "0xFFFFFFFF" -- 11 bytes of the 32).
        sprintf(g_VoiceFileScratch, "0x%X", msg->m_ID.m_ID);
        return g_VoiceFileScratch;
    }

    std::map<unsigned int, std::string>::const_iterator it = m_SoundFiles.find(msgID);
    if (it == m_SoundFiles.end())
        return "";
    return it->second.c_str();
}

IFileSystem* CVoiceProfile::OpenScriptFileSystem()
{
    // LAB_00431590 — same AGGDESC as DALib::OpenData, backend "UTF". The only test is the
    // string's length; DALib::g_Data is called untested.
    if (m_UTFPath.empty())
        return nullptr;

    FileSystemAggDesc desc;
    memset(&desc, 0, sizeof(desc));
    desc.size = 0x34;
    desc.componentName = "FileSystem";
    desc.backendName = "UTF";
    desc.dataPath = m_UTFPath.c_str();
    desc.access = GENERIC_READ;
    desc.shareMode = FILE_SHARE_READ;
    desc.creation = OPEN_EXISTING;
    desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.findHandle = 0xffffffff;

    IFileSystem* out = nullptr;
    // +0x0C IComponentFactory::CreateInstance -- the FileSystem desc stands in for AGGDESC.
    if (static_cast<IFileSystem*>(DALib::g_Data)
            ->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&out)) != 0)
        return nullptr;
    return out;
}

CVoiceMsg* CVoiceProfile::FindMessage(unsigned int msgID)
{
    // LAB_00431630.
    std::map<unsigned int, CVoiceMsg>::iterator it = m_Messages.find(msgID);
    if (it == m_Messages.end())
        return nullptr;
    return &it->second;
}

void CVoiceProfile::ResolveScriptFile()
{
    // FUN_004312e0 — DATA\AUDIO\<nickname>.utf.
    char audioDir[MAX_PATH];
    audioDir[0] = '\0';
    GetFileSysPath(audioDir, "audio", static_cast<IFileSystem*>(DALib::g_Data));

    char fullPath[MAX_PATH];
    fullPath[0] = '\0';
    _makepath(fullPath, nullptr, audioDir, m_Name, "utf");
    if (_access(fullPath, 0) == -1)
        return;

    m_UTFPath = fullPath;
}

int LoadClientVoicesINI(char const* fullPath)
{
    // FUN_00430b00 — returns how many profiles the file added (DAT_00667e28 delta).
    unsigned int const startCount = (unsigned int)g_VoiceProfiles.size();

    INIReader reader;
    CVoiceProfile* current = nullptr;

    if (reader.Open(fullPath, false) && reader.ReadHeader())
    {
        do
        {
            if (reader.IsHeader("Voice"))
            {
                CVoiceProfile local;
                unsigned int extendLength = 0;
                char extendName[0x80];
                extendName[0] = '\0';

                if (reader.ReadValue())
                {
                    do
                    {
                        if (reader.IsValue("nickname"))
                        {
                            char const* nickname = reader.GetValueString();
                            local.m_ID.m_ID = CreateID(nickname);
                            local.m_Name = StringAlloc(nickname, false);
                        }
                        else if (reader.IsValue("extend"))
                        {
                            char const* extend = reader.GetValueString();
                            if (extend == nullptr)
                            {
                                extendLength = 0;
                                extendName[0] = '\0';
                            }
                            else
                            {
                                extendLength = CopyBoundedString(extendName, sizeof(extendName), extend); // FUN_00417c50
                            }
                        }
                        else if (reader.IsValue("script"))
                        {
                            // Straight from the pointer, no null test.
                            char const* script = reader.GetValueString();
                            local.m_Scripts.push_back(std::string(script));
                        }
                        else
                        {
                            g_Fdump(FDUMP_WARNING,
                                  "%s(%d) : *** WARNING: Voice (%s) has invalid parameter %s",
                                  g_VoiceSource, 0x203, local.m_ID.GetString(),
                                  reader.GetNamePtr());
                            reader.LogLink("");
                        }
                    } while (reader.ReadValue());
                }

                if (extendLength == 0)
                {
                    std::pair<std::map<unsigned int, CVoiceProfile>::iterator, bool> inserted =
                        g_VoiceProfiles.insert(
                            std::map<unsigned int, CVoiceProfile>::value_type(local.m_ID.m_ID, local));
                    if (inserted.second)
                    {
                        current = &inserted.first->second;
                        current->ResolveScriptFile();
                    }
                    else
                    {
                        current = nullptr;
                    }
                }
                else
                {
                    // `extend = <nickname>`: the following [Sound] blocks land in that profile.
                    std::map<unsigned int, CVoiceProfile>::iterator found =
                        g_VoiceProfiles.find(CreateID(extendName));
                    current = found != g_VoiceProfiles.end() ? &found->second : nullptr;
                }
            }
            else if (reader.IsHeader("Sound") || reader.IsHeader("VoiceSound"))
            {
                if (current == nullptr)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_VoiceSource, 0x21f,
                          "Voice [Sound] listed outside [Voice] block\n");
                    reader.LogLink("");
                }
                else
                {
                    CVoiceMsg msg;
                    msg.m_Owner = current;

                    if (reader.ReadValue())
                    {
                        do
                        {
                            if (reader.IsValue("file"))
                            {
                                current->SetSoundFile(msg.m_ID.m_ID, reader.GetValueString());
                            }
                            else if (reader.IsValue("priority"))
                            {
                                msg.m_Priority =
                                    (signed char)reader.GetValueInt(0);
                            }
                            else if (reader.IsValue("attenuation"))
                            {
                                msg.m_Attenuation =
                                    (signed char)reader.GetValueInt(0);
                            }
                            else if (reader.IsValue("duration"))
                            {
                                // Parsed by the INI files, ignored by retail (no store).
                            }
                            else if (reader.IsValue("msg"))
                            {
                                msg.m_ID.m_ID = CreateID(reader.GetValueString(0));
                            }
                            else
                            {
                                g_Fdump(FDUMP_WARNING,
                                      "%s(%d) : *** WARNING: Voice (%s) has invalid [Sound] "
                                      "parameter %s",
                                      g_VoiceSource, 0x249, current->GetName(),
                                      reader.GetNamePtr());
                                reader.LogLink("");
                            }
                        } while (reader.ReadValue());
                    }

                    if (msg.m_ID.IsEmpty())
                    {
                        g_Fdump(FDUMP_ERROR,
                              "%s(%d) : *** ERROR: Voice (%s) missing [Sound] msg parameter",
                              g_VoiceSource, 0x250, current->GetName());
                        reader.LogLink("");
                    }
                    else if (current->m_Messages.find(msg.m_ID.m_ID) == current->m_Messages.end())
                    {
                        // Retail inserts a default-constructed VoiceMsg, then FUN_00431690
                        // copies +4..+0x13 over it. First entry wins; duplicates are dropped.
                        current->m_Messages.insert(
                            std::map<unsigned int, CVoiceMsg>::value_type(msg.m_ID.m_ID, msg));
                    }
                }
            }
        } while (reader.ReadHeader());
    }

    reader.Close();

    int const added = (int)g_VoiceProfiles.size() - (int)startCount;
    return added;
}

CVoiceProfile* LookupClientVoice(unsigned int voiceID)
{
    // FUN_00430ab0.
    std::map<unsigned int, CVoiceProfile>::iterator found = g_VoiceProfiles.find(voiceID);
    if (found == g_VoiceProfiles.end())
        return nullptr;
    return &found->second;
}

void ClearClientVoices()
{
    // FUN_00431850 — WinMain teardown.
    g_VoiceProfiles.clear();
}

// FUN_00445720 (the "$BGCS_*" context tokens) is FCharacterObject::ResolveBgcsContextToken
// (gf_character_object.cpp), a method of the speaking character as in retail.

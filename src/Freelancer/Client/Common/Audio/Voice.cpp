// Loader for the voice archetypes (the voices= files of freelancer.ini [Data]), the registry of
// profiles by nickname, and the lookup of the voice lines a character speaks.
//
// The classes are declared in Voice.h.
//
// Retail: freelancer.exe, Client\cmn\Voice.cpp.

#include "Voice.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"
#include "ClientSoundArch.h"
#include "GameFlow/LocationController.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // The source file name the voice loader's FDUMP messages report.
    char const* const g_VoiceSource = "E:\\FL\\Scratch\\Source\\Client\\cmn\\Voice.cpp";

    // The profiles by nickname id.
    std::map<unsigned int, CVoiceProfile> g_VoiceProfiles;

    // CVoiceProfile::GetSoundFile formats the message id into this buffer with "0x%X" and
    // returns it; the caller must copy before the next call.
    char g_VoiceFileScratch[32];

    void ReleaseFileSystem(IFileSystem* component)
    {
        if (component == nullptr)
            return;
        component->Release();
    }
} // namespace

// Retail: 0x004311d0
CVoiceMsg::CVoiceMsg()
    : m_SmArchID(-1), m_Owner(nullptr), m_Priority(0), m_Attenuation(0), m_RefCount(0)
{
    m_ID.Clear();
}

// Retail: 0x00431200
char const* CVoiceMsg::GetFileName()
{
    // No null test: every message is built by the [Sound] reader with m_Owner already set.
    return m_Owner->GetSoundFile(m_ID.ID);
}

// Retail: 0x00431220
unsigned char CVoiceMsg::Acquire()
{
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

// Retail: 0x00431260
int CVoiceMsg::Release()
{
    // Signed word compare.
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

// Retail: 0x00431410
void CVoiceProfile::SetSoundFile(unsigned int msgID, char const* file)
{
    // A resolved .utf wins over per-message `file =`.
    if (!m_UTFPath.empty())
        return;
    // Assigned straight from the INI pointer, with no null test, as in the original.
    m_SoundFiles[msgID] = file;
}

// Retail: 0x004314e0
char const* CVoiceProfile::GetSoundFile(unsigned int msgID)
{
    if (!m_UTFPath.empty())
    {
        CVoiceMsg const* msg = FindMessage(msgID);
        if (msg == nullptr)
            return "";
        // Unbounded, as in the original (at most "0xFFFFFFFF" -- 11 bytes of the 32).
        sprintf(g_VoiceFileScratch, "0x%X", msg->m_ID.ID);
        return g_VoiceFileScratch;
    }

    std::map<unsigned int, std::string>::const_iterator it = m_SoundFiles.find(msgID);
    if (it == m_SoundFiles.end())
        return "";
    return it->second.c_str();
}

// Retail: 0x00431590
IFileSystem* CVoiceProfile::OpenScriptFileSystem()
{
    // The same creation descriptor as DALib::OpenData, backend "UTF". The only test is the
    // string's length; DALib::g_DataFileSystem is called untested.
    if (m_UTFPath.empty())
        return nullptr;

    FileSystemDesc desc;
    desc.Init(m_UTFPath.c_str(), "FileSystem");
    desc.Implementation = "UTF";

    IFileSystem* out = nullptr;
    if (static_cast<IFileSystem*>(DALib::g_DataFileSystem)
            ->CreateInstance(&desc, reinterpret_cast<void**>(&out)) != 0)
        return nullptr;
    return out;
}

// Retail: 0x00431630
CVoiceMsg* CVoiceProfile::FindMessage(unsigned int msgID)
{
    std::map<unsigned int, CVoiceMsg>::iterator it = m_Messages.find(msgID);
    if (it == m_Messages.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x004312e0
void CVoiceProfile::ResolveScriptFile()
{
    // DATA\AUDIO\<nickname>.utf.
    char audioDir[MAX_PATH];
    audioDir[0] = '\0';
    GetFileSysPath(audioDir, "audio", static_cast<IFileSystem*>(DALib::g_DataFileSystem));

    char fullPath[MAX_PATH];
    fullPath[0] = '\0';
    _makepath(fullPath, nullptr, audioDir, m_Name, "utf");
    if (_access(fullPath, 0) == -1)
        return;

    m_UTFPath = fullPath;
}

// Retail: 0x00430b00
int CVoiceProfile::LoadClientVoicesINI(char const* fullPath)
{
    // Returns how many profiles the file added.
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
                            local.m_ID.ID = CreateID(nickname);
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
                                extendLength = CopyBoundedString(extendName, sizeof(extendName), extend);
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
                            std::map<unsigned int, CVoiceProfile>::value_type(local.m_ID.ID, local));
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
                                current->SetSoundFile(msg.m_ID.ID, reader.GetValueString());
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
                                // The INI files carry it; nothing stores it.
                            }
                            else if (reader.IsValue("msg"))
                            {
                                msg.m_ID.ID = CreateID(reader.GetValueString(0));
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
                    else if (current->m_Messages.find(msg.m_ID.ID) == current->m_Messages.end())
                    {
                        // First entry wins; duplicates are dropped.
                        current->m_Messages.insert(
                            std::map<unsigned int, CVoiceMsg>::value_type(msg.m_ID.ID, msg));
                    }
                }
            }
        } while (reader.ReadHeader());
    }

    reader.Close();

    int const added = (int)g_VoiceProfiles.size() - (int)startCount;
    return added;
}

// Retail: 0x00430ab0
CVoiceProfile* LookupClientVoice(unsigned int voiceID)
{
    std::map<unsigned int, CVoiceProfile>::iterator found = g_VoiceProfiles.find(voiceID);
    if (found == g_VoiceProfiles.end())
        return nullptr;
    return &found->second;
}

// Retail: 0x00431850
void ClearClientVoices()
{
    // WinMain teardown.
    g_VoiceProfiles.clear();
}

// The "$BGCS_*" context tokens are resolved by CCharacterObject::ResolveBgcsContextToken
// (CharacterObject.cpp), a method of the speaking character.

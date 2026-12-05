// The "StoryLauncher" controller: starts the "Story" controller for a player.
//
// Retail object is 8 bytes: vptr 06fb43c0 (slot 0 LAB_06ea6f50) + ControllerId at +4.
//
// Retail: Content.dll, TU16 (06ea6d50-06ea7750).

#include "Core/ContentInternal.h"  // OpenContentDataINI (FUN_06f24280), g_ContentModule
#include "Core/StaticIDs.h" // TU16 static IDs 06ea6d50..06ea6f30
#include "NPCs/NpcArchetypes.h"         // NpcCharacterDesc, LoadNpcCharacterDesc, g_SpecificNpcs (DAT_06fd081c)
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Server/Controller.h"

#include <new>
#include <utility>

// Types and helpers local to this file.
namespace
{
    class CStoryLauncher : public IDLL
    {
    public:
        explicit CStoryLauncher(unsigned int const* inControllerID);
        // Slot 1, FUN_06ea7330 -> FUN_06ea7350.
        ~CStoryLauncher() override;

        void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;

    private:
        unsigned int m_ControllerID;
    };

    // FUN_06ea6ff0; Parms is not read. Fills DAT_06fd081c from missions\specific_npc.ini; neither
    // the open nor FUN_06f32b70 is result-tested, and a repeated nickname keeps the first.
    CStoryLauncher::CStoryLauncher(unsigned int const* inControllerID)
        : m_ControllerID(*inControllerID)
    {
        pub::Controller::SetHeartbeatInterval(m_ControllerID, -1.0f);
        INIReader reader;
        OpenContentDataINI("missions\\specific_npc.ini", &reader);
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("NPC"))
                continue;
            NpcCharacterDesc desc;
            IDString nickname;
            nickname.Clear();
            LoadNpcCharacterDesc(&nickname, &desc, &reader);
            g_SpecificNpcs.insert(std::make_pair(nickname.m_ID, desc));
        }
    }

    // FUN_06ea7350: empties the process-wide table DAT_06fd081c.
    CStoryLauncher::~CStoryLauncher()
    {
        g_SpecificNpcs.clear();
    }

    // LAB_06ea6f50: message 7 carries the player id. The parameter object has a vtable
    // (06fb439c).
    void CStoryLauncher::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
    {
        if (messageID != pub::Controller::Message::PLAYER_LOGIN)
            return;

        pub::Controller::CStoryCreateParms storyParms;
        storyParms.m_PlayerID = *static_cast<unsigned int const*>(messageParms);
        char modulePath[0x104];
        GetModuleFileNameA(g_ContentModule, modulePath, 0x104);
        pub::Controller::Create(modulePath, "Story", &storyParms, pub::Controller::NORMAL);
    }
} // namespace

IDLL* CreateStoryLauncher(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    // FUN_06eeec50.
    return new (std::nothrow) CStoryLauncher(&controllerID);
}

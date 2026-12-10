// The "StoryLauncher" controller: starts the "Story" controller for a player.
//
// Retail: Content.dll.

#include "Core/ContentInternal.h"
#include "Core/StaticIDs.h"
#include "NPCs/NpcArchetypes.h"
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
        ~CStoryLauncher() override;

        void HandleMessage(pub::Controller::Message messageID, void const* messageParms) override;

    private:
        unsigned int m_ControllerID;
    };

    // Fills g_SpecificNpcs from missions\specific_npc.ini; neither the open nor
    // LoadNpcCharacterDesc is result-tested, and a repeated nickname keeps the first.
    // Retail: 0x06ea6ff0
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
            g_SpecificNpcs.insert(std::make_pair(nickname.ID, desc));
        }
    }

    // Empties the process-wide table g_SpecificNpcs.
    // Retail: 0x06ea7350
    CStoryLauncher::~CStoryLauncher()
    {
        g_SpecificNpcs.clear();
    }

    // PLAYER_LOGIN carries the player id.
    // Retail: 0x06ea6f50
    void CStoryLauncher::HandleMessage(pub::Controller::Message messageID, void const* messageParms)
    {
        if (messageID != pub::Controller::Message::PLAYER_LOGIN)
            return;

        pub::Controller::CStoryCreateParms storyParms;
        storyParms.PlayerID = *static_cast<unsigned int const*>(messageParms);
        char modulePath[0x104];
        GetModuleFileNameA(g_ContentModule, modulePath, 0x104);
        pub::Controller::Create(modulePath, "Story", &storyParms, pub::Controller::NORMAL);
    }
} // namespace

// Retail: 0x06eeec50
IDLL* CreateStoryLauncher(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CStoryLauncher(&controllerID);
}

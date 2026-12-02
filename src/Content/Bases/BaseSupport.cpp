// The BaseSupport controller, the news loader and the mission vendor offer refresh.
//
// CreateInstance("BaseSupport") builds an 8-byte object (FUN_06eb4ad0); vtable 06fb4618 has
// slot 0 HandleMessage (LAB_06eb4ba0) and slot 1 the deleting dtor (FUN_06eb4b30).
// Declarations are in BaseSupport.h.
//
// Retail: Content.dll, TU19 (06eb3ec0-06eb6c00).

// 06eb3ec0-06eb40a0: TU19's own 16 static-ID initializers (DAT_06fcef70..DAT_06fcef34),
// before g_NewsItems (LAB_06eb4440, _initterm 06fcd548) and g_BaseVisits (LAB_06eb54a0,
// 06fcd54c).
#include "Core/ContentStaticIds.h"

#include "Bases/BaseSupport.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentStageNames.h"
#include "Bases/GenericScripts.h"     // StartBarCharacterScript (FUN_06f00b60)
#include "Bases/LootProps.h"          // BuildMissionVendorOffers / ClearMissionVendorOffers (TU35)
#include "Bases/BasePop.h"                // BasePopHasPlayer (FUN_06eb3390)
#include "RandomMissions/RandomMission.h"      // CRandomMissionLoader::CanAccept / Release
#include "common_ini.h"
#include "server_pub.h"
#include "server_controller.h"
#include "common_text.h"        // FmtStr
#include "common_tstring.h"

#include <algorithm>
#include <cstring>
#include <new>

// ---------------------------------------------------------------------------------------
// News (missions\news.ini)
// ---------------------------------------------------------------------------------------

std::vector<NewsItem> g_NewsItems;

namespace
{
    // FUN_06eb5f50 (06eb5f50-06eb5fa6): FmtStr::destroy then zero all 0x18 bytes.
    void ResetNewsFmtStr(FmtStr& str)
    {
        str.Destroy();
        str.m_MadLibID = 0;
        memset(str.m_ValueIndex, 0, sizeof(str.m_ValueIndex));
    }

    void ResetNewsDescription(NewsBroadcastDescription& desc)
    {
        desc.baseID = 0;
        desc.breaking = false;
        desc.autoselect = false;
        desc.icon = 0;
        ResetNewsFmtStr(desc.categoryName);
        ResetNewsFmtStr(desc.headline);
        ResetNewsFmtStr(desc.text);
        desc.logoTexture = nullptr;
        desc.audioName = nullptr;
        desc.filter = 0;
    }

    // The 43-entry stage table walk inlined twice in FUN_06eb40c0:
    // null names are skipped, the first stricmp match wins, a miss leaves Value alone.
    void LookupNewsStage(char const* name, int& value)
    {
        for (int index = 0; index < 43; ++index)
        {
            if (g_ContentStageNames[index].name != nullptr &&
                _stricmp(name, g_ContentStageNames[index].name) == 0)
            {
                value = g_ContentStageNames[index].value;
                return;
            }
        }
    }

    // FUN_06eb40c0 (06eb40c0-06eb4430): the values of one [NewsItem] section.
    void __cdecl LoadNewsItemValues(INIReader* reader, NewsItem* item)
    {
        // One stage slot shared by both "rank" lookups and kept across values. Retail never initialises it; it is read uninitialised only when the
        // first rank name is unknown (every rank in news.ini is a table name).
        int stageValue = 0;

        while (reader->ReadValue())
        {
            if (reader->IsValue("base"))
            {
                unsigned int baseID;
                pub::GetBaseID(baseID, reader->GetValueString());
                if (std::find(item->bases.begin(), item->bases.end(), baseID) == item->bases.end())
                    item->bases.insert(item->bases.end(), baseID);
            }
            else if (reader->IsValue("rank"))
            {
                LookupNewsStage(reader->GetValueString(0), stageValue);
                item->fromStage = stageValue;
                LookupNewsStage(reader->GetValueString(1), stageValue);
                item->toStage = stageValue;
            }
            else if (reader->IsValue("breaking"))
            {
                item->desc.breaking = true;
            }
            else if (reader->IsValue("autoselect"))
            {
                item->desc.autoselect = true;
            }
            else if (reader->IsValue("icon"))
            {
                // Each compare re-reads the value; no match leaves Category alone.
                if (_stricmp(reader->GetValueString(), "critical") == 0)
                    item->desc.icon = 1;
                else if (_stricmp(reader->GetValueString(), "world") == 0)
                    item->desc.icon = 2;
                else if (_stricmp(reader->GetValueString(), "mission") == 0)
                    item->desc.icon = 3;
                else if (_stricmp(reader->GetValueString(), "system") == 0)
                    item->desc.icon = 4;
                else if (_stricmp(reader->GetValueString(), "faction") == 0)
                    item->desc.icon = 5;
                else if (_stricmp(reader->GetValueString(), "universe") == 0)
                    item->desc.icon = 6;
            }
            else if (reader->IsValue("category"))
            {
                item->desc.categoryName.BeginMadLib(reader->GetValueInt(0));
                item->desc.categoryName.EndMadLib();
            }
            else if (reader->IsValue("headline"))
            {
                item->desc.headline.BeginMadLib(reader->GetValueInt(0));
                item->desc.headline.EndMadLib();
            }
            else if (reader->IsValue("text"))
            {
                FmtStr& text = item->desc.text;
                text.BeginMadLib(reader->GetValueInt(0));
                for (unsigned int index = 1; !reader->IsValueEmpty(index); ++index)
                    text.AppendString(reader->GetValueInt(index));
                text.EndMadLib();
            }
            else if (reader->IsValue("logo"))
            {
                char* logo = StringAlloc(reader->GetValueString(), false);
                item->logo.m_Value = logo;
                item->desc.logoTexture = logo;
            }
            else if (reader->IsValue("audio"))
            {
                char* audio = StringAlloc(reader->GetValueString(), false);
                item->audio.m_Value = audio;
                item->desc.audioName = audio;
            }
        }
    }
}

// Inlined in the loader FUN_06eb44c0.
NewsItem::NewsItem()
    : fromStage(0), toStage(0x2a)
{
    audio.Clear();
    logo.Clear();
    ResetNewsDescription(desc);
}

// FUN_06eb4680 (06eb4680-06eb471f). The StringAlloc'd strings are not freed.
NewsItem::~NewsItem()
{
    desc.categoryName.Destroy();
    desc.headline.Destroy();
    desc.text.Destroy();
}

// FUN_06eb44c0 (06eb44c0-06eb4677).
void __cdecl LoadNewsItems(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("NewsItem"))
        {
            NewsItem item;
            LoadNewsItemValues(reader, &item);
            g_NewsItems.insert(g_NewsItems.end(), 1, item);                      // FUN_06eb6240
        }
    }
}

// ---------------------------------------------------------------------------------------
// BaseSupport
// ---------------------------------------------------------------------------------------

namespace
{
    struct CBaseSupport : IDLL
    {
        unsigned int m_ControllerID;                            // +4

        explicit CBaseSupport(unsigned int const& inControllerID);
        ~CBaseSupport() override;
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;
    };

    // FUN_06eb4ad0 (06eb4ad0-06eb4b28). No heartbeat is registered.
    CBaseSupport::CBaseSupport(unsigned int const& inControllerID)
        : m_ControllerID(inControllerID)
    {
        LoadGenericScripts("scripts\\gcs\\genericScripts.ini");                // FUN_06f01d70
    }

    // FUN_06eb4b50 (06eb4b50-06eb4b95).
    CBaseSupport::~CBaseSupport()
    {
        UnloadGenericScripts();                                                // FUN_06f01c70
    }

    // The "start the script of every character in the player's room" walk, inlined four
    // times in LAB_06eb4ba0 (msgs 0x1b, 0x29, 0x100b, the 0x2c tail). Base and room are
    // null-tested; the iterator is advanced after the call and end() is re-read each pass.
    void StartRoomCharacterScripts(CContentPlayerState* state)
    {
        CContentBase* base = state->GetBaseRecord();
        if (base == nullptr)
            return;
        unsigned int roomID = state->m_LocationID;
        BaseRoomState* room = base->FindRoomState(&roomID);
        if (room == nullptr)
            return;
        for (BarCharacterList::iterator it = room->m_Characters.begin();
             it != room->m_Characters.end(); ++it)
            StartBarCharacterScript(it);                                       // FUN_06f00b60
    }

    // FUN_06eb4a00 (06eb4a00-06eb4ac2, cdecl; caller msg 0x1b 06eb4caa): a rumor was told.
    // Every other character of the room offering the same rumor (Ids[0], FUN_06ea8d40)
    // loses its offer; each of them, the teller included, restarts its script. Base is not
    // null-tested, the room is.
    void __cdecl OnRumorTold(CContentPlayerState* state, BarCharacterList::iterator teller)
    {
        CContentBase* base = state->GetBaseRecord();
        unsigned int roomID = state->m_LocationID;
        BaseRoomState* room = base->FindRoomState(&roomID);
        if (room == nullptr)
            return;
        int const rumorID = teller->m_Offer.rumor->m_IDs[0];
        for (BarCharacterList::iterator it = room->m_Characters.begin();
             it != room->m_Characters.end(); ++it)
        {
            if (it->m_Offer.m_Kind != BAR_OFFER_RUMOR || it->m_Offer.rumor->m_IDs[0] != rumorID)
                continue;
            if (it != teller)
            {
                BarOffer noOffer;
                it->SetOffer(&noOffer);                                        // FUN_06ea7ef0
            }
            StartBarCharacterScript(it);
        }
    }

    // LAB_06eb4ba0 (06eb4ba0-06eb537a, RET 8): messages 1, 2, 0x1b, 0x29, 0x2c, 0x100b.
    void CBaseSupport::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        switch (messageID)
        {
        case pub::Controller::Message::BASE_ENTER:
        {
            // A player entered base Msg[0].
            unsigned int const* msg = static_cast<unsigned int const*>(parms);
            CContentPlayerState* state = FindContentPlayerState(msg[1]);      // FUN_06f49b00
            CContentBase* base = FindContentBaseInfo(&msg[0]);                // FUN_06eac0c0
            // Retail uses both below without a test; the port records no visit for a player
            // Content has no state for or a base it has no record of.
            if (state == nullptr || base == nullptr)
                break;
            // Left unset by retail when the query fails.
            unsigned int shipID = 0;
            pub::Player::GetShipID(msg[1], shipID);
            BaseVisit visit;
            if (shipID != 0)
                BuildMissionVendorOffers(base, &visit, state);                // FUN_06f047e0
            // No null test on Base or State in retail.
            unsigned int const baseID = base->m_BaseID;
            for (std::vector<NewsItem>::iterator item = g_NewsItems.begin();
                 item != g_NewsItems.end(); ++item)
            {
                // Signed stage bounds.
                if (std::find(item->bases.begin(), item->bases.end(), baseID) == item->bases.end())
                    continue;
                int const stage = (int)state->m_MissionNumber;
                if (stage < item->fromStage || stage > item->toStage)
                    continue;
                item->desc.baseID = baseID;
                unsigned long const handle = pub::GF::NewsBroadcastCreate(item->desc);
                visit.newsHandles.push_back(handle);                           // FUN_06eb5770
            }
            // The offers are copied without a reference; a second record for the player is
            // dropped.
            g_BaseVisits.insert(std::pair<unsigned int const, BaseVisit>(msg[1], visit));
            break;
        }

        case pub::Controller::Message::BASE_EXIT:
        {
            // A player left base Msg[0].
            unsigned int const* msg = static_cast<unsigned int const*>(parms);
            FindContentPlayerState(msg[1]);                                   // result unused
            CContentBase* base = FindContentBaseInfo(&msg[0]);
            std::map<unsigned int, BaseVisit>::iterator visit = g_BaseVisits.find(msg[1]);
            // Retail executes INT3 (an assertion) when the player has no visit record
            // (06eb4dbc), then goes on to the Base test. Without a debugger the INT3 ends the
            // process in retail; the port goes on without it.
            if (visit != g_BaseVisits.end())
            {
                for (std::vector<unsigned long>::iterator handle =
                         visit->second.newsHandles.begin();
                     handle != visit->second.newsHandles.end(); ++handle)
                    pub::GF::NewsBroadcastDestroy(&*handle);
                visit->second.newsHandles.clear();                             // FUN_06eb5910
                ClearMissionVendorOffers(&visit->second);                      // FUN_06f04a40
                g_BaseVisits.erase(visit);                                      // FUN_06eb5b50
            }
            if (base == nullptr)
                break;
            if (BasePopHasPlayer(msg[1]))
            {
                // Retail executes INT3 here (06eb4dd5, an assertion: BasePop must have let the
                // player go), which ends the process without a debugger; with one it unloads
                // the base anyway. The port goes on without the INT3.
            }
            base->Unload();                                                   // FUN_06eab1c0
            break;
        }

        case pub::Controller::Message::GF_OBJ_SELECT:
        {
            // The player talked to bar character Msg[0].
            unsigned int const* msg = static_cast<unsigned int const*>(parms);
            CContentPlayerState* state = FindContentPlayerState(msg[1]);
            if (state == nullptr)
                break;
            CContentBase* base = state->GetBaseRecord();
            if (base == nullptr)
                break;
            BarCharacterList::iterator character;
            BaseRoomState* room = nullptr;
            if (!base->FindBarCharacter(&character, &room, msg[0]))            // FUN_06ea95e0
                break;
            state->RecordVnpcTalk(base->m_BaseID, character->m_Nickname.m_ID);       // FUN_06f48ca0
            character->CountTalk();                                            // FUN_06ea7ee0
            if (character->m_Offer.m_Kind != BAR_OFFER_RUMOR)
            {
                StartRoomCharacterScripts(state);
                break;
            }
            state->AddRumor((unsigned int)character->m_Offer.rumor->m_IDs[0]);
            // {player, role} to controller 0 (DAT_06fb4554, a constant 0).
            struct RumorToldMsg
            {
                unsigned int playerID;
                FixedString<32> role;
            } rumorMsg;
            rumorMsg.playerID = msg[1];
            rumorMsg.role.length = 0;
            rumorMsg.role.data[0] = '\0';
            rumorMsg.role = character->m_Role.data;
            unsigned int const noController = 0;
            pub::Controller::_SendMessage(noController, pub::Controller::Message::RUMOR_HEARD, &rumorMsg);
            OnRumorTold(state, character);                                     // FUN_06eb4a00
            break;
        }

        case pub::Controller::Message::LOCATION_ENTER:
        case pub::Controller::Message::PLAYER_MISSION_CHANGED:
        {
            // Identical in retail for both messages: the player's room restarts.
            unsigned int const* msg = static_cast<unsigned int const*>(parms);
            CContentPlayerState* state = FindContentPlayerState(msg[1]);
            if (state == nullptr)
                break;
            StartRoomCharacterScripts(state);
            break;
        }

        case pub::Controller::Message::MISSION_RESPONSE:
        {
            // A mission offer was answered.
            MissionOfferAcceptMsg const* msg = static_cast<MissionOfferAcceptMsg const*>(parms);
            if (!msg->accepted)
                break;
            CContentPlayerState* state = FindContentPlayerState(msg->playerID);
            if (msg->kind == pub::Controller::MISSION_OFFER_VENDOR)
            {
                // A vendor offer. Retail tests neither the visit lookup for end() nor State for
                // null (06eb50b7..06eb50ce); the port ignores the answer of a player who is not on
                // a base or has no state.
                std::map<unsigned int, BaseVisit>::iterator visit =
                    g_BaseVisits.find(msg->playerID);
                if (visit == g_BaseVisits.end() || state == nullptr)
                    break;
                std::list<BaseVendorOffer>& offers = visit->second.vendorOffers;
                std::list<BaseVendorOffer>::iterator offer = offers.begin();
                for (; offer != offers.end(); ++offer)
                {
                    if (offer->offerID == msg->offerID)
                        break;
                }
                if (offer != offers.end())
                {
                    FmtStr reason;
                    bool accept = false;
                    if (state->GetGroupLiveMission() == 0)                     // FUN_06f487d0
                    {
                        // Loader slot 7 (+0x1c).
                        int code = 0;
                        accept = offer->data.loader->CanAccept(offer->data.mission, &reason,
                                                                 &code);
                        if (accept)
                        {
                            unsigned int controller = pub::Controller::Create(
                                "content.dll", offer->data.type.data, offer->data.mission,
                                pub::Controller::ABOVE_NORMAL);
                            IDString noVnpc;
                            noVnpc.Clear();
                            state->JoinMissionAsGroup(controller, 0, &noVnpc, false, 0);
                            MissionOfferAcceptMsg forward = *msg;
                            pub::Controller::_SendMessage(controller, pub::Controller::Message::MISSION_RESPONSE, &forward);
                        }
                    }
                    else
                    {
                        reason.BeginMadLib(0x730);
                        reason.EndMadLib();
                    }
                    pub::GF::MissionVendorAcceptance(offer->vendorHandle, accept, reason,
                                                     msg->playerID);
                    if (accept)
                    {
                        // No loader slot 5 (ReleaseMission) here, only Release.
                        pub::GF::MissionVendorOfferDestroy(&offer->vendorHandle);
                        offer->data.loader->Release();
                        offers.erase(offer);
                    }
                }
            }
            else if (msg->kind == pub::Controller::MISSION_OFFER_BAR_CHARACTER)
            {
                // A bar character's offer. Base and room are not null-tested here.
                CContentBase* base = state->GetBaseRecord();
                unsigned int roomID = state->m_LocationID;
                BaseRoomState* room = base->FindRoomState(&roomID);
                for (BarCharacterList::iterator it = room->m_Characters.begin();
                     it != room->m_Characters.end(); ++it)
                {
                    if (it->m_CharacterID != msg->offerID)
                        continue;
                    if (it->m_Offer.Accept(state, &*it))                        // FUN_06ea8d50
                    {
                        it->SetBehavior(0xffffffff);                          // FUN_06ea7ce0
                        BarOffer noOffer;
                        it->SetOffer(&noOffer);
                    }
                }
            }
            if (state == nullptr)
                break;
            StartRoomCharacterScripts(state);
            break;
        }

        default:
            break;
        }
    }
}

std::map<unsigned int, BaseVisit> g_BaseVisits;

// FUN_06eb55c0 (06eb55c0-06eb562a).
void __cdecl RefreshMissionVendorOffers(CContentPlayerState* state)
{
    std::map<unsigned int, BaseVisit>::iterator visit = g_BaseVisits.find(state->m_PlayerID);
    if (visit == g_BaseVisits.end())
        return;
    ClearMissionVendorOffers(&visit->second);                                  // FUN_06f04a40
    BuildMissionVendorOffers(state->GetBaseRecord(), &visit->second, state);   // FUN_06f047e0
}

IDLL* CreateBaseSupport(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CBaseSupport(controllerID);
}

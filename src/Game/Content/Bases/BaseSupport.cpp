// The BaseSupport controller, the news loader and the mission vendor offer refresh.
//
// CreateInstance("BaseSupport") builds the CBaseSupport controller. Declarations are in
// BaseSupport.h.
//
// Retail: Content.dll.

// First, so that the static IDs are initialised before g_NewsItems and g_BaseVisits.
#include "Core/StaticIDs.h"

#include "BaseSupport.h"

#include "Core/ContentInternal.h"
#include "Core/ContentPlayerState.h"
#include "Core/ContentStageNames.h"
#include "GenericScripts.h"
#include "MissionVendorOffers.h"
#include "BasePop.h"
#include "RandomMissions/RandomMission.h"
#include "Common/INIReader.h"
#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Common/FixedString.h"

#include <algorithm>
#include <cstring>
#include <new>

// Refusal text of a mission vendor offer while the player's group is already on a mission.
constexpr unsigned int ALREADY_ON_MISSION_STRID = 0x730;

// ---------------------------------------------------------------------------------------
// News (missions\news.ini)
// ---------------------------------------------------------------------------------------

std::vector<NewsItem> g_NewsItems;

// Helpers local to this file.
namespace
{
    // The values of one [NewsItem] section.
    // Retail: 0x06eb40c0
    void __cdecl LoadNewsItemValues(INIReader* reader, NewsItem* item)
    {
        // One stage value shared by both "rank" lookups and kept across values. The original
        // never initialises it; it is read uninitialised only when the first rank name is
        // unknown (every rank in news.ini is a table name).
        int stageValue = 0;

        while (reader->ReadValue())
        {
            if (reader->IsValue("base"))
            {
                unsigned int baseID;
                pub::GetBaseID(baseID, reader->GetValueString());
                if (std::find(item->Bases.begin(), item->Bases.end(), baseID) == item->Bases.end())
                    item->Bases.insert(item->Bases.end(), baseID);
            }
            else if (reader->IsValue("rank"))
            {
                stageValue = FindContentStageValue(reader->GetValueString(0), stageValue);
                item->FromStage = stageValue;
                stageValue = FindContentStageValue(reader->GetValueString(1), stageValue);
                item->ToStage = stageValue;
            }
            else if (reader->IsValue("breaking"))
            {
                item->Desc.Breaking = true;
            }
            else if (reader->IsValue("autoselect"))
            {
                item->Desc.Autoselect = true;
            }
            else if (reader->IsValue("icon"))
            {
                // Each compare re-reads the value; no match leaves Icon alone.
                if (_stricmp(reader->GetValueString(), "critical") == 0)
                    item->Desc.Icon = NEWS_ICON_CRITICAL;
                else if (_stricmp(reader->GetValueString(), "world") == 0)
                    item->Desc.Icon = NEWS_ICON_WORLD;
                else if (_stricmp(reader->GetValueString(), "mission") == 0)
                    item->Desc.Icon = NEWS_ICON_MISSION;
                else if (_stricmp(reader->GetValueString(), "system") == 0)
                    item->Desc.Icon = NEWS_ICON_SYSTEM;
                else if (_stricmp(reader->GetValueString(), "faction") == 0)
                    item->Desc.Icon = NEWS_ICON_FACTION;
                else if (_stricmp(reader->GetValueString(), "universe") == 0)
                    item->Desc.Icon = NEWS_ICON_UNIVERSE;
            }
            else if (reader->IsValue("category"))
            {
                item->Desc.CategoryName.BeginMadLib(reader->GetValueInt(0));
                item->Desc.CategoryName.EndMadLib();
            }
            else if (reader->IsValue("headline"))
            {
                item->Desc.Headline.BeginMadLib(reader->GetValueInt(0));
                item->Desc.Headline.EndMadLib();
            }
            else if (reader->IsValue("text"))
            {
                FmtStr& text = item->Desc.Text;
                text.BeginMadLib(reader->GetValueInt(0));
                for (unsigned int index = 1; !reader->IsValueEmpty(index); ++index)
                    text.AppendString(reader->GetValueInt(index));
                text.EndMadLib();
            }
            else if (reader->IsValue("logo"))
            {
                char* logo = StringAlloc(reader->GetValueString(), false);
                item->Logo.Value = logo;
                item->Desc.LogoTexture = logo;
            }
            else if (reader->IsValue("audio"))
            {
                char* audio = StringAlloc(reader->GetValueString(), false);
                item->Audio.Value = audio;
                item->Desc.AudioName = audio;
            }
        }
    }
} // namespace

// Runs after the three FmtStr default ctors.
// Retail: 0x06eb5f50
void NewsBroadcastDescription::Init()
{
    BaseID = 0;
    Breaking = false;
    Autoselect = false;
    Icon = 0;
    CategoryName.Reset();
    Headline.Reset();
    Text.Reset();
    LogoTexture = nullptr;
    AudioName = nullptr;
    Filter = 0;
}

NewsItem::NewsItem()
    : FromStage(0), ToStage(0x2a)
{
    Audio.Clear();
    Logo.Clear();
    Desc.Init();
}

// The StringAlloc'd strings are not freed.
// Retail: 0x06eb4680
NewsItem::~NewsItem()
{
    Desc.CategoryName.Destroy();
    Desc.Headline.Destroy();
    Desc.Text.Destroy();
}

// Retail: 0x06eb44c0
void __cdecl LoadNewsItems(INIReader* reader)
{
    while (reader->ReadHeader())
    {
        if (reader->IsHeader("NewsItem"))
        {
            NewsItem item;
            LoadNewsItemValues(reader, &item);
            g_NewsItems.insert(g_NewsItems.end(), 1, item);
        }
    }
}

// ---------------------------------------------------------------------------------------
// BaseSupport
// ---------------------------------------------------------------------------------------

// Types and helpers local to this file.
namespace
{
    // The BaseSupport controller: base visits, news, vendor offers and the bar characters'
    // answers of docked players.
    struct CBaseSupport : IDLL
    {
    private:
        unsigned int m_ControllerID;

    public:
        explicit CBaseSupport(unsigned int const& inControllerID);
        ~CBaseSupport() override;
        void HandleMessage(pub::Controller::Message messageID, void const* parms) override;

        // The long cases of HandleMessage.
        void OnBaseEnter(pub::Controller::BaseMessage const* msg);
        void OnMissionResponse(pub::Controller::MissionResponseMessage const* msg);
    };

    // No heartbeat is registered.
    // Retail: 0x06eb4ad0
    CBaseSupport::CBaseSupport(unsigned int const& inControllerID)
        : m_ControllerID(inControllerID)
    {
        LoadGenericScripts("scripts\\gcs\\genericScripts.ini");
    }

    // Retail: 0x06eb4b50
    CBaseSupport::~CBaseSupport()
    {
        UnloadGenericScripts();
    }

    // The "start the script of every character in the player's room" walk, shared by
    // HandleMessage (GF_OBJ_SELECT, LOCATION_ENTER, PLAYER_MISSION_CHANGED, the
    // MISSION_RESPONSE tail). Base and room are null-tested; the iterator is advanced after
    // the call and end() is re-read each pass.
    void StartRoomCharacterScripts(CContentPlayerState* state)
    {
        CContentBase* base = state->GetBaseRecord();
        if (base == nullptr)
            return;
        unsigned int roomID = state->GetLocationID();
        BaseRoomState* room = base->FindRoomState(&roomID);
        if (room == nullptr)
            return;
        for (BarCharacterList::iterator it = room->Characters.begin();
             it != room->Characters.end(); ++it)
            StartBarCharacterScript(it);
    }

    // Called for GF_OBJ_SELECT: a rumor was told. Every other character of the room offering
    // the same rumor (IDs[0]) loses its offer; each of them, the teller included, restarts
    // its script. The base is not null-tested, the room is.
    // Retail: 0x06eb4a00
    void __cdecl OnRumorTold(CContentPlayerState* state, BarCharacterList::iterator teller)
    {
        CContentBase* base = state->GetBaseRecord();
        unsigned int roomID = state->GetLocationID();
        BaseRoomState* room = base->FindRoomState(&roomID);
        if (room == nullptr)
            return;
        int const rumorID = teller->Offer.Rumor->IDs[0];
        for (BarCharacterList::iterator it = room->Characters.begin();
             it != room->Characters.end(); ++it)
        {
            if (it->Offer.Kind != BAR_OFFER_RUMOR || it->Offer.Rumor->IDs[0] != rumorID)
                continue;
            if (it != teller)
            {
                BarOffer noOffer;
                it->SetOffer(&noOffer);
            }
            StartBarCharacterScript(it);
        }
    }

    // Case BASE_ENTER of HandleMessage: a player entered a base.
    void CBaseSupport::OnBaseEnter(pub::Controller::BaseMessage const* msg)
    {
        CContentPlayerState* state = FindContentPlayerState(msg->PlayerID);
        CContentBase* base = FindContentBaseInfo(&msg->BaseID);
        // Retail uses both below without a test; the port records no visit for a player
        // Content has no state for or a base it has no record of.
        if (state == nullptr || base == nullptr)
            return;
        // Left unset by retail when the query fails.
        unsigned int shipID = 0;
        pub::Player::GetShipID(msg->PlayerID, shipID);
        BaseVisit visit;
        if (shipID != 0)
            BuildMissionVendorOffers(base, &visit, state);
        // No null test on Base or State in retail.
        unsigned int const baseID = base->BaseID;
        for (std::vector<NewsItem>::iterator item = g_NewsItems.begin();
             item != g_NewsItems.end(); ++item)
        {
            // Signed stage bounds.
            if (std::find(item->Bases.begin(), item->Bases.end(), baseID) == item->Bases.end())
                continue;
            int const stage = (int)state->GetMissionNumber();
            if (stage < item->FromStage || stage > item->ToStage)
                continue;
            item->Desc.BaseID = baseID;
            unsigned long const handle = pub::GF::NewsBroadcastCreate(item->Desc);
            visit.NewsHandles.push_back(handle);
        }
        // The offers are copied without a reference; a second record for the player is
        // dropped.
        g_BaseVisits.insert(std::pair<unsigned int const, BaseVisit>(msg->PlayerID, visit));
    }

    // Case MISSION_RESPONSE of HandleMessage: a mission offer was answered.
    void CBaseSupport::OnMissionResponse(pub::Controller::MissionResponseMessage const* msg)
    {
        if (!msg->Accepted)
            return;
        CContentPlayerState* state = FindContentPlayerState(msg->PlayerID);
        if (msg->Kind == pub::Controller::MISSION_OFFER_VENDOR)
        {
            // A vendor offer. The original tests neither the visit lookup for end() nor state
            // for null; the port ignores the answer of a player who is not on a base or has no
            // state.
            std::map<unsigned int, BaseVisit>::iterator visit =
                g_BaseVisits.find(msg->PlayerID);
            if (visit == g_BaseVisits.end() || state == nullptr)
                return;
            std::list<BaseVendorOffer>& offers = visit->second.VendorOffers;
            std::list<BaseVendorOffer>::iterator offer = offers.begin();
            for (; offer != offers.end(); ++offer)
            {
                if (offer->OfferID == msg->OfferID)
                    break;
            }
            if (offer != offers.end())
            {
                FmtStr reason;
                bool accept = false;
                if (state->GetGroupLiveMission() == 0)
                {
                    int code = 0;
                    accept = offer->Data.Loader->CanAccept(offer->Data.Mission, &reason,
                                                             &code);
                    if (accept)
                    {
                        unsigned int controller = pub::Controller::Create(
                            "content.dll", offer->Data.Type.Data, offer->Data.Mission,
                            pub::Controller::ABOVE_NORMAL);
                        IDString noVnpc;
                        noVnpc.Clear();
                        state->JoinMissionAsGroup(controller, 0, &noVnpc, false, 0);
                        pub::Controller::MissionResponseMessage forward = *msg;
                        pub::Controller::_SendMessage(controller, pub::Controller::Message::MISSION_RESPONSE, &forward);
                    }
                }
                else
                {
                    reason.BeginMadLib(ALREADY_ON_MISSION_STRID);
                    reason.EndMadLib();
                }
                pub::GF::MissionVendorAcceptance(offer->VendorHandle, accept, reason,
                                                 msg->PlayerID);
                if (accept)
                {
                    // No ReleaseMission here, only Release.
                    pub::GF::MissionVendorOfferDestroy(&offer->VendorHandle);
                    offer->Data.Loader->Release();
                    offers.erase(offer);
                }
            }
        }
        else if (msg->Kind == pub::Controller::MISSION_OFFER_BAR_CHARACTER)
        {
            // A bar character's offer. Base and room are not null-tested here.
            CContentBase* base = state->GetBaseRecord();
            unsigned int roomID = state->GetLocationID();
            BaseRoomState* room = base->FindRoomState(&roomID);
            for (BarCharacterList::iterator it = room->Characters.begin();
                 it != room->Characters.end(); ++it)
            {
                if (it->CharacterID != msg->OfferID)
                    continue;
                if (it->Offer.Accept(state, &*it))
                {
                    it->SetBehavior(0xffffffff);
                    BarOffer noOffer;
                    it->SetOffer(&noOffer);
                }
            }
        }
        if (state == nullptr)
            return;
        StartRoomCharacterScripts(state);
    }

    // Retail: 0x06eb4ba0
    void CBaseSupport::HandleMessage(pub::Controller::Message messageID, void const* parms)
    {
        switch (messageID)
        {
        case pub::Controller::Message::BASE_ENTER:
            OnBaseEnter(static_cast<pub::Controller::BaseMessage const*>(parms));
            break;

        case pub::Controller::Message::BASE_EXIT:
        {
            // A player left a base.
            pub::Controller::BaseMessage const* msg =
                static_cast<pub::Controller::BaseMessage const*>(parms);
            FindContentPlayerState(msg->PlayerID);                            // result unused
            CContentBase* base = FindContentBaseInfo(&msg->BaseID);
            std::map<unsigned int, BaseVisit>::iterator visit = g_BaseVisits.find(msg->PlayerID);
            // The original asserts when the player has no visit record, then goes on to the
            // base test. Without a debugger the assertion ends the process in the original;
            // the port goes on without it.
            if (visit != g_BaseVisits.end())
            {
                for (std::vector<unsigned long>::iterator handle =
                         visit->second.NewsHandles.begin();
                     handle != visit->second.NewsHandles.end(); ++handle)
                    pub::GF::NewsBroadcastDestroy(&*handle);
                visit->second.NewsHandles.clear();
                ClearMissionVendorOffers(&visit->second);
                g_BaseVisits.erase(visit);
            }
            if (base == nullptr)
                break;
            if (BasePopHasPlayer(msg->PlayerID))
            {
                // The original asserts here (BasePop must have let the player go), which ends
                // the process without a debugger; with one it unloads the base anyway. The port
                // goes on without the assertion.
            }
            base->Unload();
            break;
        }

        case pub::Controller::Message::GF_OBJ_SELECT:
        {
            // The player talked to a bar character.
            pub::Controller::BarCharacterSelectMessage const* select =
                static_cast<pub::Controller::BarCharacterSelectMessage const*>(parms);
            CContentPlayerState* state = FindContentPlayerState(select->PlayerID);
            if (state == nullptr)
                break;
            CContentBase* base = state->GetBaseRecord();
            if (base == nullptr)
                break;
            BarCharacterList::iterator character;
            BaseRoomState* room = nullptr;
            if (!base->FindBarCharacter(&character, &room, select->CharacterID))
                break;
            state->RecordVnpcTalk(base->BaseID, character->Nickname.ID);
            character->CountTalk();
            if (character->Offer.Kind != BAR_OFFER_RUMOR)
            {
                StartRoomCharacterScripts(state);
                break;
            }
            state->AddRumor((unsigned int)character->Offer.Rumor->IDs[0]);
            // To controller 0.
            pub::Controller::RumorHeardMessage rumorMsg;
            rumorMsg.PlayerID = select->PlayerID;
            rumorMsg.Role.Clear();
            rumorMsg.Role = character->Role.Data;
            unsigned int const noController = 0;
            pub::Controller::_SendMessage(noController, pub::Controller::Message::RUMOR_HEARD, &rumorMsg);
            OnRumorTold(state, character);
            break;
        }

        case pub::Controller::Message::LOCATION_ENTER:
        case pub::Controller::Message::PLAYER_MISSION_CHANGED:
        {
            // One body in the original for both messages: the player's room restarts. The read
            // through LocationMessage serves PLAYER_MISSION_CHANGED too:
            // PlayerMissionChangedMessage holds its PlayerID at the same place.
            unsigned int const playerID =
                static_cast<pub::Controller::LocationMessage const*>(parms)->PlayerID;
            CContentPlayerState* state = FindContentPlayerState(playerID);
            if (state == nullptr)
                break;
            StartRoomCharacterScripts(state);
            break;
        }

        case pub::Controller::Message::MISSION_RESPONSE:
            OnMissionResponse(static_cast<pub::Controller::MissionResponseMessage const*>(parms));
            break;

        default:
            break;
        }
    }
} // namespace

std::map<unsigned int, BaseVisit> g_BaseVisits;

// Retail: 0x06eb55c0
void __cdecl RefreshMissionVendorOffers(CContentPlayerState* state)
{
    std::map<unsigned int, BaseVisit>::iterator visit = g_BaseVisits.find(state->GetPlayerID());
    if (visit == g_BaseVisits.end())
        return;
    ClearMissionVendorOffers(&visit->second);
    BuildMissionVendorOffers(state->GetBaseRecord(), &visit->second, state);
}

IDLL* CreateBaseSupport(char const* /*Name*/, unsigned int controllerID, void const* /*Parms*/)
{
    return new (std::nothrow) CBaseSupport(controllerID);
}

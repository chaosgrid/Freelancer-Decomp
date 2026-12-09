// CPlayerTradeOffer: one player's side of a trade in progress (money offered, accepted flag and
// the source player).
//
// Declared in PlayerTradeOffer.h.
//
// Retail: Common.dll, class CPlayerTradeOffer.

#include "Common/PlayerTradeOffer.h"

// Retail 0x0631d620 onwards, plus ICF-shared accessors.

// Retail: 0x0631d8a0
CPlayerTradeOffer::CPlayerTradeOffer()
    : m_SourcePlayerID(0)
    , m_TargetPlayerID(0)
    , m_TargetOffer(nullptr)
    , m_MoneyOffered(0)
    , m_Accepted(false)
{
}

// Retail: 0x0631d630
CPlayerTradeOffer::CPlayerTradeOffer(CPlayerTradeOffer const& other)
    : m_SourcePlayerID(other.m_SourcePlayerID)
    , m_TargetPlayerID(other.m_TargetPlayerID)
    , m_TargetOffer(other.m_TargetOffer)
    , m_List(other.m_List)
    , m_MoneyOffered(other.m_MoneyOffered)
    , m_Accepted(other.m_Accepted)
{
}

CPlayerTradeOffer& CPlayerTradeOffer::operator=(CPlayerTradeOffer const& other)
{
    // 0x0631d720. No self test beyond the list's own.
    m_SourcePlayerID = other.m_SourcePlayerID;
    m_TargetPlayerID = other.m_TargetPlayerID;
    m_TargetOffer = other.m_TargetOffer;
    m_List = other.m_List;
    m_MoneyOffered = other.m_MoneyOffered;
    m_Accepted = other.m_Accepted;
    return *this;
}

// Retail: 0x0631d8e0
CPlayerTradeOffer::~CPlayerTradeOffer()
{
}

unsigned long CPlayerTradeOffer::GetMoneyOffered()
{
    return m_MoneyOffered;
}

void CPlayerTradeOffer::SetMoneyOffered(unsigned long money)
{
    m_MoneyOffered = money;
}

bool CPlayerTradeOffer::GetAccepted()
{
    return m_Accepted;
}

void CPlayerTradeOffer::SetAccepted(bool accepted)
{
    m_Accepted = accepted;
}

void CPlayerTradeOffer::SetSourcePlayerID(unsigned int id)
{
    m_SourcePlayerID = id;
}

unsigned int CPlayerTradeOffer::GetTargetPlayerID()
{
    return m_TargetPlayerID;
}

void CPlayerTradeOffer::SetTargetPlayerID(unsigned int id)
{
    m_TargetPlayerID = id;
}

void CPlayerTradeOffer::SetTargetOffer(CPlayerTradeOffer* offer)
{
    m_TargetOffer = offer;
}

// Retail: 0x06261dc0
EquipDescList& CPlayerTradeOffer::GetList()
{
    return m_List;
}

// Retail: 0x062d1ad0
unsigned int CPlayerTradeOffer::GetSourcePlayerID()
{
    return m_SourcePlayerID;
}

// Retail: 0x0629fb90
CPlayerTradeOffer* CPlayerTradeOffer::GetTargetOffer()
{
    return m_TargetOffer;
}

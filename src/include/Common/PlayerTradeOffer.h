// CPlayerTradeOffer: one player's side of a trade in progress.
//
// Server.dll allocates two per trade in IServerImpl::InitiateTrade and keeps them in
// PlayerData::TradeOffer. All access goes through named members on both sides of the DLL
// boundary.
//
// Retail: Common.dll, class CPlayerTradeOffer.

#pragma once

#include "Exports.h"
#include "EquipDesc.h"

// CPlayerTradeOffer -- one per player while a trade is in progress.
class COMMON_API CPlayerTradeOffer
{
public:
    CPlayerTradeOffer();
    CPlayerTradeOffer(CPlayerTradeOffer const& other);
    CPlayerTradeOffer& operator=(CPlayerTradeOffer const& other);
    virtual ~CPlayerTradeOffer();

    unsigned int GetTargetPlayerID();
    unsigned long GetMoneyOffered();

    void SetMoneyOffered(unsigned long money);

    bool GetAccepted();

    // IServerImpl::AcceptTrade reads the flag for its mutual-accept check.
    void SetAccepted(bool accepted);

    void SetSourcePlayerID(unsigned int id);

    void SetTargetPlayerID(unsigned int id);

    void SetTargetOffer(CPlayerTradeOffer* offer);

    // The offered items.
    EquipDescList& GetList();
    unsigned int GetSourcePlayerID();
    CPlayerTradeOffer* GetTargetOffer();

private:
    unsigned int m_SourcePlayerID;
    unsigned int m_TargetPlayerID;
    CPlayerTradeOffer* m_TargetOffer;
    EquipDescList m_List;
    unsigned long m_MoneyOffered;
    bool m_Accepted;
};

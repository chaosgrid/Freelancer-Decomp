// Watchable, the head of a BaseWatcher chain, and CommReferrable, the holder of a message id
// prefix.
//
// Watchable's destructor and unwatch detach every watcher still pointing at the object. The
// classes are declared in common_net.h.
//
// Retail: Common.dll, classes Watchable and CommReferrable.

#include "common_net.h"
#include "common_ini.h" // INI_Reader -- CommReferrable::read_comm_ini_data
#include "common_goods.h" // BaseWatcher (the nodes of Watchable's chain)

// ===========================================================================
// Watchable
// ===========================================================================

Watchable::Watchable()
    : Head(nullptr)
{
}

Watchable::~Watchable()
{
    // .text:06280b30: JMP Watchable::unwatch (the count is discarded).
    unwatch();
}

Watchable& Watchable::operator=(const Watchable& Other)
{
    // Retail copies a single DWORD
    Head = Other.Head;
    return *this;
}

unsigned int Watchable::unwatch()
{
    // 0x063415e0: detaches every node and returns how many there were.
    unsigned int Count = 0;
    BaseWatcher* Node = Head;
    while (Node != nullptr)
    {
        BaseWatcher* const Next = Node->Next;
        Count++;
        Node->Watched = nullptr;
        Node->Next = nullptr;
        Node = Next;
    }
    Head = nullptr;
    return Count;
}

// ===========================================================================
// CommReferrable
// ===========================================================================

CommReferrable::CommReferrable()
{
    // .text:06261060
    MsgIdPrefix.Length = 0;
    MsgIdPrefix.Data[0] = '\0';
}

CommReferrable::CommReferrable(const CommReferrable& Other)
{
    // .text:06261080: the whole TString<64> block-copied.
    memcpy(&MsgIdPrefix, &Other.MsgIdPrefix, sizeof(MsgIdPrefix));
}

CommReferrable& CommReferrable::operator=(const CommReferrable& Other)
{
    // .text:062610a0: TString<64>::operator=(Other.MsgIdPrefix.Data) inlined; no self check.
    MsgIdPrefix = Other.MsgIdPrefix.Data;
    return *this;
}

bool CommReferrable::read_comm_ini_data(INI_Reader& Reader)
{
    // .text:0632e7b0
    if (!Reader.is_value("msg_id_prefix"))
        return false;

    MsgIdPrefix = Reader.get_value_string();
    return true;
}

TString<64> const& CommReferrable::GetMsgIdPrefix() const
{
    // .text:0632e7a0
    return MsgIdPrefix;
}

bool CommReferrable::HasVoiceInfo() const
{
    // .text:0629d860
    return MsgIdPrefix.Length != 0;
}

// Server-side proxy for one connected DirectPlay client: queues outgoing messages and sends
// them coalesced, and keeps per-client activity and send history.
//
// Class CDPClientProxy is declared in dalib_net.h; CDPServer creates and owns the proxies.
//
// Retail: DALib.dll, class CDPClientProxy.

#include "dalib_net.h"
#include "CDPNetCodec.h"

namespace
{
    // SendMsgs packs queued messages into one block of at most this many bytes (.text:065c37c7).
    const unsigned long kBatchSize = 0x400;
    // Deflate output buffer for one batch (.text:065c380a).
    const unsigned long kCompressedBatchSize = 0x800;
    // From this size on a message is sent raw: the client inflates every block into 0x7fff bytes
    // (CDPClient::DispatchMsgs .text:065c1e8b).
    const unsigned long kMaxCompressedMsgSize = 0x7fff;
}

// Retail DALib.dll.c CDPClientProxy::CDPClientProxy(void) @ 0x36b0.
CDPClientProxy::CDPClientProxy()
{
    LastActivityTime = timeGetTime();
    LastHistoryUpdateTime = LastActivityTime;
}

// Retail DALib.dll.c CDPClientProxy::~CDPClientProxy(void) @ 0x3710.
CDPClientProxy::~CDPClientProxy()
{
    // Retail (065c3710) leaves the send queue to CDPMsgList's destructor, which frees only the
    // list nodes; after a failed SendTo the queued copies are never sent. The port frees them.
    while (CDPMessage* const Msg = SendQueue.GetNextMsg())
    {
        free(Msg->Data);
        delete Msg;
    }
    Owner = nullptr;
    PlayerId = 0;
}

// Copy ctor @ 0x3f30 / operator= @ 0x4030 are the compiler's memberwise members (implicit).

// Retail DALib.dll.c CDPClientProxy::Send @ 0x3a00 -- queue a copy of Data for later coalesced
// transmission by SendMsgs.
bool CDPClientProxy::Send(void* Data, unsigned long Size)
{
    CDPMessage* const Message = new CDPMessage();
    Message->SenderId = PlayerId;
    Message->Size = Size;
    unsigned char* const Copy = (unsigned char*)(malloc(Size));
    memcpy(Copy, Data, Size);
    Message->Data = Copy;

    SendQueue.Lock();
    QueuedCount++;
    QueuedBytes += (int)Size;
    SendQueue.Add(Message);
    SendQueue.Unlock();

    // Retail discards SendMsgs' result; Send always returns true.
    SendMsgs();
    return true;
}

// Retail DALib.dll.c CDPClientProxy::SendMsgs @ 0x3730 (.text:065c3730..065c39ed) -- sends the
// queue in blocks. Messages are packed whole into a batch of up to 0x400 bytes; a message that does
// not fit sends the batch first, a message larger than a whole batch goes out on its own. A block
// goes out deflated when that is not larger, raw otherwise; nothing on the wire tells them apart,
// the client tries to inflate every block (CDPClient::DispatchMsgs). Every SendTo result is stored
// in bConnected, and nothing sets it back: after one failed send the proxy sends nothing more,
// SendMsgs returns false and Send keeps queueing.
bool CDPClientProxy::SendMsgs()
{
    // .text:065c3730: function-level static (guard .data:065ca1d0 bit 0, object .data:065ca1d8,
    // destroyed through atexit by .text:065c39f0), built before the connection test.
    static CDPNetCodec Codec;

    // .text:065c3764: not connected -- false, without taking the lock.
    if (!bConnected)
        return false;

    SendQueue.Lock();
    // .text:065c3783: an empty queue sends nothing and keeps LastActivityTime.
    if (SendQueue.PeekNextMsg() != nullptr)
    {
        LastActivityTime = timeGetTime();

        unsigned long BatchSize = 0;
        unsigned char Batch[kBatchSize];
        unsigned char CompressedBatch[kCompressedBatchSize];

        // .text:065c3799 / 065c397d: the connection is tested before every peek.
        while (bConnected)
        {
            CDPMessage* const Msg = SendQueue.PeekNextMsg();
            if (Msg == nullptr)
                break;

            if (Msg->Size + BatchSize <= kBatchSize)
            {
                // .text:065c37ce: it fits -- append it to the batch.
                memcpy(Batch + BatchSize, Msg->Data, Msg->Size);
                BatchSize += Msg->Size;
                QueuedBytes -= (int)(Msg->Size);
                QueuedCount--;
            }
            else if (BatchSize != 0)
            {
                // .text:065c380a: it does not fit -- send the batch. The message stays queued and is
                // taken again against the empty batch.
                if (Codec.Compress(Batch, BatchSize, CompressedBatch, sizeof(CompressedBatch)) &&
                    Codec.GetLastCompressedSize() <= BatchSize)
                    bConnected = Owner->SendTo(this, CompressedBatch, Codec.GetLastCompressedSize());
                else
                    bConnected = Owner->SendTo(this, Batch, BatchSize);
                BatchSize = 0;
                continue;
            }
            else
            {
                // .text:065c3862: larger than a whole batch -- the message goes out on its own. Its
                // counters drop before anything is sent.
                QueuedBytes -= (int)(Msg->Size);
                QueuedCount--;

                if (Msg->Size < kMaxCompressedMsgSize)
                {
                    // .text:065c3880: zlib asks for 0.1% + 12 bytes more than the input; retail
                    // allows 1% + 13.
                    const unsigned long CompressedMsgCapacity = Msg->Size * 101 / 100 + 13;
                    unsigned char* const CompressedMsg = (unsigned char*)(malloc(CompressedMsgCapacity));

                    // .text:065c389c: retail sends the batch here although it is empty (BatchSize is 0
                    // on this path), with the same deflated-or-raw choice as every batch: a
                    // zero-length send, made even when the malloc failed, whose result the next send
                    // overwrites.
                    if (Codec.Compress(Batch, 0, CompressedBatch, sizeof(CompressedBatch)) &&
                        Codec.GetLastCompressedSize() == 0)
                        // Not reached: Compress refuses fewer than 0x20 bytes.
                        bConnected = Owner->SendTo(this, CompressedBatch, Codec.GetLastCompressedSize());
                    else
                        bConnected = Owner->SendTo(this, Batch, 0);

                    if (CompressedMsg != nullptr)
                    {
                        // .text:065c3900: deflated when that is not larger, raw otherwise.
                        if (Codec.Compress(Msg->Data, Msg->Size, CompressedMsg, CompressedMsgCapacity) &&
                            Codec.GetLastCompressedSize() <= Msg->Size)
                            bConnected = Owner->SendTo(this, CompressedMsg, Codec.GetLastCompressedSize());
                        else
                            bConnected = Owner->SendTo(this, Msg->Data, Msg->Size);
                        free(CompressedMsg);
                    }
                    else
                    {
                        // .text:065c393b: no buffer -- raw.
                        bConnected = Owner->SendTo(this, Msg->Data, Msg->Size);
                    }
                }
                else
                {
                    // .text:065c394c: 0x7fff bytes or more -- raw, without the empty batch.
                    bConnected = Owner->SendTo(this, Msg->Data, Msg->Size);
                }
            }

            // .text:065c395d: the message leaves the queue whether or not its send succeeded.
            SendQueue.GetNextMsg();
            free(Msg->Data);
            delete Msg;
        }

        // .text:065c3988: the rest of the batch, if the proxy is still connected.
        if (bConnected && BatchSize != 0)
        {
            if (Codec.Compress(Batch, BatchSize, CompressedBatch, sizeof(CompressedBatch)) &&
                Codec.GetLastCompressedSize() <= BatchSize)
                bConnected = Owner->SendTo(this, CompressedBatch, Codec.GetLastCompressedSize());
            else
                bConnected = Owner->SendTo(this, Batch, BatchSize);
        }
    }
    SendQueue.Unlock();
    // .text:065c39e4: true on every path past the connection test, whatever the sends returned.
    return true;
}

// Retail DALib.dll.c CDPClientProxy::Disconnect @ 0x3ac0.
bool CDPClientProxy::Disconnect()
{
    Owner->DisconnectClient(PlayerId);
    return true;
}

// Retail DALib.dll.c CDPClientProxy::GetConnectionStats @ 0x3ad0.
bool CDPClientProxy::GetConnectionStats(DPN_CONNECTION_INFO* Info)
{
    if (Owner == nullptr)
        return false;
    return Owner->GetConnectionStats(this, Info);
}

// Retail .text:065c3b00 (+0x58).
double CDPClientProxy::GetLinkSaturation()
{
    return LinkSaturation;
}

// Retail .text:065c3af0: empty (ICF-shared with IDPMsgHandler::OnConnect / OnAddHost). Called for
// DPN_MSGID_SEND_COMPLETE by CDPServer::HandleDPServerMsg.
void CDPClientProxy::OnMsgSent(unsigned long SendTime)
{
    (void)SendTime;
}

// Retail DALib.dll.c CDPClientProxy::UpdateQueueHistory @ 0x3b10 -- 3-slot rolling history of
// queued bytes (own + CDPServer-side, via GetSendQBytes), refreshed at most once/second;
// LinkSaturation = average(history) / 3 * 0.0005.
void CDPClientProxy::UpdateQueueHistory()
{
    const DWORD Now = timeGetTime();
    if (Now - LastHistoryUpdateTime <= 1000)
        return;
    LastHistoryUpdateTime = Now;

    const unsigned int ServerSideBytes = Owner != nullptr ? Owner->GetSendQBytes(this) : 0;
    const unsigned int CurrentBytes = ServerSideBytes + (unsigned int)QueuedBytes;

    QueueHistory[2] = QueueHistory[1];
    QueueHistory[1] = QueueHistory[0];
    QueueHistory[0] = CurrentBytes;

    const unsigned long Sum = QueueHistory[0] + QueueHistory[1] + QueueHistory[2];
    LinkSaturation = (double)(Sum / 3) * 0.0005;
}

// Retail DALib.dll.c CDPClientProxy::GetSendQSize @ 0x3b80.
unsigned int CDPClientProxy::GetSendQSize()
{
    const unsigned int ServerSide = Owner != nullptr ? Owner->GetSendQSize(this) : 0;
    return ServerSide + (unsigned int)QueuedCount;
}

// Retail DALib.dll.c CDPClientProxy::GetSendQBytes @ 0x3ba0.
unsigned int CDPClientProxy::GetSendQBytes()
{
    const unsigned int ServerSide = Owner != nullptr ? Owner->GetSendQBytes(this) : 0;
    return ServerSide + (unsigned int)QueuedBytes;
}

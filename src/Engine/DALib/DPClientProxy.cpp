// Server-side proxy for one connected DirectPlay client: queues outgoing messages and sends
// them coalesced, and keeps per-client activity and send history.
//
// Class CDPClientProxy is declared in Net.h; CDPServer creates and owns the proxies.
//
// Retail: DALib.dll, class CDPClientProxy.

#include "DALib/Net.h"
#include "DPNetCodec.h"

// Constants local to this file.
namespace
{
    // SendMsgs packs queued messages into one block of at most this many bytes (.text:065c37c7).
    const unsigned long BATCH_SIZE = 0x400;
    // Deflate output buffer for one batch (.text:065c380a).
    const unsigned long COMPRESSED_BATCH_SIZE = 0x800;
    // From this size on a message is sent raw: the client inflates every block into 0x7fff bytes
    // (CDPClient::DispatchMsgs .text:065c1e8b).
    const unsigned long MAX_COMPRESSED_MSG_SIZE = 0x7fff;
} // namespace

// Retail DALib.dll.c CDPClientProxy::CDPClientProxy(void) @ 0x36b0.
CDPClientProxy::CDPClientProxy()
{
    m_LastActivityTime = timeGetTime();
    m_LastHistoryUpdateTime = m_LastActivityTime;
}

// Retail DALib.dll.c CDPClientProxy::~CDPClientProxy(void) @ 0x3710.
CDPClientProxy::~CDPClientProxy()
{
    // Retail (065c3710) leaves the send queue to CDPMsgList's destructor, which frees only the
    // list nodes; after a failed SendTo the queued copies are never sent. The port frees them.
    while (CDPMessage* const msg = m_SendQueue.GetNextMsg())
    {
        free(msg->m_Data);
        delete msg;
    }
    m_Owner = nullptr;
    m_PlayerID = 0;
}

// Copy ctor @ 0x3f30 / operator= @ 0x4030 are the compiler's memberwise members (implicit).

// Retail DALib.dll.c CDPClientProxy::Send @ 0x3a00 -- queue a copy of data for later coalesced
// transmission by SendMsgs.
bool CDPClientProxy::Send(void* data, unsigned long size)
{
    CDPMessage* const message = new CDPMessage();
    message->m_SenderID = m_PlayerID;
    message->m_Size = size;
    unsigned char* const copy = (unsigned char*)(malloc(size));
    memcpy(copy, data, size);
    message->m_Data = copy;

    m_SendQueue.Lock();
    m_QueuedCount++;
    m_QueuedBytes += (int)size;
    m_SendQueue.Add(message);
    m_SendQueue.Unlock();

    // Retail discards SendMsgs' result; Send always returns true.
    SendMsgs();
    return true;
}

// Retail DALib.dll.c CDPClientProxy::SendMsgs @ 0x3730 (.text:065c3730..065c39ed) -- sends the
// queue in blocks. Messages are packed whole into a batch of up to 0x400 bytes; a message that does
// not fit sends the batch first, a message larger than a whole batch goes out on its own. A block
// goes out deflated when that is not larger, raw otherwise; nothing on the wire tells them apart,
// the client tries to inflate every block (CDPClient::DispatchMsgs). Every SendTo result is stored
// in m_Connected, and nothing sets it back: after one failed send the proxy sends nothing more,
// SendMsgs returns false and Send keeps queueing.
bool CDPClientProxy::SendMsgs()
{
    // .text:065c3730: function-level static (guard .data:065ca1d0 bit 0, object .data:065ca1d8,
    // destroyed through atexit by .text:065c39f0), built before the connection test.
    static DPNetCodec codec;

    // .text:065c3764: not connected -- false, without taking the lock.
    if (!m_Connected)
        return false;

    m_SendQueue.Lock();
    // .text:065c3783: an empty queue sends nothing and keeps m_LastActivityTime.
    if (m_SendQueue.PeekNextMsg() != nullptr)
    {
        m_LastActivityTime = timeGetTime();

        unsigned long batchSize = 0;
        unsigned char batch[BATCH_SIZE];
        unsigned char compressedBatch[COMPRESSED_BATCH_SIZE];

        // .text:065c3799 / 065c397d: the connection is tested before every peek.
        while (m_Connected)
        {
            CDPMessage* const msg = m_SendQueue.PeekNextMsg();
            if (msg == nullptr)
                break;

            if (msg->m_Size + batchSize <= BATCH_SIZE)
            {
                // .text:065c37ce: it fits -- append it to the batch.
                memcpy(batch + batchSize, msg->m_Data, msg->m_Size);
                batchSize += msg->m_Size;
                m_QueuedBytes -= (int)(msg->m_Size);
                m_QueuedCount--;
            }
            else if (batchSize != 0)
            {
                // .text:065c380a: it does not fit -- send the batch. The message stays queued and is
                // taken again against the empty batch.
                if (codec.Compress(batch, batchSize, compressedBatch, sizeof(compressedBatch)) &&
                    codec.GetLastCompressedSize() <= batchSize)
                    m_Connected = m_Owner->SendTo(this, compressedBatch, codec.GetLastCompressedSize());
                else
                    m_Connected = m_Owner->SendTo(this, batch, batchSize);
                batchSize = 0;
                continue;
            }
            else
            {
                // .text:065c3862: larger than a whole batch -- the message goes out on its own. Its
                // counters drop before anything is sent.
                m_QueuedBytes -= (int)(msg->m_Size);
                m_QueuedCount--;

                if (msg->m_Size < MAX_COMPRESSED_MSG_SIZE)
                {
                    // .text:065c3880: zlib asks for 0.1% + 12 bytes more than the input; retail
                    // allows 1% + 13.
                    const unsigned long compressedMsgCapacity = msg->m_Size * 101 / 100 + 13;
                    unsigned char* const compressedMsg = (unsigned char*)(malloc(compressedMsgCapacity));

                    // .text:065c389c: retail sends the batch here although it is empty (batchSize is 0
                    // on this path), with the same deflated-or-raw choice as every batch: a
                    // zero-length send, made even when the malloc failed, whose result the next send
                    // overwrites.
                    if (codec.Compress(batch, 0, compressedBatch, sizeof(compressedBatch)) &&
                        codec.GetLastCompressedSize() == 0)
                        // Not reached: Compress refuses fewer than 0x20 bytes.
                        m_Connected = m_Owner->SendTo(this, compressedBatch, codec.GetLastCompressedSize());
                    else
                        m_Connected = m_Owner->SendTo(this, batch, 0);

                    if (compressedMsg != nullptr)
                    {
                        // .text:065c3900: deflated when that is not larger, raw otherwise.
                        if (codec.Compress(msg->m_Data, msg->m_Size, compressedMsg, compressedMsgCapacity) &&
                            codec.GetLastCompressedSize() <= msg->m_Size)
                            m_Connected = m_Owner->SendTo(this, compressedMsg, codec.GetLastCompressedSize());
                        else
                            m_Connected = m_Owner->SendTo(this, msg->m_Data, msg->m_Size);
                        free(compressedMsg);
                    }
                    else
                    {
                        // .text:065c393b: no buffer -- raw.
                        m_Connected = m_Owner->SendTo(this, msg->m_Data, msg->m_Size);
                    }
                }
                else
                {
                    // .text:065c394c: 0x7fff bytes or more -- raw, without the empty batch.
                    m_Connected = m_Owner->SendTo(this, msg->m_Data, msg->m_Size);
                }
            }

            // .text:065c395d: the message leaves the queue whether or not its send succeeded.
            m_SendQueue.GetNextMsg();
            free(msg->m_Data);
            delete msg;
        }

        // .text:065c3988: the rest of the batch, if the proxy is still connected.
        if (m_Connected && batchSize != 0)
        {
            if (codec.Compress(batch, batchSize, compressedBatch, sizeof(compressedBatch)) &&
                codec.GetLastCompressedSize() <= batchSize)
                m_Connected = m_Owner->SendTo(this, compressedBatch, codec.GetLastCompressedSize());
            else
                m_Connected = m_Owner->SendTo(this, batch, batchSize);
        }
    }
    m_SendQueue.Unlock();
    // .text:065c39e4: true on every path past the connection test, whatever the sends returned.
    return true;
}

// Retail DALib.dll.c CDPClientProxy::Disconnect @ 0x3ac0.
bool CDPClientProxy::Disconnect()
{
    m_Owner->DisconnectClient(m_PlayerID);
    return true;
}

// Retail DALib.dll.c CDPClientProxy::GetConnectionStats @ 0x3ad0.
bool CDPClientProxy::GetConnectionStats(DPN_CONNECTION_INFO* info)
{
    if (m_Owner == nullptr)
        return false;
    return m_Owner->GetConnectionStats(this, info);
}

// Retail .text:065c3b00 (+0x58).
double CDPClientProxy::GetLinkSaturation()
{
    return m_LinkSaturation;
}

// Retail .text:065c3af0: empty (ICF-shared with IDPMsgHandler::OnConnect / OnAddHost). Called for
// DPN_MSGID_SEND_COMPLETE by CDPServer::HandleDPServerMsg.
void CDPClientProxy::OnMsgSent(unsigned long sendTime)
{
    (void)sendTime;
}

// Retail DALib.dll.c CDPClientProxy::UpdateQueueHistory @ 0x3b10 -- 3-slot rolling history of
// queued bytes (own + CDPServer-side, via GetSendQBytes), refreshed at most once/second;
// m_LinkSaturation = average(history) / 3 * 0.0005.
void CDPClientProxy::UpdateQueueHistory()
{
    const DWORD now = timeGetTime();
    if (now - m_LastHistoryUpdateTime <= 1000)
        return;
    m_LastHistoryUpdateTime = now;

    const unsigned int serverSideBytes = m_Owner != nullptr ? m_Owner->GetSendQBytes(this) : 0;
    const unsigned int currentBytes = serverSideBytes + (unsigned int)m_QueuedBytes;

    m_QueueHistory[2] = m_QueueHistory[1];
    m_QueueHistory[1] = m_QueueHistory[0];
    m_QueueHistory[0] = currentBytes;

    const unsigned long sum = m_QueueHistory[0] + m_QueueHistory[1] + m_QueueHistory[2];
    m_LinkSaturation = (double)(sum / 3) * 0.0005;
}

// Retail DALib.dll.c CDPClientProxy::GetSendQSize @ 0x3b80.
unsigned int CDPClientProxy::GetSendQSize()
{
    const unsigned int serverSide = m_Owner != nullptr ? m_Owner->GetSendQSize(this) : 0;
    return serverSide + (unsigned int)m_QueuedCount;
}

// Retail DALib.dll.c CDPClientProxy::GetSendQBytes @ 0x3ba0.
unsigned int CDPClientProxy::GetSendQBytes()
{
    const unsigned int serverSide = m_Owner != nullptr ? m_Owner->GetSendQBytes(this) : 0;
    return serverSide + (unsigned int)m_QueuedBytes;
}

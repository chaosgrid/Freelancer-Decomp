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
    // SendMsgs packs queued messages into one block of at most this many bytes.
    const unsigned long BATCH_SIZE = 0x400;
    // Deflate output buffer for one batch.
    const unsigned long COMPRESSED_BATCH_SIZE = 0x800;
    // From this size on a message is sent raw: the client inflates every block into 0x7fff bytes
    // (CDPClient::DispatchMsgs).
    const unsigned long MAX_COMPRESSED_MSG_SIZE = 0x7fff;
} // namespace

// Retail: 0x065c36b0
CDPClientProxy::CDPClientProxy()
{
    m_LastActivityTime = timeGetTime();
    m_LastHistoryUpdateTime = m_LastActivityTime;
}

// Retail: 0x065c3710
CDPClientProxy::~CDPClientProxy()
{
    // The original leaves the send queue to CDPMsgList's destructor, which frees only the list
    // nodes; after a failed SendTo the queued copies are never sent and leak. Here they are
    // freed.
    while (CDPMessage* const msg = m_SendQueue.GetNextMsg())
    {
        free(msg->Data);
        delete msg;
    }
    m_Owner = nullptr;
    m_PlayerID = 0;
}

// The copy constructor and operator= are the compiler's memberwise ones (implicit).

// Queues a copy of data for later coalesced transmission by SendMsgs.
// Retail: 0x065c3a00
bool CDPClientProxy::Send(void* data, unsigned long size)
{
    CDPMessage* const message = new CDPMessage();
    message->SenderID = m_PlayerID;
    message->Size = size;
    unsigned char* const copy = (unsigned char*)(malloc(size));
    memcpy(copy, data, size);
    message->Data = copy;

    m_SendQueue.Lock();
    m_QueuedCount++;
    m_QueuedBytes += (int)size;
    m_SendQueue.Add(message);
    m_SendQueue.Unlock();

    // SendMsgs' result is dropped; Send always returns true, as in the original.
    SendMsgs();
    return true;
}

// Sends the queue in blocks. Messages are packed whole into a batch of up to 0x400 bytes; a
// message that does not fit sends the batch first, a message larger than a whole batch goes out
// on its own. A block goes out deflated when that is not larger, raw otherwise; nothing on the
// wire tells them apart, the client tries to inflate every block (CDPClient::DispatchMsgs).
// Every SendTo result is stored in m_Connected, and nothing sets it back: after one failed send
// the proxy sends nothing more, SendMsgs returns false and Send keeps queueing.
// Retail: 0x065c3730
bool CDPClientProxy::SendMsgs()
{
    // A function-level static, built before the connection test and destroyed at exit.
    static DPNetCodec codec;

    // Not connected: false, without taking the lock.
    if (!m_Connected)
        return false;

    m_SendQueue.Lock();
    // An empty queue sends nothing and keeps m_LastActivityTime.
    if (m_SendQueue.PeekNextMsg() != nullptr)
    {
        m_LastActivityTime = timeGetTime();

        unsigned long batchSize = 0;
        unsigned char batch[BATCH_SIZE];
        unsigned char compressedBatch[COMPRESSED_BATCH_SIZE];

        // The connection is tested before every peek.
        while (m_Connected)
        {
            CDPMessage* const msg = m_SendQueue.PeekNextMsg();
            if (msg == nullptr)
                break;

            if (msg->Size + batchSize <= BATCH_SIZE)
            {
                // It fits: append it to the batch.
                memcpy(batch + batchSize, msg->Data, msg->Size);
                batchSize += msg->Size;
                m_QueuedBytes -= (int)(msg->Size);
                m_QueuedCount--;
            }
            else if (batchSize != 0)
            {
                // It does not fit: send the batch. The message stays queued and is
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
                // Larger than a whole batch: the message goes out on its own. Its
                // counters drop before anything is sent.
                m_QueuedBytes -= (int)(msg->Size);
                m_QueuedCount--;

                if (msg->Size < MAX_COMPRESSED_MSG_SIZE)
                {
                    // zlib asks for 0.1% + 12 bytes more than the input; the original allows
                    // 1% + 13.
                    const unsigned long compressedMsgCapacity = msg->Size * 101 / 100 + 13;
                    unsigned char* const compressedMsg = (unsigned char*)(malloc(compressedMsgCapacity));

                    // As in the original, the batch is sent here although it is empty (batchSize
                    // is 0 on this path), with the same deflated-or-raw choice as every batch: a
                    // zero-length send, made even when the malloc failed, whose result the next
                    // send overwrites.
                    if (codec.Compress(batch, 0, compressedBatch, sizeof(compressedBatch)) &&
                        codec.GetLastCompressedSize() == 0)
                        // Not reached: Compress refuses fewer than 0x20 bytes.
                        m_Connected = m_Owner->SendTo(this, compressedBatch, codec.GetLastCompressedSize());
                    else
                        m_Connected = m_Owner->SendTo(this, batch, 0);

                    if (compressedMsg != nullptr)
                    {
                        // Deflated when that is not larger, raw otherwise.
                        if (codec.Compress(msg->Data, msg->Size, compressedMsg, compressedMsgCapacity) &&
                            codec.GetLastCompressedSize() <= msg->Size)
                            m_Connected = m_Owner->SendTo(this, compressedMsg, codec.GetLastCompressedSize());
                        else
                            m_Connected = m_Owner->SendTo(this, msg->Data, msg->Size);
                        free(compressedMsg);
                    }
                    else
                    {
                        // No buffer: raw.
                        m_Connected = m_Owner->SendTo(this, msg->Data, msg->Size);
                    }
                }
                else
                {
                    // 0x7fff bytes or more: raw, without the empty batch.
                    m_Connected = m_Owner->SendTo(this, msg->Data, msg->Size);
                }
            }

            // The message leaves the queue whether or not its send succeeded.
            m_SendQueue.GetNextMsg();
            free(msg->Data);
            delete msg;
        }

        // The rest of the batch, if the proxy is still connected.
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
    // True on every path past the connection test, whatever the sends returned.
    return true;
}

// Retail: 0x065c3ac0
bool CDPClientProxy::Disconnect()
{
    m_Owner->DisconnectClient(m_PlayerID);
    return true;
}

// Retail: 0x065c3ad0
bool CDPClientProxy::GetConnectionStats(DPN_CONNECTION_INFO* info)
{
    if (m_Owner == nullptr)
        return false;
    return m_Owner->GetConnectionStats(this, info);
}

// Retail: 0x065c3b00
double CDPClientProxy::GetLinkSaturation()
{
    return m_LinkSaturation;
}

// Empty. Called for DPN_MSGID_SEND_COMPLETE by CDPServer::HandleDPServerMsg.
// Retail: 0x065c3af0
void CDPClientProxy::OnMsgSent(unsigned long sendTime)
{
    (void)sendTime;
}

// A 3-slot rolling history of queued bytes (own + CDPServer-side, via GetSendQBytes), refreshed
// at most once a second; m_LinkSaturation is the integer average of the history times 0.0005.
// Retail: 0x065c3b10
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

// Retail: 0x065c3b80
unsigned int CDPClientProxy::GetSendQSize()
{
    const unsigned int serverSide = m_Owner != nullptr ? m_Owner->GetSendQSize(this) : 0;
    return serverSide + (unsigned int)m_QueuedCount;
}

// Retail: 0x065c3ba0
unsigned int CDPClientProxy::GetSendQBytes()
{
    const unsigned int serverSide = m_Owner != nullptr ? m_Owner->GetSendQBytes(this) : 0;
    return serverSide + (unsigned int)m_QueuedBytes;
}

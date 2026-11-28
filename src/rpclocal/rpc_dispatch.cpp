// The server-to-client dispatcher: takes a received packet, finds its payload codec by channel
// and opcode, and delivers it to the real IClient in freelancer.exe (or to the chat client for
// channel 1 opcode 5).
//
// Channel = header >> 16, opcode = header & 0xfff. Channel 1 handles opcodes 1..0x1d and channel
// 2 handles 1..0x5b; anything else is dropped. Each case is the Deliver of a codec in
// rpc_payload_ch1.cpp or rpc_payload_ch2.cpp.
//
// Retail: rpclocal.dll, IServerImpl::HandlePacket.

#include "rpc_transport.h"
#include "rpc_payloads.h"
#include "rpc_iclient.h"
#include "common_server_types.h"

// The real IClient inside freelancer.exe is at .data:0x06dbbcd8, the chat client at
// .data:0x06dbbcd4.

// ---------------------------------------------------------------------------
// retail IServerImpl::HandlePacket (0x06d81170)
// ---------------------------------------------------------------------------
bool RpcHandleIncomingPacket(FPacketBase* Packet) {
    // No packet test. Jump tables: channel 1 at .text:06d83cb0, channel 2 at .text:06d83b44;
    // every slot holding 06d83b1f is the default branch.
    //
    // Every non-default slot of both tables has exactly one Deliver in GChannel1Codecs /
    // GChannel2Codecs, and none of the default slots has one (ch1 defaults 3,6,7,9,a,b,c,d;
    // ch2 defaults 9,c,12,18,1b,1c,36,3a,3b,50; 21 + 81 = 102 codecs). A missing codec
    // therefore IS the default branch. Each case calls through the real client untested,
    // so no null test here either.
    const FRpcPayloadCodec* Codec = RpcFindPayloadCodec(Packet->GetChannel(), Packet->GetOpcode());
    if (Codec == nullptr) {
        return false;
    }
    return Codec->Deliver(Packet, GRealClient, GRealChatClient);
}

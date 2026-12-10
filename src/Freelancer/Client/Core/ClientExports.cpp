// The exported client facades of freelancer.exe: the IClientImpl object `Client` and its two
// getters, plus the IClient special members.
//
// The IClient slot bodies live in Network/IClientImpl.cpp and IClientS.cpp (see
// IClientImpl.h); retail Server, rpclocal and remoteserver reach them through these
// exports.
//
// Retail: freelancer.exe, the exports of Client.

#include "Freelancer/IClientImpl.h"
// CMD5Hash: nothing in this file calls it. The original exe compiled MD5Hash.h with the class
// dllexport and so exports its own copy constructor, operator=, GetStatePtr and vtable; including
// the header here emits them (MD5HASH_API = dllexport under FREELANCER_EXPORTS). Every other
// member resolves to DALib.lib's import thunks.
#include "DALib/MD5Hash.h"

// IClient special members — same trivial bodies Server/rpclocal define for their
// own link of this abstract base (exe does not import Server's copies).
IClient::IClient() {}
IClient::IClient(const IClient& other) { (void)other; }
IClient& IClient::operator=(const IClient& other)
{
    (void)other;
    return *this;
}

// The client object, exported under the data name `Client`; remoteserver.dll imports it. Its
// static initializer is IClientImpl's constructor (IClientImpl.cpp).
IClientImpl g_Client;

// Retail: 0x005b0860
extern "C" __declspec(dllexport) IClient* GetClientInterface()
{
    return static_cast<IClient*>(&g_Client);
}

// The IChatClient sub-object of the client object.
// Retail: 0x005b0870
extern "C" __declspec(dllexport) IChatClient* GetChatClientInterface()
{
    return static_cast<IChatClient*>(&g_Client);
}

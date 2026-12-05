# The list server protocol

This page specifies what the list server library `gundll.dll` puts on the wire and what it accepts, so that a list server can be written from it. The library is described in [gundll.md](gundll.md). The original library and the rebuilt one behave the same on the wire; everything below holds for both.

Both programs of the game are clients of the list server: the dedicated server (`FLServer.exe`) registers itself, the game client fetches the list. Both connect with the same library and the same handshake. The project's list server, written from this page, is described in [listserver.md](../listserver.md).

Statements marked **inferred** are not read from the client's code. They describe what a list server has to do, or what the original list server presumably did, as far as the client allows a conclusion. The section "What is inferred" collects them.

Addresses in this page are those of the original `gundll.dll` unless another module is named.

## Transport

- **DirectPlay 8, client and server, over UDP.** The library creates an `IDirectPlay8Client` and connects through the TCP/IP service provider (`CLSID_DP8SP_TCPIP {EBFE7BA0-628D-11D2-AE0F-006097B01411}`). The list server is a DirectPlay 8 server (`IDirectPlay8Server`) of a client/server session. There is no traffic outside DirectPlay; the library opens a UDP socket only to find a free local port, and closes it at once.
- **Host and port.** Both programs take them from `freelancer.ini`, section `[ListServer]`, keys `hostname` and `port` (see [freelancer-ini.md](../ini/freelancer-ini.md)). The `freelancer.ini` in `bin\` names port 2300. The host text is converted to UTF-16 in the ANSI code page (at most 64 characters) and given to DirectPlay as the address component `hostname`, so DirectPlay resolves names. The local port is any free UDP port.
- **Application.** The connect names the application GUID `{A690F026-26F0-4E57-ACA0-ECF868E48D21}`: the client has it built in, the dedicated server takes `[Freelancer] AppGUID` of `freelancer.ini`, which is this GUID in the stock file. The instance GUID is `GUID_NULL`. A list server hosts its session with this application GUID; any session name.
- **Connect parameters** (`0x10030610`): application description of 0x48 bytes with `DPNSESSION_CLIENT_SERVER`, no password, no security descriptor, no credentials, no user connect data, asynchronous. The library sets no DirectPlay capabilities: connect retries, keep-alives and the time-out of a dead link are DirectPlay's defaults.
- **Accepting.** Accept every connect without a password. Send no reply data with the accept: the client reads connect reply data as transport records and messages, and hands such messages to the game before the "connected" event. A refused connect reaches the game as `E_ACCESSDENIED` (status 4), any other connect failure as `0xC1120401`.
- **One message per DirectPlay message.** A message is one XML element as UTF-8 text with a terminating NUL byte. There is no binary header and no length field. Several elements in one DirectPlay message are not split: the client reads the first and ignores the rest.
- **Sending.** The client sends every message with `DPNSEND_GUARANTEED | DPNSEND_NOCOPY`, normal priority, no time-out. A list server sends guaranteed as well (inferred: the client has no retransmission or ordering of its own).
- **Size.** The client reads the size of a received DirectPlay message as 16 bits (`0x1002fc44`). A message must therefore be shorter than 65,536 bytes, NUL included; keep messages well below that. The client converts the text to UTF-16 and parses it in one buffer; it sends nothing larger itself (the dedicated server's HostData is below 1.5 KB). On the server side, `dwMaxRecvMsgSize` of DirectPlay 9's `DPN_CAPS_EX` (`IDirectPlay8Server::SetCaps`) makes DirectPlay discard a larger message as it arrives, without assembling it; the connection stays and the message never reaches the server's handler.
- **The first two bytes.** The client reads the first two bytes of a message as a little-endian 16-bit number. A value below 1000 marks a transport record (below), any other value application data, which runs to the end of the message. Any text that starts with `<` and a letter gives a value above 1000. A message must have at least two bytes, the last of which is NUL; a message without the NUL at its end is dropped.
- **Transport records.** Values below 1000 belong to the library's transport: type 0 is an 8-byte latency probe, type 1 a clock record (an 8-byte head and data). A list server needs none of them and sends none. The original client never returns from a message that holds a record of type 2 to 999 or a clock record whose offset and length fields add up to `0xfff8`, nor from a message of one byte; it hangs the game's thread (see [retail_bugs_fixed.md](../retail_bugs_fixed.md)).
- **End of a connection.** The client ends a connection with DirectPlay's `Close`; the server sees the player leave. A lost link is found by DirectPlay's keep-alives.

## Text format

```
<Name attr="value" attr="value" />
<Name attr="value" > children </Name>
```

- The element name selects the message type; the type code is not on the wire. Element and attribute names are matched without regard to the case of A to Z; end tags must repeat the start tag's name exactly.
- **Values.** Double quotes only. The four entities `&quot;` `&amp;` `&lt;` `&gt;` are the only ones decoded (case-sensitive); any other `&` sequence is an error (`0xC1121C06`). There are no numeric character references, comments, declarations, processing instructions or CDATA sections. The library's writer escapes exactly these four characters in values and nothing else.
- **Numbers.** Decimal, signed 32-bit, digits and at most one `-` (`%d`). The correlation value `Cx` and the result `HR` are written as `0x` and lowercase hexadecimal digits (`0x%x`); the reader decodes the letters `A` to `F` wrongly, so write them in lowercase.
- **Headers.** Every request carries `Cx`; every response carries `Cx` and `HR`, both required when the client parses them. A response echoes the `Cx` of its request. Local events carry neither.
- **Binary values** are child elements `<Name Val="..."/>`. The reader takes the first attribute of the child, whatever its name. The value is coded with the 64 characters `abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!.` (values 0 to 63): each group of three bytes is taken as one little-endian 24-bit number `v = b0 | b1 << 8 | b2 << 16` and written as four characters `v & 63`, `(v >> 6) & 63`, `(v >> 12) & 63`, `(v >> 18) & 63`; a last group of one or two bytes gives two or three characters in the same way. There is no padding. The decoder refuses a character outside the alphabet and left-over bits that are not zero (`0xC112000C`).
- **Limits of the reader.** Names start with a letter and continue with letters, digits and `_`, ASCII only; an element name has at most 126 characters, an attribute name at most 127. At most 63 attributes per element, at most 128 levels of nesting. Whitespace is space, tab, CR and LF, allowed between attributes, around `=` and before `>`. An element holds either text or child elements, not both. Repeated attributes are kept; a lookup by name finds the first. Whatever follows the root element is not read.
- **Form of the library's own texts.** A space follows `<Name` and every attribute, and the end tag is followed by a space: `<Page Cx="0x0" Vid="101" PageNo="0" Num="0" Str="" />`, `...</ConInfo> `. A list server need not copy the spacing.

## Messages

Type codes are `0xSDKK`: S the service (1 connection, 7 hosting and browsing), D the direction (1 request, 2 response, 3 local event). The messages the game uses:

| Code | Element | Direction | Attributes; children | Used by |
|---|---|---|---|---|
| `0x1100` | `Connect` | client to server | `Cx`, `ProtoVer="3.3"` | both |
| `0x1200` | `ConnectRes` | server to client | `Cx`, `HR`, `Random`; `<RSAKey Val/>` | both |
| `0x1103` | `ConInfo` | client to server | `Cx`, `Locale`, `AppGuid`; `<CdKey Val/>`, `<Random Val/>` | both |
| `0x1203` | `ConInfoRes` | server to client | `Cx`, `HR`, `Time` | both |
| `0x7100` | `HostData` | client to server | `Cx`; `<HostData>` with `<New>`, `<Mod>`, `<Del>` | dedicated server |
| `0x7200` | `HostDataRes` | server to client | `Cx`, `HR` | dedicated server |
| `0x7104` | `Page` | client to server | `Cx`, `Vid`, `PageNo`, `Num`, `Str` | client |
| `0x7204` | `PageRes` | server to client | `Cx`, `HR`, `Cnt`, `Vid`, `VIdx`, `VTotal`; `<Row/>` per row | client |

The local events ConnectEv (`0x1300`), DisconnectEv (`0x1301`) and ConnectFailedEv (`0x1302`) never travel. The full table of element names (184 entries) is `g_GunMessageNames` in `src/include/GunDll/Protocol.h`; the fields of every class are in `src/Network/GunDll/GunMessageTable.h`. An element the client does not know is dropped (`0xC112000E`); a known element of another service reaches the game's reader, which ignores it. Neither affects the connection.

The game never sends the other browsing requests `ViewList` (`0x7102`), `HdrRow` (`0x7103`) or `RowPg` (`0x7105`), nor any account, friends or chat request.

## The handshake

After DirectPlay reports the connect complete, the client and the server exchange four messages. The status the game sees is 1 (connecting) until the client has received ConInfoRes.

### 1. Connect (client)

```
<Connect Cx="0x156a2b8" ProtoVer="3.3" />
```

`Cx` is the address of the library's connection object, a 32-bit value without meaning for the server. `ProtoVer` is always `3.3`.

### 2. ConnectRes (server)

```
<ConnectRes Cx="0x156a2b8" HR="0x0" Random="-1717986919" ><RSAKey Val="..."/></ConnectRes>
```

- `Cx`: the value of Connect. The client copies it into ConInfo and does not test it.
- `HR`: `0x0`. A value below 0 sets the client to status 4; see "What a list server must do".
- `Random`: any signed 32-bit decimal number, the server's part of the key derivation. Optional; 0 when absent.
- `RSAKey`: required. Its value is a CryptoAPI `PUBLICKEYBLOB` in the 64-character coding: `BLOBHEADER {bType 0x06, bVersion 0x02, reserved 0, aiKeyAlg 0x0000a400 CALG_RSA_KEYX}`, `RSAPUBKEY {magic "RSA1", bitlen, pubexp}`, then the modulus, least significant byte first, `bitlen / 8` bytes. A ConnectRes without the child is dropped by the client's reader (`0xC1121C04`) and the client stays in status 1.

The key size must be 384 to 1024 bits. The client imports the key with "Microsoft Base Cryptographic Provider v1.0", which on current Windows refuses RSA keys outside that range (`NTE_BAD_LEN`); the client then stays in status 1. A 1024-bit key with exponent 65537 works with the original and the rebuilt library. The client does not check the key against anything: any valid key is accepted, and a list server can use one key pair for all connections.

### 3. ConInfo (client)

The client, in this order (`0x100070b0`):

1. opens the per-user CryptoAPI key container "Gun2Key" of the Base provider (`PROV_RSA_FULL`), creating it when it does not exist;
2. imports the server's key (`CryptImportKey`);
3. takes four random bytes `C` (`CryptGenRandom`);
4. hashes eight bytes with MD5: `C` as generated, then `Random` as a 32-bit little-endian number; derives an RC4 key from the hash (`CryptDeriveKey(CALG_RC4, 40-bit key, CRYPT_EXPORTABLE)`). The key is the first five bytes of the MD5 digest; the Base provider adds eleven zero bytes of salt, so the RC4 key used for encryption is those five bytes followed by eleven zero bytes (16 bytes);
5. exports the RC4 key wrapped under the server's key as a `SIMPLEBLOB`;
6. encrypts the key name with RC4: the UTF-8 text with its terminating NUL. The game's key name is `CD-KEY`, so the plain text is the seven bytes `CD-KEY\0`;
7. sends ConInfo.

```
<ConInfo Cx="0x156a2b8" Locale="0" AppGuid="{A690F026-26F0-4E57-ACA0-ECF868E48D21}" ><CdKey Val="..."/><Random Val="..."/></ConInfo> 
```

- `Cx`: the `Cx` of ConnectRes.
- `Locale`: decimal; the game passes 0.
- `AppGuid`: the application GUID in braces, uppercase.
- `CdKey`: the RC4 cipher text of step 6, coded.
- `Random`: the `SIMPLEBLOB` of step 5, coded: `BLOBHEADER {bType 0x01, bVersion 0x02, reserved 0, aiKeyAlg 0x00006801 CALG_RC4}`, the algorithm of the wrapping key (`0x0000a400`), then the RSA cipher text, least significant byte first, as long as the modulus.

The client's four random bytes are not sent. A server that wants the key unwraps it: read the cipher text after the 12-byte head as a little-endian number `c`, compute `m = c^d mod n` with the private key, and write `m` as a big-endian number of the modulus' length. It reads `00 02`, at least eight non-zero padding bytes, `00`, and the five key bytes (PKCS #1 v1.5, block type 2). RC4 with those five bytes and eleven zero bytes decrypts `CdKey` to the key name and its NUL. The list function does not need any of this: the client sends nothing else encrypted, and the key name of the game is the constant `CD-KEY`.

If any step fails, the client sends nothing more and stays in status 1 (no event, no time-out).

### 4. ConInfoRes (server)

```
<ConInfoRes Cx="0x156a2b8" HR="0x0" Time="0" />
```

- `HR`: `0x0`. A value below 0 sets the client to status 4.
- `Time`: any signed 32-bit decimal number; optional. The library hands it to the game in a ConnectEv, which the game does not read.

The client then sets status 2 (connected), queues a ConnectEv for the game and, when a host session exists, schedules a HostData. The game asks for `IGunHost` and `IGunBrowser` only in status 2.

After the handshake every message is plain text. There is no integrity check, no message authentication and no sequence number; DirectPlay provides delivery and order.

The client acts on ConnectRes and ConInfoRes whenever they arrive: a second ConnectRes repeats steps 1 to 7, and a ConInfoRes without a preceding ConnectRes sets status 2.

## Server registration (HostData)

The dedicated server, once it is connected, calls `CreateSession(server name)` and sets the properties `GameOpts` and `GameDesc` of item 0. The library sends one HostData message at the next dispatch after one or more changes.

```
<HostData Cx="0x0" ><HostData ><New ><Item ItemId="0" NumP="0" GameV="1234" Locale="0" GName="My server" GameOpts="2302:16:0:1:1:01234567-89abcdef-01234567-89abcdef:12345" GameDesc="A description" /></New> <Mod ></Mod> <Del ></Del> </HostData> </HostData> 
```

- `Cx` is always `0x0`. The outer element is the message; the inner `HostData` holds the three lists, which are always present (possibly empty).
- **Items.** Item 0 is the session, items 1 to n would be players (`AddPlayer`; the game adds none). `ItemId` is decimal. Every other attribute of an `Item` is a property: its name is the attribute name, its value the attribute value (escaped). The order of items and of properties is the order of the library's hash tables; do not depend on it.
- **New**: items not sent before on this connection, with every property.
- **Mod**: items sent before whose properties changed, with only the properties that were added or changed (with the new value) and those that were removed (with an empty value). A change of the letter case A to Z alone is not a change: `SetProperty` keeps the stored value and the difference ignores it.
- **Del**: `<Item Num="id" />` for each item that no longer exists.
- **Properties of item 0** as the dedicated server sets them:

| Property | Value |
|---|---|
| `GName` | the server name (`CreateSession`) |
| `GameV` | the server version as decimal text (`IGunConnection::Initialize`) |
| `Locale` | `0` (`Initialize`) |
| `GameOpts` | `<ports>:<max players>:<password 0/1>:<PvP 0/1>:<new players 0/1>:<server signature>:<server id>`; the ports are decimal and joined by `,` |
| `GameDesc` | the server description |
| `NumP` | the number of items minus one: `0` |

- **Limits.** A property name has at most 127 characters, a value at most 127 UTF-16 characters. A longer value is refused by `SetProperty` (`0xC1120005`) and not sent. The dedicated server does not test the result, so a server description of 128 characters or more is missing from its HostData.
- **When it is sent.** Every change schedules one message; changes before the next dispatch are sent together. The dedicated server sets its properties once per connection, right after the handshake, and never again: player counts and changed settings are not reported. With the stock game a list server therefore receives one HostData with a `New` item 0 per connection. A second ConInfoRes on the same connection makes the client send a HostData with three empty lists. After a reconnect of the same library object everything comes again as `New`. `Mod` and `Del` occur only with callers that change properties later, remove properties or players, or end the session; the game does none of these, but a list server should accept them.
- **The host's address** is not in the message. A list server takes it from the DirectPlay connection of the registering server (inferred) and the game ports from `GameOpts`.
- **Answer.** `<HostDataRes Cx="0x0" HR="0x0" />`. The client drops it without looking at it; a missing answer has no effect. Answer every HostData (inferred: the original server did).
- **Lifetime.** The library sends nothing when the connection ends. A list server removes the entry when the registering server's DirectPlay connection ends (inferred). The dedicated server reconnects, and registers again, after every loss of the connection and every 13 hours.

## The server list (Page and PageRes)

The client sends, when it is connected and the player asks for the Internet server list:

```
<Page Cx="0x0" Vid="101" PageNo="0" Num="0" Str="" />
```

`Vid` is always 101, `Num` 0, `Str` empty, `Cx` 0. After every PageRes with at least one row it asks for the next page number; a PageRes without rows ends the pass. The next refresh starts again at page 0.

```
<PageRes Cx="0x0" HR="0x0" Cnt="2" Vid="101" VIdx="0" VTotal="2" >
  <Row A="1" A="My server" A="A description" A="1234" A="2302:16:0:1:1:01234567-89abcdef-01234567-89abcdef:12345" A="203.0.113.7" />
  <Row A="2" A="Other" A="" A="1234" A="2302,2303:32:1:0:1:76543210-fedcba98-76543210-fedcba98:17" A="198.51.100.20" />
</PageRes>
```

- `Cx` and `HR` are required by the client's reader; a PageRes without them is dropped. `Vid`, `VIdx` and `VTotal` are optional (0 when absent). `Cnt` is not read: the row count is the number of `Row` children. Children with other names are skipped. The game reads none of `Cx`, `HR`, `Vid`, `VIdx`, `VTotal` and treats every PageRes as the answer to its current request.
- **A row** is built from the attributes of a `Row` element in document order; their names are not looked at (the original writer names every column `A`). The game uses columns 1 to 5:

| Column | Content | What the game does with it |
|---|---|---|
| 0 | any text, for example a row id | not read |
| 1 | `GName` | the server name in the list |
| 2 | `GameDesc` | the description |
| 3 | `GameV` | read with `_wtoi`; the list's version filter compares it |
| 4 | `GameOpts` | split at `:`: the ports (split at `,`), then max players, password, PvP, new players, server signature, server id. A text without the `:` fields, or a server id of -1, drops the entry |
| 5 | the host's address | dotted IPv4 text, converted with `inet_addr` |

- **Every row needs at least six attributes.** The original client reads columns 1 to 5 without testing the count; a shorter row, or a `<Row/>` without attributes (a null row), makes it read past the row or through a null pointer. The rebuilt client skips such rows ([network_hardening.md](../network_hardening.md)).
- The client de-duplicates entries by server signature and server id. It then asks each listed server directly over DirectPlay for its ping, player count and current settings; the list server takes no part in that.
- **Page size and order** are the server's choice: `Num` is 0, and nothing in the client limits a page except the message size. Pages of 1 to 40 rows and of up to 16 KB work with the original and the rebuilt library and pass the game's reader.

## Result codes

- `HR` in a response is an HRESULT, written `0x%x`. `0x0` is success.
- The client acts on `HR` only in ConnectRes and ConInfoRes: below 0 it sets status 4 with that value as the last error and sends nothing more on the connection.
- The library's own results (`0xC112xxxx`, facility `0x112`) are listed with the original's texts in `src/include/GunDll/Protocol.h`. Those that follow from what a server sends: `0xC1121C00` to `0xC1121C06` (XML syntax, too many attributes, tag mismatch, missing child, nesting, bad entity), `0xC1120007` (a required attribute is missing), `0xC112000C` (a number or binary value that cannot be converted), `0xC112000E` (unknown element), `0xC1120401` (connect failed), `0xC112040C` to `0xC112040F` (the session ended, by reason). A message that fails to parse is dropped; the connection stays.

## What a list server must do so that original and rebuilt clients work with it

1. Host a DirectPlay 8 client/server session over TCP/IP with the application GUID `{A690F026-26F0-4E57-ACA0-ECF868E48D21}`, on the port the clients' `freelancer.ini` names, without a password. Send no connect reply data. The session flags `DPNSESSION_NOENUMS` (no answers to enumeration queries; the library never enumerates) and `DPNSESSION_FAST_SIGNED` work with the original and the rebuilt library on the DirectPlay of current Windows; a signed session needs DirectPlay of DirectX 9 or later on the client.
2. Send each message as one guaranteed DirectPlay message: one UTF-8 XML element, NUL-terminated, at least two bytes, well under 64 KB. Never send transport records.
3. Write `Cx` and `HR` as `0x` with lowercase hexadecimal digits, other numbers in decimal, values with the four entities, double quotes only.
4. Answer Connect with ConnectRes: `HR="0x0"`, the `Cx` of Connect, a `Random`, and an `RSAKey` child holding a `PUBLICKEYBLOB` of type `CALG_RSA_KEYX` with a modulus of 384 to 1024 bits (1024 recommended). Do not send a private key blob: the client stores it in the user's key container.
5. Answer ConInfo with ConInfoRes, `HR="0x0"`. Answer each step once.
6. Never refuse a handshake step with `HR` below 0 unless the resulting reconnects are acceptable: the client then opens two new DirectPlay connections per refusal without a pause, the dedicated server about one every 1.5 to 2 s.
7. Close links that stay idle or stuck in the handshake: the client never gives up by itself and shows "connecting" for as long as the link exists. The game's wrapper connects again at once after the close (status 3), and the handshake runs again; the deadline therefore sets how often such a client comes back. A connect refused by DirectPlay (status 4, `E_ACCESSDENIED`) is also tried again.
8. Accept HostData with `New`, `Mod` and `Del`; treat every attribute of an `Item` other than `ItemId` as a property; an empty value in `Mod` removes the property. Answer with HostDataRes.
9. Take the registering server's address from its DirectPlay connection. Tie the entry's lifetime to that connection. Replacing an entry of the same server signature and server id when it registers again (inferred for the original server) lets any client remove another server's entry: both values are in every row of the list. The client keeps the first row of each server signature and server id and drops later ones; when it updates the name, description and player count of that entry from the server's own answer it keeps the row's address and ports. A list server that lists entries oldest first therefore lets whoever holds the oldest entry with a server's signature and id receive the players who choose that server in the list. A list server can narrow this by listing each server signature and server id for one address only: the first address that registers them, kept for a time after its last entry with them has gone, so that a copy registering while the real server reconnects is not listed. This does not help against a copy that registers first (after a restart of the list server, or while the real server has been away longer than that time), and it delays the listing of a server whose address changes by that time.
10. Answer every Page with a PageRes with `HR="0x0"`; give every `Row` at least six attributes in the column order above, the address as dotted IPv4 text; end the list with a page without rows.
11. Answer requests the game does not send (other browsing requests, account, friends, chat) with their response element and an `HR` below 0, so that another client is not left waiting (inferred).
12. Do not serialise a received message back to text with the library's own writer when the list server links the library's code: the writer recurses once per sibling element.

## What is inferred

These are not read from the client's code; they follow from what the client accepts, or describe the original list server's behaviour as far as it can be concluded.

- The page size, the order of the rows and the meaning of column 0 in the original server. The client sorts and filters its list itself; `Str` (a filter) is always empty. Pages of 1 to 40 rows and up to 16 KB, rows in registration order and a decimal number in column 0 work with both libraries.
- Expiry of entries. The client shows no sign of a time limit: the dedicated server never sends an update and keeps its connection open, so the entry presumably lives as long as that connection.
- That the original server took the host's address from the connection, and the ports from `GameOpts`; the client connects to the address in column 5.
- That the original server answered every HostData, and the unit and use of `Time` in ConInfoRes. A HostDataRes with a failing HR (`0x80070005`) leaves both libraries connected and unchanged; `Time="0"` works with both.
- That the original server sent clock records; nothing in the client waits for them. A server that sends no transport record works with both libraries.
- What the original server answered to requests of other services, and which `HR` it used to refuse.
- Whether the original server decrypted `CdKey`. The key name the game sends is the constant `CD-KEY`, so it carries no information.

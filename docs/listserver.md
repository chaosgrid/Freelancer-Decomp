# listserver.exe: a list server for the game

`listserver.exe` is a list server for Freelancer. Dedicated servers (`FLServer.exe`) register with it, and game clients fetch the Internet server list from it. It speaks the protocol of the list server library `gundll.dll` described in [list_server_protocol.md](re/list_server_protocol.md) and works with the original `gundll.dll` and with the rebuilt one in `src\Network\GunDll`, so unmodified original games can use it as well. It is a console program built from `src\listserver` into the configuration's output folder (`bin\`, `bin_debug\`, `binasan\`). The game itself does not need it.

## Running it

```
listserver.exe [-port <udp port>] [-ini <settings file>]
```

- The program needs the Windows feature DirectPlay (Windows Features, "Legacy Components"). Without it the program stops with a message naming the feature.
- Settings are read from `listserver.ini` beside the program, or from the file `-ini` names. Without `listserver.ini` every setting has its default (below); a file named with `-ini` must exist. `-port` overrides the port of the file.
- The log goes to the console and, when `log` is set, to a file. Ctrl+C or closing the console window stops the server cleanly: the session is closed at once, and DirectPlay tells the connected clients with its disconnect frames. QuickEdit is switched off in the console window while the server runs (a selection would stop every console write, and with it the server) and restored at the end.
- Exit codes: 0 after a clean stop; 1 when the server cannot start (DirectPlay missing, the port in use, a bind address that is not one of the machine's); 2 for a bad command line, or a settings file named with `-ini` that does not exist or whose path is longer than 259 characters.
- The UDP port (default 2300) must reach the machine: open it in the firewall and forward it in the router. The server uses no NAT traversal (no UPnP).
- Entries are held in memory only. After a restart the list is empty until the dedicated servers register again; a dedicated server reconnects and registers again by itself when its connection ends.

## Pointing the game at it

Both programs read the list server's address from `freelancer.ini`, section `[ListServer]`:

```
[ListServer]
hostname = listserver.example.org
port = 2300
```

The dedicated server needs this in the `freelancer.ini` of its program folder and must have Internet reporting switched on ("Internet accessible" in its settings); the clients need it in theirs. `hostname` may be a name or an IPv4 address. The `freelancer.ini` in this repository's `bin\` names the community list server.

A dedicated server is listed with the address its connection to the list server comes from. A dedicated server behind NAT is therefore listed with its public address, which is what clients need. Addresses are listed as they are seen: a dedicated server on the list server's own machine that connects through `127.0.0.1` is listed as `127.0.0.1`, and one that reaches the list server through a LAN address is listed with its own LAN address, which clients on the Internet cannot reach. Such a server should use the list server's public address as `hostname`.

## Settings

`listserver.ini`; a value outside its range is clamped to the range, a value that is not a number is ignored. Both are reported in the log.

| Section | Key | Default | Range | Meaning |
|---|---|---|---|---|
| `[Server]` | `port` | 2300 | 1..65535 | UDP port of the DirectPlay session |
| `[Server]` | `bind` | empty | | a dotted IPv4 address to listen on; empty: every IPv4 adapter and `127.0.0.1` |
| `[Server]` | `log` | empty | | log file, appended to; relative to the program's folder; empty: console only |
| `[Server]` | `max_log_megabytes` | 64 | 1..4096 | size at which the log file is renamed to `<log>.old` (an earlier `.old` is replaced) and a new file is started |
| `[Server]` | `signed_session` | 1 | 0..1 | 1: DirectPlay's fast-signed session; 0: an unsigned session (see "The session") |
| `[Limits]` | `max_connections` | 1000 | 1..100000 | connections in total; a connect beyond it is refused |
| `[Limits]` | `max_connections_per_address` | 16 | 1..100000 | connections from one IP address; a connect beyond it is refused |
| `[Limits]` | `max_entries` | 1000 | 1..100000 | registered servers in total, listed or not; also the most server identities held without an entry |
| `[Limits]` | `max_entries_per_address` | 10 | 1..100000 | registered servers from one IP address; also the most server identities one address holds without an entry |
| `[Limits]` | `identity_hold_seconds` | 900 | 0..86400 | how long a server identity stays with its address after the last entry of that address with it went away; 0: no identity rule (see "Server identities") |
| `[Limits]` | `handshake_seconds` | 20 | 2..600 | time from the connect to the end of the key exchange |
| `[Limits]` | `idle_seconds` | 120 | 5..86400 | time without a message after which a connection without an entry is closed |
| `[Limits]` | `max_message_bytes` | 8192 | 4096..65000 | size of a received message, its terminating NUL included |
| `[Limits]` | `window_seconds` | 10 | 1..3600 | the period of the two rates below |
| `[Limits]` | `max_messages_per_window` | 100 | 5..1000000 | messages one connection may send per period |
| `[Limits]` | `max_pages_per_window` | 60 | 1..1000000 | page requests of one connection per period that are answered with rows |
| `[Limits]` | `max_properties` | 16 | 6..62 | properties of one entry |
| `[Limits]` | `max_property_chars` | 127 | 16..127 | UTF-16 characters of one property value |
| `[Limits]` | `max_send_queue_bytes` | 65536 | 16384..16777216 | bytes waiting to be sent to one connection |
| `[Limits]` | `max_queued_bytes` | 16777216 | 65536..268435456 | received bytes waiting for the server's main thread, all connections together |
| `[Pages]` | `max_rows_per_page` | 40 | 1..500 | rows of one page |
| `[Pages]` | `max_page_bytes` | 16000 | 8192..60000 | bytes of one page |

A file with every default:

```
[Server]
port = 2300
bind =
log =
max_log_megabytes = 64
signed_session = 1

[Limits]
max_connections = 1000
max_connections_per_address = 16
max_entries = 1000
max_entries_per_address = 10
identity_hold_seconds = 900
handshake_seconds = 20
idle_seconds = 120
max_message_bytes = 8192
window_seconds = 10
max_messages_per_window = 100
max_pages_per_window = 60
max_properties = 16
max_property_chars = 127
max_send_queue_bytes = 65536
max_queued_bytes = 16777216

[Pages]
max_rows_per_page = 40
max_page_bytes = 16000
```

`max_connections_per_address` must be above the number of game programs that share one public address and use the list at the same time (players behind one router).

## The session

The server hosts a DirectPlay 8 client/server session with Freelancer's application GUID, no password, no DPNSVR registration (`DPNSESSION_NODPNSVR`) and no NAT traversal. It does not answer DirectPlay's enumeration queries (`DPNSESSION_NOENUMS`): the library never enumerates the list server, and each answer would be larger than the query, sent to whatever source address the query names.

With `signed_session = 1` the session is fast-signed (`DPNSESSION_FAST_SIGNED`): DirectPlay answers a connect frame once, with a signed answer, and keeps no state for the sender until the sender returns that signature; every frame of an established link carries a value of that link, so frames with a forged source address are not taken. A peer needs DirectPlay of DirectX 9 or later for this. The DirectPlay of current Windows is such a version, and both the original and the rebuilt `gundll.dll` connect with it. An operator whose clients cannot connect sets `signed_session = 0`: the session is then unsigned, DirectPlay repeats its answer to a connect frame twice at most and keeps state for each source of such a frame until it gives up, and a link can be completed by a sender that never receives the answers.

## The limits and what happens at each

The server never answers a step of the handshake with a failing result: the game would connect again at once, without a pause. A connection it does not want is left unanswered and closed at its deadline, or closed at once when it breaks a rate or size limit. After a close the game connects again; the deadlines therefore set the rate at which a misbehaving client comes back.

| Limit | Checked | Effect |
|---|---|---|
| `max_connections`, `max_connections_per_address` | when DirectPlay reports the connect | the connect is refused; the library reports `E_ACCESSDENIED` (status 4) and the game connects again |
| `max_message_bytes` | by DirectPlay, as the message arrives | DirectPlay discards the message without assembling it; the connection stays |
| `max_messages_per_window` | per message | the connection is closed |
| a message that is not one NUL-terminated UTF-8 text of one element, or does not follow the reader's rules (below) | per message | the message is counted and not answered |
| a message of a type the server does not serve | per message | counted, not answered |
| `Connect`, `ConInfo`, `HostData`, `Page` in the wrong state | per message | counted, not answered |
| a key exchange that does not give the key name `CD-KEY` | at `ConInfo` | no answer; the connection is closed at the handshake deadline |
| `handshake_seconds` | once a second | the connection is closed |
| `idle_seconds` | once a second | a connection without an entry is closed |
| `max_entries`, `max_entries_per_address` | at a new entry | the `HostData` is refused (`HostDataRes` with HR `0x80070005`) |
| `max_properties`, `max_property_chars`, a property twice in one item, a `GameOpts` that is not printable ASCII | at `HostData` | the `HostData` is refused as a whole (HR `0x80070057`); the entry stays as it was |
| an entry whose server identity another address holds | at a new entry or an identity change | the entry is kept and answered as any other and not listed (see "Server identities") |
| `max_pages_per_window` | at `Page` | the page is answered without rows, which ends the client's pass |
| `max_send_queue_bytes` | before a page is sent | the connection is closed |
| `max_queued_bytes` | when DirectPlay hands over a message | the message is dropped and the connection closed |

The client does not read the HR of `HostDataRes`; a refused `HostData` has no visible effect on the dedicated server.

The reader of received messages accepts the subset of XML the library writes: one root element at the first byte, double-quoted values with the four entities `&quot;` `&amp;` `&lt;` `&gt;`, empty-element tags, end tags that repeat the start tag's name exactly, whitespace between attributes, around `=`, between child elements and after the root. It refuses everything else, among it comments, declarations, numeric character references, single quotes, a raw `<` in a value, text inside an element, more than four levels of elements, more than 64 elements and more than 63 attributes on one element. It does not recurse.

## What it logs

One line per event, with the local time. Event lines (connections, entries, refusals) have a budget of 20 lines a second; the lines over it are counted and reported in one line a second (`N event lines left out`). An event line is cut at 400 bytes. Start-up, shutdown and error lines have no budget. When the log file reaches `max_log_megabytes` it is renamed to `<log>.old`, replacing an earlier one, and a new file is started, so the log takes at most two files of that size.

- start: the settings, the addresses and port DirectPlay listens on;
- `connection N from <address> accepted`; `connection N closed: <reason> (after S s, ... messages ignored)` with the counts of messages of an unknown type, malformed messages and messages out of order;
- `connection N: key exchange failed (<step>); not served`;
- `entry E registered by connection N (<address>): name "...", GameOpts "..."`, the values in double quotes with `"` and `\` written as `\"` and `\\`; `entry E changed by connection N (P properties)`; `entry E removed: <reason>`;
- `entry E of connection N not listed: its server identity is held by <address>`; `server identity "<signature>":<id> passed from <address> to <address>; entry E listed`;
- `connection N: HostData refused: <reason>` and `connection N: limit max_pages_per_window ...`: one such line per connection and rate period in total;
- `connect from <address> refused: limit <name>`, at most one line a second, with the number of refusals not logged since;
- on stopping, the totals of the run.

Names and descriptions in the log are the cleaned values (below).

## Choices where the protocol leaves room

- **IPv4 only.** The server listens on IPv4 adapters only: the client reads a listed server's address as dotted IPv4 text.
- **One key pair per run.** A 1024-bit RSA key exchange key pair is made at start-up with "Microsoft Base Cryptographic Provider v1.0" in a `CRYPT_VERIFYCONTEXT` context; it lives in memory only, nothing is written to the user's key containers. The Base provider imports the client's `SIMPLEBLOB` under this key pair; no named container is needed. `Random` in `ConnectRes` is four bytes from `CryptGenRandom`, new for every connection.
- **The key exchange is checked.** The session key is unwrapped from `ConInfo`'s `Random` and `CdKey` decrypted with it; the plain text must be `CD-KEY` with its NUL, the key name of the game. `AppGuid`, `Locale` and `ProtoVer` are not checked. The check is not bound to the connection (the server's `Random` takes no part in what it verifies): a `ConInfo` made once against the run's public key passes on every connection of the run, so the check keeps out peers that do not perform the key exchange and nothing more.
- **Answers.** `ConInfoRes` carries `Time="0"`. Every response echoes the `Cx` of its request, written `0x` and lower-case hexadecimal digits.
- **One entry per connection.** An entry is item 0 of the connection's `HostData`: `New` sets its properties, `Mod` changes them (an empty value removes a property), `Del` of item 0 removes the entry. Items of players (ids other than 0) are not kept. A `Mod` for an entry the server does not have changes nothing. Every property is kept, within the limits; the rows show four of them.
- **Lifetime.** An entry lives exactly as long as the connection that made it; there is no expiry by time. A server that registers again over a new connection gets a new entry; an older entry of the same server signature and id is not replaced, because both values are public and anyone could remove another server's entry that way. Until DirectPlay notices that the old connection is gone, both exist; see "Server identities" for which of them are listed.
- **The address** in a row is the IP address of the registering connection as DirectPlay reports it.
- **Values.** A received message must be well-formed UTF-8. A property value may have at most `max_property_chars` UTF-16 characters (127 is also the library's limit); control characters (U+0000..U+001F, U+007F..U+009F), the line and paragraph separators (U+2028, U+2029) and the bidirectional controls (U+061C, U+200E, U+200F, U+202A..U+202E, U+2066..U+2069) in values are replaced by spaces; `GameOpts` must be printable ASCII, as the client converts it with the C locale. Values are escaped with the four entities when they are sent.
- **Rows.** `<Row A="E" A="GName" A="GameDesc" A="GameV" A="GameOpts" A="address" />`: column 0 is the entry's number, columns 1 to 5 as the client reads them; a missing property gives an empty value. Every row has all six attributes.
- **Pages.** The listed entries (all entries except those whose server identity another address holds) are sent in the order they registered, oldest first. A page holds up to `max_rows_per_page` rows and no more than `max_page_bytes` bytes. Page 0 starts a pass over the list; the page after the last one answered continues it after the last row sent; any other page number is answered without rows. Within one pass an entry appears at most once; an entry that is listed from the start to the end of the pass appears exactly once; an entry that is removed or stops being listed before its turn does not appear; an entry that is registered or becomes listed during the pass appears if the pass has not yet gone past its place, which for a new entry is the end. `Cnt` is the number of rows, `Vid` echoes the request, `VIdx` is the number of rows sent before in the pass, `VTotal` the number of entries listed. `Num` and `Str` are not used.
- **No transport records.** The server sends only messages; clock records are not needed.

## Server identities

The client keeps one row per server identity, the pair of server signature and server id in `GameOpts` (the text between its fifth and sixth `:`, and the number after the sixth as `atoi` reads it), and drops later rows with the same pair. When the real server answers the client's direct query, the client takes that server's name, description and player count into the kept row but keeps the row's address and ports. Whoever has the first row of a server's identity therefore receives the players who choose that server in the list, and the identity, the name and the description are in every row for anyone to copy.

The server lists an identity for one address only. The first IPv4 address that registers an entry with an identity holds it. While an entry of the holder with that identity exists, and for `identity_hold_seconds` after the last one went away, entries with the same identity from other addresses are kept and answered exactly as any other entry but are not listed. When an entry of the holder comes back within that time, it is listed and the hold goes on. When the time runs out, the identity passes to the address of the oldest remaining entry with it, whose entries are then listed, or ends when there is none. An entry whose identity changes through `Mod` gives up the old identity as if it had gone and takes up the new one as a new registration. Several entries of the holder's own address with the same identity are all listed, oldest first. An entry whose `GameOpts` carries no identity the client reads (fewer than six `:`, or an id of -1) is listed. With `identity_hold_seconds = 0` there is no rule: every entry is listed.

An identity held while no entry of its holder exists is kept only while that address holds fewer than `max_entries_per_address` such identities and the server fewer than `max_entries`; otherwise the identity passes at once, as when the time runs out. A held identity is never pushed out by a newer one. The identities are kept in memory only.

What the rule does not prevent: whoever registers an identity first after a start of the list server, or after its holder has been gone for longer than `identity_hold_seconds`, holds it, and keeps it for as long as an entry of that address with it exists. What it costs: a server whose address changes is not listed until `identity_hold_seconds` have passed after its old link ended (the end of a link is noticed only after DirectPlay's time-out when the server vanished without closing it); where servers on changing addresses are common, a lower value shortens that time. The protocol has no means to tell the real server from a copy.

## What it does not do

- The other message types of the library (accounts, friends, chat rooms, news, `ViewList`, `HdrRow`, `RowPg`) are counted and not answered. The game sends none of them.
- No authentication of dedicated servers: anyone can register any name, description and server signature.
- No persistence, no IPv6, no NAT traversal, no administration interface.
- No limit on the rate of new connects from one address beyond the per-address connection limit.

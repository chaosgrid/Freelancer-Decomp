# DALib

DALib links DACOM components together and gives shared access to the engine, sound, renderer and file system interfaces. The public declarations are in `src/include/DALib/DALib.h`, `Net.h` and `MD5Hash.h`. The implementations are in `src/Engine/DALib/`.

Initialization obtains interfaces through SystemContainer, then sets up sound, the engine and the effects library. Global references are released in a fixed order. The result of the last Release is kept between calls, so that remaining references can be checked. Exported type names and static members are kept. Interfaces use the shared component headers. The open-data descriptor keeps its own size.

DirectPlay notifications are placed into synchronized queues and handed to the game handlers during DispatchMsgs. Received DirectPlay buffers are returned through ReturnBuffer. Copied enumeration replies and outgoing data have separate malloc and free ownership. The registry of server-side client proxies is shared by the module and is not kept per server. zlib streams are created when first used, independently for receiving and sending, and are reset after each operation.

## Sending on the server

On the server, `CDPClientProxy::Send` queues a copy of each message. `SendMsgs` (`0x065c3730`) sends the queue in blocks.

- Whole messages are packed into a batch of up to `0x400` bytes. A message that does not fit sends the batch first.
- A block goes out deflated when the deflated size is less than or equal to the raw size, and raw otherwise. The compressor refuses blocks under `0x20` bytes.
- Nothing on the wire marks a deflated block. The client tries to inflate every block into `0x7fff` bytes and takes it raw when that fails.
- A message larger than a batch goes out on its own. From `0x7fff` bytes it goes out raw. Below that it goes out deflated or raw as above, preceded by a zero-length send of the empty batch. Every message of `0x401..0x7ffe` bytes therefore follows a zero-length send.
- Each send result becomes the connected flag of the proxy, and nothing sets it back. After one failed send the proxy sends nothing more, while `Send` keeps queueing and counting.
- The messages of a batch whose send fails are lost, because they have already left the queue. A message that is sent on its own and whose send fails is lost too.

## GUN wrapper and MD5

`CGunWrapper` (`src/Engine/DALib/GunWrapper.cpp`) is the game's side of the list server library `gundll.dll`. It loads the library from the path it is given, obtains the class factory with `DllGetClassObject`, creates the connection (`IGunConnection`), calls `Initialize` and `Connect`, and in status 2 asks for `IGunHost` and `IGunBrowser`. `Update` reconnects in status 3 and 4, with a pause of 10 s only after a `Connect` that fails at once; it has no time-out. Its `Read` ignores every message. The references are released on a worker thread with its own `CoInitialize`, and `Shutdown` waits for those threads. The interfaces, with the names of the original where they are known, are declared in `src/include/GunDll/GunDll.h`, which `Net.h` includes. The library itself is in `src/Network/GunDll`; see [gundll.md](gundll.md).

CMD5Hash (retail: MD5Hash) is exported as a class. The special members and accessors that the header defines keep the exports for the consumer modules. DALib provides the remaining bodies.

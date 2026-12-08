# Freelancer Decomp

The source code of **Freelancer** (2003): the game client, the dedicated server and the engine
DLLs, rebuilt in C++ from the original game. You build it with a current Visual Studio and play
it with the game data from your own copy of Freelancer.

The repository contains no game data. You need the `DATA` folder of an installed Freelancer.

Documentation: [docs/README.md](docs/README.md). Code explorer: [tools/explorer/README.md](tools/explorer/README.md).

## Building and running

1. **Clone** this repository.
2. **Add the game data.** Copy the `DATA` folder of an installed Freelancer, or of a mod, into
   the repository root, next to `src`.
3. **Build the Release configuration** of `src\Freelancer.sln` (`Release|Win32`) in Visual
   Studio, or from a Developer Command Prompt:

   ```
   msbuild src\Freelancer.sln -t:Build -p:Configuration=Release -p:Platform=Win32
   ```

4. **Start `bin\freelancer.exe` from inside the `bin` folder.** The paths to the DLLs and to the
   game data are relative to it.

The build puts everything into `bin\`. That folder already holds the settings files the game
starts with (`DACOM.INI`, `freelancer.ini`, `FLConfigDatabase.txt`, `NewPlayer.fl`,
`MPNewCharacter.fl`).

### What you need

- Visual Studio 2026 (platform toolset v145) with the *Desktop development with C++* workload,
  the *C++ MFC for latest v145 build tools (x86 & x64)* component (the server's window uses it)
  and a Windows 10 or 11 SDK. No old DirectX SDK is needed. Everything builds as 32-bit.
- For Debug builds (`bin_debug\`), Python 3 on the `PATH`: a build step copies the settings
  files from `bin\`.

## What is in the repository

```
src\          the Visual Studio solution (Freelancer.sln) and all source code
bin\          the Release build and the settings files
EBUEula.dll   the licence dialog of the original game
EXE\          gundll.dll, the multiplayer server list library: a copy the Release build writes here
docs\         documentation
```

`EBUEula.dll` is taken unchanged from the original game. It is a third-party part and was not
rebuilt. The multiplayer server list library `gundll.dll` is rebuilt in `src\Network\GunDll`;
the build writes it into `bin\`, and the Release build also copies it to `EXE\`, where a game
started from `bin\` looks for it (`..\exe\gundll.dll`). Everything else the game loads is built from `src\`.
`src\listserver` builds `listserver.exe`, a list server that dedicated servers and clients can use
in place of the community list server ([docs/listserver.md](docs/listserver.md)).

## Differences from the original game

The game is meant to behave like the original. Where it does not, that is written down:

- [docs/deviations.md](docs/deviations.md): where the game behaves differently on purpose, such as widescreen
  support and what is needed to run on current Windows.
- [docs/retail_bugs_fixed.md](docs/retail_bugs_fixed.md): bugs of the original that are fixed.
  Fixes that change how the game looks or plays are optional and off by default.

## License

The source code of Freelancer Decomp is released into the public domain under
[The Unlicense](LICENSE). This does not cover third-party code and files in the repository:
the libraries under `src\ThirdParty\zlib\vendor` and `src\ThirdParty\qhull\vendor` keep their own licenses, and the
files taken from the original game (`EBUEula.dll` and `EULA.RTF`) and the game data remain the property
of their owners.

## Credits

See [CREDITS.md](CREDITS.md).

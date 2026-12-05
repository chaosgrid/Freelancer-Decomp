# movie.dll

`movie.dll` is a standalone (non-DACOM) DLL that plays the intro movies. It has seven cdecl `MediaPlayer::*` exports. Read this page if you change the movie playback at client startup.

The port is `src/Engine/Movie/`. The exports are declared in `src/include/Movie/Movie.h`. `PlayStartupMovies` in `src/Freelancer/Client/Core/EngineInit.cpp` calls six of them through the import library `movie.lib`: `SetApproach`, `Startup`, `PlayMovie`, `UpdateMovie`, `StopMovie` and `Shutdown`. The exe of the original imports them statically in the same way.

Function addresses and globals are in the comments at the definitions in `src/Engine/Movie/`. The big-number, random-stream and hash library behind the `IWMAuthorizer` (field arithmetic, RC4, MD4, SHA-1) is in `src/Engine/Movie/Crypto/`.

The path that is used is approach 0 (DirectShow). `SetApproach` ignores its argument and always sets 0.

- `PlayMovie` builds a `CLSID_FilterGraph` and `CLSID_WMAsfReader` graph (`IFileSourceFilter::Load`, `EnumPins` and `Render`, `IMediaControl::Run`). It returns while the movie is still playing.
- The window is subclassed (notification `0x8001`; Shift and Escape end the movie). After that the COM objects are released and the window procedure is restored.
- `UpdateMovie` calls `Sleep(0x12C)` and returns a "movie finished" byte. It does not poll `IMediaEvent`.
- The graph gets an `IServiceProvider` that returns an `IWMAuthorizer` for `IID_IWMReader`.

Approach 2 (MCI: `MCIWndCreateA`, class `MPMCIParent`) runs only if the approach flag is already 2. `Startup` registers the parent window class only in that case.

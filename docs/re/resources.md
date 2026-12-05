# PE resources (string / HTML / VERSIONINFO)

The client texts (IDS, infocard HTML, versions) are stored in resource DLLs that contain no code. The port rebuilds them from dumps of the original DLLs. This page explains where the sources come from, how the encoding is handled, and what counts as a resource project in the solution. The implementation is in `src/Game/Resources/` (`import_decompiled_rc.py`, `ResourceDll.props`).

The client IDS are in separate resource DLLs. `WinMain` calls `LoadLibrary("resources.dll")`, then `[Resources]` in `freelancer.ini` lists the others (`LoadClientIniData`, `DataConfigProgress.cpp`). The lookup uses `FindResourceExA(RT_STRING / RT_HTML)`.

## Where the files come from

The resource scripts under `src/Game/Resources/<module>/` were imported once from a Resource Hacker dump of the DLLs of the original (`<module>.rc` plus sidecar HTML, ICO and BMP files). The VERSIONINFO blocks were converted to the `rc.exe` form, and the sidecars were copied. The import script is no longer in the repository. The scripts are maintained as source.

## Encoding

The import read the exported `.rc` with its BOM and wrote the scripts in UTF-8. `ResourceDll.props` sets `rc.exe /c65001` for all resource DLLs and all configurations. The generated scripts also contain `#pragma code_page(65001)`, because the code projects do not include this property sheet.

Non-ASCII escape sequences of Resource Hacker stand for character values. For example, `\xFC` in the name Saarbrücken is U+00FC. The scripts hold such characters directly in UTF-8. They do not use single-byte octal escapes, because `rc.exe` decodes those through the code page, and under UTF-8 this gives U+FFFD.

In the built PE, `RT_STRING` stores length-prefixed UTF-16. The client reads these words directly, and there is no UTF-8 conversion on this path. `RT_HTML` comes from UTF-16LE sidecar files with a BOM. The compiler includes them as binary data and does not change the encoding.

The exported data also differ from the PE files of the original in wording, XML markup and language identifiers. A match with the sources shows that the encoding is preserved. It does not show that the data is equal to the original.

## Solution

The solution is flat. Folders in Visual Studio are created by hand. Do not name a folder `Resources`, because Visual Studio confuses it with the `resources` project.

- **Resource DLLs** (`src/Game/Resources/`, `/NOENTRY`) build into `bin\`: `resources`, `InfoCards`, `MiscText`, `NameResources`, `EquipResources`, `OfferBribeResources`, `MiscTextInfo2`, `serverresources`.
- **Code:** the DLLs, `Common.lib` and the exe. Code modules that had a dump have their own `.rc` (VERSIONINFO). Common also has a debug MENU and DIALOGEX, and its VERSIONINFO is removed so that it does not duplicate the one of the exe.
- **freelancer** is the client exe. `src/Freelancer/Resources/freelancer.rc` holds ICON 103 and VERSIONINFO.

`Content.dll` has no dump, so no VERSIONINFO was added.

`serverresources`: `rc.exe` does not accept the binary `RT_TOOLBAR` (type 241 plus `.bin`) as a TOOLBAR script. The resource is skipped, and the rest is in the DLL.

The importer defines the set of imported modules with `CODE_MAP`, `RESOURCE_ONLY` and `SKIP_DUMP`. A project in the solution does not mean that its resources are imported.

## What the resource DLLs provide

Resource DLLs provide STRINGTABLE, HTML and VERSIONINFO. They are loaded from `bin\`. No other folder is searched.

The client and Common interpret RDL, build NeuroNet controls and display text. A text in a resource DLL does not show that these parts are correct.

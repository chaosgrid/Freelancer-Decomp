// Loader for the rich text fonts and styles (rich_fonts.ini). The plain fonts.ini loader is
// LoadFonts in font_imp.h; the fonts it builds are found by nickname with FindMenuFontImp.
//
// Retail: freelancer.exe, FUN_0057e310.

#pragma once

// fonts.ini is loaded by FUN_00417800 (LoadFonts); the fonts it builds are found by nickname
// with FUN_004177b0 (FindMenuFontImp).

struct IFileSystem;

// FUN_0057e310, cdecl(value, filesystem). FUN_005b0c30 passes DALib::g_Data. [TrueType] "font" lines go to
// COMMON SetStandardFont, each [Style] becomes a RenderDisplayList handed to
// StyleCollection::set_style under the CRC-16 of its "name".
void LoadRichFontsFromINI(char const* relPath, IFileSystem* filesys);

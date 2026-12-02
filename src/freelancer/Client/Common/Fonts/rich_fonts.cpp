// Loader for rich_fonts.ini: registers the standard fonts and turns each [Style] into a
// RenderDisplayList stored under the CRC-16 of its name.
//
// Retail: freelancer.exe, FUN_0057e310.

#include "Common/Fonts/rich_fonts.h"

#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // GetFileSysPath
#include "Common/Text.h"
#include "Core/globals.h"                   // CopyBoundedString (FUN_00417c50)
#include "Common/Fonts/ids_rdl.h"                   // RdlAppendNode

#include <string.h>
#include <windows.h>

namespace
{
    // The style id is a CRC-16/CCITT of the "name" value, seeded 0xffff, byte-wise, with no
    // final xor. Retail keeps it in a 32-bit register and replaces only the low word, so the
    // upper half accumulates bits from the << 12 -- they never reach the low word, and
    // StyleCollection::set_style takes an unsigned short.
    unsigned int HashStyleName(char const* name)
    {
        unsigned int crc = 0xffff;
        size_t length = strlen(name);
        unsigned char const* cursor = reinterpret_cast<unsigned char const*>(name);
        while (length != 0)
        {
            unsigned int const swapped = ((crc & 0xff) << 8) | ((crc >> 8) & 0xff);
            crc = (crc & 0xffff0000) | *cursor;
            crc ^= swapped;
            crc ^= (crc & 0xff) >> 4;
            crc ^= crc << 12;
            crc ^= (crc & 0xff) << 5;
            ++cursor;
            --length;
        }
        return crc;
    }

    void AppendJustify(RenderDisplayList& styleList, TextJustify mode)
    {
        CJustifyNode node(mode);
        RdlAppendNode(styleList, node.Clone());
    }
}

void LoadRichFontsFromINI(char const* relPath, IFileSystem* filesys)
{
    // FUN_0057e310.
    char fullPath[MAX_PATH];
    GetFileSysPath(fullPath, relPath, filesys);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return;
    if (!reader.ReadHeader())
        return;

    // The face name as a length-prefixed 0x80-byte string; the length is never read again.
    unsigned int faceLength = 0;
    char faceName[0x80];

    // The style id. Written only by a "name" line and never reset per section.
    // Deviation: before the first "name" retail reads whatever the stack slot holds (a [Style]
    // with no "name" registers under the previous section's id, or under garbage if it is the
    // first); the port starts it at 0.
    unsigned int styleID = 0;

    do
    {
        if (reader.IsHeader("TrueType"))
        {
            faceLength = 0;
            faceName[0] = '\0';
            if (!reader.ReadValue())
                continue;
            do
            {
                if (!reader.IsValue("font"))
                    continue;

                unsigned int const index = (unsigned int)reader.GetValueInt(0);
                char const* const face = reader.GetValueString(1);
                if (face == nullptr)
                {
                    faceLength = 0;
                    faceName[0] = '\0';
                }
                else
                {
                    faceLength = CopyBoundedString(faceName, 0x80, face);  // FUN_00417c50
                }

                // The three style bytes are always 0.
                CTextRenderContext::FontDesc desc = {};
                desc.name = faceName;
                desc.size = (unsigned long)reader.GetValueInt(2);
                desc.bold = 0;
                desc.italic = 0;
                desc.underline = 0;
                if (index < 0x20)                                // unsigned
                    SetStandardFont((int)index, desc);
            } while (reader.ReadValue());
            (void)faceLength;
        }
        else if (reader.IsHeader("Style"))
        {
            // Attributes {flags 0, R/G/B 0xff}, the "given" mask 0.
            unsigned int packed = 0xffffff00;
            unsigned int mask = 0;
            RenderDisplayList styleList;

            if (reader.ReadValue())
            {
                do
                {
                    if (reader.IsValue("name"))
                    {
                        styleID = HashStyleName(reader.GetValueString());
                    }
                    else if (reader.IsValue("font"))
                    {
                        // The font index goes into bits 3..7 of the flag byte.
                        unsigned char const font = (unsigned char)reader.GetValueInt(0);
                        unsigned char const flags = (unsigned char)packed;
                        unsigned char const newFlags =
                            (unsigned char)((font << 3) ^ (flags & TEXT_ATTR_STYLE_MASK));
                        packed = (packed & TEXT_ATTR_COLOR_MASK) | newFlags;
                        mask |= TEXT_ATTR_FONT_MASK;
                    }
                    else if (reader.IsValue("bold"))
                    {
                        unsigned char const value = (unsigned char)reader.GetValueBool(0);
                        unsigned char const flags = (unsigned char)packed;
                        unsigned char const newFlags =
                            (unsigned char)(flags ^ ((value ^ flags) & TEXT_ATTR_BOLD));
                        packed = (packed & TEXT_ATTR_COLOR_MASK) | newFlags;
                        mask |= TEXT_ATTR_BOLD;
                    }
                    else if (reader.IsValue("italic"))
                    {
                        unsigned char const value = (unsigned char)reader.GetValueBool(0);
                        unsigned char const flags = (unsigned char)packed;
                        unsigned char const newFlags =
                            (unsigned char)(flags ^ (((value << 1) ^ flags) & TEXT_ATTR_ITALIC));
                        packed = (packed & TEXT_ATTR_COLOR_MASK) | newFlags;
                        mask |= TEXT_ATTR_ITALIC;
                    }
                    else if (reader.IsValue("underline"))
                    {
                        unsigned char const value = (unsigned char)reader.GetValueBool(0);
                        unsigned char const flags = (unsigned char)packed;
                        unsigned char const newFlags =
                            (unsigned char)(flags ^ (((value << 2) ^ flags) & TEXT_ATTR_UNDERLINE));
                        packed = (packed & TEXT_ATTR_COLOR_MASK) | newFlags;
                        mask |= TEXT_ATTR_UNDERLINE;
                    }
                    else if (reader.IsValue("color"))
                    {
                        unsigned int const red = (unsigned char)reader.GetValueInt(0);
                        unsigned int const green = (unsigned char)reader.GetValueInt(1);
                        unsigned int const blue = (unsigned char)reader.GetValueInt(2);
                        packed = (packed & 0xff) | (red << 8) | (green << 16) | (blue << 24);
                        mask |= TEXT_ATTR_COLOR_MASK;
                    }
                    else if (reader.IsValue("justify"))
                    {
                        char const* const justify = reader.GetValueString();
                        if (_stricmp(justify, "left") == 0)
                            AppendJustify(styleList, TEXT_JUSTIFY_LEFT);
                        else if (_stricmp(justify, "center") == 0)
                            AppendJustify(styleList, TEXT_JUSTIFY_CENTER);
                        else if (_stricmp(justify, "right") == 0)
                            AppendJustify(styleList, TEXT_JUSTIFY_RIGHT);
                    }
                } while (reader.ReadValue());
            }

            // The TRANode goes after any justify nodes.
            {
                TextRenderAttributes attrs;
                attrs.packed = packed;
                CTRANode node(attrs, mask, 0);
                RdlAppendNode(styleList, node.Clone());
            }

            // The list is copied into the registry.
            StyleCollection::SetStyle((unsigned short)styleID, styleList);
        }
    } while (reader.ReadHeader());
}

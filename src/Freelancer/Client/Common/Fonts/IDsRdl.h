// Turning an IDS resource, or any UTF-16 run, into a RenderDisplayList. The whole NeuroNet UI
// sits on this layer: every label, chat prefix and infocard reaches its RDL through one of the
// two entry points.
//
// The IDS entry point resolves the module from the high word of the id, then reads the text
// from a custom type-23 resource or the STRINGTABLE, tries XML, and falls back to the plain
// text splitter.
//
// Retail: freelancer.exe, the IDS text-to-RDL helpers.

#pragma once

// LoadIDsIntoRdl(ids, rdl) resolves the module from the HIGH sixteen bits of the id, then:
//   - looks for a custom resource of type 23 with the low sixteen bits as its id. If it is
//     there, the whole resource is the text; a leading 0xFEFF byte-order mark is skipped.
//   - otherwise falls back to the ordinary STRINGTABLE (type 6), block (id >> 4) + 1, entry
//     id & 0xf, exactly like GetIDsStringW.
// It then tries CXMLReader::ReadBuffer on the text and, only if that fails, hands the text to
// AppendTextAsRdl. Ordinary IDS strings are not XML, so the second path is the usual one.
//
// AppendTextAsRdl splits a UTF-16 run on three characters -- CR, LF and VT -- emitting a
// CTextNode (or CTextPtrNode) for each stretch between them and a CParagraphNode for each
// break.

#include "Common/RenderDisplayList.h"

// The exe-side list append (std::list::push_back). The list takes the node.
void RdlAppendNode(RenderDisplayList& rdl, CRDLNode* node);

// The clone-append idiom: node is cloned, the clone cloned again into the list, the first
// clone deleted.
void RdlAppendClone(RenderDisplayList& rdl, CRDLNode const& node);

// A clone of every node of source appended to dst, in order.
void RdlAppendCopy(RenderDisplayList& dst, RenderDisplayList const& source);

// Releases every node and empties the list.
void RdlClear(RenderDisplayList& rdl);

// count is in CHARACTERS. useTextPtr picks CTextPtrNode (which keeps the caller's
// pointer) over CTextNode (which copies); the IDS path passes true.
void AppendTextAsRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                     bool useTextPtr);

// CXMLReader::ReadBuffer, then AppendTextAsRdl on failure.
void AppendTextMaybeXMLRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                           bool useTextPtr);

// Deletes the LAST CParagraphNode in the list, in insertion order, and returns whether it found
// one.
//
// Each node is asked for its CParagraphNode* conversion, which only CParagraphNode answers
// with itself. The walk scans from the END, so it strips a TRAILING break -- without it a label
// whose resource ends in a newline would carry an extra blank line.
bool RdlRemoveLastParagraph(RenderDisplayList& rdl);

// Resolve resource, CXMLReader::ReadBuffer, else AppendTextAsRdl.
// Appends to whatever the list already holds. Returns false only when no module/resource.
bool LoadIDsIntoRdl(unsigned int ids, RenderDisplayList& rdl);

// The idiom the original spells out inline at each of LoadIDsIntoRdl's 143 call sites:
//
//     if (LoadIDsIntoRdl(ids, rdl))   RdlRemoveLastParagraph(rdl);
//     else                          { append CJustifyNode(TEXT_JUSTIFY_CENTER); append CTextNode(debug); }
//
// The debug string is an English stub compiled into the shipped binary, which is why the game
// still prints readable text when a resource DLL is missing or stripped. Returns true when the
// localised resource was used.
bool LoadIDsTextIntoRdl(unsigned int ids, RenderDisplayList& rdl, const wchar_t* debugText);

// The label loads of the intro pages: the list emptied (RdlClear), then the IDS text loaded
// (LoadIDsIntoRdl).
void LoadIDs(RenderDisplayList& rdl, unsigned ids);

// The same, the trailing paragraph cut when the load worked (RdlRemoveLastParagraph).
void LoadIDsCut(RenderDisplayList& rdl, unsigned ids);

// The same behind a CStyleNode.
void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids);

// TextRenderAttributes' bit fields: flag byte bit 0 = a, bit 1 = b, bit 2 = c & 1, bits 3..7 =
// d; the low 24 bits of rgb above it. The attribute bundle is the Packed word.
TextRenderAttributes PackTextAttributes(unsigned char a, unsigned char b, unsigned char c,
                                        unsigned char d, unsigned long rgb);

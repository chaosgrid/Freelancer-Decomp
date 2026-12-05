// Turning an IDS resource, or any UTF-16 run, into a RenderDisplayList. The whole NeuroNet UI
// sits on this layer: every label, chat prefix and infocard reaches its RDL through one of the
// two entry points.
//
// The IDS entry point resolves the module from the high word of the id, then reads the text
// from a custom type-23 resource or the STRINGTABLE, tries XML, and falls back to the plain
// text splitter.
//
// Retail: freelancer.exe, FUN_0057da40 and FUN_0057db50.

#pragma once

// FUN_0057da40(ids, &rdl) resolves the module from the HIGH sixteen bits of the id, then:
//   - looks for a custom resource of type 23 with the low sixteen bits as its id. If it is
//     there, the whole resource is the text; a leading 0xFEFF byte-order mark is skipped.
//   - otherwise falls back to the ordinary STRINGTABLE (type 6), block (id >> 4) + 1, entry
//     id & 0xf, exactly like GetIDsStringW.
// It then tries XMLReader::read_buffer on the text and, only if that fails, hands the text to
// FUN_0057db50. Ordinary IDS strings are not XML, so the second path is the usual one.
//
// FUN_0057db50 splits a UTF-16 run on three characters -- CR, LF and VT -- emitting a TextNode
// (or TextPtrNode) for each stretch between them and a ParagraphNode for each break.

#include "Common/RenderDisplayList.h"

// The exe-side list append. Retail inlines std::list::push_back (FUN_0046c800) at every call
// site. The list takes the node.
void RdlAppendNode(RenderDisplayList& rdl, CRDLNode* node);

// The clone-append idiom (FUN_0046c800 / FUN_0046bb00 with a fresh clone, or the same steps
// inline): Node is cloned, the clone cloned again into the list, the first clone deleted.
void RdlAppendClone(RenderDisplayList& rdl, CRDLNode const& node);

// The FUN_0046c800 copy loop: a clone of every node of Source appended to Dst, in order.
void RdlAppendCopy(RenderDisplayList& dst, RenderDisplayList const& source);

// Releases every node and empties the list.
void RdlClear(RenderDisplayList& rdl);

// FUN_0057db50. Count is in CHARACTERS. bUseTextPtr picks TextPtrNode (which keeps the caller's
// pointer) over TextNode (which copies); retail passes true from the IDS path.
void AppendTextAsRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                     bool useTextPtr);

// FUN_0057e2c0: XMLReader::read_buffer, then AppendTextAsRdl (FUN_0057db50) on failure.
void AppendTextMaybeXMLRdl(const wchar_t* text, unsigned int count, RenderDisplayList& rdl,
                           bool useTextPtr);

// FUN_0057eb40: deletes the LAST ParagraphNode in the list, in insertion order, and returns
// whether it found one.
//
// Retail tests vtable slot 0x38 on each node: every class inherits RDLNode's 0x06325390
// (null) there EXCEPT ParagraphNode, which installs 0x06261260 (returns `this`).
// The walk scans from the END, so it strips a TRAILING break -- without it a label whose
// resource ends in a newline would carry an extra blank line.
bool RdlRemoveLastParagraph(RenderDisplayList& rdl);

// FUN_0057da40: resolve resource, XMLReader::read_buffer, else AppendTextAsRdl.
// Appends to whatever the list already holds. Returns false only when no module/resource.
bool LoadIDsIntoRdl(unsigned int ids, RenderDisplayList& rdl);

// The idiom every one of FUN_0057da40's 143 call sites spells out inline:
//
//     if (LoadIDsIntoRdl(ids, rdl))   RdlRemoveLastParagraph(rdl);
//     else                          { append JustifyNode(1); append TextNode(debug); }
//
// The debug string is an English stub compiled into the shipped binary, which is why the game
// still prints readable text when a resource DLL is missing or stripped. Returns true when the
// localised resource was used.
bool LoadIDsTextIntoRdl(unsigned int ids, RenderDisplayList& rdl, const wchar_t* debugText);

// The label loads of the intro pages, which retail spells inline at each site: the list emptied
// (FUN_0046c860 over begin..end), then the IDS text loaded (FUN_0057da40).
void LoadIDs(RenderDisplayList& rdl, unsigned ids);

// The same, the trailing paragraph cut when the load worked (FUN_0057eb40).
void LoadIDsCut(RenderDisplayList& rdl, unsigned ids);

// The same behind a StyleNode.
void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids);

// FUN_00571220 (among PageServerSelect's code) -- TextRenderAttributes' bit fields: +0x00
// bit 0 = A, bit 1 = B, bit 2 = C & 1, bits 3..7 = D; the low 24 bits of the dword at +0x01 =
// Rgb (the struct's fifth byte is kept). The port's attribute bundle is the first dword.
TextRenderAttributes PackTextAttributes(unsigned char a, unsigned char b, unsigned char c,
                                        unsigned char d, unsigned long rgb);

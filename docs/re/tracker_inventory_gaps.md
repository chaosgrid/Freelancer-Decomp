# Code without a function in the Ghidra listing: freelancer.exe `.text`

Part of `freelancer.exe`'s `.text` belongs to no function in the Ghidra listing
(`references/ghidra_export/freelancer.exe.asm` and `.c`). Ghidra creates a function only where
something refers to the address as code. A body that is reached only through a virtual table or
a jump table is left as a label (`LAB_xxxxxxxx`) or as undecoded bytes (`??`), although a
disassembler working from the PE decodes it as ordinary x86. The fix on the Ghidra side is
"Create Function" at the address and a new export.

This matters in two ways:

- **Completeness.** The port is complete when every function of the listing is ported, plus
  these blocks. Where such a block is ported, the port's source carries its address like any
  other anchor.
- **Searching.** A search of the listing does not see what these bodies read or write. A claim
  such as "nothing reads this member" needs a disassembly of the class's whole address range
  from the binary itself, not only a search of the exported functions.

Almost all uncovered blocks are alignment `INT3`/`NOP` padding between functions. The blocks of
32 bytes and more are listed below. The list was made by taking the PE `.text` range minus the
union of the listing's function intervals and classifying what is left (disassembly, virtual
table references from `.rdata`, the neighbouring functions).

## Blocks >= 32 bytes

| Address | What it is |
|---|---|
| `0x00412e41` (body `0x00412e50`) | FontString paint/draw (vtable `0x5c8cdc`) |
| `0x00574380` (`EnterState` `0x005743a0`) | menu EnterState, a 19-case switch, table `0x575360` |
| `0x00573eae` (body `0x00573eb0`) | menu state Update/EnterState driver (vtable `0x5e306c`) |
| `0x0059a69e` (body `0x0059a6a0`) | Win3D / WinControl draw prologue (vtable `0x5e5ce8`) |
| `0x005b8220` | not code: remainder of the PE Debug Directory / CodeView (NB10 + path to `FreeLancer.pdb`) |
| `0x005a1cb8` (body `0x005a1cc0`) | NeuroNet control style application (`FUN_004177b0` + id/scale) |
| `0x005753ac` (`0x5753b0`, `0x5753d0`) | caption flags and IDS caption + style |
| `0x00534ed3` | mid-function fragment (Ghidra did not determine the parent's boundary), `vtable+0x150`, masks `0x103`/`0x803` |
| `0x0051f773` (body `0x0051f780`) | view mapper `[ecx+8]+0x1c` -> 0/1/2 (tradelane, vtable `0x5dc368`) |
| `0x00556ba9` (body `0x00556bb0`) | `rep movsd` x12 into `dst+0x5c` (hotspot, vtable `0x5e12f8`) |
| `0x004c715f` (body `0x004c7160`) | callback trampoline `CALL [this+0x18](arg)` in the sensitivity settings (vtable `0x5d6d54`) |

## Further gaps in the current export

The table above was made against an earlier export of the listing. The export now under
`references/ghidra_export` leaves out more bodies of the same kind; these were met while naming
struct members and are not a complete list:

| Address | What it is |
|---|---|
| `0x005ab590` .. `0x005abc3f` | the login manager's `Read` |
| `0x0053db60`, `0x0053b910` | client receivers of server calls (the set-directive receiver among them) |
| `0x0058a7f0` | the NeuroNet text control's draw; many other virtual functions of the NeuroNet windows and of the HUD elements are labels only |

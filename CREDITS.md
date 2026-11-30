# Credits

## Authors

- **Giperion**: initial decompilation.
- **chaosgrid**: further work: refactoring, naming, documentation, review of the differences from
  the original, bug fixes and network hardening.

## AI models

Most of the reverse-engineering work of the initial decompilation was done with Claude Opus 5.5
at high reasoning effort.

The further work used mainly Claude Fable 5.2, Claude Opus 5.5 and Claude Sonnet 5.5, and to a
small extent Gemini 4 Neon, all at high or extra-high reasoning effort.

## Indirect contributions

The AI models used for this project were trained on public material. That material includes
what the Freelancer community has published over more than twenty years. The people in the first
four subsections below built a large part of that knowledge through four community projects. They
are named in recognition of that work. None of them took part in this project. The last
subsection names the public sources on the list server protocol.

The names are taken from each project's own credits and from the contributor lists of its
repositories, as of November 2026, in the spelling the source uses. A person can appear under
more than one name.

### FLHook

The extension framework for the Freelancer server.

- Development and supervision, as its README states: mc_horst (initial development), w0dk4
  (versions 1.5.5 to 2.0.0), FriendlyFire (2.1.0 and later), Laz and Raikkonen (4.0.0 and
  later), Laz and Aingar (5.0.0 and later).
- Contributors to the repository: Aingar, dsyalex, dwmunster, Friendly0Fire, IrateRedKite,
  Lazrius, MrNen, Nekura, oliverpechey, Schmackbolzen, Shiniri, wire0, zibbizor.
- Contributors to the Discovery Freelancer fork: araxestroy, danswann, dd84ai, dsydalziel,
  ItsRaisu, JohnWildkins, lnvoker, PhoenixxClaw, VibrantClouds.
- Thanked in the README files of its forks: Nen, Niwo, and the Hamburg City Server admin team.

### Freelancer: HD Edition

From its credits file: BC46, Bidza, Bolte, Buck Danny, Caenen, Callum McGing, DAVENAT0R, DF,
dmutlu, DragonFire, FireFlyEx, Freestalker.fl, IrateRedKite, Jason Hood, Jeider, Keenan Weaver,
M0tah, OutCast, Raikkonen, Skotty, Thaddeus, Venemon, Whiskas T-Mech, Why485, Worldwave,
XxSARGExX.

### JFLP (Jason's Freelancer Patch)

- Author: Jason Hood (adoxa).
- Credited in its readme and in the patch notes it includes: Bakedpotato, Buck Danny, Crabtree,
  Crazy, Gibbon, Klaus, Louva-Deus, mknote, Moonhead, Phoenix, Raumpirat, Ruppet, Thaddeus,
  Lancer's Reactor, and the WTS team.

### FLUF (Freelancer Unified Framework)

- Lazrius (project creator) and Aingar (co-creator).
- Also credited in its README: BeagleRush, Nekomaru.
- Contributors to the repository: dsyalex, IrateRedKite, josbyte.

### The list server protocol

The rebuilt list server library and the description of its protocol were checked against public
community material on the protocol. The names are those the sources use; some are handles. None of
these people took part in this project.

- Posts in the thread "Freelancer network protocols" of The Starport forum: ariaxu (recordings of
  a dedicated server's registration traffic), Crazy, w0dk4, Cannon, Omicron and Alex.; and
  M0tah and adoxa, in a Starport thread on client changes to the server list's version check.
- The community list server fllistserver.com, operated by Crazy, through which original clients
  and servers find each other after a change of the host name in `freelancer.ini`.
- open-zone by algr000, an open ZoneMatch server for Dungeon Siege over DirectPlay 8, whose
  description of the same message family was compared.

## The original game

Freelancer was developed by Digital Anvil and published by Microsoft in 2003.

The list server library `gundll.dll` is Microsoft's: its version resource names Microsoft
Corporation as the company, "MSN Gaming Zone" as the product and "GUN Dll" as the file, version
0.50.142.1.

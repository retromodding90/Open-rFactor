<!-- manual-parts: begin -->
# rFactor Vita porting manual (rfvita), the port's own functions, second part: the mods, the multiplayer and the large scenes

A part of the manual `docs/PORTING.md`, whose first lines list its files. It holds the mods' archives and folders, the showroom, the menu themes, the HUD widgets, the change of series, the multiplayer, the pad's steering, the rFm and the career, the AI's plugin point, the large scenes and the track animations. A reference to a heading of the manual leads to it in whichever file it is.

---

<!-- manual-parts: end -->

## Mod archives (port choice)

(28 November 2026; the player's wish of 27 November 2026; `~Mod Archives`; `modfs.c`, `modarc.c`, `plat.h`; the launcher's Mods page: `docs/PORTING_PC.md`, "Installer and launcher"; for players: [MODS.md](../MODS.md).)

**Not the game's.** rFactor reads a mod only unpacked in its folders (`GameData`, `rFm`...): a player who installs many ends up with folders he can no longer tell apart. The port reads, besides, the `.zip` files of a `Mods` folder at the root of the game's folder (its `.7z` files too until 8 December 2026: "The choice", below), one archive per mod, as if each were unpacked there, and never unpacks one into the game's folders. **Without an archive in `Mods`**, or with `~Mod Archives` 0, nothing is mounted, nothing is held, and every reading call is the machine's own (checks below: the simulation's lines, the harness and the costs as `main`'s).

**One layer under `fsutil.c` and `mas.c`, not cases in the readers.** `plat.h`'s reading functions (`plat_open`, `plat_read`, `plat_pread`, `plat_seek`, `plat_close`, `plat_stat`, `plat_dir_open`, `plat_dir_read`, `plat_dir_close`) are now `modfs.c`'s, in the common code; each platform's file layer gives the machine's own under the names `plat_sys_*` (`plat_pc_fs.c`, `plat_vita_fs.c`: renamed, nothing else changed). Every reader above sees the archives' files without a line of its own: a file's search (`find_ci`, `resolve_from`, `walk_find`, `veh_ref_find`, the windows of `mas.c`), the folders' listings (the catalogue's vehicles and tracks, the rFm, the talents, the sounds, the music), the MAS of a `SearchPath` (`mas.c` opens and reads them by pieces), the sounds' streams, the videos, the texture cache's reads. Writing (`plat_write`, `plat_mkdir`, `plat_remove`, `plat_rename`) is the machine's alone, and a file opened to be written is the machine's: **nothing is ever written in an archive**, and what the game writes (profiles, setups, results) goes where it went.

**The folder.** `<game>/Mods`, read once at the start, its top level only: its subfolders are not read (on the Vita, which has no launcher, an archive is turned off by moving it into one), but its two categories. The port never makes it in the player's own installation; Open-rFactor's installer makes it, empty, in its copy (`installer/README.md`). On the PC, `rfpc.ini`'s `DisabledMods` names the archives turned off, `|` between them (the launcher's Mods page writes it; `plat_mods_disabled`): they stay where they are.

**The categories** (10 December 2026, the user's wish of the same day; `game/modplace.h`; the launcher's side: `docs/PORTING_PC.md`, "The categories of the Mods folder"; for players: [MODS.md](../MODS.md), "The categories of the Mods folder"). `Mods/Series` (the mods that bring a series or cars) and `Mods/Locations` (tracks only) are read as the top of `Mods`: their zips and mods' folders are mods (`modfs.c` `place_found`, called for the top, then `Series`, then `Locations`), nothing deeper; their names are never a mod's (`mod_is_category`, as `Showrooms` and `Servers`). **The rule: the names of `Mods` are one namespace.** The order of the archives and their conflicts go by the name alone (the key: the name, a folder as its `name.zip`; a folder before its archive of the same stem), wherever the mod lies, so that moving a mod from the top into a category, or back, changes nothing the game reads: its place in the order, the conflicts it wins, `DisabledMods` (names), its cache (keyed by the name) and the twin rule (a folder read instead of its archive, anywhere in `Mods`). A name found in two places is read in the first of the top, `Series`, `Locations`; the others are not mounted, and the log says each (`mods: Series/MyMod.zip: not read: MyMod.zip of the same name is (a name is one mod, wherever it is in Mods: the top first, then Series, then Locations)`). Every other line of an archive names it with its place (`Series/MyMod.zip`), and the mount's summary counts the mods of each category. The categories are made, empty, in a marked copy and in the Vita's folder at the start (`main.c` `mods_folder_make`), beside `Mods/Showrooms`. The multiplayer finds a player's own archive of a server's name in any place (`modfs_find_archive`; its path under `Mods`, `Series/MyMod.zip`, is the one the session reads), and knows a server's copy by its folder (`modfs_session_copy`: `Mods/Servers/<fingerprint>/`); the server lists the zips of every place; the protocol is unchanged (a server sends names, never paths).

**The formats** (`modarc.c`, shared with the launcher, which reads and checks an archive with the same code):
- zip: its central directory, zip64 included; the names in UTF-8 (the flag of bit 11, or the Unicode path field 0x7075) or in the format's code page 437, then in the game's page 1252 as the machines' listings give names (`name_from_system`); stored (method 0) and deflate (8) members, each CRC checked when it is unpacked; another method or an encrypted member is listed and not read (the log and the Mods page say so).
- 7z (never mounted since 8 December 2026: "The choice", below; the reader stays for the launcher's conversion): the LZMA SDK 26.06 (public domain; `game/third_party/lzma`, `THIRD_PARTY_NOTICES.md`): its header reader; a block of one LZMA, LZMA2 or copy coder decoded as a stream, the decoder's dictionary cut to the block's size (nothing further back is ever read); a block with filters (BCJ, BCJ2, the branch filters, delta) decoded whole in memory, up to 512 MiB; PPMd and encrypted blocks not read.
- RAR: **not read**: the UnRAR source's licence is not an open-source licence (it forbids using the code to recreate the RAR compression). The log says so (`mods: old_mod.rar: a RAR archive is not read (the UnRAR licence is not an open-source licence): unpack it and pack it again as .zip ...`), and the launcher's Mods page too, which packs the unpacked folder. Since 8 December 2026 the launcher converts a RAR of an Open-rFactor copy to a zip by itself, unpacked by the PC's own unpacker (PC manual, "The Mods folder repaired at the start").
- A name is cleaned: `\` as `/`, a drive, a leading slash, empty and `.` segments dropped; a name with a `..` segment (it would name a file outside the archive) or under the Mac's `__MACOSX` is set aside.

**Where the content starts** (`arc_mounts`). Mods found online start at `GameData\…`, `rFactor\GameData\…`, `Vehicles\…`, `Locations\…`, or are a car's own folder. The shallowest folders (three deep at most) holding a `GameData`, `rFm` or `UIData` folder are the game's root; else those holding a `Vehicles` or `Locations` folder are `GameData`; else an archive with VEH files is a car's folder (in `GameData/Vehicles/`, under its one top folder's name, or under the archive's name when its files lie at its top), one with GDB files a track's. The log says how each archive is mounted:
`mods: rtrainer_deflate.zip: zip, 12.1 MiB, 75 files mounted (stored 13, read in place; compressed 62, unpacked once into the cache), "rFactor/" as the game's folder; brings 24 VEH, 0 GDB, 0 rFm`.

**Conflicts** (the player's rule of 28 November 2026: "the mod selected should win; it changes when the series changes"). **The series' archive first**: the archive that holds the rFm of the series in use is read before the game's folder and the other archives, as the game reads the files of a mod unpacked over its folder (`modfs_select`). Its file is opened in place of the game's loose one (`plat_open`), and `plat_stat` and a folder's listing give its size and dates. An archive with several rFm files wins while any of them is the series; an archive without an rFm never does; a series whose rFm the game's folder has itself is the game's own (no archive then). The choice is made at the start with the profile's series (the first profile's `Game Description`, `SRGrandPrix05.rfm` without one, as `load_profile`; `apps.c` `apps_start_series`), before the menus, the shaders and the catalogue read their files, and again each time the game opens a mod (`apps.c` `open_mod`). **The other files**: a file of the game's folder is read before an archive's (the machine's open is asked first; on the PC through its `run/` map over the installation; with Mods folder only, only a file of the game's own content or one outside the catalogue's four folders: "Mods folder only (port choice)"). Between two archives the one last in alphabetical order (the names without case, as NTFS orders them) is read: a `zz_patch.zip` replaces what it holds, and a later archive's folder where an earlier one has a file (or the reverse) takes its place. The log counts the conflicts and lists the first 200: `mods: conflict: GameData/Vehicles/rTrainer/Trainer.hdv: zz_patch.zip's is read, rtrainer_stored.zip's is not`, `... the game's folder has it, zz_patch.zip's is not read`, followed by `(but while its series is chosen)` for an archive with an rFm; each change of the series' archive writes one line: `mods: the series' archive (its rFm .../rFm/Shift_Street.rfm): rFactor SSTR.zip, read before the game's folder and the other archives (699 of its files before the game's own); 699 files read from another place than before (no series' archive): ...`, or `mods: no series' archive (the series' rFm ... is not an archive's): ...`. **Each series' mod apart** (21 December 2026, `~Mod Series Apart`): while a mod's series is chosen, the files another series' mod puts directly into the game's own folders (`GameData\Shared`, `GameData\Talent`...) are not read; a mod's own folders stay read by every series ("Each series' mod apart (port choice)", below).

**What a change of the series' archive reads again** (`apps.c` `series_files`, when it changed a file): as the game reads its mod's files again when it loads one, what the menus keep of the files that changed is read again: the catalogue (its VEH, GDB, HDV, GEN, TBC... when one of the files that changed is under `GameData\Vehicles`, `GameData\Locations` or `rFm`: `content_scan` again, its cache by the files' stamps; the career of the series left saved first, its deals made again), the cars' banks and samples kept and the menus' sounds (`sound_files_changed`), the models and physics kept (`spin_drop_bodies`, `phys_defs_clear`), a MAS's directory (`mas.c`: read again at its next lookup when the file at its path is no longer the one indexed, its size or dates: `index_fresh`). Kept as read at the start, as the game reads them once: UIData's interface (`UI.OSC`, its MAS files) and the core shaders (`coreshaders.mas`): with the profile's series.

**The menus: the game's, by the player's choice** (`~Mod Menus`, 0 by default; the player's words of 28 November 2026: "for now I would rather keep the game's own menus and ignore the modded ones, until I decide"). At 0 every file under `UIData` is read as without a series' archive (the game's loose file first, then the last archive in alphabetical order): the menus are the game's whatever the series, SSTR's `UI.OSC` ("xUI HD", its `xUI_HD.mas` and its fonts) is not read. At 1 the series' archive's files under `UIData` are read first too, as the game with the mod unpacked over its folder. The rest of the rule (sounds, `coreshaders.mas`, cars, tracks) is the same at 0 and 1. The game's rule (copy `p2_sstrcar`): its configuration's defaults (`sub_493780`) hold the interface's file `ui.osc` and `OptionsDir` `UIData\`; `Config.ini` (`sub_495250`) and a mod's `ConfigOverrides` (`sub_4654D0`) may set `OptionsDir` (`sub_493B20`), no key names the file; the options object reads `OptionsDir` + `ui.osc` (`sub_4ED750`) once, when it is made (`sub_4EF050`, "Initiate options object creation", then `Options_OSC_Reader::ReadOSC`, `sub_510150`), before the first profile and its mod are loaded (`sub_45F290` after it): the menus come from `Config.ini`'s `OptionsDir`, not from a mod's, and are never read again when the series changes (`sub_4EF050` makes the object only while there is none). A mod's `OptionsDir` (SSTR's `UIData\Shift_Street\`) serves the files read from it later. The port reads from the rFm's `OptionsDir`: the credits (`credits.c`), the start's pictures `LegalNotice.jpg` and `Gametitle.jpg` (`intro.c`, after the profile's series is opened, which the game shows before) and the dictionary's last fallback `GAME.DIC` (`lang.c`); `UI.OSC`, the menus' MAS files and the cursors' shapes come from the root's `UIData` (`main.c`, `display_cursor_files`), and the menus' sounds from `OptionsSounds` at the start (`sound.c`). A line says it: `mods: the series' change read again: the catalogue (... ms), the cars' and the menus' sounds, the models and physics kept; N of UIData's files and the core shaders stay as read at the start; ... ms in all`.

**A file made over another archive's file** (28 November 2026; the launcher's rain tyres of the cars in archives, `docs/PORTING_PC.md`, "The tyres manager"). A zip's member may name, in an extra field of its central directory (id `0x524F`, the bytes "OR": `ORF`, the version 1, the CRC-32 and the size of a file, then a note for the launcher; `modarc.h` `ArcOver`), the file it was made from. `modfs.c` reads it only over that very file: when the file the rule gives at its path (the series' archive's, else the last archive's in alphabetical order) is another archive's member of that size and that CRC (the central directory's: nothing is read), the entry made over it is read instead, above everything, the series' archive included; this is decided again at each change of the series' archive (`resolve`). Otherwise it is set aside, as if the archive did not hold it, and the log says so for the start's state: `mods: ~Open-rFactor rain tyres.zip: GameData/Vehicles/rF3/rF3_Tires.tbc not read without a series chosen: made over a file of 9609 bytes, CRC 15bdc7cb; rF3.zip's is 9666 bytes, CRC d40aef48`, or `...; no other archive has that file`. So a file made from an archive's file never hides another version of it (the archive updated by its author), and nothing of it is mounted, not even its folder, once that archive is turned off or removed; a loose file of the game's folders is read first as always, and a later archive's file replaces it as any other. Only Open-rFactor's launcher writes such fields: an ordinary archive has none, and nothing changes for it (an archive's list holds them apart, `ArcList.over`: no byte more per entry). Test word `tyrelist` (port tool): once, 3 s after the green, the player's compounds as the garage's spinner and the pit menu's tyre line write them (`tyrelist: the player's compounds: garage (front) 0 Rue, 1 Pluie; pit menu (tyres) 0 Pas de changement , 1 Rue, 2 Pluie`; `garage_monitor.c` `garage_test_compounds`, `race_pits.c` `race_test_pit_tyres`).

**The index.** One tree of the mounted names under the game's root, made once at the start (`main.c`, before any file of the game is read and before a profile is loaded) and only read afterwards, by any thread: a node a name, its children in NTFS's order, a hash of (folder, name without case as `name_fs_cmp` compares) for the lookups. A folder's listing is the machine's entries in their order with the archives' names it does not hold merged in NTFS's order, as the files unpacked there would be listed on NTFS; a name's stamp is its member's size and date, with its archive's date as its creation, so that the catalogue's cache reads a changed archive's files again. A folder only the archives have takes, for its number, a handle on the Mods folder's listing, never read. Its readers (a lookup, a member's opening, a folder's merge) hold its lock shared, together, on any thread; only what changes it (the mount, a download's remount, a series' selection, a session's archives) holds it whole: the main thread never waits for a load's or a read-ahead's reading (21 December 2026; before, one reader at a time, and a frame's lookup could wait for a model's merge of a large folder). A background thread holds each of the layer's locks at the frames' priority (`plat.h` `thread_hold_begin`).

**Reading a member.** A stored member is a window on a handle of its own on the archive (the machine's handle, whose number no other open file has): `plat_read`, `plat_pread`, `plat_seek` (from its end too) and `plat_close` of it work on the member's bytes, read in place. A compressed one is unpacked once into the port's cache, `plat_cache_dir()/mods/<the archive's key>/<its entry>` (never the game's folders), the first time it is opened: a deflate member alone, a 7z block whole (every file it holds), each written as `.tmp`, its CRC checked, then renamed; afterwards the machine's handle on that file. An archive's cache carries its stamp (`archive.txt`: its name, size and date): an archive whose size or date changed has its cache emptied at the next start, an archive gone (or turned off) has its cache removed. One unpacking at a time (a mutex), and a member already in the cache is opened without it (`cache_found`: its file is there whole, renamed once written), so that a reader never waits for another thread's unpacking of another member; the lines it leaves are written by the main thread after the catalogue and after each load (`modfs_flush`), one for each member of 1 MiB or more and one count for the others: `mods: brianza_deflate.zip: GameData/Locations/Brianza/Brianza.mas (26.4 MiB) unpacked into the cache in 55.1 ms`.

**The launcher's conversion** (28 November 2026; PC manual §40.10, its Convert to zip). The best archive for the port is a zip whose MAS files are stored: read in place, nothing of it in the cache but its small compressed files, read by the Vita too; a 7z brings a whole block into the cache at the first file opened in it. The launcher's Mods page, in an Open-rFactor copy only (the player's own installation, its `Mods` folder included, is never written), writes a 7z, or a zip whose MAS files are compressed, again as such a zip with the same entries (asked first, or by itself at the launcher's start since 8 December 2026: PC manual, "The Mods folder repaired at the start"; checked member by member against the archive with this reader; the archive then deleted), under a name that keeps its place in the archives' order, so that the conflicts come out the same. `modfs.c` sees only another archive, and empties or removes the old one's cache by its rule above. rTrainer and Brianza as 7z at 7-Zip's level 9, then converted: the `sim` lines `8dbc545ff42e` both times, at 0 and 2 workers; the cache 83.6 MiB, then 2.2 MiB; the first start's catalogue 1.5 s, then 0.25 s.

**The choice** `~Mod Archives`: 1 on the PC and the Vita (the zips), 0 none. A 7z is never mounted (the author's decision of 8 December 2026, after a tester's first start on a laptop stopped for minutes in the catalogue: a 7z's block is unpacked whole into the cache before any of its files is read, and 7-Zip puts a whole mod in one block): `log.txt` says so for each one (`mods: MyMod.7z: a 7z archive is not read, not mounted: Open-rFactor.exe converts it to a zip at its start ...`), and the launcher converts it at its start in an Open-rFactor copy. The PC's value was 2 (zip and 7z) until then; a 2 read from an older `rfpc.ini` reads the zips alone. Read once at the start, before a profile: the machine's value or `rfpc.ini`'s line (the launcher's Mods page); a profile's `rfvita_options.ini` is read too late for it.

**Checks** (PC Release, 28 November 2026; the smoke's words of AGENTS.md at 0 workers unless said; test roots of junctions to the installation, read only, without `GameData\Vehicles\rTrainer` and `GameData\Locations\Brianza`, those two copied into test folders and packed by 7-Zip 26 in five archives; outside the repository, `captures/modarchives`):

| `Mods` | `sim` lines |
|---|---|
| none (the installation; `main`'s references) | `8dbc545ff42e`, 3,320 lines, at 0 and 2 workers; the rain's smoke as `main`'s `rfpc.exe` |
| the two mods loose in the test root | `8dbc545ff42e` |
| `rtrainer_stored.zip` (root `GameData\`, stored) + `brianza_deflate.zip` (root `Locations\`, deflate): the cache empty, then made | `8dbc545ff42e` both times |
| `rtrainer_deflate.zip` (root `rFactor\GameData\`, 62 deflated and 13 stored members) + `brianza.7z` (root `GameData\`, LZMA2 level 9, one block) | `8dbc545ff42e`, at 0 and 2 workers |
| `rtrainer.7z` (root `Vehicles\`, LZMA2 level 5) + `brianza_deflate.zip` | `8dbc545ff42e` |
| the first two and `zz_patch.zip`, whose `Trainer.hdv` says 600 kg instead of 573 | `662e10fb089d`: the lines of the same patched file unpacked in the game's folder |
| the same with the original `Trainer.hdv` loose in the game's folder | `8dbc545ff42e`: the game's file read, the conflict listed |
| `DisabledMods=zz_patch.zip \| rtrainer.7z` | `8dbc545ff42e`, the two "turned off" |
| `~Mod Archives=1` (`rfpc.ini`) beside `rtrainer.7z` | the 7z "not read on this machine", the zips read |

Besides: an archive touched (its date changed): "changed since its cache was made: its cache emptied (49.7 MiB)", then unpacked again; an archive turned off: its cache removed (49.7 MiB); a file `old_mod.rar` (a RAR signature): its line; every member of the five archives unpacked by `modarc.c` byte for byte equal to its file (a test program outside the repository). The PC's and the Vita's builds without a warning; `tools/check_build.py` 110 files (the 94 of before, `modfs.c`, `modarc.c` and the SDK's 14).

**Cost** (the same test roots; the menus' catalogue at the start and the track's load, `menu init` and `track:` lines; "cold": the run folder's caches empty, "warm": a second start; two runs each, ms):

| | menu init, cold | warm | track load, cold | warm |
|---|---|---|---|---|
| `main`, the mods loose | 244, 280 | 100, 165 | 1,020, 1,067 | 261, 291 |
| this change, the mods loose | 252, 363 | 105, 106 | 1,052, 1,296 | 260, 286 |
| this change, the two zips | 254, 257 | 123, 116 | 1,141, 1,132 | 273, 273 |
| this change, `rtrainer.7z` and the deflate zip | 432, 441 | 116, 102 | 1,167, 1,134 | 273, 265 |

The mount itself: 0.4 to 1.1 ms for two or three archives; a stored zip of 20,000 files: 41.7 ms, 3.1 MiB of index, the catalogue 27 ms longer for its 20,000 more names. The first start after a compressed mod is added pays its unpacking: Brianza's two MAS (49.7 MiB) 84 ms at the track's load, rTrainer's 7z block (21.4 MiB) 160 ms in the catalogue, Brianza's at level 9 (62.2 MiB) 1.08 s (LZMA2 decodes 56 MB a second on one core of this PC). The cache then holds the members opened: 49.7 MiB for the deflated Brianza (14 of its 52 files), the whole block for a 7z (21.4 and 62.2 MiB). Afterwards a load is 10 to 15 ms longer with the archives (each member's open asks the machine first), the catalogue as long.

**The Vita** (the same code). The index's structures in the Vita's build: an archive's entry 72 bytes, a node 28, its hash's slots 8 at most; about 150 bytes a file, 2.9 MiB for the 20,000 files above (the PC's 3.1 MiB with its 8-byte pointers); a zip's central directory is read whole at the mount (about 100 bytes a file) and freed. A 7z block's decoder holds its dictionary, cut to the block's size: 16.5 MiB for 7-Zip's level 5 (its default), 64.5 MiB at level 9, as much as 1.5 GiB when set by hand, in a heap of 128 MiB the menus, the textures and the loads share; a deflate member needs 32 KiB. Hence the Vita's value 1: zip only. Not run on the console nor in Vita3K in this work: the index's memory and an unpacking's time there are in the roadmap.

**What remains** (roadmap, "Mod archives: what remains"): the launcher's PS Vita page copies the copy's folders, not its `Mods`; the console's measures; what a change of series does not read again (UIData's interface, the core shaders, the rFm files).

### Mod menus: a quote left open, more layers and fonts (the game's rule) (8 December 2026)

Several mods' menu files hold a caption whose closing quote is missing: the line `Caption1="< Jump` of a page's button, in Shift Street's archive (`rFactor SSTR.zip`: `UIData/UI.OSC`, the menus the series reads with `~Mod Menus` 1, `UIData/Shift_Street/UI.osc`, `UIData/xUI/Source/UI.OSC` and `XUI.osc`), GTPC's (`UIData/PTC/UI.osc`), OrF_Historic's (`UIData/HISTORIC GT/UI_v1.OSC`) and RallyWorld's (`UIData/RALLY/UIF1_2014.osc`). These are the mods' own menus, played in the game with their pages. `osc.c` took a quoted value on to the next quote, lines further: the value took its gizmo's closing brace with it, and every page after it fell into the layer above. `menu.c` takes the pages of the top-level layers (`read_layer`), so 22 layers of Shift Street's menu were lost, its track selection (`TRACK_SELECT`) and its race pages (`SELECTCIRCUITPAGE`, `SELECTCIRCUITPAGE2`) among them: the log said `nav: no page "TRACK_SELECT"`, and the buttons Tracks and Race did nothing (the user's report of 8 December 2026). With the quote read as below, the menu still lost its pages: `menu.c` kept 16 layers and 48 fonts (`OptionsFont`) in tables of that size, and these menus hold more (Shift Street's 36 layers and 50 fonts; OrF_Historic's `UI.OSC` and `UI_v2.OSC`, without such a line, 34 layers, of which the port read 16).

**The rule.** A quoted value ends at its closing quote or at its line's end, whichever comes first (`osc.c` `read_value`): a quote left open closes with its line, as in a reader of lines. The game's reader was not read in the executable for it; the rule is the one these menus need to show in the port the pages they show in the game. A file without such a line is read as before, node for node. **The menu's size.** The layers and the fonts are lists that grow with the file (`Menu.layers`, `Menu.fonts`, `menu.c` `read_layer` and `menu_load`), as many as it holds: the game reads these menus whole; the installed `UI.OSC` (12 layers, 13 fonts) is read as before.

**Checks** (8 December 2026; `osc.c` of `main` and of this change compiled into a test reader outside the repository, which prints a menu's whole tree, a node a line, and the layers found inside another layer):

| menu | `main` | this change |
|---|---|---|
| the game's `UIData/UI.OSC` (19,049 nodes) | 12 layers | the same tree, node for node |
| Shift Street's `UIData/UI.OSC` (17,246 nodes) | 14 layers at the top, 22 inside another layer; `TRACK_SELECT`, `SELECTCIRCUITPAGE` and `SELECTCIRCUITPAGE2` not found | 36 layers at the top, none inside another; the three pages found |
| Shift Street's three other menus, GTPC's `PTC/UI.osc`, RallyWorld's `UIF1_2014.osc` | 14 at the top, 22 inside | 36 at the top, none inside; the three pages found |
| OrF_Historic's `UI_v1.OSC` | none at the top, 8 inside | 7 at the top, none inside |
| the mods' menus without such a line: GTPC's `PTC2/UI.OSC`, OrF_Historic's `UI.OSC` and `UI_v2.OSC`, RallyWorld's `RALLYWORLD4.0_UIData/UI.OSC`, F1 2000's `F1_2000.OSC` | | the same trees, node for node |

**In the port** (a test root of junctions to the installation, read only, its `UIData` the game's files with Shift Street's top-level `UIData` files over them, as the mod unpacked; the test word `page=TRACK_SELECT,SELECTCIRCUITPAGE,SELECTCIRCUITPAGE2`): `main` reads 14 layers and 48 fonts and logs `nav: no page` for the three pages; the quote alone, 16 layers and the same three lines; this change, `layers 36`, `fonts 50`, the three pages `open`, and in a window of 1,280 x 720 (`menushots=`) the track selection (the series' tracks, the track's information, pictures and outline) and the race page (the vehicle, the opponents, the session's settings) drawn in Shift Street's menu (pictures kept outside the repository).

Besides: the required checks of `docs/CONTRIBUTING.md` (the harness, the smokes, the builds) as `main` (`osc.c` and `menu.c` read only menu files).

**The game's gizmos the installed `UI.OSC` does not use** (the same day; spec_pages_osc 1.6, read in the copy `gizmo18`). Shift Street's menu names 18 gizmos that the installed `UI.OSC` does not use. A mod adds no code: 17 are the game's own classes, now the port's:

- `APP_CHECKBOX_RUNPRACTICE2` to `4`: the player file's `Run Practice2` to `4`, the class of `RUNPRACTICE1` (`settings.c`); the sessions already read them (`main_session.c`).
- The force feedback's sliders: one class of the game for twelve of the controller file's keys, each between the class's bounds (`settings.c`; Shift Street uses six: the jolt, the kerbs' magnitude and pull, the steering's damper, force exponent and vibration). Their text is the value over the bounds' width, a rule of their own (`SLIDER_WIDTH`).
- `APP_SPINBOX_GAMEOPT_CH_FORMATION`: the career file's season key `RACECOND_formation`, as the championship's other spinners.
- `TEXTINPUT_QUICKCHAT_07` to `12`: the player file's Quick Chat #7 to #12 (`apps.c`: twelve boxes, the game's).
- `APP_TEXTVALUE_GARAGEWATERTEMP` and `GARAGEOILTEMP`: the water's and the oil's temperatures the player's car records, as the tyres' (20 C at the start); `APP_TEXTVALUE_GARAGEKPHORMPH`: "kph" or "mph" by `Speed Units` (`garage_monitor.c`).
- `APP_UNIQUE_DISPLAY_CAREERSTATS`: the career's ten totals, a row each (`apps_lists.c`).

The 18th, `APP_SLIDER_GAMEOPT_CH_AIDRIVERAGGRESSION`, is a name no class of the game has: the game logs "undefined gizmo type" and leaves the gizmo out of its page.

**What remains** (roadmap, "Mod menus: names the game does not know"): the port gives an unknown slider or check box a generic entry that does nothing (`settings_find`) where the game leaves the gizmo out; before leaving such names out, the 25 sliders and check boxes of the game the port still reads generically need their rules.

### A mod's cars surveyed one by one (port tool `carsurvey`, 28 November 2026)

The player's test of a very large mod (rFactor Shift Street Ultimate Renewed, "SSTR": one zip of 48.9 GB, 101,921 files, 1,564 VEH; his rule: the mod works in the game, the port is what fails). Test word `carsurvey` (`carsurvey=PART`: the VEH whose path holds PART), before the menus, headless: every VEH a series accepts, under the series that takes it with the deepest `VehiclesDir` (`feeltest`'s rule), that series' archive chosen as when the game opens it (`modfs_select`), loaded as for a session without a texel or a sample read: its VEH's files by the game's rule (`veh_ref_find`), its race model's files and textures through its GEN's window (`spin.h` `spin_survey`: each lookup told with where it was found, its SearchPath and MASFile lines with the folder or MAS taken), its lamps and mirrors (`spin_survey_lamps`: each lamp instance, its glow mesh, its parts and images, the port's projector lamps), its physics and the HDV's `TireBrand` among the series' TBC files, its cameras (`race_survey_cams`), its sounds (`sound_survey`: the `.sfx` found from the VEH's folder, every sample of both views found the game's way, `sub_548C70`: the name from the game's folder then from `VehicleSound`, or only the port's way, then taken or refused by `audio_probe`, which reads a member's first bytes without unpacking it into the cache, `modfs_peek`), and every line its load writes in the log. A block a car in `<port folder>/carsurvey.txt`, then the cars with each cause and the names missing most often. Test word `modcheck` (port tool): every name both the archives and the game's folder have, read through `plat_open`, its bytes' CRC-32 against the archive's member and the game's file (`modfs_check`).

The game's rules read for it (copy `p2_sstrcar`): a sample is the `.sfx` value as `sscanf("%f, %s")` or `"%s"` leaves it (cut at its first blank; the line upper-cased outside quotes by the reader, `sub_60AE60`, so that `VS_outSIDE_` is the game's `VS_OUTSIDE_`), with `.wav` added when the name holds none (`sub_548C70`), opened from the game's folder then from the sound folder the car's load gives (`VehicleSound`, `sub_5B2460`); the VEH's `Cameras` is found from its folder up to `VehiclesDir`, `default.cam` without one, and the scan refuses the VEH without it (`sub_47D9D0`, "Couldn't find cam file"); a GEN's unknown token becomes `unknown_token_<name>` (`sub_58C300`): the game knows no `<COMPOUNDn>` nor `<COMPOUNDnEXISTS>`, the `F1LRCLUB2013` cars' tyre meshes are as missing in it.

The survey of SSTR, 1,687 cars (the 1,330 of its series and 357 that only the developers' series "All Tracks and Vehicles" takes, under the game's `VehiclesDir` where their `<VEHDIR>` lines name folders that do not exist, as in the game: 37 of them without a model). In the 1,330 of the series: 8 samples refused in 8 cars (four files that hold a zlib stream, not a WAV: `DodgeRT`, `SaleenRaptor`, `BIRDCAGE` and `MGTC`'s `..._IN_ONIDLE` / `..._IN_ONMID`), 7,923 samples named that neither the archive nor the game has (1,519 names, in 880 cars: `null.wav`, `Brakes\brakes_low.wav`, `secondary\hitwall1ex.wav`...; none found only by the port's own fallbacks), 6 cars with a GMT that no file of the archive or the game holds (`P206GTI_CPHOOD.GMT`, `BMW_320_RAIN_LOGO.GMT`...), 2 with a texture image no file has (10 before the shaders' work of the same day: a wheel's or a tread's images 1 and 2), 78 whose `DefaultLivery` is not in the VEH's folder (29 of them in a `Skins` folder, which the game reads for the player's skin list only, spec_modeles_voiture 6.2), 161 without head lamp instances, 73 with a lamp instance without its glow mesh's name (an upgrade's token there, `<HLIGHTDS>`, `<SPOTSON>`, or `HLGLO_PS1.GMT`): the game's rules, nothing the port reads otherwise. Two causes were the port's:
- **A car folder deeper than 10** (`spin_showroom.c` `find_root`): the race model's loader found the game's folder by climbing from the VEH's folder to the one holding `Config.ini` (else `GameData`), 10 folders at most; SSTR's two GT40 roadsters lie 11 below it (`HISTORICAL FIA GT\GTC-65\GT 40\roadster\Roadster\A-1966X1\x1_01`): no GEN found, no model, the player's car too. The same day's change of `find_root` (the port's game root, `plat_game_root`, first when the car lies below it: the game's working folder; the shaders' work, "A big mod's shaders: files below ShadersDir, every block, every define, entries named by a macro (the game's rule)") makes it: 2 cars without a model before it, 0 after.
- **The projector's head lamps behind the car's centre** (`spin_meshes.c` `lamp_faces`, the port's lamps: "Headlight beams as light (port choice)"): 165 cars of the series. A glow mesh may hold the lamps of the other end too (the 997 GT3 RS's `HLGLO_DS`, faces from -1.65 to +2.13 m along: its tail lamps, lit with the headlights), and the centre of all its faces fell 1.09 m behind the car's centre. Now a head lamp is the centre of its faces in the body's front half, a brake lamp of those in its rear half (all its faces when none is there). 165 cars, then 14: the Formula 1 cars, whose `HLIGHTDS` / `HLIGHTPS` are the rain light at the back and which have no projector, and the `Dodge_ChargerDAY`, whose upgrade's head lamp mesh lies at the back (then 0, below). 361 cars' head lamps and 22 cars' brake lamps moved; no car of the game's installation changed.

What the player saw in the game, his answers to the survey (the same day; copy `p2_sstrcar`):
- **An engine layer whose sample is not read** (`sound.c` `bank_view`; spec_son 4.2): SSTR's `SaleenRaptor` sounds right in the game. Its cockpit's first power layer, `RAPTOR_IN_ONIDLE.WAV`, holds a zlib stream, not a WAV, which the game's sound library does not read either (its file callbacks, `sub_548FB0` / `sub_5490A0` / `sub_549120`, registered by `sub_54A140`, read the file as it is: no other file, extension, folder or unpacking); but the game counts a set's layers by the samples its `.sfx` names (`sub_5AF900` makes the slot's entry for any name, `sub_5AF2C0` counts the entries, `sub_5B2460` ignores a failed read): that layer is silent, the four above it sound. The port stopped at the first sample not read: the Raptor's cockpit had no engine under throttle (`soundlog`, the wall drive at Brianza_JR: at 6,600 rpm and full throttle no engine voice before, its layers 4 and 5 after). 110 cars (104 of the series) had fewer layers than the game in a view (a sample refused or missing: the LADA 21083's 0 of 4, the `Camaro_PC` safety car's 0 of 5); 0 after.
- **The beam and the lamps' pairs by their instances** (`spin.c` `lamp_pairs`, `lights.c` `lights_car`; spec_phares 1.1, 6.1): the game switches the projector in the head lamps' block, only when both instances `HLIGHTDS` and `HLIGHTPS` exist (`sub_58D890`), whatever their meshes; without them the projector stays as its `Active=` left it, off with every GEN's `Active=False`. An instance is there when the GEN makes it: one whose only mesh is `Render=False`, or an empty mesh, counts (`sub_5D3370` finds it by its name). The port lit every projector with the headlights and paired the instances that had a part drawn. 8 cars of the series lose a beam the game never shows (`Ferrari_599_GTO`, `Mercedes_AMG_GT_R`, `Mk1GolfgtiRabbit`: no head lamp instance; the 944, C4 Corvette, Countach, MR2 and RX-7 of `PRODUCTION_GT`, whose upgrade's level 0, "HEADLIGHTS DOWN", comments both instances out); 14 switch glows the port left off (7 cars' head lamps, 10 cars' brake lamps: the Porsche 997s' `HlightDS` holds `hlglo_ds.gmt Render=False`, the UAZ's `HlightPS` the empty `wrc_spotlights_NO.gmt`). In the game's installation the 34 RallyWorld 4.0 GENs without head lamp instances (27 rallycross, 6 hill climb, one of ROC3) lose their beam too; the stock game's 23 GENs have both.
- **The Dodge_ChargerDAY's head lamps** (`spin_meshes.c` `lamp_faces`, "Headlight beams as light (port choice)"): its headlights light in the game, its closed lights included. Its upgrade "Front Lights Style" (level 0 "Closed Lights") puts `HLGLO_PS.GMT` in both head lamp instances, through the tokens `<HLIGHTDS>` and `<HLIGHTPS>` (replaced as the game does: `sub_586E20` reads the levels line by line, braces or not; `sub_58C300` writes the installed level's value, level 0 without one, and nothing for `<UPNUMBER>`): a mesh of its tail lamps alone (z +2.63 to +2.68 m, its nose at -2.84). The game switches `HLIGHTPS`'s, not `HLIGHTDS`'s (it is not `HLGLO_DS`), and its beam, the projector's, lights the road ahead: the pair exists. The port's lamps for `~Beam Light` took those faces, all behind the centre: the light came from the tail (Brianza_JR at 22:00: a pool of light behind the car). A head lamp with no face in the body's front half is now none, the lamps at the nose. Head lamps behind the centre: 11 cars of the series before (the Charger; 10 Formula 1 cars without a projector, whose head lamp instances are the rain light), 0 after. The other cars of the 73 whose lamp instance had no glow mesh of its name (61 since the showroom's work of the same day reads the meshes the game keeps undrawn: the 12 whose glow is a `Render=False` mesh, the Porsche 997s', the NSX's, the A364's, now find it, still undrawn, the same switching) follow the game's rule: their level 0 or their GEN names a mesh that is not `HLGLO_DS` / `HLGLO_PS` / `BLGLO_DS` / `BLGLO_PS` (`<SPOTSON>` as `wrc_spotlights_NO.gmt`, the extra lamps off; `HLGLO_PS1.GMT`, `NONE.GMT`, `HLGLO_OFF_DS.GMT`, `HLGLO_DOWN_DS.GMT`...), which the game does not switch either.

Sounds and conflicts: before the player's rule of 28 November the game's folder was read before the archive, and 92 of its 698 names the game's folder has (the 606 others the same bytes) were the game's: 42 `46V8FPEngine` and 44 `RCEngine` samples, 4 `Ambient` (the crowd, the start lights), `coreshaders.mas` and `UI.OSC`; the series' archive now reads them (`modcheck`: 92 read from the archive with the series, 92 from the game's folder with `OWChallenge06`). The survey and its blocks: outside the repository, `captures/sstr_cars`.

## Each series' mod apart (port choice)

(21 December 2026; the author's words: "the zipped mods influence each other, which is not good: with the EnduRacers SP3 mod not every car is detected in the list; with every other mod removed and only that one left, there is no car at all", then the same day: "our mods still have an influence, because cars appear in my EnduRacers mod although it is not complete; the other mods must not be detected when I select a series"; `~Mod Series Apart`; `modfs_rules.c` `holders_find`, `arc_apart`, `apart_here`, `holder_reader`, `folders_seen`, `resolve`; `modfs.c` `file_at`, `dir_at`, `holders_log`; `modfs_open.c` `modfs_unseen`; `content.c` `cat_cache_keep_aside`; for players: [MODS.md](../MODS.md), "What works and what does not".)

**What the author saw, and why.** Two things, read in the mods' own files (data only, nothing of them run) and checked against the real rFactor 1.255's car scan (`spec_shared` §1.1.6, the rule of "VEH set aside as by the game's scan", written again in a script over the archives' names and their HDV and GEN keys, for a clean 1.255 with each mod unpacked alone over it):
- **No car with SP3 alone: the real game shows none either.** `EnduRacers_ES_SP3.zip` is the third service pack of EnduRacers' Endurance Series v4 (its rFm: "SP3 THE FINALE ONE", `Mod Name = Endurance Series by EnduRacers SP3`), not a whole mod. Its 224 VEH all miss files the base mod brings: the `HeadPhysics` `ES_Proto_Headphysics.ini` (129 VEH) and `ES_GT_Headphysics.ini` (49), the HDV's damage files `ESGTC_Flat6GT3_damage.INI` (38) and `LMS10_OrecaFLM_damage.INI` (7), the pace car's `cmaps.mas` (1); 15 of its car folders (the DBR9, C6R, Murcielago, S7R, F430, Panoz, 996 and 997 RSR, Spyker, R10, Creation, Euskadi, 908, ARX, Courage C65, RS Spyder, Zytek 06S) hold only new physics for cars whose models, GEN and VEH are the base mod's. The port's `rFm scan:` line now names the references missed most (`content.c` `miss_report`): `rFm scan: 224 VEH under VehiclesDir, 0 accepted, ... 224 references; ...; the references missed most: HeadPhysics not found (ES_Proto_Headphysics.ini) for 129 VEH, HeadPhysics not found (ES_GT_Headphysics.ini) for 49 VEH, file of the HDV not found (ESGTC_Flat6GT3_damage.INI) for 38 VEH`.
- **With the other mods, the cars the real game lists.** The author's other EnduRacers zip, the Flat6 Standalone mod, has the same folders (`GameData\Vehicles\EnduranceSeries`, `GameData\Shared\EnduranceSeries`, `GameData\Talent\EnduranceSeries`) and brings both HeadPhysics, the GT3's damage file and `cmaps.mas`: with it, 217 of SP3's 224 VEH pass, in the real game as in the port, before and after this change; the 7 Oreca FLM (LMPC) still miss `LMS10_OrecaFLM_damage.INI`, which neither zip holds. No series of the author's mods shows another count than the real game's (table below).
- **What does influence the other series**: the files a series' mod puts into the game's own folders. Every series reads those folders whatever its own (the shaders of `GameData\Shared`, the talents of `GameData\Talent`, the files `GameData\Vehicles` holds for every car, the sounds' folders, `UIData`), so that with every mod unpacked into the game, each series reads the others' files there. In the author's copy, 1,054 files of 7 series' mods (`holders_find`; the folders the copy's own folder has, its root, not `rFm`): Shift Street (`rFactor SSTR.zip`) 850 (747 samples into the stock sounds' folders, 48 `UIData` files, 35 in `GameData\Shared`: its shader pack, 15 in `GameData\Vehicles`: `smr2cmaps.mas`, its common TBC files...), a GT mod 171 (its 170 drivers' `.rcd` at the top of `GameData\Talent`), OrF_Historic 23 (21 `UIData\UISounds` samples), GTPC 4 (its `GameData\Shared` flare and its programs), RallyWorld 3, SP3 2 and Flat6 1 (read-me files at the root). A file the game's folder has itself is the game's for every series but the mod's own (the conflicts above); the others were read by every series: in a GT mod's series, Shift Street's shader pack added 369 programs to the 150 of the game (`shaders: ShaderLevel 3, 519 shaders (369 from mod GFX)`), all compiled by glslang at the start (384 programs made once the showroom's first car is drawn; the first frame at 12.2 s with an empty cache of programs, 0.7 s once it is made), against 150 shaders and 15 programs with this change (the first frame 0.4 s).

- **What still leaked with value 1** (the author's second report): a mod's own folders stayed read by every series, so the SP3 series still listed 217 cars made of the Flat6 mod's files (its HeadPhysics, damage file and `cmaps.mas` in their common `GameData\Vehicles\EnduranceSeries`), and every mod series listed the other series' tracks: 209 tracks in each of them with all the mods, against 44 to 140 with its mod alone (a GT mod's 66 layouts, RallyWorld's, GTPC's 3 in every series). Value 2 sets them apart too.

**The rule** (`~Mod Series Apart` 2, the default since its second day). While a mod's series is chosen (`modfs_select` found its archive), **no file of another series' mod** (an archive with an rFm, `Arc.rfm`) is read, in its own folders as in the game's (`apart_here`: every file but those of `rFm`, where every series' file is, so that the game still lists every series): the series sees the game's own files, its own archive and the archives without an rFm (the tracks of `Mods\Locations`, a patch, a car alone; Open-rFactor's shelves, `Mods\Showrooms` and `Mods\PitCrew`, are never mods), as the game with that mod alone in its folder. Where another series' file is left, the game's file, the series' archive's or the last archive in alphabetical order that the rule leaves is read (`holder_reader`, over `holders_find`'s list: the archives' files in the game's own folders, and the other paths several archives have, 5,323 in the author's copy), and with none the file is absent (`file_at`). A folder of the archives none of whose files or folders is read (another series' mod's own folder) is absent too (`folders_seen`, `Node.unseen`, `dir_at`: not listed, `plat_stat` fails), so that a walk of `GameData\Vehicles` does not enter the other series' folders (10,058 of them while a GT mod's series is chosen); a folder the game's folder has always stays. Every reader goes through these functions: the catalogue's cars and tracks, the talents, the sounds, the shaders, the MAS files, `UIData` (with `~Mod Menus` 0 the menus stay the game's, as before), the showroom. A service pack made to complete another series' mod (EnduRacers' SP3) shows what its own archive holds: no car alone, and the `rFm scan:` line names the files its cars miss (`HeadPhysics not found (ES_Proto_Headphysics.ini) for 129 VEH...`); with the base mod's files in the same archive (or folder of `Mods`) it lists them. **The game's series** (its rFm in the game's folder: no series' archive) read every mod's files, as the game with them all unpacked (its "All Tracks and Vehicles" lists every mod's cars, its Lienz Festival RallyWorld's Lienz cars). **Online**, the session's archives follow the same rule among themselves (`resolve`'s session layer: an archive of the session that is another series' mod is left out there too), on every machine alike; the network identity changes with the default (`port.c` is part of it: two builds that read different files for a series never race together).

**Value 1** (the rule's first day, kept as a choice): only the files another series' mod has directly in one of the game's own folders are not read there (`arc_apart`): the game's file, the series' archive's or the last archive in alphabetical order that the rule leaves is read (`holder_reader`), and with none the file is absent (`file_at`: not opened, not listed, `plat_stat` fails). "The game's own folders" are those the game's folder has on disk (`Node.game`: `GameData\Shared`, `GameData\Talent`, `GameData\Vehicles` itself, `GameData\Sounds\<a stock folder>`, `UIData`...) and the root; `UIData` only with `~Mod Menus` 1 (with 0 its files are read as without a series' archive: "Mod archives (port choice)"); `rFm` never (every series' file is there). With value 1 **a mod's own folders are read by every series** (a folder the game does not have: `GameData\Vehicles\EnduranceSeries`...): SP3's cars find the Flat6 mod's HeadPhysics in their common folder, as the real game with both unpacked finds them, and every series lists the other series' tracks.

**Not the game's**: the game, with several mods unpacked into one folder, reads each of those files for every series (the last unpacked over the others); the port reads each mod as the game would with that mod alone. Hence a port choice, `~Mod Series Apart`: 2 on the PC and the Vita, hidden in the launcher (it changes the cars, the tracks and the talents a series has, so a race); 1 the files in the game's own folders only; 0 the archives' rule alone. The index's list of the files the rule may leave is made once at the mount (`holders_find`: 3.4 ms for the author's 17 archives, sorted by node) and each change of series reads it by a binary search; a change of series now changes most files' reading (266,445 at the first choice of a GT mod's series, `resolve` 15 ms; 3.8 to 12.3 ms from one series to another), so the kind of each change is told from its node's folders without writing its path (`change_kind`).

**The catalogue's cache** (`content.c`, "the catalogue's cache on the card") keeps the records of files the series in use does not see but another series does (`modfs_unseen`, `cat_cache_keep_aside`): choosing that series again reads none of its files (`catalog: ... cache used: 4865 kept, 0 read, 8843 aside`). A record whose file no archive has any longer goes, as before.

**Journal.** At the mount: `mods: 1054 files of 7 series' mods in the game's own folders (GameData\Shared, GameData\Talent, UIData...), 5323 other paths that several archives have; while a mod's series is chosen, ~Mod Series Apart 2: no file of another series' mod read, its own folders' too; found in 3.4 ms`. At each change of the series' archive the line `mods: the series' archive ...` counts them: `(0 of its files before the game's own; 276285 files and 11081 folders of other series' mods not read, ~Mod Series Apart 2)` (SP3's series; with 1: `878 files and 0 folders of other series' mods not read in the game's own folders`).

**The test word `catalog`** now counts each series with its own archive chosen (`apps_surveys.c` `catalog_under`, the catalogue read again when that changes one of its files, `apps.c` `catalog_read_again`, then the series in use opened again: `open_mod`), so that its `catalog:` lines are the counts the series' car list shows.

**Checks of value 2** (21 December 2026; the same test copy and sets as below; `main` 5f3bfb1a's build against this change; the test word `catalog` with `~Mod Menus=1`, headless). Cars and tracks each series lists, `main` / this change:

| series (mod) | its mod alone | all the mods |
|---|---|---|
| Endurance Series SP3 | 0 cars, 44 tracks / the same | 217, 209 / **0, 44** (SP3 and Flat6 alone: 217, 44 / **0, 44**) |
| Flat6 Series | 343, 44 / the same | 343, 209 / 343, **44** |
| F1 1951 (ORM) | 62, 44 / the same | 62, 209 / 62, **44** |
| F1 2000 (RVR) | 23, 44 / the same | 23, 209 / 23, **44** |
| a GT mod | 914, 110 / the same | 914, 209 / 914, **110** |
| Virtua_LM GTPC | 410, 47 / the same | 410, 209 / 410, **47** |
| OrF Historic GT & T.C | 927, 44 / the same | 927, 209 / 927, **44** |
| RALLYWORLD 4.0, its Raid | 1,977 and 235, 140 / the same | the same cars, 209 / **140** tracks |
| SCC 2001, 2002, 2003, All Season | 39, 58, 51, 148; 44 / the same | the same cars, 209 / **44** tracks |
| WEC Series'24 | 72, 44 / the same | 72, 209 / 72, **44** |
| Shift Street | 1,330, 44 / the same | 1,330, 209 / 1,330, **44** |
| the game's Lienz, NSCRS, OWC, Panoz, SRGP | | 169, 34, 51, 72, 51 cars; 140, 140, 137, 140, 140 tracks / the same |
| All Tracks and Vehicles | 229 to 2,448 cars, 44 to 140 tracks / the same | 6,857, 209 / the same |

Every mod series now lists with all the mods exactly what it lists with its mod alone; 44 tracks are the game's and the 6 track zips of `Mods\Locations`. The car lists (`page=VEHICLE_PAGE menushots=250`, 1280 x 720, all the mods): SP3 "0 cars, 44 tracks", empty lists, no showroom (217 cars and the Flat6 GT3 before); Flat6, a GT mod, Shift Street and SR Grand Prix the same lists and cars (the turning car aside), only the tracks' count changed. **Times** (all the mods, the cache warm): the mount 266 to 278 ms before, 271 to 276 after (nine starts each); the start's catalogue (the profile's GT mod) 373 to 387 ms, now 80 to 83 ms (1,223 cars read instead of 7,080), the headless first frame at 0.94 to 1.32 s instead of 1.20 to 1.62 s; a change of series from the GT mod (`mods: the series' change read again ... ms in all`): to SP3 2.3 ms before, 40.4 after; F1 2000 2.2, 35.6; Flat6 360.9, 40.6; Shift Street 359.7, 154.9; RallyWorld 367.0, 134.0; All Tracks and Vehicles 359.7, 374.0. Before, the catalogue held every series' cars and was read again (360 ms) only when the change touched one of its files; now each series' catalogue holds its own and is read again at each change, smaller.

**Checks of value 1** (21 December 2026; PC; a test copy of the author's copy, its `GameData`, `UIData`, `rFm` and his mods' zips hard links, read only; his profile copied; `main` acde5caf against this change; sets of `Mods`: SP3 alone, Flat6 alone, both, each other mod alone (each with the 6 tracks' zips), all of them; the test word `catalog` with `~Mod Menus=1`, headless; "this change, 0": `~Mod Series Apart=0`). The cars each series lists:

| series (mod) | real 1.255, the mod alone | `main` / this change, alone | all the mods: the script / `main` / this change / this change, 0 |
|---|---|---|---|
| Endurance Series SP3 (`EnduRacers_ES_SP3.zip`) | 0 | 0 / 0 | 217 / 217 / 217 / 217 (with the Flat6 mod alone: 217 / 217 / 217) |
| Flat6 Series (`EnduRacers ES Flat6 Standalone.zip`) | 343 | 343 / 343 | 343 / 343 / 343 / 343 |
| F1 1951 (ORM) | 62 | 62 / 62 | 62, the same four times |
| F1 2000 (RVR) | 23 | 23 / 23 | 23 |
| a GT mod | 914 | 914 / 914 | 914 |
| Virtua_LM GTPC (a folder of `Mods`) | 410 | 410 / 410 | 410 |
| OrF Historic GT & T.C | 927 | 927 / 927 | 927 |
| RALLYWORLD 4.0, its Raid | 1,977, 235 | the same | the same |
| SCC 2001, 2002, 2003, All Season | 39, 58, 51, 148 | the same | the same |
| WEC Series'24 | 72 | 72 / 72 | 72 |
| Shift Street | 1,330 | 1,330 / 1,330 | 1,330 |
| the game's Lienz, NSCRS, OWC, Panoz, SRGP | 30, 34, 51, 72, 51 | the same | 169 (RallyWorld's Lienz cars), 34, 51, 72, 51 |
| All Tracks and Vehicles | 228 | | 6,858 / 6,857 / 6,857 / 6,857 (the script counts one VEH more under `GameData\Vehicles`, 7,081 against the port's 7,080, before and after alike) |

The series' car list (`page=VEHICLE_PAGE menushots=250`, 1280 x 720, the series `EnduranceSeries.rfm`): SP3 alone, empty lists and "0 cars" before and after, pixel for pixel; all the mods, "217 cars", the tree from "Endurance Series" (GT1, GT2, GTC, Flat6 GT3...), the Flat6 GT3 in the showroom, the same lists (the turning car aside). The GT mod's series with all the mods (`spinyaw=150`): "914 cars", the same picture before and after, pixel for pixel, with 369 fewer shaders. **The mount's time** (the author's 17 archives, 293,557 names; the line `mods: ... 17 archives mounted ...; N ms`, his log's 3,842.3 ms): `main`'s installed build 3,868 to 4,160 ms (eight starts), `main`'s sources built here 4,087 to 4,101 ms, this change 269 and 274 ms, the first frame of a headless start at 1.3 to 1.7 s instead of 5.1 to 5.8 s. Most of it was not this rule (the list of the files in the game's own folders 1.2 to 1.4 ms, the change of series as before: the GT mod's line 0.98 ms before, 1.0 ms after) but the index's names sorted folder by folder by an insertion sort (`sort_children`), 4.3 s of the mount in a test build timed step by step, quadratic in a folder's names where a big mod's folders hold thousands: now a `qsort` by NTFS's order, then the order the names were added in, the same order (the catalogue's lines, the 200 conflict lines and the skins' counts identical).

**The launcher** reads a copy's archives the same way for the profile's series without this rule (`orf_modview.c`, the tyres manager's and the rain tyres' view): its lists are not a series' car list, and it reads each car's files as the archives' rule gives them.

**Car Tool** (21 December 2026; the author's words: "now that the mods are well isolated, Car Tool no longer sees them"). Car Tool built its list of the cars from the catalogue of the series in use, the profile's, which this rule limits to that series' mod: with the GT mod's series chosen, 236 cars in its log instead of every mod's. Its list is now read with every mod, as rFactor's own series read them (`apps.c` `apps_every_mod`: no series' archive chosen, the catalogue read again, what the series read let go of; the series stays the profile's), and a car chosen is loaded under a series of its own, opened over its own archive as its race opens it (`cartool.c` `car_series_open`; the order of the series tried, `carlist.h` `CarListTry`: its own mod's first, then rFactor's own, then the others; a series taking every vehicle only for a car no other series takes). Going back to the list reads every mod again, so that the next car, of whatever series, is read over its own archive with nothing of the previous one: the change of series lets go of the models, shaders and sounds (`~Series Refresh`). For players: `docs/CAR_TOOL.md`, "The list: one rule with the launcher".

**Checks** (21 December 2026; test copies of the author's copy, its game folders and mods hard links, read only, his profile copied; `main` 4a5c9d41's `cartool.exe` against this change's; windows of 1280 x 720 beyond the screens, sound at 2 %; a script of Car Tool's test words):

| | `main` | this change | `main` with `~Mod Series Apart` 0 |
|---|---|---|---|
| every mod, the profile's series OrF Historic | 158 cars in 19 series | 2,241 cars in 19 series | 2,241 |
| Flat6 and SP3 alone, the profile's series Flat6 | 31 cars in 7 series | 47 cars in 7 series | 47 |

- every mod: the search "viper" found nothing before (the GT mod's cars were not listed), the GT mod's 19 Vipers and RallyWorld's after; the GT mod's Viper loaded under its own series, then Shift Street's Golf GTI under `Shift_Street.rfm` right after it, then OrF Historic's Cobra 427 under `HISTORIC GT.rfm`: each car's box, its pieces, its textures and its programs in the log the same as when it is loaded first (the Golf first, then the Viper, in another run), the Viper's programs 10 after the Golf's 485 (Shift Street's shaders let go of); the Cobra the same before and after (the turning car aside);
- Flat6 and SP3: the Flat6 GT3, whose files both archives have, is read under `Flat6Series.rfm` (SP3's series does not list it with its own files); SP3's other cars, listed as before, are not opened ("The car MC12_043033.veh is not in the series"), as SP3's race lists none of them;
- a second start with the catalogue's cache: every mod read in 0.40 s and the list in 0.31 s (3 to 12 s the first time, the cache empty);
- the launcher's lists ("Steering per car", the tyres manager: 2,241 cars) the same before and after, byte for byte: they never had this rule; each series' cars and tracks (the test word `catalog`) the same before and after.

## Mods folder only (port choice)

(3 December 2026; the user's wish of 3 December 2026; `PORT_MODS_FOLDER_ONLY`, without a key since 8 December 2026; `game/stocklist.h`, `stocklist.c`, `stocklist_names.c`, `tools/stocklist.py`, `modfs.c`, `main.c`; the launcher and the installer: `docs/PORTING_PC.md`, "Installer and launcher"; for players: [MODS.md](../MODS.md).)

**Not the game's.** rFactor reads every mod unpacked into its folders: a series is an `rFm` file, a car a folder of `GameData\Vehicles`, a track one of `GameData\Locations`, and whatever lies there is in its catalogue. The user's wish (3 December 2026): "from now on the game should take into account only the mods in the Mods folder; those installed outside it must not count, offline as online, the dedicated server too"; asked about the game's own content, his answer: rFactor's own content stays, any other mod laid loose is ignored, and the launcher offers to tidy it into a zip of `Mods` to get it back ("the vanilla game stays as it is, only the mods work this way"). **With `PORT_MODS_FOLDER_ONLY` 1** (the PC's and the Vita's value; always since 8 December 2026, below) the port reads, under the catalogue's four folders, only rFactor's own content and the archives of `Mods` ("Mod archives (port choice)"); **at 0** (the table's value changed, for a comparison) every loose file is read, as the game reads it.

**The game's own content** (`game/stocklist.h`). What a clean rFactor 1.255 installation has under `rFm` (the series), `GameData\Vehicles` (the cars, their upgrades), `GameData\Locations` (the tracks) and `GameData\Talent` (the drivers' talents): its six series (`OWChallenge06`, `NSCRS06`, `SRGrandPrix05`, `Panoz`, `Lienz2006`, `ANY_DEV_ONLY`), their cars and tracks, with what the 1.250 and 1.255 updates brought (FBMW07, rF3, Lienz...): 290 folders and 2,063 files, each by its whole path, in `game/stocklist_names.c`, which `tools/stocklist.py write <clean rFactor 1.255>` writes from such an installation (the user's own clean copy). **Names only**: no file is opened, no byte of a game file, no size and no fingerprint, only the names a folder's listing gives, the same kind of facts as the stock files' names the rain tyres' tables already hold (AGENTS.md, "Clean room"). No size and no fingerprint on purpose: the port's own changes to the stock files of an Open-rFactor copy (the rain tyres' TBC, the rain treads' MAS) keep their names, and a stock file a mod changed is still the game's file, read as the game reads it. A path is compared without case (ASCII: no stock name has another character), `\` or `/` between its segments; a binary search in the sorted list (`stock_path`: outside the four folders, the game's own, or not). `tools/stocklist.py check <rFactor>` lists what an installation has beyond the list (each top-most entry once) and what of the list it lacks; the author's installation: 20 entries beyond it (the loose mods AE86_N2, F1_2000_RVR, RALLYWORLD4.0, Shift_Street, their rFm files and pictures, their talents, three TBC and a MAS added to `GameData\Vehicles`), nothing of the list missing.

**A mod installed loose** is anything else under those four folders: a mod's folder, its rFm, a VEH or a GDB added to a folder of the game (a skin, a variant), a TBC or a MAS added to `GameData\Vehicles`, a talent file. It is not there for the port: `modfs.c` leaves it out of `plat_open`, `plat_stat` and the folders' listings, so every reader of the game sees the same catalogue (the series, the cars and their upgrades, the tracks, the talents) and no reader handles it itself; the series' list, the content scan, the vehicles' and tracks' lookups and the multiplayer's checks all go through those calls. A loose file left out **no longer comes before an archive's file** of the same path (the conflicts' rule of "Mod archives (port choice)": a loose file first only when it is the game's own content or outside the four folders), and the conflicts' count no longer lists it (`game_clashes`). **The rest of the game's folder is read as before**: `UIData`, `GameData\Sounds`, `Shared`, `Commentary`, the music and the videos are common to every mod (the user's rule: the game's common files stay read), and a mod's sounds left there by its loose installation are read only by a car that names them. Writing is untouched: the profiles, setups and results go where they went.

**The log.** At the start (`main.c`, before `modfs_mount`, before any file of the catalogue is read) `modfs_only_mods` walks the game's own folders of the four trees once (not a mod's folder: its top-most entry only) and writes one line for each item left out, 1,000 at most, then a count with its time:
`mods: GameData/Vehicles/AE86_N2/: not in Mods: ignored (a folder installed loose; Mods folder only)`,
`mods: rFm/AE86CLUB.rfm: not in Mods: ignored (a file installed loose; Mods folder only)`,
`mods: Mods folder only: 8 items installed loose ignored; under rFm, GameData/Vehicles, GameData/Locations and GameData/Talent only the game's own content (a clean rFactor 1.255's 290 folders and 2063 files) and the mods of Mods are read (Open-rFactor.exe's Mods page lists the loose mods and how to put them into Mods); 8.9 ms`.
At 0: `mods: Mods folder only 0: every loose file of the game's folder is read, as the game`. Without any archive in `Mods` the layer makes its index's lock and windows for this filter alone, so the filtered listings work with `~Mod Archives` 0 too.

**Online and the dedicated server.** Nothing of the multiplayer handles the filter: it reads the catalogue as every reader does. A host offers the files of its session's series, track and cars (`netdl.c`), which a loose mod can no longer be: it offers only rFactor's own content and its archives (`docs/MULTIPLAYER.md`, "Mods folder only: what a host offers"). A client checks a server's series, track and cars through the catalogue and `plat_stat` (`apps_net_track_known`, `apps_net_vehicle_known`): one it has only loose is missing for it, and it downloads the server's files as a zip of its `Mods` folder, as any missing mod; never a loose file read in its place. The dedicated server starts through the same start (`main.c`: `modfs_only_mods` before `modfs_mount`, the one mount), with the same choice.

**The PS Vita**: the same code and the value 1 on the console's folder (`ux0:data/rfvita`): a mod goes there as a zip of its `Mods` folder (zip only: "Mod archives (port choice)"). The launcher's PS Vita page never copies a loose mod there, and does not list a loose rFm's series (nor, yet, does it copy the copy's `Mods`: roadmap, "Mod archives: what remains").

**The launcher and the installer** (PC manual, "The Mods page (28 November 2026)", "Mods installed loose (3 December 2026)"): the Mods page lists the mods installed loose that the port leaves out, grouped as a player sees them (a car's or a track's folder with the rFm files that name it, a lone rFm with its pictures, what was added to a folder of the game), with **Tidy** for each in an Open-rFactor copy (packed into `Mods\<name>.zip`, checked by the port's reader, its loose files set aside in `Mods\Set aside`, never deleted; hidden since 4 December 2026, the card then names them and says how to play one from `Mods`), and until 8 December 2026 the switch `~Mods Folder Only`; the installer names the loose mods of the installation it copies and offers, ticked by default, to tidy them in the copy (the original is only read). The launcher's view of a copy (the tyres manager, the rain tyres, the cars) leaves the loose mods out as `rfpc` does.

**The choice** `PORT_MODS_FOLDER_ONLY`: 1 on the PC and the Vita (the user's wish), 0 the game's (every loose file read). Read once at the start, before a profile and before the mount. Until 8 December 2026 it was the port choice `~Mods Folder Only`, the machine's value or `rfpc.ini`'s line (the launcher's Mods page had its switch). **Without its switch** (8 December 2026, the author's decision for version 0.8.1): the rule is always applied, a line of `game/port.h` without a key, as the other rules no one sets (the log's line of the port's choices says `Mods folder only=1`); an old line `~Mods Folder Only=0` of `rfpc.ini` is no longer read, and `rfpc` says so (`rfpc: rfpc.ini: ~Mods Folder Only is not a port choice (game/port.h): not read`). The launcher's Mods page names the mods installed loose in a card of their own and says how to play one: its archive in `Mods`, or a folder of `Mods` that holds its `GameData` and `rFm`, offline only ("A folder of Mods as a mod"; PC manual §40.12).

**Checks** (PC Release, 3 December 2026; test roots of hard links to the author's installation, its giant loose mods (SSTR, RallyWorld, F1 2000) left out, AE86_N2 and its `AE86CLUB.rfm` kept loose as the test's mod; the smoke's words with `rfm=AE86CLUB.rfm`; outside the repository, `captures/mods_only`):

| Root | Result |
|---|---|
| AE86_N2 and its rFm loose (unmarked) | 8 items left out (their lines, 8.9 ms), `autotest: rfm not found`, the race on `OWChallenge06`: the `sim` lines `f7f077e0a266`, the smoke's reference |
| a marked copy, AE86_N2 tidied by the launcher into `AE86_N2.zip` (694 files) | the series' archive `AE86_N2.zip`, 72 VEH accepted, the player's `ADVAN_L25.veh`: `9e540539761c` |
| AE86_N2 loose and its `AE86_N2.zip` in `Mods` (unmarked) | the archive's files read, no conflict listed: `9e540539761c` |

Online on the loopback (two `rfpc`, `Headless`; the host `mphost` with `rfm=AE86CLUB.rfm`, the client `mpjoin=127.0.0.1:P mpdl=accept`): the host with AE86 only loose has no such series ("autotest: rfm not found"), opens its server on `OWChallenge06` and offers 12 items, all rFactor's own (the client: "nothing of the server's 12 item(s) is missing here"); the host with `AE86_N2.zip` opens on `AE86CLUB.rfm` and offers its archive; the client, which has AE86 only loose (its catalogue 308 vehicles, the mod left out), shows the box (1 item, 218.0 MiB), takes the server's `AE86_N2.zip` into its copy's `Mods` (its SHA-256 and its 1,395 pieces checked, 1.2 s), mounts it, reads its lists again (7 series, 380 vehicles) and opens `AE86CLUB.rfm`. `tools/stocklist.py check` on the author's installation: the 20 top-most entries above, nothing of the list missing. The harness reads its files without the port's file layer: unchanged.

## A folder of Mods as a mod

(4 December 2026; the user's wish of 4 December 2026: a mod read from a folder of `Mods`, for modders; `~Mod Folders`; `game/modfs.c`, `modarc.c` (`ARC_DIR`), `apps.c` (`apps_mods_online`), `main.c`; the launcher: `docs/PORTING_PC.md`, "The Mods page: a mod as a folder (4 December 2026)"; for players and modders: [MODS.md](../MODS.md), "A mod as a folder (for modders)".)

**Not the game's.** rFactor reads a mod unpacked into its folders; the port reads it from an archive of `Mods` ("Mod archives (port choice)", "Mods folder only (port choice)"), which a modder would pack again after each change. A folder at the top of `Mods` (`Mods\<name>\`) is read as its archive would be: the same roots (`modarc.h` `arc_mounts`), the same VEH, GDB, rFm and talents, the same rules of conflicts and of the series' archive.

**The folder as an archive** (`modarc.h` `ARC_DIR`). At the mount `modfs.c` walks the folder once (`plat_sys_dir_*`) and makes its list as an archive's directory would be (`arc_dir_begin`, `arc_dir_add`, `arc_dir_end`): each file's path under the folder, its size and date. A folder whose name starts with a dot (`.git`, `.svn`) is left out, as is a path too long for `PATH_CAP` (the log counts them). The list goes through `arc_mounts` as any archive's, so a folder holding `MyMod\GameData\...` or a car's own folder is mounted where its zip would be. A member is opened where it is (`plat_sys_open` of the folder's file, a window of the layer as a stored member's), `plat_stat` gives the file as it is at that moment, and nothing goes to the cache. An entry made over another archive's file (`ArcOver`: the launcher's rain tyres and wipers) needs that file's CRC-32: a folder's is computed when first asked, from the file as it is.

**Its place.** The archives are mounted in the order of their names (NTFS's, as the game's folders are). A folder is ordered as the zip it would be packed into, `<name>.zip`, just before an archive of that very name: it takes the place its zip had, and the conflicts stay the same when a mod is unpacked to be edited or packed again. An archive whose name without its extension is a mounted folder's (`MyMod.zip` or `MyMod.7z` beside `MyMod\`) is not mounted: `mods: MyMod.zip: not mounted: the folder MyMod/ of the same name is read in its place (a mod being edited, offline; the multiplayer reads this archive)`, and a car is never listed twice. Not mods: `Set aside` (the launcher's), `Downloading` (`netdl.c`'s), a name starting with a dot (`mods: Set aside/: not a mod: the launcher's folder of what it set aside`). Not mounted: an empty folder, one with nothing of the game (`mods: X/: not mounted: no game content found ...`), one turned off on the Mods page (`DisabledMods=`, its name). Nothing deeper is a mod: a folder's subfolders are its content.

**A change seen at the next load.** A folder's file is read as it is each time it is opened. What a reader keeps of a file between two openings is checked against it: `mas.c` keeps a MAS's directory and reads it again when `modfs_generation` changed and the file's size or date did; `main.c` changes the generation at each load of a track while a folder is mounted (`modfs_folders_fresh`), so a MAS changed between two sessions is read again. The catalogue's cache compares each file's size and date: a VEH or an upgrade file changed is read again at the next start. The names (a file added or removed) are those of the mount, the start's.

**Offline only** (the user's decision of 4 December 2026: the multiplayer takes the ZIPs only). `modfs_set_folders`: 1 the folders read, 0 not even walked (the multiplayer), -1 the same for `~Mod Folders` 0; the log says which (`mods: X/: a folder, not read: the multiplayer reads the archives of Mods only (a folder is a mod offline)`). The dedicated server mounts without them from its start (`main.c`). In the game, at the menus while nothing loads, `main_session.c` `mods_online` (the multiplayer's game mode, a role on the network, the test words `mphost` and `mpjoin`) drives `apps_mods_online`: going online, `modfs_remount` mounts the archives again without the folders (`mods: the archives mounted again (the folders of Mods left out: online)`), the lists are read again, and a series in use that only a folder held gives way to `SRGrandPrix05` (else the first series) while the profile keeps its choice, with the message "This mod is a folder: Repack it on the Mods page to play online." (`porttext.c`, in the game's seven languages); the rules page's LOAD CIRCUIT then opens no server (`mpcreate: LOAD CIRCUIT refused: the series X is a folder of Mods (offline only)`), nor do `mphost` (`mphost: no server: ...`) and the dedicated server (`dedicated: no server: ...`). Back offline, the folders are mounted again and the series of before opened again. A folder is thus never listed, announced, offered by `netdl.c` or compared with a server's files: the protocol, `netdl.c` and the downloads are unchanged.

**A fix found on the way.** `modfs.c` kept the conflicts' counts of a mount after listing them: a second mount (`modfs_remount`, after a download too) added its own to them and listed entries it had not written, which ended the program. The counts are now set back to 0 with the list.

**The PS Vita**: the same code and `~Mod Folders` 1: a folder of `ux0:data/rfvita/Mods` is read the same way (the console's `plat_sys_dir_*`), its archives beside it zips only.

**The choice** `~Mod Folders`: 1 on the PC and the Vita (the user's wish), 0 the archives alone. Read once at the start, before the mount: the machine's value or `rfpc.ini`'s line.

**Checks** (PC Release, 4 December 2026; a marked test copy of a clean rFactor 1.255 with, in its `Mods`, a part of a large mod unpacked: its series, two cars, their sounds and shared files, 1,660 files, 73.4 MiB; outside the repository, `captures/mod_folders`):

| Test | Result |
|---|---|
| a race on `Brianza_JR` with the folder's series and car | the folder mounted (walked in 1.9 ms), the car read from it: `mass 1411.0 kg` |
| the car's upgrade file and VEH changed by hand (`Mass` 1411 to 1511), the next race in the same run folder | the catalogue's cache: 445 kept, 2 read; `mass 1511.0 kg` |
| the launcher's Repack, then its Unpack to edit | `SSTR mini.zip` written and checked (1,660 files, its 17 MAS files stored) in 1.1 s, the folder set aside; unpacked and checked in 0.5 s, the zip set aside |
| the folder (then changed to 1611) and its zip together | the zip not mounted, the series' 2 cars once, offline `mass 1611.0 kg` |
| the same on 127.0.0.1, a host and a client | both mount the archives again without the folder; the server offers `SSTR mini.zip`, the client has it the same; both drive `mass 1511.0 kg` |
| the series only in the folder: `mphost`, `mpcreatetest` | `mphost: no server: the series Shift_Street.rfm is a folder of Mods: This mod is a folder: ...`; the creation page on `SRGrandPrix05` with the message |
| every name of a 49 GB mod as empty files (100,296 files in 5,231 folders; 57 more under `.svn` left out), then the same names as a stored zip | the folder walked in 201 ms (132 ms at the next start), its mount 300 / 230 ms, the zip's 129 / 121 ms; the start to the menus 1.12 / 0.99 s, 0.91 / 0.87 s with the zip, 0.73 / 0.68 s without a mod |

## The showroom picked (port choice)

(4 December 2026; the user's wish of 4 December 2026: showrooms as packs, one shown in every series; `~Showroom`;
`game/modfs.c` (`rooms_mount`, `modfs_showroom`), `spin_showroom.c` (`pack_scene`, `scene_window`, `pack_mas_left`), `main.c`,
`plat.h` `plat_showroom`; the launcher: PC manual, "The Mods page: the showrooms"; for players: [MODS.md](../MODS.md),
"Showrooms".)

**Not the game's.** The game stages `<VehiclesDir>vview.scn` in front of the car's spinner GEN, the series' own showroom
(sub_58C300; "Menus: the widget of a press, the main menu's showroom and the direction of its rotation"): a mod brings
its showroom in its vehicles folder, and players replace that file by hand to see another. The port reads showrooms as
packs of a folder of their own and shows the one picked in every series, without touching a file.

**The folder** `Mods/Showrooms`, Open-rFactor's own like `Set aside` and `Downloading` (`modfs_folders.c` `own_folder`; the
launcher's `orf_modview.c` `mv_own_folder`): never a mod, so never mounted as one offline, by the multiplayer or by the
dedicated server, never listed, offered or sent (the multiplayer's lists are the mods'). `main.c` makes it at the start
where the port writes in the game's folder (an Open-rFactor copy, the Vita's folder: `plat_own_root` is the root), never
in the player's own installation; the launcher makes it in each of its copies.

**A pack** is a zip, a 7z or a folder there that holds a `Vview.scn` at any depth, without case; the folder of the
shallowest one is its base, its name the file's without its extension or the folder's. At each mount (`modfs_mount`,
`modfs_remount`) `rooms_mount` reads the folder after the mods: its folders first, read in place (`room_walk`, at most
16 folders down, a name starting with a dot left out); then its archives, each listed by the archives' reader and
mounted with its base's files alone as `<root>/Mods/Showrooms/<name>/` (one mount, `from` its base): a path that no
mod's file reaches, since `arc_mounts` maps nothing under `Mods`. A folder before an archive of its name, the first
archive in alphabetical order before another; a RAR is not read, a 7z not with `~Mod Archives` 1 (the Vita). The log has
one line per pack (`mods: Showrooms/<name>: a showroom: its Vview.scn in <its base>, read as <path>`, or why not) and
the count in the mount's summary line. `modfs_showroom(name)` gives a pack's base, absolute, by its name without case.

**The scene** (`spin.c`). `showroom_scene` is `pack_scene`, then `series_scene` (the game's): with a pack picked and
found, its `Vview.scn` is staged in place of the series' one whatever the series, its folder the scene's base
(`SearchPath=.`), so its views, lights, instances and the car's place are the pack's. The window the spinner GEN opens
(`open_window`, `VARIANT_SPINNER`) is, in order: the pack's `SearchPath` lines from its base and the MAS its `MASFile`
lines name, found there (`scene_window`); then the series' window as the game builds it (`<VehiclesDir>` and its own
`vview.scn`'s lines), so that what the series' cars may name in their showroom is still found; then the car's GEN
lines, as always; last, the pack's `MASFile` lines it does not hold, looked for in the window's folders unless the
series' scene or the car's GEN opened an archive of that name already (`pack_mas_left`: the turbine pack of the tests
names `shared.MAS`, Shift Street's), else left out as the game leaves a MAS it does not find (`showroom: the pack's
MASFile ... found neither in the pack nor in the series' and the car's folders (...): ignored`, once a series; a
window the car's lines filled leaves them out without a line).

**The car sees the pack's files, never in place of its own** (5 December 2026, a tester's 20 pictures of the turbine
showroom: 19 Shift Street cars without their body panels). The game reads the showroom and the car through one window,
the scene's lines first: `sub_4E8190` has `sub_58C300` write `<VehiclesDir>vview.scn`'s lines above the spinner GEN's
own into `tmpvehicle.scn` (a line of a comment alone left out, `sub_60AE60` kind 3), then loads that scene
(`sub_4E2280`) with the base folder `SearchPath=.` names set to `VehiclesDir` (`dword_AAD6F8`, through `sub_5C94F0`;
Shift Street's rFm makes it `GameData\Vehicles\Shift_Street\`); each `SearchPath` and `MASFile` line is added at the tail of its list (`sub_5CA540`
then `sub_536460`; `sub_5D0470` then `sub_5D0410`; a MAS opened from the game's folder, else from each search folder,
`sub_5CFB00`), and `sub_5DE270` takes a name from the game's folder, the scene's folders, the permanent folders, then
the scene's MAS and the permanent MAS, each list walked from its head (`sub_477870`, `sub_47FC70`): the first found
wins. So the pack's own lines keep their place: a texture the car names that the pack holds is the pack's, read before
the series' and the car's own (the turbine pack's `SSTR_ENVMAP08.dds`, an environment map of the Shift Street cars).
Its `MASFile` lines it does not hold are the port's reading (installed by hand in the series' folder, the pack's
`shared.MAS` would be Shift Street's, opened through `SearchPath=.`), and before the car's lines Shift Street's
`shared.mas` (14.5 MB: 10 GMTs of a few triangles carrying the series' generic materials, `WCCARBODY.GMT`,
`WCEXTRA1.GMT`, `GENERIC_CARBON.GMT`...) gave its `WCCARBODY.GMT` of 6 triangles in place of the body of every car
whose body bears that name, its `GENERIC_CARBON.GMT` in place of a car's own carbon parts: 75 of the series' 1,159
GEN (`partsurvey`, section 5: 55 bodies, among them the tester's 19 cars, the E500, the E60 AMG, the Audi RS2, the
Brabus cars, the Cadillac Eldorado, the Blazer, the Suburban, the Ram SRT10, the Mustang GT 5.0, the RS200 and the
G-Power M5; 20 carbon parts). The game shows these cars whole in the series' own showroom (its `Vview.scn`
names `NKP_SHOWROOM_V.MAS` alone), and the pack is a port choice, which never takes a piece of a car away: its MAS of
another folder come after the car's lines (`open_window`), and serve the car only with what its own window does not
hold: after the change none (`partsurvey`: 0 meshes taken; the 24 GEN left with a mesh or a part not drawn are
listed below, the same before and after). With the pack copied by hand into the real game's `Shift_Street` folder the game would show the
same bodiless cars (its rule above); the user checks it there. The window is the spinner's only, so nothing changes on
a track.

**Nor a texture of its own** (5 December 2026, the user's picture of SSTR's Ford Mustang Homemade Gymkhana 7 1965 in
the turbine showroom: the whole car magenta, body, rims, tyres and wing, its livery's art in shades of magenta). The
game looks a stage's texture up as `<name>.DDS` over the whole window, then as `<name><ext>` (`sub_5D1B20` calls
`sub_5D0FD0` with the first name and, when that fails, with the second; `sub_5D0FD0` reads the file's information
through `sub_5CCC70`, which finds the file with `sub_5DE270`: the game's folder, the scene's folders, then its
archives, the first found wins): a `.DDS` anywhere in the window comes before a `<name><ext>` earlier in it
(`spec_modeles_voiture` 5.1). The Mustang's body, rims, tyres, brake discs, carbon, `SPEC_COLORS` and dials (10 of its
27 materials, program `L2CmapAddAlphaReflectT0`) name `SPECULAR.TGA` on their cube stage, a 256 x 256 32-bit TGA of
the car's own `G7_homemade_CMAPS.MAS`; the pack's `shared.MAS` (Shift Street's `shared.mas`, after the car's lines)
holds a `SPECULAR.DDS`, a 16 x 16 2D DXT5, which the lookup took. A 2D DDS on a cube stage is the game's filled cube
(`spec_materiaux_textures` 9.2: magenta of alpha 0 in a DXT5), and that program adds the cube's colour weighted by the
base map's alpha (0.75 to 1 in its livery `g7_01.dds`): the car magenta. In the series' own showroom (its `Vview.scn`
names `NKP_SHOWROOM_V.MAS` alone) and on a track, no `SPECULAR.DDS` is in the window: the car's TGA, the car as the
mod shows it (with the pack copied by hand into the real game's folder, the game's rule above would show it magenta
too). The pack being the port's, its MAS of another folder come last for both names of a texture (`spin_textures.c`
`texture_files`, `g_win_late`): `<name>.DDS` then `<name><ext>` in the rest of the window first, those archives only
for a texture of which the rest holds neither; a `.DDS` they hold never takes the place of the car's `<name><ext>`.
The cube stages read the same two names through it (`upload_cube`, `upload_cube_2d`). The log says it once a load
(`showroom: N textures read from the window's own file, not the .DDS of the same name in the pack's MAS of another
folder (...): specular (cube stage)`, the cube of a cube stage marked), and `partsurvey` counts it (its causes
"textures read from the window's own file, not the .DDS of the pack's MAS of another folder" and, of them, "the cube of
a cube stage", the filled cubes). Of `shared.mas`'s 445 members, 386 are `.DDS`; the survey of the series' 1,159 GEN
in the turbine pack finds 14 GEN with a texture the pack's `.DDS` took before the change, 14 textures: the Mustang's
cube `SPECULAR` (the one filled cube, the one car magenta), the `SPECULAR` specular map (stage 1 of
`L2BumpCmapSpecMapT0`, 2D) of 11 PMC cars (Barracuda, Charger Shark, Corvair, Cougar, Cyclone, El Camino, Firebird 400,
GSX, Mustang, Mustang Boss, Super Bee), read as the 16 x 16 `.DDS` in place of their own `specular.tga` (their shine
a little different, no colour), the Factory Five GTM's `DISCGLOW` and the Charger SRT8's `BREMBO_DISK02_DIFFUSE`;
after the change none (the cause lists the same 14, now read from the car's own file). The rest of the survey is
unchanged (0 meshes taken, 1,135 GEN without a loss). Pictures of the Mustang in the turbine pack, the series' own
showroom and on Brianza, and of the 11 PMC cars before and after, outside the repository (`captures/sstr_magenta/`).

**The same scene as the series' own: the game's path** (5 December 2026, the tester's own log). The tester's log mounts
no pack (`0 showrooms in Mods/Showrooms`) and its spinner line says `showroom 12`, the turbine scene's 12 parts (Shift
Street's own `Vview.scn` has 348): his turbine scene was Shift Street's own `Vview.scn` (his SSTR archive has 105,332
files and 1,659 VEH, the tests' 101,921 and 1,564; or a copy by hand), the game's path, where the port builds the
window as the game does, the series' scene's lines then the car's: `shared.mas` comes before the car's own MAS there
and gives the same stand-ins, in the port as in the game's rule above. The change does not touch that path. SSTR
itself ships a `VviewDEFAULT.scn` with the turbine's two lines (`MASFile=Showroom.MAS`, `MASFile=shared.MAS`; no
`Showroom.MAS` in the archive), its `Vview.scn` naming `NKP_SHOWROOM_V.MAS` alone. The way to that scene with the cars
whole is the pack (`Mods/Showrooms`, the choice `~Showroom`). Two leads of that log, read and set aside: the line
`spin: 1 meshes laid out in their instance's pose (gen_poses), the largest move 0.454 m (WCCARBODY.GMT)` is
`gen_poses` reading the header of the mesh the window gives, here the stand-in's own pose (in the log of each of the
19 cars alone before the change, in none after, nor in the witness Mustang G7's); it stays wherever a car's own window
gives `shared.mas`'s mesh, the game's rule (`WCCARBODY.GMT` 342 lines and `WCCARBODYSH.GMT` 188 of the survey's log
after the change, 413 and 205 before). `<STARTUPGRADES>` alone on the line above `Instance=SLOT<ID>` in the E500's
showroom GEN is the upgrades' mark: a race model's turns into `//` (`sub_58C300`), the showroom repeats the block once
per level (`spec_modeles_voiture` 3.1); the root `SLOT` is the next line, read either way (the same GEN shows the
whole E500 after the change). The body's `LODOut=(25.0)` holds the turntable's 5 m.

**What else `partsurvey` finds** (Shift Street's 1,159 GEN, with the turbine pack after the change and with the
series' own showroom, the same figures): 3 meshes not found, named with an upgrade token the car does not define
(`unknown_token_BODY` in the Lamborghini Diablo GTR's and the Renault Clio 3's GEN, `unknown_token_SEATSA1` in the
Nissan Silvia S15's), the name the game writes too (`sub_58C300`, `unknown_token_%s`): no file bears it, the game finds
nothing either; 1 mesh not read as a GMT (the UAZ 31514's `wrc_spotlights_NO.gmt`), the mod's file; 24 parts of 20
GEN outside their LOD range at 5 m with no other level of their instance drawn (steering wheels, driver dummies, a
suspension, the Morgan's rear tyre), the showroom's level of detail, open in the roadmap ("The showroom's level of
detail against the real game"); 844 parts of 50 GEN outside their range with another level drawn, the game's LOD. No
GEN line the window had no room for, no empty mesh or part, no instance switched off, no visibility mask, no cockpit
part, no blended part without a texture.

**Follows the series and the choice.** `pack_scene` reads the choice each time the spinner's scene is staged (a series
changed, the car changed, the showroom loaded again): the same pack in every series. A pack picked and not found (gone,
no `Vview.scn`, not read) or whose `Vview.scn` cannot be read: the series' own showroom, and one log line for each name
and outcome (`showroom: ~Showroom "<name>": no showroom of that name in Mods/Showrooms ...: each series' own
showroom`).

**The choice** `~Showroom`, a text like `~Pit Crew Folder` (no line of `port.h`: it holds no text): a pack's name, ""
(the default on both machines) each series' own, the game's. A profile's `rfvita_options.ini` first, else the
machine's (`plat_showroom`): the PC's `rfpc.ini` `Showroom=` (or `--Showroom`), which the launcher's Mods page writes;
the Vita's "" (no launcher: the profile's line). The multiplayer does not read it: each machine shows its own player's
pick, nothing of it is sent.

**The PS Vita**: the same code; a zip or a folder of `ux0:data/rfvita/Mods/Showrooms`, picked by the profile's
`~Showroom=` line. Built, not run on the console.

**Checks** (PC Release, 4 December 2026; a marked test copy holding a part of the SSTR mod as a folder of `Mods`, the
user's turbine showroom copied into `Mods/Showrooms` as its 7z, a folder pack made from another showroom's files, and
the same 7z at the top of `Mods`; the menus' pictures with the test words `page=MAIN+MENU menushots=250 spinyaw=150`):

| Test | Result |
|---|---|
| no pack picked, Shift Street then `OWChallenge06` | each series' own showroom, as the game's |
| the turbine 7z picked, Shift Street | the 7z's 3 files mounted as `Mods/Showrooms/<name>/`; its scene staged, the car in it |
| the same, `OWChallenge06` | the turbine scene with the OWC car; `shared.MAS` not in the pack nor the series' folder: its line, ignored |
| the folder pack picked, `OWChallenge06` | read in place, its scene staged |
| the same 7z at the top of `Mods` | mounted as a mod, as before (its files over SSTR's while another series is chosen); the launcher's note under it |

**Checks of 5 December 2026** (PC Release; a marked test copy, the user's SSTR archive read in place, the turbine 7z in
`Mods/Showrooms`, a fresh profile; each car alone with `rfm=Shift_Street.rfm opt=Mod_Menus=1 page=VEHICLE+DEV+ONLY
veh=<file> spinyaw=150 menushots=250`, then in a row with `vehs=`; the surveys with `partsurvey` and `--Headless 1`):

| Test | Result |
|---|---|
| the tester's 19 cars alone, before | bodies or panels missing as in his pictures; `WCCARBODY.GMT` (or `GENERIC_CARBON.GMT`) from `shared.mas` |
| the same, after | whole; the witness Mustang G7 the same before and after |
| the same 19 in a row (`vehs=`), before and after | the same parts as alone (from the second car on, the first skin of the car's list, `skins\Aintree Green.dds`) |
| `partsurvey`, turbine pack, before | 75 GEN with a mesh taken from the pack's `shared.MAS` (55 bodies, 20 carbon parts) |
| `partsurvey`, turbine pack, after | 0 taken; 1,135 GEN without a loss; the rest listed above |
| `partsurvey`, the series' own showroom | 0 taken; the same rest |
| the Mustang Gymkhana 7 (`g7_01.veh`) in the turbine pack, before the texture change | the whole car magenta, as in the user's picture; `matsurvey`: 10 materials with "a DDS that is not a cube map: the game's filled cube" on `specular.tga` |
| the same, after | black with its livery, as in the series' own showroom; the log: `1 textures read from the window's own file, ...: specular (cube stage)` |
| the Mustang in the series' own showroom and on Brianza_JR (swingman camera), before and after | the same, its own look |
| the 11 PMC cars and the BMW 850i in the turbine pack (`vehs=`), before and after | none magenta; the PMC cars' shine a little different (their own specular map); the 850i the same |
| `partsurvey`, turbine pack, after the texture change | 14 textures of 14 GEN read from the car's own file where the pack's `.DDS` was before, 1 the cube of a cube stage (the Mustang's); the rest of the survey the same |

## Menu themes (port choice)

(1 December 2026; the user's wish of 1 December 2026; `~Menu Theme`, `~Theme Screens`; `theme.c`, `theme_api.c`, `themefont.c`,
the main loop's host functions in `main.c`; for theme authors: [MODDING_THEMES.md](../MODDING_THEMES.md).)

**Not the game's.** The game draws its menus from `UIData/UI.OSC` (the port too: `osc.c`, `menu.c`, `ui.c`, `apps.c`). A
**menu theme** draws them otherwise: its own layout, colours, fonts and new functions, written in Lua 5.4 in a folder of
the themes' folder (`plat_themes_dir`: `themes` beside `rfpc.exe`, the VPK's `app0:themes` or `ux0:data/rfvita/themes`),
chosen in the launcher (rfpc.ini's `~Menu Theme=1` and `MenuTheme=<folder>`; on the Vita `~Menu Theme Name` of
`rfvita_options.ini`). `~Menu Theme 0`, the default on both machines, is the game's menus: nothing of the themes runs,
and the menus are the same pixel for pixel. `~Mod Menus 1` comes first (a mod's menus, no theme).

**What a theme draws.** Every page of UI.OSC (158 in the game's file), the port's boxes ("Files to download") and the
loading screen (`loadbar_set_theme`). It never copies a page's logic: its **model of the page** (`ui.page()`) is the
page's widgets as the main loop draws and presses them. Each widget's type comes from the loop's own tests (`th_widget`:
`skip_gizmo`, `text_box`, the showrooms, `apps_widget_class`), what it shows from its own drawing run with the drawing
captured (`ui_capture`: the texts and pictures it would draw, nothing reaching the screen, so a value, a translation, a
format is the page's), a list's rows from the rows its drawing builds (`apps_list_model`), a spinner's, a slider's or a
check box's value from the functions that draw them (`apps_widget_value`). Its actions are the page's: a press is the pad's
cross on the widget (`th_press`: the class's action, `apps_click` or `class_click`, then the OSC actions, `run_actions`),
a row is picked by the row's own action (`apps_list_activate`: `activate_row`), a spinner steps by `apps_adjust`, a slider
is pressed on its track where the value is, a tab, a branch, Do_Page, Do_Last_Page and Run_Code are `press_tab`,
`press_branch`, `nav_open`, `nav_back`, `run_code`. The game's menus never run while a theme draws: the theme's frame
replaces `draw_page` and the input of the OSC pages; the text boxes keep the game's keyboard.

**The 3D car** (`spin_car_view`): the showroom's car as `spin_draw` draws it (its model, livery, installed upgrades,
lights, materials, reflections) without the scene of `Vview.scn` (the parts of the scene: `shwfloor`, the panels
`purchased`, `locked`, `not_purchased`, `Sphere01`) nor its floor's reflection, over what the theme drew (the view clears
its depth only), the camera the theme's (yaw, the showroom's own turn, distance, height, elevation). The showroom of the
game's menus is unchanged (`spin_draw` is the same function with no theme's view). A theme must show it on its choice of
the car: theme.ini's `CarView`, checked at the start.

**Lua in a sandbox.** Lua 5.4.8 (`cmake/lua.cmake`, fetched at its version, its SHA-256 checked; MIT), its core and the
base, string, table, math and utf8 libraries only: no io, os, package, debug; `load` of text only, no `dofile`, `loadfile`
or `string.dump`; `require` reads the theme's own files. The theme's Lua state has its allocator (96 MiB at most on the
PC, 24 MiB on the Vita) and a hook every 1 000 instructions (a call stopped after 250 ms, its first run after 3 s; the time
of the game's own functions a press runs is not counted). An error, a call stopped, the memory exhausted, a theme not
found or refused (its `Api`, its `CarView`): a line in `log.txt` (`theme: "pitwall" stopped: main.lua:12: ...` and the
traceback), the message line of the screen, and the game's menus for the rest of the run.

**Screens and languages.** `sys.screen()` gives every theme the same classes (by W / H: stacked under 1.0, compact to
1.55, standard to 1.95, wide to 2.7, ultrawide to 4.2, triple from 4.2 or with `~Theme Screens 3`), the scale
`s = min(H / 900, W' / 1200)` and the safe zone (at most 2.4 H wide, the middle screen of three); no text under 11 pixels.
The texts are UTF-8 (the dictionary's code page 850 converted both ways), the game's dictionary through `lang.tr`, the
theme's own texts per dictionary (`lang/<Language>.txt`), capitals that keep their accents (`lang.upper`). TrueType fonts
of the theme are drawn by stb_truetype (`themefont.c`: glyphs rasterised once per size into atlas pages).

**Verified** (1 December 2026, Brianza_JR, the frozen profile): with `~Menu Theme 0`, twelve pages of the game's menus (the
main menu, the showroom, the settings, a dialog over a page...) are the same pixel for pixel as `main`'s, with `~Mod Menus 1`
too; the smoke's simulation lines and the harness's are unchanged. With Pit Wall, the test word `themetest` visits the 158
pages: none falls back to the game's look, every widget that takes a press is drawn where the theme takes the press, the
navigation buttons pressed through the theme open their pages and the spinners come back to their values (docs/MODDING_THEMES.md,
"Testing a theme"): 158 pages, 1773 widgets drawn where they take a press, 381 navigation buttons, 80 spinners, the 3D car on
its 2 pages, a keyboard a page opens closed at once (the tests type nothing). `themeflow` goes the whole way through the
theme's own input (the main menu's launch, the track, DRIVE, the car, the monitor, LEAVE TRACK, EXIT), its readers of the
session called on the way. `themesizes` draws the theme at any size off the screen: at the window's size the same pixels as
the screen (clips counted in the target's rows, its tiles copied without blending). `themefail=error|loop|memory` give the
game's menus back with their lines in `log.txt`.

## HUD widgets (port choice)

(17 December 2026; the author's wish, as Assetto Corsa's apps; `~HUD Widgets`; `hudwidgets.c`, `hudwidgets_panel.c`,
`hudwidgets_lua.c`, `hudwidgets_text.c`, `luabox.c`, `theme_gfx.c`, `theme_api.c`; the mirror's target in `cockpit.c`;
for players and widget authors: [MODDING_WIDGETS.md](../MODDING_WIDGETS.md).)

**Not the game's.** The game draws its driving HUD at fixed places: the stats bar, the tachometer, the MFD, the icons,
the message centre, the Automap and Show Seating (`hud.c`), the virtual mirrors (`race_draw.c`). With `~HUD Widgets`
(1 on both machines) each of them is a widget the mouse moves, resizes and turns off from a panel at the screen's right
edge, and widgets written in Lua add what the game does not draw. `~HUD Widgets 0`: the game's HUD, no panel, no
pointer, no Lua widget, nothing of this section runs.

**The game's parts, to the pixel.** Each part is drawn by the game's own code in a zone of its own (`hudw_part`): the
screen's zone while it was never moved, so the screen is the game's to the pixel; once moved, that zone scaled (the same
scale across and down, from 0.5 to 3) and moved so that the part's box lands where the player put it, never off the
screen. The virtual mirror enlarged gets its own target at the size shown (`hudw_mirror_eighths`,
`cockpit.c`): 1024 x 64 at x 1 as the game's (`MIRROR.BMP`), as many times larger in eighths up to 3 times and 4096
pixels across, never past `~Rearview Target Limit` (the PS Vita's 1024: its mirror stays 1024 x 64). Its switch in the
panel is the game's own (Rearview, Toggle Mirror).

**The mouse and the panel** (PC): moved, the system's pointer shows for 3 s; at the right edge the panel slides in
(TrueType text in the game's language, IBM Plex Sans as the theme Desk's; a part's icon from the HUD's icon font where
it has one, a Lua widget's own `Icon`, else a letter no row above shows; a greyed row is a part the game does not
draw now, its switch still acting); "Game layout" puts every part back and turns the Lua widgets off. Over a widget, its frame; a drag moves it, its corner's grip resizes it. Nothing
pauses. In the free view and the drone camera the mouse is the camera's. The PS Vita keeps the layout and the Lua
widgets but has no panel: its front touch is a control the player binds (`CTL_FRONT_TOUCH_BIT`), so a finger there
cannot also move widgets.

**The layout** is kept per profile in the port's folder (`widgets_data/layout/<profile>.txt`, the store's format of
`themestore.h`, its reader fuzzed: `tools/filefuzz` target `widget`): each widget's place and height as fractions of the
screen and its switch; a part never moved has no place there. Written whole beside, then in its place, at each change.

**Lua widgets.** Those of `Mods/Widgets` (a folder read in place, or a zip mounted as `Mods/Widgets/<name>/` and never
as a mod: `modfs.c`'s shelf `MODFS_SHELF_WIDGETS`, `modfs_widget`): the player's and, on the PC, the program's, which
Open-rFactor's installer puts there (PORTING_PC.md, "The HUD widgets in the copy's Mods\Widgets"; nothing of them
beside `rfpc.exe`, `plat_widgets_dir` empty); on the PS Vita first the program's own folder (`plat_widgets_dir`:
`ux0:data/rfvita/widgets` when it is there, else the VPK's `app0:widgets`: no installer writes the console's `Mods`).
The panel's font is the port's own, not a widget's (`plat_fonts_dir`: `fonts` beside `rfpc.exe`, the VPK's
`app0:fonts`; `cmake/widgets.cmake` `RFV_FONT_FILES`). Each widget is described by
its `widget.ini` (`hudw_desc_read`), listed after the game's parts, off until the player turns it on. `Mods/Widgets` is
read again at each track's load when its listing changed (`modfs_widgets_changed`: names, sizes and dates; offline only,
online at the next start). Each widget on runs in its own Lua state, the menu themes' sandbox (`luabox.c`: Lua 5.4.8,
base, string, table, math and utf8; its own files only; its store in `widgets_data/store/`), with the themes' drawing in
its own units scaled to its box (`theme_gfx_frame`) and the game's readers of what the player sees (`theme_api.c`
`theme_api_open_widget`: no `ui`, `car`, `game.watch` nor anything that acts). Its limits: 16 MiB of Lua state on the
PC, 4 MiB on the PS Vita; its start 1 s, a call 50 ms; on average over 2 s, 1 ms per frame drawn on the PC and 2 ms on
the PS Vita for one widget, 3 ms and 5 ms for all of them (past it the slowest stops); the time counted is its whole
call, its store's writes included. A widget in error or too slow stops alone: its line in `log.txt` with the traceback,
its row red in the panel; the game and the other widgets go on. Online nothing changes: a server never sends nor asks
for a widget, the protocol is the same.

**The examples** (the repository's `widgets/`, built into `dist/rfpc/Mods/Widgets` and the VPK's `app0:widgets`): `map`,
`relative`, `pedals`, `tyres`, `delta` (MODDING_WIDGETS.md, "The examples").

**Verified** (17 December 2026; Brianza_JR, OW Challenge 2006, 20 cars; the author's PC, an RTX 4090). The screen
while nothing is moved, against the build before the widgets, the same words and seed, 8 shots each (cockpit, TV
cockpit with the three virtual mirrors, nose, swingman, the MFD's pit page, the display mode): 1280 x 720 with
WidescreenUI 1 and 0, 1024 x 768 with WidescreenUI 1, 1600 x 900 with WidescreenUI 0, and `~HUD Widgets 0`: 0 pixels
differ in the 40 shots. The 7 menu themes: themetest's 158 pages and its lines, themeflow's steps, the same as the
build before; no picture differs where two runs of the build before agree (the ones that differ hold an animated
control or the turning car). The smoke's `sim` lines: identical byte for byte with 0 and 2 workers and with the build
before. The virtual mirror enlarged is sharp: its target 1792 x 112 at x 1.75, 3072 x 192 at x 3 (1024 x 64 at x 1);
the graphics card's frame 1.51 ms at x 1, 1.53 ms at x 1.75 and x 3, the offscreen passes 0.18 ms in the three. The
cost at 1600 x 900 (`log.txt`'s "perf drive" and "prof" lines, 4000 frames, one run at a time): the game's parts as
widgets cost nothing measurable (the HUD's 0.08 ms with `~HUD Widgets` 1 and 0; the drawing on the processor 2.24 and
2.29 ms, the build before's 2.32 ms; with the launcher's Low preset 1.82 and 1.83 ms); the five examples on together
0.20 ms of Lua a frame (`map` 0.15, `delta` 0.020, `tyres` 0.018, `relative` 0.014, `pedals` 0.003), the HUD's
0.30 ms; each started in 0.1 to 0.2 ms in the loading screen, the drive's first frames as long as the build before's
(the longest 15.5 to 16.1 ms in every run, 15.8 ms before). A widget that raises an error and one of 3 ms a frame
stopped alone, their line in `log.txt`, their row red; a widget's sandbox has no `ui`, `car`, `game.watch`, `io` nor
`os`; a zipped widget reads its own files. The limits, in one run of three sessions: a widget asking more than its
16 MiB stopped ("out of its memory"); four of 0.85 ms each (3.41 ms together) stopped the slowest of them, the three
others went on; an `on_draw` that loops stopped at 50 ms (one frame of 55 ms), an `on_load` that loops at 1 s in the
loading; a widget put into `Mods/Widgets` between two sessions ran from the next track's load, and taken out was gone
at the one after, without a restart. The reader of the layout and of `widget.ini`: `tools/filefuzz` target `widget`,
35 million inputs, no fault. The PS Vita: the VPK builds without a warning; in Vita3K (not on a console) the saved
layout is read (the tachometer and three widgets moved) and the five examples run, each in its 4 MiB state.

## Change of series (port choice)

(30 November 2026; the user's report and decision of the same day; `~Series Refresh`; `apps_widgets.c` `series_refresh`, `shaders.c` `shaders_series_reset`, `spin_load.c` `spin_series_refresh`, `sound.c` `sound_series_refresh`, `gfx.h` `gfx_prog_free`; the game's rule: `spec_reglages` §4, "What a change of rFm reads again, and what it does not", and `spec_shaders` §1.4.)

**The report.** "A great many cars lost their reflections again, in the showroom and in the race", back after the program was started again; then the user found the cause: started on F1 2000, Shift Street chosen in the menus without a restart. Reproduced on `main` d276cd7 (a start on F1 2000, `seq=series=Shift_Street.rfm,360_Modena.veh`, against a start on Shift Street): the 360 Modena matt grey after the change, shiny on a start on Shift Street. `shaders.c` read the GFX files once, at the first load, from the `ShadersDir` of the series then (`GameData\Shared`: 519 blocks); Shift Street's `ShadersDir` (`GAMEDATA\SHARED\SSTR\`, 618 blocks, its cars' bodies, glass and chrome drawn by its own blocks: `SSTRDX9GENERIC01T0S0CUBE`...) was never read, and its materials fell to their lower levels.

**The game's rule** (read in the executable, `spec_reglages` §4): the game reads its shaders once, at its start (`VidMan::Enter`, `sub_48E5E0`, then the device's creation `sub_5F0830` -> `sub_607970` -> `sub_5FB460`), after the profile's series has applied its `ConfigOverrides` (`PlayerFile::Enter`); a change of series sets `ShadersDir` again and reads nothing. The menus and their sounds are read once too, when the options object reads the OSC. By this reading the game itself keeps the shaders of the series it started with, and would draw the same grey 360 after the same change (not observed in the real game: the user's words of the same day take the game for free of the problem; an observation would settle it, and would not change the port's choice). What a change of series does read again in the game (the catalogue, the TBC register, the talents, the helmets, the language, the career...) the port read again already, but two lists and the track chosen (below).

**The port's choice `~Series Refresh`** (`port.h`; 1 on the PC and on the Vita, hidden in the launcher). The user's decision: "at a change of series everything must be refreshed correctly", "even if the game does not have the problem, the port must refresh absolutely everything to avoid any problem in the mods; if we must do better than the real game, we do". At a change of series in the menus (`open_mod` with another rFm, once its `ConfigOverrides` are current and its archive chosen), `series_refresh`:
- lets go of every car model, the showroom's included, and forgets its key: the next frame of the menus loads it again, with the new `VehiclesDir`'s `vview.scn` (`spin_series_refresh`; the opponents' models are gone with the track already);
- lets go of every shader block, mod shader and program (`shaders_series_reset`): the port's programs and the mods' compiled shaders are given back to the backend (`gfx_prog_free`), and the next load reads the GFX of the new series' `ShadersDir` (`shaders_init`), as a start on it would. On the PC the program leaves the registry at once (its number may be given again), its pipelines leave the table, and its modules, pipelines and memory go to the list of what is given back once the frames that may read them are done (`vk_prog_free`, `vk_mem.c`); on the Vita the program and its two shaders are deleted at the next frame's start, once the GPU has finished the frames sent (`gfx_vitagl_prog_reap`);
- reads the menus' sounds again from the new series' `OptionsSounds` (`sound_series_refresh`; the cars' sounds dropped);
- plays the new series' music at once (`sound.c` `music_series_switch`; the user's report of 8 December 2026: "at a
  change of series there is still something we do not refresh: the music"): the game reads the new `MusicDir`'s list
  at the change (`sound_config_changed`) but goes on with the track playing, whose next one comes from the new list
  (`spec_son` §8): a few minutes of the series left. The port lets the track of another folder go out over a second,
  then one of the new list's comes in over a second; a track of the same folder plays on, and with no track playing
  (the series left had no music) the new one comes in so;
- forgets the pictures read from the game's folders and closes the menus' animations (read and opened again at their next drawing: a file the series' archive gives or takes away, the new series' `OptionsAnim` and `<rFm>.bik`).
A line says it: `series: ~Series Refresh, Shift_Street.rfm: the car models let go of, the showroom's loaded again; the shaders of <game>/GameData/Shared let go of (519 blocks, 383 programs, 369 of them mods' compiled shaders), read again from the new series' ShadersDir at the next load; the menus' sounds read again from .../UIData/Shift_Street/UISounds (another folder); the music: 2 tracks of .../Music/Shift_Street, the track playing goes out, one of its list comes in; the menus' pictures and animations read again`. With `~Series Refresh` 0 the game's rule: the shaders and the menus' sounds of the series the program started with, for the whole run. The same rFm opened again reloads nothing (the game's, `sub_4654D0`).

**Measured** (the music, 8 December 2026; the test root of the menus' measures below, its `Mods` holding a test
archive whose rFm, a copy of `OWChallenge06.rfm`, sets `MusicDir=MUSIC\Virtua_LM\PTC\` (ten tracks of the GTPC mod in
the game's `Music` folder); a window of 1,280 x 720, the sound at 2 %; words `log nopad rfm=OWChallenge06.rfm
seq=series=MusicTest.rfm,series=OWChallenge06.rfm seqmenu=600 seqquit`): the first menu plays `03-rFactor-GCS.mp3`
of the game's `Music`; the test series chosen, `the music: 10 tracks of .../Music/Virtua_LM/PTC, the track playing
goes out, one of its list comes in`, then `music: .../Music/Virtua_LM/PTC/Gerasimos - Introduction theme.mp3` a
second later; OW Challenge again, `2 tracks of .../Music`, and `02-rFactor-GroovyRubber.mp3`. A line `music: <file>`
says each track started.

**The game's rule, whatever the choice** (what the port kept from one series to the next): the talents (`*.rcd` under `DriversDir`, read again by the game at each change of rFm, `sub_464E80`) and the flags (`OptionsFlags`, read by the game at each picture) are forgotten at a change of series; the files found for the menus' pictures (the flags, the tracks' thumbnails, the rFm's icons) are looked for again; the track chosen stays chosen when the new series lists it (`content.c` `content_filter`: the game keeps its scene by name in the scenes it reads again, `sub_47D2B0` -> `sub_47C9A0`), where the port kept its place in the list, another track when the series lists others (F1 2000's 37 tracks, the SSTR archive's 40: Mills_Long became Brianza_Oval), and across a catalogue read again for a series' archive (`content_scan`).

**Everything that depends on the series** (the inventory of 30 November 2026):

| What | Read by the port | The game at a change of series | The port |
|---|---|---|---|
| `ConfigOverrides`' folders | `rfm_config_value`, at each use | `Config.ini` again, then the new overrides | as before |
| Dictionary (`LanguagesDir`, `LanguagesFile`) | `lang_load` (`open_mod`) | read again | as before |
| Catalogue (vehicles, tracks), TBC register | `content_filter` (`open_mod`); `content_scan` when the series' archive changes files | read again | as before |
| Career, seasons, filters, `Max Opponents`, random tables | `open_mod` | read again | as before |
| Helmets (`HelmetsDir`) | `helmets_invalidate` (`open_mod`) | read again | as before |
| Music (`MusicDir`), sounds (`SoundDir`, `VehicleSound`), spotter | `sound_config_changed` (`open_mod`) | read again or at their use; the track playing ends first | as before; `~Series Refresh`: the new music at once (the track playing goes out) |
| HUD (`RFHUD.MAS` of `VehiclesDir`), cockpit, track, crew, physics | at each load | at each load | as before |
| Talents (`DriversDir`) | `talents_read`, once per run | read again | read again (the game's rule) |
| The track chosen | `content_filter`, its place in the list | kept by name | kept by its file (the game's rule) |
| Flags (`OptionsFlags`), the pictures' files | a list and a cache, once per run | read at each picture | read again (the game's rule) |
| Showroom's car and `<VehiclesDir>vview.scn` | `spin.c`, kept while the same VEH is shown | read with each spinner GEN | `~Series Refresh`: loaded again |
| Shaders (`ShadersDir`), programs | `shaders.c`, once per run | once, at the start | `~Series Refresh`: read and made again |
| Menus' sounds (`OptionsSounds`) | `sound.c`, at the start | once, with the OSC | `~Series Refresh`: read again |
| Menus' animations (`OptionsAnim`, `<rFm>.bik`) | `movie.c`, while drawn | opened by their widgets | `~Series Refresh`: opened again |
| Decoded pictures of the game's folders | `ui.c`, by path | read when shown | `~Series Refresh`: decoded again |
| Registers of textures and materials by name | `spin.c`, `matreg.c`, held by the meshes | per scene | emptied with the models |
| Caches on disk: the cars' textures (Vita), SPIR-V, pipelines' keys, the archives' members, the MAS directories | keyed by the source's path, size and date; by the text; by the SPIR-V; by `modfs_generation` | none | as before: their keys hold the series' files |
| Menus (`UI.OSC`, its MAS files, fonts, cursors) | `main.c`, at the start, from the game's `UIData` | once, from `Config.ini`'s `OptionsDir` | `~Mod Menus` 1 and the series' archive changed `UIData`'s files, or its rFm names another menus' file (`OptionsDir`, `OSCFile`): read again (`menus_reload`, below) |
| Start's pictures (`LegalNotice.jpg` of `OptionsDir`), the trace (`LogDir`) | at the start | at the start | as before: events of a start |

**The menus of a series' archive (`~Mod Menus` 1; the user's request of 8 December 2026: "if we choose the mods' menu, the menu must refresh correctly at each change of series, instead of restarting the game").** A series whose archive changes files under `UIData` (another `UI.OSC`, its MAS files, the cursors' shapes: `modfs_select`'s count `ui`) brings its menus at once, without a restart: `apps.c` `series_files` raises a flag (`apps_menus_changed`) and the main loop (`main.c` `menus_reload`), after the frame's requests and before the page is drawn, reads the new `UI.OSC` as the start reads it (its layers, attributes, fonts and tooltips), frees the old menus' pictures and fonts (`ui_shutdown`), their archives (`mas_free`) and the old menu (`menu_free`), reads the new `Source_MAS` archives and the cursors' shapes, and puts the player back on the same pages: the names of the history's pages and of the current one are kept (`nav.c` `nav_path_save`) and opened again on the new menus in that order (`nav_path_restore`), a page the new menus lack left out (the start page when the first one is missing). What pointed into the old menus is let go of first: the page shown to its handlers (`main_menu.c` `main_menu_forget`: the next frame is a new page to `apps_page_shown`, the keyboard given back), the game's mouse and the buttons' frames, the sliders' and text boxes' states, the menus' videos and the pictures read from files (`apps_widgets_forget`), the hovered widget's sound, the showroom's drag. A new `UI.OSC` that cannot be read leaves the menus shown as they were. The same rFm opened again, or a series that changes nothing under `UIData` (the game's own series after one of the game's, or `~Mod Menus` 0, where `UIData` is read as without a series' archive), reads nothing again.

**A series whose rFm names its own menus' folder** (the user's report of 8 December 2026: "why are GTPC's menus not applied? Shift Street applies its menus at the change of mod but not the others; everything must work whatever the mod"). Shift Street's archive replaces the game's `UIData/UI.OSC` itself; GTPC's (`GTPC v1 by Virtua LM (rF1).zip`) replaces none of the game's files: its rFm `VLM_PTC.rfm` sets `OptionsDir=UIDATA\PTC\` in its `ConfigOverrides`, and its menus are `UIData/PTC/UI.osc` with their `xUI_HD.mas` beside them. The game's configuration reads the interface as `OptionsDir` + `OSCFile` (`ui.osc` by default; the keys a mod's `ConfigOverrides` may set, `rfm.c` `k_config_keys`), so the mod's menus are those of its own folder, played in the game with the mod's rFm as the profile's at the start. With `~Mod Menus` 1 the port reads the series' menus' file the same way (`apps.c` `apps_menus_file`: the rFm's `OptionsDir` and `OSCFile` through `rfm.c` `rfm_config_dir`, the folder found in the game's folders or the archives, else the game's `UIData/UI.OSC`), at the start and at each change of series that names another file (`apps.c` `menus_file_check` raises the same flag), and each `Source_MAS` of that file is looked for beside it first, then in `UIData` (`main.c` `menus_library`). The folder keys' reading is written once for the port (`rfm.c` `rfm_config_folder`, `rfm_config_dir`), which the sounds, the videos, the dictionary and the credits read too. GTPC's own menus' sounds (`UIData/PTC/UISounds`) are not its `OptionsSounds`, which it leaves at the game's: they stay unheard, as in the game. With `~Mod Menus` 0 the menus are the game's, whatever the rFm says. A line says it: `menus: the series' menus read again (~Mod Menus 1): 36 layers, 50 fonts, 1 archives; on SELECTCIRCUITPAGE (9.0 ms)`, and the change of series' line counts `N of UIData's files read again with the menus (~Mod Menus 1)`.

**Measured** (8 December 2026; a test root of the stock game whose `Mods` holds a test archive: an rFm, a copy of `OWChallenge06.rfm`, with Shift Street's menus, its `UI.osc` and `xUI_HD.mas`, as `UIData/UI.OSC` and `UIData/xUI_HD.mas`; `~Mod Menus` 1 given on the command line, a window of 1,280 x 720; words `log nopad rfm=OWChallenge06.rfm seq=open=SELECTCIRCUITPAGE,series=MenusTest.rfm,series=OWChallenge06.rfm seqmenu=150 seqquit`; pictures kept outside the repository): the game's menus (12 layers, 13 fonts, 6 archives) on the circuit's page, then the test series chosen: Shift Street's "xUI HD" menus (36 layers, 50 fonts, its archive) in 9.0 ms, on its own `SELECTCIRCUITPAGE`, its pictures and fonts drawn; then OW Challenge again: the game's menus in 9.5 ms, on the circuit's page again, the same picture as before the round trip. No restart, no page missing from the log.

**Measured** (8 December 2026; the same test root, its test archive this time a copy of `OWChallenge06.rfm` whose `ConfigOverrides` sets `OptionsDir=UIDATA\PTC\`, with GTPC's `UIData/PTC/UI.osc` and `xUI_HD.mas`; `~Mod Menus` 1 on the command line, headless; the same words): the game's menus on the circuit's page (12 layers, 13 fonts, 6 archives), the test series chosen: `menus: the series names another menus' file (its OptionsDir, OSCFile): read again (~Mod Menus 1)`, then `menus: the series' menus read again (~Mod Menus 1): UIData/PTC/UI.osc, 36 layers, 50 fonts, 1 archives; on SELECTCIRCUITPAGE (8.0 ms)`; OW Challenge again: `UIData/UI.OSC, 12 layers, 13 fonts, 6 archives` (8.9 ms). Started on the test series (`rfm=MenusTest.rfm`): `UIData/PTC/UI.osc` read on the main menu at the first frame; with `~Mod Menus` 0 no menus' file read again.

What stays: the menus are the game's (`UIData`, read once, as the game reads them) whatever the series with `~Mod Menus` 0, the default. The counts since the start (`materials: ... so far`, the SPIR-V cache's) and the lines a run writes once (the encoder's check) are a run's, not a series'.

**Verified** (PC, 30 November 2026; pictures and logs outside the repository, `captures/series_switch`):

- **The method.** A start on series A with B chosen in the menus (`seq=series=B.rfm,CAR.veh`), against a start on B (the frozen profile's `Game Description` set to B, every rFm in `KnownRFMs.ini`), with the words `log nopad drive camfix=3 track=Mills_Long spinyaw=28 seqsecs=20 seqmenu=150 seqquit raceshots=6,2,2 wseed=7 seedload`: the showroom after the change (the menus held 150 frames, as a start holds them) against the showroom of the start, two pictures of the race from the swingman camera, and the logs from that load on (`log.txt`, `shaders.txt`) with their times, run folders and the process's memory masked. Two port tools made the runs comparable: `seqmenu=` holds the menus again after a change of series (before, the load came at once), and `seedload` seeds the game's generator before each load (the menus draw from it at each frame, so that two runs whose menus ran a different count of frames drew another field).
- **F1 2000 -> Shift Street** (the 360 Modena): the showroom 0 pixels apart; the race 15 and 6 pixels apart in 921,600 (two cars far ahead: the frame the picture takes); `shaders.txt` the same 1,484 lines (618 blocks, 468 of them mods', `GameData\Shared\SSTR`; the same programs); `log.txt` the same track line (`programs 47`, 116 materials, 168 textures), the same opponents and models, the same GPU figures in every `mem` line (programs alive, textures, images). On `main` d276cd7: 519,937 pixels apart, the 360 matt grey, `GameData\Shared`'s 519 blocks.
- **Shift Street -> F1 2000** (`Arrows_18`): the showroom 0 pixels apart; the race 472 and 170 pixels (the clouds' edges: the dynamic sky moves with the wall clock); `shaders.txt` the same 1,164 lines (`GameData\Shared`, 519 blocks; before, Shift Street's 618 stayed); `log.txt` the same (`programs 49`).
- **OWChallenge06 -> RallyWorld 4** (`bah_01`): the showroom 0 pixels apart; `shaders.txt` the same 89 lines (`GameData\Shared\RW`, 157 blocks; before, `GameData\Shared`'s 519 stayed); `log.txt` the same; the race pictures apart by the frame they take (the buggy rolls at 3 to 4 km/h: the whole picture moves).
- **The SSTR archive and F1 2000's 7z** (an unmarked test root of junctions to a clean rFactor 1.255 and a `Mods` folder holding `rFactor SSTR.zip`, 101,921 files, and `F1 (2000) v1.1 by RVR (rF1).7z`: each series' archive read first, `~Mod Archives` 2): F1 2000 -> SSTR and SSTR -> F1 2000 against starts on them: the showrooms 0 pixels apart; the races 25 and 2 pixels, 1,716 and 1,368 pixels (the cars far ahead, the clouds' edges); `shaders.txt` the same 1,484 and 1,164 lines; `log.txt` the same track, grid, models and GPU figures. The circuit chosen stayed Mills_Long (before the change of `content_filter`: Brianza_Oval, the same place in SSTR's list of 40 tracks as Mills_Long in F1 2000's 37).
- **What stays apart in the logs**, every one a run's and not a series': the counts since the start (`materials: ... so far`, `textures: ... so far`, the skin lists built, the render targets made and freed, the SPIR-V cache's reads, the archives' members unpacked into the cache), the lines a run writes once (the texture encoder's check, the commentary script's opening, the first `Compressed Textures` lines), the process's memory, and the lines written at times of the wall clock (the AI's and the race's state, the `prof` lines; the run that changes series ran its race a little longer).
- **No leak** (one run: `seq=` F1 2000 and Shift Street four times each in turn, a race each, `seqsecs=6`): at each return to the same series' menus the same GPU figures, round after round (F1 2000's menus: 383 programs alive, 123 textures of 57 MiB, 487 MiB of images; Shift Street's: 482 programs, 178 textures of 89 MiB, 522 MiB; after their races 423 and 539 programs, the Vulkan registry no longer than the programs alive); the process's memory moves with the sessions, 1,627 to 2,101 MiB over the eight, F1 2000's menus at 1,805, 1,903 and 1,899 MiB, as with `~Series Refresh` 0 in the same run (1,626 to 2,030 MiB, F1 2000's menus at 1,777, 1,878 and 2,026 MiB): no growth of its own.
- **The weather's effects after a change** (`wsteps=0.88`, a race in the rain on F1 2000, then Shift Street chosen and a race in the rain): the dynamic sky, the clouds' shadow map, the rain, the splashes, their veil and the drops on the screen ask for their programs once a run; after the change they are made again at their first use (`shader_sky_kind_bind`; `shaders.txt`: programs 75 to 79 of the second race), and draw (`prof sky` lines of the second race as of the first).
- **The Vita**: the VPK built without a warning; the console's path (`gfx_vitagl_prog_reap`) not run in Vita3K (the user's instance).

## Multiplayer (step 2)

The port's multiplayer, step 2 of `docs/MULTIPLAYER.md` (its plan, decisions and security rules; the game's rule:
`spec_multijoueur`): a race weekend between PCs on a LAN or by direct IP, built on 1 December 2026 in five parts (the
second: the session, the race's start and race control under the server, below "The session under the server"; the
third: the garages, the contacts, the safety car and the weather of the server, below "The end of step 2"; the fourth:
Fixed Upgrades, the rules page's server options, Edit Grid, the penalty mass, passengers and driver swaps, below "The
rest of step 2"; the fifth: the swap in motion, at a stop and to another car, the laggy labels, the seats, the delayed
car graphics, the laps after a swap, below "The last points of step 2") and
tried with two and three `rfpc` on one PC through the loopback. What it holds: `docs/MULTIPLAYER.md`, "Step 2: what is
built" and "Step 2: the inventory" (nothing of the step left; the trial on two or three PCs is the author's tester's:
`docs/ROADMAP.md`, "Done"). The PC's sockets, ports and firewall: PC manual, "The network
(multiplayer)". The Vita has no network yet (`plat_net_available` 0): its Connect tabs say so, as before.

### Who decides what (the game's rule, spec_multijoueur 12)

Each machine simulates the cars it drives and sends their states: a client its player's car, the server (the host: it
drives too) its own car and every AI car. The server runs the session (its type, clock, rules, slots, the AI) and relays
every car to every client. Every machine shows the cars it does not simulate as **remote cars**: field entries of
`ai_tick.c` marked remote (`ai_set_remote`, the game's controller type 2), which have no controller, no physics pass and no
braking walk: at each 40 Hz tick their pose comes from `netcar.c` at the tick's clock (`remote_tick`, through the
remote source `net.c` gives `ai.c`), is set on their car's state (`phys_set_motion`: the player's contacts read it
there) and drawn as any field car's. Their line crossings are their own machine's (the `CROSSING` event, the game's
class 3 subtype 6), scored by `cross` as a field car's. The cars a machine simulates follow the offline simulation
exactly: nothing of the network enters their steps.

### The pieces

- `plat.h`, "the network": UDP sockets, never blocking; the PC's in `plat_pc_net.c`.
- `netproto.c`: the port's protocol (a 24-byte header: magic `ORFN`, the protocol's version (3 since the end of step 2,
  below; 1 in its first part, 2 in its second), type, flags, the connection's token, the
  datagram's number and acknowledgements, the reliable number, the length), one message per datagram of at most 1,200
  bytes, every field bounded (`netproto.h`), every reader all or nothing.
- `netrel.c`: the reliable layer (the author's choice, not ENet): acknowledgements on every datagram (the newest number
  and a mask of 32), a reliable message sent again in a new datagram after the retransmission time (RFC 6298's, 0.1 to
  1 s, doubling to 4 times), given once and in order (a window of 32: the quota of pending messages).
- `nethash.c`: SHA-256 (the file check, the network identity) and SipHash-2-4 (the handshake's cookie), checked against
  FIPS 180-4's and the SipHash paper's vectors (`tools/netfuzz` "selftest").
- `netcar.c`: the remote cars' prediction, below.
- `net.c`: the session (handshake, slots, rates, relay, clock, events, chat, the timeouts, the list) on the main thread
  between the frames' steps: datagrams in and out at the start of each frame (`net_frame`, main.c), nothing during the
  steps but what they read (the remote cars' latest states, the crossings received) and queue (the crossings of the
  machine's own cars, `net_cross` from `rp_cross`).

### The handshake and the refusals (spec_multijoueur 3.5, 13)

`HELLO` (the network identity, a nonce) is answered by `CHALLENGE` with a cookie, SipHash-2-4 of the client's address,
port, nonce and a 10 s time bucket under the server's random key: the server keeps nothing for an address until its
`JOIN` brings the cookie back. `JOIN` carries the driver (name, Unique ID, the declared rates, spectator) and, with a
`Join Password`, its answer (two SipHash-2-4 of the cookie and the nonce under a key made from the password with
SHA-256: the password never travels; step 3 adds the encrypted channel). The server answers `SESSION` (the connection's
random 32-bit token, which every later datagram must carry, and the server's information, §9.3) or `REFUSE` with the
game's texts: "Incompatible game versions." (another protocol version or network identity), "The game is full."
(`Max MP Players`), "Current session closed." (`Closed MP Qualify Sessions` in qualifying), "Bad password.", the ban
(UserData's `bans.txt`, the game's lines "address unique-id name" and its score: the address's matching parts, +2 the
name, +2 the number, 4 refuses). A client gives up after 8 s: "Join timed out.". Once its track is loaded, the client
sends `READY` (its VEH, second name, upgrade code); the server adds its car as a remote car of its field (the next entry:
`apps_net_entry_add`, then the game's Add AI path, `ai_add`), answers `VERIFY` (the slot, its clock, every car's laps)
and every car's `VEHICLE`, and sends the new one to the others ("<name> has entered the game."). A client's car asked
during the race gets no slot ("Not Ready In Time For Race", §8.3). The client then sends `CHECK`: the SHA-256 of the
track's GDB, the rFm and its VEH, compared by the server with its own; a mismatch is announced with the game's texts
(`Report Mismatches`) and `Mismatch Response` decides the kick (§13.4); a VEH the server does not have: "Server Does Not
Recognize Vehicle"; `Unique Vehicle Check` (with `~MP Used Cars` the cars in use are said before the track loads:
"Multiplayer: the cars in use").

The **network identity** (MULTIPLAYER.md, "The decisions") is the SHA-256 of the protocol's version, the build's tag
and `RFV_NET_ID`, which `cmake/build_id.cmake` makes from the files of `RFV_NET_IDENTITY` (`cmake/sources.cmake`: the
simulation's code, the port's choices, the protocol; their line ends made LF): two builds whose simulation could differ
refuse each other. A build from the sources says "unofficial build" in the list and the logs.

### The cars' rates (spec_multijoueur 10)

(The game's rule, as step 2 built it. Since 4 December 2026 the port has the modern network instead, with no mode of
the game's: "Multiplayer: the modern network".)

- The **declared rates** of `Multiplayer.ini` (`Net Connection Type`, `Upstream` / `Downstream Rated KBPS`), never a
  measure; the usable bytes a second with the game's efficiencies (0.65 to 0.80 for a machine's own, 0.70 to 0.85 for a
  class or a peer).
- A **client's car**: r = min(0.7 × its upload, 0.6 × the server's rate / the session's drivers) / 104 states a second,
  above 6 r = 6 + 0.8 (r − 6), held to 4 .. 35 Hz; a state held back half an interval while the extrapolation of the
  last one sent stays within 0.15 m and 0.5 m/s with the same lights and pit flags (§10.2; M on the rule's direction).
  On the LAN class (5,000 kbit/s) 35 Hz before the holds: 23 to 24 states a second were sent in the runs below.
- The **server's pool**: its own cars sampled at each of its frames with a step (the game: every 0.01 s).
- The **relay** to each client: a budget (the smallest of the server's upload over its clients, the client's
  download, `Max Data Per Client`), an interval by the client's class (1/6 to 1/64 s), each other car at the client's
  car rate (6 to 32 Hz by its declared download), the nearest first, the first half of what fits in full (57 bytes in
  the port's message) and the rest in the short form (25 bytes: position, packed orientation, speed), a carry of at most
  a quarter of a second's budget.

### The remote cars (spec_multijoueur 11, `netcar.c`)

- **The clock** (§11.1): a client asks the server's session clock once a second and the server asks each client (their
  round trips are the springs' latency and `/ping`); the gap is closed by the game's share (0.25 + 0.75 × best / current
  round trip, held within half a round trip and 0.5 s), a gap over 1 s jumped ("Synchronizing game"). The client's own
  session clock is moved (`race_clock_shift`): the common clock is the session's clock on every machine, and every state
  and crossing is stamped with it.
- **Extrapolation** (§11.2, `sub_5C0B30`): the shares of the acceleration (Δt (1 − 1.25 |Δt|) under 0.4 s), of the roll
  and pitch rates (Δt (1 − 5 |Δt|) under 0.1 s) and of the yaw rate (Δt (1 − |Δt| / 1.5) under 0.75 s), the gravity on the
  vertical, Δt held within `Extrapolation Time` + 1 s (the speeds then zero). The AI path's bend (`Path Prediction`,
  §11.2, `sub_5BFC60`; since the second part): the path's velocity where the state was (a0) and where the straight
  extrapolation goes (a1), from the waypoints (`ai_path_at`: the step holding the place, between the waypoint's chord
  times its reference profile's speed and the next one's, the normals likewise); its change of velocity (a1 − a0) / Δt,
  weighed `Path Prediction` − |v − a0| / √(|v|² + 0.01), moves the position by half of it times (Δt − h) Δt and the
  velocity by it times (Δt − h); the path's frames' turn over Δt, in the car's axes, times (Δt − the yaw's share),
  weighed (π/4 − the car's angle to the path) × 4/π × `Path Prediction`. The reference profile is the local player's
  (the game's "last vehicle computed"): without one (no car taken yet) the extrapolation stays straight.
- **Springs** (§11.3, `sub_524DA0`): sub-steps of 0.025 s (one a 40 Hz tick), the target's own change given first, then a
  spring and a damper on the position (`Position Spring`, the vertical at least 64) and on the orientation (`Orientation
  Spring`) at the factor 2 / (latency + age) (each held within 1 s), capped at 512, the damping 2 × `Damping Multiplier`
  × √stiffness; more than 10 m from the target: a jump. The car is drawn at the shown pose, carried between ticks by the
  target's velocities, as the game's.
- **Late cars** (§11.4): a car whose latest state is older than `Extrapolation Time` or of another session is hidden
  (`ai_remote_hidden`: not drawn, out of the contacts); it comes back with its next state.
- **Contacts** (§11.5, `spec_contact` §6.2, §8): a remote car is a rival of the player's car only while its state is
  younger than the server's `Collision Fade Thresh`; the normal impulse with it is cut by the share min(1, age /
  threshold) of its state's age (`PhysRival.fade_cut`, 0 for every other car: the offline contacts are unchanged); its
  share of the contact goes to the network's prediction of it (`ai_push_impulse` for a remote car: Δv = J / m and Δω on
  its principal moments, of which `netcar_kick` keeps 75 %), the springs then bringing it back to its own machine's
  states; its own machine gives its car its own impulse from its own contact. The same in the AI's passes (the server's
  AI cars, a player's car the AI drives: `set_traffic`, the remote car's share owed, never given to its state here). The
  position correction's share (`spec_contact` §9) to the shown car: since the end of step 2, below.
- **The ground**: the game's remote cars collide with the track within `Remote Vehicle Collision` (200 m) of the
  machine's own car; the port has no pass for a car it does not simulate, and keeps the shown car within that distance
  at its latest state's height over the ground (`netcar_floor`); farther, the shown car is the extrapolation's as the
  game's (a car at rest sinks by the gravity's share of its state's age: 0.15 m at 0.2 s). Since 21 December 2026 kept
  so at any distance (`~MP Grounded Cars`: "The remote cars on the ground").
- **The sound**: a remote car sounds while it is shown (`ai_shown`), collidable or not: its engine from its machine's
  revs and throttle (the state's), its gear changes; no gearbox whine (its shaft's speed and torque do not travel).

### The session, chat and the rest

- The client takes the server's series (rFm), track (GDB) and session at its join, its weekend's field the server's
  cars (`apps_net_field`: none drawn); it follows the server's later changes of session (`SESSION` event, §8.1), its
  aids are capped by the server's thirteen `Allowed ...` levels and Toggle AI Control needs the server's `Allow AI
  Toggle` (§8.7); no session is paused, no time accelerated, no instant replay is played in the car. The host advances by itself `Server Session End
  Timeout` seconds after a session ended (§8.6).
- Chat (§4): lines through the chat box or the car's Realtime Chat (`race_chat_typed`), `/w`, `/ping` ("Ping: n ms
  (Best: n ms)"), `/set upload` / `/set download` (10 to 10,000 kbit/s), `/vote` ("Voting not available on non-dedicated
  servers"), `/admin` (the `Admin Password` and its texts); the administrator's other commands: below, "The session
  under the server". The Quick Chat commands send the player file's lines, one every 0.667 s (§4.2). A
  client's lines are paced the same way by the server. The lines go to the chat boxes and, with `Allow Chat In Car`, to
  the message centre (`race_chat_show`).
- Boot (the monitor's Boot on a client's car, §5.3): "You have been booted" to it, "<name> was removed from the game: ..."
  to the others, its car unloaded; a leaving client: "<name> left the game."; its record (name, Unique ID, VEH,
  upgrade code, laps) kept, and a return with the same gets its laps back ("... returned with matching
  vehicle/upgrades: restoring score (n laps)", §8.8). Timeouts (§15): 25 s of silence drops a connection; 300 s without a
  car state from a client kicks it ("Server is not receiving updates from client").
- The pages (§3): the Connect tabs open the server list (`MPLOBBY`: the LAN search at once with `Gamelist AutoRefresh
  (LAN)`, the list's rows "name, circuit, players, ping", Refresh, Add server's address, LOAD GAME, the password page,
  `JOIN FAILURE PAGE` with the reason), the creation page (`MULTIPLAYER_CREATEGAME`, then the circuit and rules pages;
  the rules page's LOAD CIRCUIT loads the track and opens the server) and `MPSETTINGS`; the host's and the client's
  grids (`MPHOSTGRID`, `MPCLIENTGRID`) show the monitor's list. In game mode 5 the server's field starts with `Minimum
  AI` cars (§8.6); its Add AI is announced to the clients.

### The session under the server (step 2's second part)

The game's rule (`spec_multijoueur` §8.9, read on 1 December 2026): the steward's session clock runs on every machine,
its race steps (the presentation's end, the lights' launch, the green of a rolling start, the incidents and the caution)
only where the session is decided; the lights' launch and a phase change travel as events applied everywhere; each
client's own scoring record brings it the phase, the caution's state, the start and end times and the sectors' flags.
The port's `race_net.c` has a multiplayer mode (`race_net_mode`: 0 offline, 1 the server, 2 a client) and `net.c` carries
race control as events of the protocol's version 2:

- **The weekend**: the server's information gives its sessions as its `race.c` made them (kinds, lengths, lap limits),
  its sessions' serial and its current rules (`k_rule_key`: the start type, the flag rules, the walkthrough, the
  reconnaissance and its times, the blue flags, the parc fermé, the multipliers, the failures, the time scale and the
  start time, the safety car's options, the private qualifying, the fixed upgrades); a client's weekend is made from
  those sessions (`race_net_sessions`, `build_sessions`) and the rules are its current values for the session
  (settings' test values on the bare names, its own put back when it leaves: `keep_set`, `keep_restore`); in game mode 5
  the bare names read the profile's MULTI values (`settings_multi`).
- **A change of session** (the next one, Restart Race, Restart Weekend, the host's automatic advance after `Server Session
  End Timeout`, `/restartwarmup`): the server's serial changes, `SESSION` tells the kind and how it began, every client
  begins that session from its start (`race_goto_session`: back at its monitor, as the game's `sub_529880`), a client
  without a slot asks again for one; no client simulates the end of a qualifying (`race_finish_session` is the server's,
  and never simulates a remote car).
- **The race's start**: the server's start runs on the session's clock as the game's in multiplayer (`net_host_rule`: the
  presentation at the race's loading, a formation or a rolling start at 35 s, a standing start's lights once the clock
  has passed 32 s), whoever is in his car; `CONTROL` gives the clients the phase, whether the procedure began and the
  presentation is under way, the formation's start, the lights' first light and green, the green's time (at once on a
  change); a client (`net_follow`, each step) begins its procedure, ends the presentation, launches its lights at the
  server's times (`start_lights` takes them instead of its own draw) and goes green with the server, and makes no start
  decision of its own (no lights after its formation, no rolling green, no skip). Getting in before the green puts the
  car on its grid slot (`place_on_grid`; a car the AI drives given back to it there); going to the monitor before the
  green does not start the race again in multiplayer (the server's).
- **The grid**: `GRID` gives the slots in their places while the race's order can change (the qualifying's, `/editgrid`
  in the warm-up or before the start); a client takes its place (`race_net_grid_place`: its slot, the formation's files
  made again). A joiner after an edit makes the server say "New client joined after qualifying positions were manually
  edited.  Please re-check qualifying order!".
- **Race control**: `CONTROL` also carries the full-course caution's state (a client says the caution's first messages
  and shows its flag, its pits closed or open and the laps it adds; it runs neither the incidents nor the caution's
  cycle), the race's laps and minutes (`/racelength`) and the local yellows (each slow car's lap distance and how long it
  stays, the port's form of the game's sector flags, sent every 0.25 s at most while they change).
- **The standings and the statuses**: `STANDINGS` (the server's order, at each change, every 0.5 s at most) orders each
  client's monitor (`race_net_order`); `STATUS` brings a car's finish status from the machine that drives it (the
  player's on every machine, the server's AI cars on the server; `ai_remote_status`).
- **The administrator's commands** (§4.3): `/admin` (the `Admin Password`: a regular administrator, three at most; the
  `SuperAdminPassword`: the super-administrator; alone: none), `/apwd` (the super's), `/editgrid <place> <name>`,
  `/addpenalty <car> <n>` (−2 longest line, −1 drive-through, 0..60 a stop-and-go; to the car's machine as `PENALTY`),
  `/subpenalty <type> <car>`, `/changelaps <car> <n>` (`LAPS`, on every machine), `/throwyellow [n]` (Flag Rules 2: the
  caution pending, n laps over 1), `/clearyellow` (the caution's laps back to 2), `/restartwarmup`, `/racelength 1..3`,
  `/unthrottle`, `/batch <file>` (a plain name of the profile's folder, 128 commands at most); a car named by its slot
  or its driver's name. `/setmass`: since the fourth part (below, "The rest of step 2").
- **The pages and the players**: after the join, `CLIENT TEAM SELECT` (its lists the vehicle page's, on the server's
  series; its LOAD CIRCUIT loads the track; `NO_PLAYER_CARS_PAGE` without a vehicle); the password typed on `MULTI CLIENT
  PASSWORD ENTRY` answers the cookie; the favourites (`bookmarks.xml` read by `net_read_bookmarks`, bounded and fuzzed:
  listed on `MPLOBBY_FR_AND_BK`, one picked asked for its information; the vote page's Bookmark adds the server joined,
  the file written whole in the game's lines with an empty password: the port keeps none); the nationality's index in
  the game's list; spectators (`Spectator Mode`: no slot, every car relayed and the session's messages; `Allow
  Spectators` 0 refuses them, "Spectators Disallowed In Race" at the race; `Allow Spectator Chat`).
- **The results**: `<ServerName>` and `<MOTD>` in the header of a multiplayer session (`results_network`).
- **The test words** (net.h): `mpdrive` (in the car at each new session), `mpsay=K,T,TEXT` (a line or a command at a
  session's clock), `mpkickname=NAME`, `mpsilent=T0,T1` (no state of the client's car between two session clocks).

### Security (MULTIPLAYER.md, "The security model")

Only data crosses the network: nothing is downloaded in this step. Every reader of a received message is bounded (no
length from the network sizes a buffer, no allocation driven by a message), refuses a message out of its bounds whole,
and is fuzzed (`tools/netfuzz`). Nothing is kept for an address before the cookie; every datagram of a connection
carries its token; a client may send only its own car's states and events (another slot is refused and counted); the
list's answers are limited to 20 a second (a forged query reflects little); a text received is shown as text only.
Refused datagrams are counted in the `net:` line and the first twenty named in the log with the reader that refused them.

### How it was tried (1 December 2026)

- **Two `rfpc` on one PC through the loopback** (127.0.0.1 only; no firewall box appeared), both `Headless`, the test
  words `mphost` and `mpjoin=127.0.0.1:34397` (net.h), Brianza_JR, OWChallenge06, the host with two AI cars, both
  players' cars handed to the AI (`cmd=Toggle_AI_Control@3`; a client may do so only with the server's `Allow AI
  Toggle`, which these runs did not check yet: the test word `mpaitoggle` sets it on the server), a practice session: the client joins at the host's 22 s,
  its clock synchronised (a jump of 21.8 s, then shares), gets slot 3, loads the host's car and its two AI cars as remote
  cars ("*** LOADING Human Slot ..."), the host loads the client's; the file check (3 sums, 0 mismatches); chat both
  ways; the client's leave seen by the host ("Client left the game."); the same client back (another `rfpc`, the same
  name, Unique ID, VEH and code): "returned with matching vehicle/upgrades".
- **The rates**: on the LAN class the client sends 23 to 24 states a second (the holds), the server 32 a second of each
  of its three cars to the client (96 a second), 34 datagrams and 5.3 KB a second to the client, 25 datagrams and
  2.0 KB a second back.
- **The gaps** (`mpgap`, `tools/netgap.py`): each machine logs its own cars at each step's clock and the cars it shows at
  each 40 Hz tick; the gap is the distance between a car shown at the common clock t and where its own machine had it at
  t (interpolated between its two steps around t), from the 10th second of the session. Through `tools/netsim.py`
  (round trip added half each way, a jitter of a tenth of it, losses each way):

  | Round trip added, losses | Round trip measured | The client's car shown by the server: gap mean / 95 % / largest (m) | The server's car shown by the client: mean / 95 % / largest (m) |
  |---|---|---|---|
  | 0 ms, 0 % (no simulator) | below 1 ms | 0.009 / 0.019 / 0.49 | 0.005 / 0.010 / 1.13 |
  | 0 ms, 2 % | below 1 ms | 0.014 / 0.026 / 0.94 | 0.004 / 0.008 / 0.83 |
  | 0 ms, 10 % | below 1 ms | 0.010 / 0.024 / 0.69 | 0.009 / 0.019 / 0.93 |
  | 50 ms, 0 % | 48 to 63 ms | 0.049 / 0.100 / 0.48 | 0.011 / 0.025 / 0.51 |
  | 50 ms, 2 % | 49 to 63 ms | 0.071 / 0.215 / 1.49 | 0.011 / 0.023 / 0.73 |
  | 50 ms, 10 % | 51 to 59 ms | 0.066 / 0.177 / 0.64 | 0.012 / 0.028 / 0.47 |
  | 150 ms, 0 % | 129 to 160 ms | 0.181 / 0.501 / 1.69 | 0.036 / 0.091 / 0.54 |
  | 150 ms, 2 % | 130 to 165 ms | 0.191 / 0.513 / 1.57 | 0.030 / 0.066 / 0.61 |
  | 150 ms, 10 % | 129 to 165 ms | 0.192 / 0.568 / 2.45 | 0.032 / 0.083 / 0.66 |
  | 300 ms, 0 % | 267 to 331 ms | 0.376 / 0.793 / 1.26 | 0.072 / 0.208 / 1.48 |
  | 300 ms, 2 % | 258 to 356 ms | 0.399 / 0.878 / 1.89 | 0.074 / 0.250 / 1.09 |
  | 300 ms, 10 % | 261 to 333 ms | 0.369 / 0.771 / 1.91 | 0.065 / 0.207 / 1.12 |

  Each run: 2,000 to 3,000 instants of each car (about 70 s of the client's session, the cars at 24 to 29 m/s on
  average, moving 70 to 89 % of the time). The client's car is shown farther from its truth than the server's: it is sent
  at 23 to 24 states a second with the game's holds (a state held while its extrapolation stays within 0.15 m), the
  server's at 32 a second; the gap grows with the latency, as the game's extrapolation without the AI path's bend lets
  it (0.38 m on average at 300 ms of round trip, 1.3 % of the 29 m the car runs in that time); the losses change little
  (a lost state is replaced by the next one; the join's datagrams are sent again every 0.5 s and the reliable messages by the reliable layer). The
  largest gaps are the springs' catching up after a jump of the car's state (the first states after the join, a car put
  back in its garage). The server's two AI cars stayed in their garages in most runs (practice): their 2 cm in some runs
  was the floor's margin of that build, since taken out. A client's clock corrections were within ±45 ms once
  synchronised (the simulator's jitter, a tenth of the round trip each way). Five datagrams were refused in the twelve runs, each counted and named: four on clients with 10 % of losses (a datagram of the connection that came before the acceptance, which was lost and sent again) and one on the server at 300 ms (a datagram without the connection's token).

- **Fuzzing** (`tools/netfuzz`): `netfuzz selftest` (FIPS 180-4's SHA-256 vectors and a million "a", SipHash-2-4's vectors, every message written
  then read back the same and refused at each shorter cut, 200 reliable messages in order through a third of the
  datagrams lost both ways), then 15 minutes of random and mutated inputs (seed 20261201): 700 million inputs, every reader
  and the reliable layer, no fault, UBSan on, each input at the end of a page whose next page cannot be read. The first
  run found one fault (an empty datagram flagged reliable reached the session as a message of type 0): fixed in the header's
  reader and the reliable layer, the same seed then passed. AddressSanitizer and libFuzzer are not in zig's toolchain on
  Windows (its ASan runtime is missing, libFuzzer is refused): the CI's job (Linux, clang) is set to run the same targets
  under libFuzzer with ASan and UBSan for 120 s (`.github/workflows/build-check.yml`; not run here).
- **Offline unchanged** (the branch's final build; `main` a26e173 as the baseline): the harness's 32 outputs identical in
  float and on the PC, the walls −222.82 and −222.27; the smoke's `sim` lines `f7f077e0a266` at 0 and 2 workers, as the
  reference; the rain smoke `701f7709247f` as `main`'s `rfpc.exe`. Without a session `net_frame` returns at once and no
  field car is remote: the `prof` lines of the smoke as `main`'s. A second loopback run with the final build (the
  server's `Allow AI Toggle` set by `mpaitoggle`, `/ping`, Boot at 95 s): the gaps 0.008 and 0.005 m on average, the
  booted client told "You have been booted: test" and gone without a second "left the game.".

### How the second part was tried (1 December 2026)

Two and three `rfpc` on one PC through the loopback (127.0.0.1 only; no firewall box appeared), all `Headless` but the
pictures' run, Brianza_JR and OWChallenge06, the host with two AI cars, both players' cars handed to the AI at each
getting in (the profile's `AI Controls Driver`, the server's `Allow AI Toggle`), a weekend shortened by the test words
(`sesmins=1`: practice 1, qualifying and warm-up of one minute; `laps=3`), `Server Session End Timeout` 15 s, the test
words of net.h driving the rest:

- **The weekend**: the host's practice, qualifying, warm-up and race followed by the client at each automatic advance
  ("Next session: 5 (the server's, serial 2)" ...); the client's sessions the server's (the same kinds, lengths and lap
  limits); in the warm-up `/editgrid 1 Client` put the client on pole ("Client moved to position 1 on the grid by the
  administrator"), and at the race the grid "3 0 1 2" reached the client ("Set slot 3 to place 1"); both cars, the AI
  driving, placed on their slots ("aitoggle: placed on the grid, still the AI's"); the presentation (phase 2) ended by
  the server on the client; the lights at 4.52 s and the green at 9.84 s (9.91 s through the simulator) on both
  machines; nobody disqualified at the start (the first run, before getting in put the car on its slot, had both
  players' cars out of the pits under the red light).
- **Race control**: `/throwyellow 2` at 60 s: the caution's states 1, 2, 5 and 0 followed on the client; `/addpenalty
  Client -1` (a drive-through on the client's car), `/changelaps Client 1` ("lap adjustment applied to Client (+1)") on
  both machines; the end: each car's finish status from its own machine, the same laps (3/3) and the same order on both
  monitors (the server's standings). Two faults found and fixed on the way: a remote car's first lap was not counted (a
  race's first crossing from the grid is no timing point its machine sends: the lap is now opened from the lap its
  machine timed), and its last lap was lost when its flag (`STATUS`) was applied before its last crossing (the
  crossings now go first, the status after them).
- **The players**: chat both ways; a third `rfpc` joined at 40 s and was booted at 50 s ("Client2 was removed from the game:
  test"); the client's car silent from 150 s to 154 s of the race (`mpsilent`): hidden on the host at 151.93 s (its
  latest state 2.01 s old, `Extrapolation Time` 2 s) and shown again at 154.18 s.
- **The gaps** (`tools/netgap.py --session`), the client's car shown on the host and the host's car on the client, the
  race (about 15,000 instants each):

  | Profile | Round trip | The client's car on the host: mean / 95 % (m) | The host's car on the client: mean / 95 % (m) | The host's AI cars on the client: mean (m) |
  |---|---|---|---|---|
  | loopback, no simulator | below 1 ms | 0.021 / 0.041 | 0.022 / 0.084 | 0.027, 0.018 |
  | `netsim.py`, +300 ms, 10 % of losses | 256 to 369 ms | 0.373 / 0.822 | 0.112 / 0.307 | 0.231, 0.158 |

  The other sessions through the simulator: 0.35 to 0.40 m for the client's car, 0.09 to 0.17 m for the host's. The
  largest gaps (6 to 7 m) are the placings: a car put at once on its grid slot or in its garage, which its shown car
  reaches at its next state. The connection type was the profile's (ISDN): the client sent 9 to 12 states a second
  (its rate and the hold-back rule), the host 36 a second of its three cars; one datagram refused on the client (one
  of the connection's before its acceptance, lost and sent again).
- **The pictures** (both windows at 960 × 540, `shotevery`, the host with five AI cars, the client's car left on its
  grid slot without the AI): the start (the server's lights at 4.52 s and green at 10.23 s, on both), the caution (its message on
  both windows, its states 1, 2, 4 and 5 on the client), the host's chequered flag, and contacts: the host's AI cars
  brushing the client's car as they came by from 165.8 s ("mpgap kick" on the client: 0.1 to 0.5 m/s given to the shown
  cars, once 3.9 m/s), none logged on the host (its AI's pass and the client's own car's are not the same test, as in
  the game where each machine judges its own cars); kept outside the repository with the logs' lines (the maintainers'
  `captures/multiplayer/step2b`). `walldrive` does not drive in a weekend's race (its frame counter starts at the first
  green): a tool's limit, left.
- **A fault found and left**: both players' cars took garage 11/0 (each machine searches its own player's garage as off
  line, without the other players' cars), so at a session's start they overlap there and push each other (30 contacts
  on the client at 2.0 to 2.7 s of the practice, at most 0.46 m/s); mended at the end of step 2 (below, "The end of step
  2").
- **Offline unchanged** (`main` 6188631 as the baseline): the harness's 32 outputs identical in float and on the PC,
  the walls −222.82 and −222.27; the smoke's `sim` lines `f7f077e0a266` at 0 and 2 workers; the rain smoke
  `701f7709247f`; `simscan`: `phys_ai_ahead` reaches no write. No remote car exists off line: every new path of
  `race.c`, `ai.c` and `physics.c` is behind the multiplayer's mode, a remote car or a rival's fade (0 off line).
- **Fuzzing** (`tools/netfuzz`): the self-test (the new events written, read back and cut at each byte; a slot twice in a
  grid refused; the favourites' file with an entity and an entry without a port), then 900 s (seed 20261201): 850
  million inputs over every reader, the new events' payloads and `bookmarks.xml` included, no fault.

### The end of step 2: the garages, the contacts, the safety car, the weather (1 December 2026)

The game's rule read on 1 December 2026 (`spec_multijoueur` §8.10, §9.4, §11.5) and what the protocol's version 3 carries
(`docs/MULTIPLAYER.md`, "Step 2: the end"):

- **The garages** (§8.10). The game searches a car's pit and garage spot (`sub_480190`, the port's `garage_search`) on
  each machine when the car loads there, seeing the cars loaded before it, and at a race's start in multiplayer every car
  again in the slots' order (`sub_4647E0`); nothing travels, and the machines agree only when they load the same cars in
  the same order. The port's server keeps that search: its player at the first placement, its AI cars at the field's
  making, each joiner when its ready message comes (`bot_make`), every car again in the slots' order at a race's start
  (`ai_garages_again`, the player's car first, none cleared before); **the result travels** in each car's vehicle record
  (`NetVehicle.pit`, `spot`), sent again when a garage changes (`host_garage_watch`), the joiner's own record sent to it
  too. A client takes every car's (`client_garages`: `ai_set_garage` for a field car, its home and stall with it;
  `race_net_garage` for its own, the car put there again while it waits at the monitor, else its stall for the stops),
  whatever its own search found; so every machine has the same garages, also for a client joining during a session, a
  driver who left and freed his garage, an AI car added between two joins. The log says each: "net: slot N (name): the
  server's garage P/S (this machine's P/S)". A client gets in only once its own record is in (since 21 December 2026,
  "The joiner's own car at its garage").
- **The contacts** (§11.5, `spec_contact` §1.2). A remote car's own pass in the game tests only the track: a contact with
  it is found by its partners' passes on each machine, each judging its own cars. The AI against AI rate filters a pair
  only when both cars are the AI's (controller type 1): an AI car now meets a remote car at every pass (`set_traffic`,
  the remote cars added on the ticks the rate leaves out; none exists off line), so the host's AI cars find their
  contacts with a client's car as the client finds its own. The position correction's share (`spec_contact` §9) of a
  remote car is owed with its impulse (`PhysReaction.move`, physics.c `owe_move`, never moved here) and 75 % of it goes to
  the shown car (`netcar_move`), beside 75 % of its change of velocity (`netcar_kick`). Each machine logs its runs of
  contacts with a shown car: "net: contact: <its car> of this machine with <the other> shown here, t0 to t1: n pass(es),
  the shown car's largest share" (the car whose pass found it: the reactions are routed after each pass, the player's
  included).
- **The safety car** (§8.9). On a client it is the server's (`race_net_mode` 2 → `ai_set_sc_remote`): never driven
  there; the race control carries its state (`NetControl.sc`: in the session, leading, waiting for the head of the queue,
  going in, parked; the game's class 3 subtypes 24 to 27), which `net_follow` gives `ai_net_sc` (its car made at its
  place when the server's is in the session); its states travel as slot 104's (`race_net_car` -1, sampled with the
  server's own cars, first in the relay while it leads); its line crossings are the server's (`ai_set_sc_cross_hook`,
  slot 104's `CROSSING` events), counted by `sc_line_event` at the client as at the server. Its pose at each tick is the
  remote source's (`sc_remote_tick`, index -2), drawn and collidable as the server's. The client builds the caution's
  queue from the crossings as the game does (`line_event`), and judges its own car's caution rules against it and this
  safety car as off line (the speed behind the car followed, passing, the queue's file), its pits closed while the server's
  are (`NetControl.pits_closed` in the caution's states 1 and 2: a stop there is "Pitted On Closed Pitlane").
- **The weather** (§9.1, class 1 subtypes 4 and 5). The server sends its session's weather (`WEATHER` what 0) at each new
  session and to a joiner: the session's weather seed, the Weather mode, the start, the scale, the mode 4 file's seed and
  the clouds' maps the track's LOGOMAP.MAS gave; then its state (what 1: weather_pack's 14 bytes) when it differs from the
  last sent or 2.5 s after it, as the game records it (and 0.5 s apart at least: the weather's update runs once a second). A client starts its session's weather again
  with them (`race_net_weather`: `weather_session_restart` with the server's values, the mode 4 file drawn again from
  the server's seed, `wfx_mode4_again`; the clouds' maps by `track_cloud_maps_set`), then takes each state
  (`weather_net_state`: the clouds, the rain, both wetnesses, the air, the track, the parc ferme's flag; its own update
  going on from there). The port's Variable weather, its storms and the port's dynamic sky are drawn from the seed and
  moved by the weather's time (the common clock times the scale): the same sky and the same rain at the same moment on
  both machines, and the track wetted alike (the dry line of each car is drawn by the machine that shows it, as before).

### How the end of step 2 was tried (1 December 2026)

Two and three `rfpc` on one PC through the loopback (127.0.0.1 only; no firewall box appeared), Brianza_JR and
OWChallenge06, the host with three AI cars, both players' cars handed to the AI at each getting in (the profile's `AI
Controls Driver`, the server's `Allow AI Toggle`), a weekend shortened by the test words (`sesmins=1`, `laps=3` or `5`),
`Server Session End Timeout` 15 s, `/throwyellow 2` typed by the host's test word 40 s (75 s in the first run) into the
race; the host's weather the port's Variable weather of seed 7 (it rains from the start), each client's own a dry one
of another seed (`weather=0 wseed=3`, `weather=1 wseed=5`). Runs: A and C, both windows (opened at 960 x 540), pictures
every 4 and 3 s; B and D, three `rfpc` without a window, the first client through `tools/netsim.py` at 300 ms of round
trip and 10 % of losses each way, the second joining directly during the qualifying (D: the final build). The logs'
lines and the pictures are kept outside the repository (the maintainers' `captures/multiplayer/step2c`).

- **The garages**: on every machine the same garage for every car, the log's "mpgap garages" line of each session (10 s
  after its start) the same on the host and the clients: the host's car 11/0, its AI cars 1/0, 2/0, 3/0 (their pits by
  their PitGroup), the first client 11/1 (the host's group's pit, its second spot), the client joining in the qualifying
  0/0 (pit 11 full: the next pit with a free spot, the search's second round). Each client's own search had given
  other garages ("the server's garage 11/1 (this machine's 11/0)"; the joiner's view of the first client "11/1 (this
  machine's 0/0)"), each taken back to the server's. The pictures at each session's start show the two players' cars
  in two neighbouring garages, the partition between them (the first part's fault: both in 11/0 and pushing each other).
  The two cars driven out together by the AI still touch at the garages' exit (4.4 to 4.6 s of a session), as two cars
  leaving neighbouring garages at once: each machine finds that contact for its own car.
- **The contacts**: each machine logs its own cars' contacts with a shown car, with the car whose pass found them. In
  C (the loopback): the qualifying's garage exit, the host's car with the client's at 4.43 to 4.53 s on the host and at
  4.45 s on the client; in the race the host's AI car Wanda Paringua with the client's car at 28.33 s on the host
  (its pass: the shown client car given 1.67 m/s) and at 28.28 to 28.68 s on the client (its own pass: the shown AI car
  given 2.37 m/s), Brad Manning and the client's car at 242.80 to 242.95 s on the host and 242.21 to 243.01 s on the
  client. Through the simulator (D) the same: the qualifying's exit at 4.53 to 4.70 s on the host and 4.51 to 4.58 s on the
  client; in the race the host's car and the client's at 170.35 to 171.20 s and 170.94 to 171.18 s, Brad Manning and
  the client's car at 228.30 to 228.48 s and 228.24 to 228.54 s, Brad Manning and the second client at 227.90 to 229.50 s
  and 227.70 to 229.70 s, Ruddy Faction and the client's car at 359.30 to 359.38 s and 359.17 to 360.80 s. In A the
  shares of one contact were opposite on the two machines (96.5 s: the client's car given -1.32 m/s
  along x on the host, the host's AI car +3.18 m/s on the client). Before this part an AI car met a remote car only at
  the AI to AI rate and the step2b trial logged none of these contacts on the host. A contact can still be found on one
  machine only: the client's car close behind an AI car in the caution's queue (160.6 to 161.9 s, 42 passes on the
  client) met the AI car as shown there, a fifth of a second behind its truth, where on the host the AI car was ahead
  of the client's shown car: each machine judges its own cars with the others as it shows them, as the game.
- **The safety car**: on the client the server's, its state and its crossings the server's, in step with the host
  (C, the race): the caution at 40.02 s (the client 40.05 s), the safety car leading and waiting for the head at 68.85 s
  (68.86 s), leading at 74.65 s (74.67 s), going in at 168.10 s (168.11 s), out of the lead at 239.03 s (239.05 s),
  parked at 257.85 s, out again for the steward's second caution at 314.42 s (314.45 s), going in at 413.50 s (413.50 s),
  parked at 503.55 s (503.56 s); its crossings of the three lines received ("net: the safety car's cross in s=104"). The
  client's own car (the AI driving it) joined the queue at its line (status 10, its place 3 of 4, following the car
  ahead), ran behind it at the queue's pace down to 39 m from the safety car (33 m in D), and the host's car did the same on the
  host (its place 2); the pictures show the same queue led by the safety car on both windows (225 and 226 s).
- **The weather**: the client's session weather the server's at each session (its log: "weather: session 5 seed
  0x00000007 (the server's), Weather mode 6"), its own dry weather of seed 3 replaced; sampled every 5 s on both
  machines (`mpgap weather`, `captures`' weather_compare_*.txt), the conditions within 0.002, the rain within 0.008, both
  wetnesses within 0.003, the air and the track within 0.04 deg C at the nearest samples (up to half a second apart:
  the weather's update once a second), in every session of the four runs and for the client joining in the
  qualifying; the pictures show the same sky and the same rain on both windows.
- **The gaps through the simulator** (D, the race, `tools/netgap.py --session Race --skip 10`, 31,000 to 35,000 instants
  a car): the first client's car on the host 0.36 m on average (95 % 0.81 m), the host's car on that client 0.19 m
  (0.47), its AI cars 0.20 to 0.26 m; the second client (no simulator) shown on the host 0.04 m, the host's cars on it
  0.03 to 0.05 m; the two clients on each other 0.27 and 0.32 m (through the host's relay and the simulator): as the
  second part's figures (B: the same within 0.04 m). The simulator dropped 1,258 of 13,209 datagrams up and 1,711 of
  17,235 down. Through it the race control's changes of the safety car reached the client 0.15 to 0.6 s after the host's
  (the half round trip, a lost message sent again).
- **Fuzzing** (`tools/netfuzz`): the self-test (the vehicle record's pit and spot, the race control's safety car, the
  weather's setup and state written, read back and cut at each byte; a safety car leading but not shown, a cloud map
  with a path or of another name, a scale over 60 refused), then 900 s (seed 20261201): 580 million inputs over every
  reader, the new event's payload included, no fault.
- **Offline unchanged**: no remote car, no owed reaction and no server's weather exist off line. The harness's 32 outputs
  identical in float and on the PC, the walls -222.82 and -222.27; the smoke's `sim` lines `f7f077e0a266` at 0 and 2
  workers, as the reference; the rain smoke `701f7709247f`, as `main`'s `rfpc.exe`; `simscan`: `phys_ai_ahead` reaches no
  write (the same reads as before).

### The rest of step 2: Fixed Upgrades, the server options, Edit Grid, the penalty mass, passengers (1 December 2026)

The game's rule read on 1 December 2026 (`spec_multijoueur` §3.4, §3.6, §4.3, §6.2, §8.7, §9.1, §9.4) and the protocol's
version 4 (`docs/MULTIPLAYER.md`, "Step 2: the rest"):

- **Fixed Upgrades** (§9.4). The ready message's code (`net_client_ready`, the host's own record in `host_slots`) is
  `apps_net_ready_code`'s: the owned car's installed levels packed in the upgrade file's order (`upgrades_code_pack`), or,
  with the server's Fixed Upgrades (a client: the server's information, known before its track loads; the host: its own
  option), the AIList levels of the class package the installed levels score (`upgrades_net_levels`, through the menus'
  `upgrades_score_class`, the reading of `sub_585940`); a car the career does not own sends zeros. The machine's own car is
  loaded with the same levels (`apps_upgrade_levels`, which `race.c` gives the physics, the race model, the cockpit
  information and the sounds), as the game loads a slot's car from its record; every other machine loads the car with
  the record's code (the remote car's readings, `phys_ai_code_begin`). A record whose code, name, nationality, VEH or
  second name changes is a new car (`client_vehicle`, `sub_530560`). The test word `mpgap` writes, 30 s into each session,
  each car's record code and the code of its car as the machine loaded it ("mpgap upgrades").
- **The rules page's server options** (§3.4). The eleven `APP_SPINBOX_MULTIALLOWEDAID_*` and
  `APP_SPINBOX_MULTIFORCEDRIVINGVIEW` are `settings.c` definitions marked as `Multiplayer.ini`'s (`k_mp_file`): read
  through `net_option` and written by `net_option_set` (`settings_on_mp_file`), which sets the key's line in the
  profile's `Multiplayer.ini` between its quotes, its comment and the other lines kept (a key the file lacks added at the
  end of its server section); each arrow steps by one with a wrap, the texts the game's (`sub_4DD640`). The host applies
  its own information as a client does (`net_host_start`: `cap_aids`, `race_net_rules`), and every machine applies
  Forced Driving View (`race_cameras.c` `forced_view_frame` each frame and `apply_starting_view` at getting in, with the game's
  message "Forced Driving View: ...") and Must Be Stopped (`race_exit_request`: "Vehicle must be stopped before exiting in
  multiplayer" above 2.5 m/s).
- **Edit Grid** (§3.6). `MP HOST MODIFY QUALIFICATION ORDER`'s panes are `apps.c`'s lists `LIST_QUAL_LEFT` and
  `LIST_QUAL_RIGHT` (`g_qual`): its entry, active in the warm-up only, fills the left pane with every car in its slot's
  order (`qual_fill`); a double click (two clicks on a row within 500 ms) moves the driver to the other pane's end
  (`qual_move`); Accept, active once the left pane is empty, sets the race's grid in the right pane's order
  (`race_grid_set`) and the server's warning for a later joiner (`net_grid_edited`). The grid then travels as before.
- **The penalty mass** (§4.3). `/setmass <car> <kg>` (0 to 255) makes the event `MASS` for every machine (`mass_apply`),
  which gives the car its penalty mass (`Car.ballast`): the player's car in its tank with the aids' weight penalties
  (`aid_penalty`, which starts from it: the game's tank step, `sub_572E80`), the AI's copy of the player's car and every
  field car in their mass (`ai_set_ballast`, `ai_player_ballast`; the AI's mass follows its fuel at each tick in the port,
  the penalty with it), their contacts' mass with it (`coll_mass`); the message "<kg> kg penalty mass applied to <name>"
  and the results' `<PenaltyMass>`. A new session's cars take it again (`mass_watch`). Off line the mass is 0 and every
  sum it enters is the same to the bit.
- **Passengers and hot swaps** (§6.2). Passenger Select (the command, read at the monitor: `race_monitor_commands`) on a
  spectator's machine rides the car the cameras follow (`net_passenger_select`: "Passengers Disallowed", "<driver> has
  refused you as a passenger." for an AI car, "Vehicle File Missing"), the view in its cockpit (`race_net_ride`); the
  server (`host_ride`) tells the driver "<name> is now riding with you." and sends the car's record with its co-drivers
  (`NetVehicle.co_name`); the same car again stops the ride. Driver Hot Swap in the car (`net_hotswap`; offline, or
  without `Allow Hotswaps`, "HotSwapping Disallowed") gives the car to its first co-driver after `Driver Hotswap Delay`:
  `SWAPAT` to him through the server, "You Lose Control In: n seconds" and "You Gain Control In: n seconds"
  (`race_net_countdown`); at the time the driver's machine sends, with `Driver Swap Setups`, its garage's settings in
  parts (`SETUP`), then the car's state (`SWAP`: the record of the replay, gear, fuel, laps), leaves the car without
  retiring (`race_net_hand_car`) and rides it; the server gives the slot to the co-driver (its node, its name: `host_swap`,
  the shown car's driver `ai_net_driver`, the results' drivers and changes); the co-driver's machine applies the setup
  but its steering lock and brake pressure, drops its shown car of the slot and takes the car with its own
  (`race_net_take_car`: got in, placed where it was left, its fuel and laps; "GO!") and drives the slot from then on. The
  port's limits of this part: the host's own car (its slot 0) is not handed over (lifted by step 5: "Multiplayer: the two
  machines' return and the host's own car"); the car was taken at rest where it was left and the co-driver had to have
  loaded the slot's own car (both lifted by the last points of step 2, below). A
  client without a car of its own (a spectator, a passenger) lists none in its results (`net_spectating`).
- **Spectators** get every car's record at their join (`host_ready`): the first part sent them the cars' states without
  the records, so they showed no car.
- **The safety car's name on a client**: below, "How the rest of step 2 was tried".

### How the rest of step 2 was tried (1 December 2026)

Two and three `rfpc` on one PC through the loopback (127.0.0.1 only; no firewall box appeared), SRGrandPrix05's Hammer
(the owned `RFACTOR_20.veh`) on Brianza_JR, the host with two or three AI cars, the client's career with installed
upgrades (Exhaust 3, Engine Tuning 2, Weight Reduction, Tires, Brakes and Spoiler 1), the host's Fixed Upgrades on; the
logs' lines and the pictures are kept outside the repository (the maintainers' `captures/multiplayer/step2d`).

- **Fixed Upgrades**: the client's installed levels scored the HammerGT package; its ready code 556519cb 01000000 and its
  car loaded with the package's levels on its own machine (243.9 kW, 1525 kg against the base car's 158.4 kW, 1600 kg);
  every machine's "mpgap upgrades" lines give each car's record code and loaded code the same (the client's 556519cb
  01000000 on the host, the client and a spectator), and the results' `<UpgradeCode>` the same on the three machines.
  The host's own record took the package its levels score (Hammer6, its code 0).
- **The rules page** (in a window, `mpcreatetest mprules`): the twelve spinners stepped, their texts the game's ("Allowed"
  to "Medium Allowed", "Up or Down Only", "Nose, Cockpit"...), each value written in `Multiplayer.ini` between its quotes,
  its comment kept; the server then opened capping its own aids and with Forced Driving View 2 (pictures of the page
  before and after).
- **Edit Grid**: in the warm-up, every car moved from the left pane's end to the right one, then Accept: the qualifying
  order Client, Alex Fieldstone, Alan Wood, James Fritz, Host enacted, the race's grid sent "4 3 2 1 0" and the client put
  on place 1 ("Set slot 4 to place 1").
- **The penalty mass**: `/setmass Client 150` in a practice: the client's car (HammerGT, 1525 kg, 40 l, driven by the AI)
  had its largest full-throttle acceleration fall from 4.32 to 3.92 m/s2 at 25-30 m/s and from 2.50 to 2.25 m/s2 at
  40-45 m/s (x0.907 and x0.901; the masses' ratio 1555 / 1705 = 0.912; the other bands x0.935 to x0.967, a gear change
  inside them), on its own machine; the host's shown car and a spectator's took the 150 kg, the message on every
  machine ("150.0 kg penalty mass applied to Client"), `<PenaltyMass>` in every machine's results; a new session's cars
  took it again.
- **Passengers and the hot swap** (a host, a client driving, a second client as a spectator): the spectator's Passenger
  Select on the client's car at 45 s ("You are now riding with: Client"; "Client2 is now riding with you." on the
  driver, "Client2 rides the car of Client" on the server); the driver's Driver Hot Swap at 90 s, the time 93 s to the
  co-driver, the setup in parts and the state at 93 s; the server gave slot 2 to Client2 ("Client2 took over Client's
  car", one driver change), Client2's machine took the car ("GO!" at 93.03 s) and drove the slot from then on, Client
  riding it. A weekend run to the qualifying with the same three machines (the co-driver of the same package, HammerGT): the swap
  at 53 s of the practice, the setup passed (83 settings), the co-driver's AI then driving the car; in the qualifying's
  results the car under "Client2" with the code 556519cb 01000000 on the three machines, the old driver (now a passenger)
  listing no car of his own. A co-driver of another code is refused by the server ("HotSwapping Disallowed", the
  countdown stopped): before that rule a first run gave the co-driver's car its own levels.
- **The safety car's name on a client**: a weekend in two windows, `/throwyellow 2` in the race: the client's safety car a
  rival there as on the host at every second of the caution ("mpgap sclabel", 168 seconds on each); its name drawn over
  it on the client within 175 m (the picture at 97 s, 25 m behind it), as on the host. The step2c picture's missing name
  was the game's rule: three cars nearer than the safety car took the three labels the game draws. Mended on the way:
  the label no longer depends on Safety Car Collidable, and on the network the labels follow Display Vehicle Labels'
  multiplayer bit.
- **Through the simulator** (`tools/netsim.py`, 300 ms of round trip, 10 % of losses each way, the first client through it,
  the second direct; the whole weekend with three AI cars, the penalty mass, Edit Grid and the safety car): the gaps of
  the race (`tools/netgap.py --session Race --skip 10`, 13,000 instants a car): the client through the simulator shown on
  the host 0.35 m on average (95 % 0.76 m), the host's cars on that client 0.08 to 0.14 m, the direct client's car on the
  host 0.05 m, the host's cars on it 0.03 to 0.04 m; as the earlier parts' figures. The simulator dropped 741 of 7,415
  datagrams up and 986 of 9,644 down.
- **Fuzzing** (`tools/netfuzz`): the self-test (the penalty mass, a ride, a swap's time and state, a setup's part written,
  read back and cut at each byte; a ride of slot 200, a swap in gear 50 and a setup's part past its total refused), then
  900 s (seed 20261201). The first run found a fault (a vehicle record's co-drivers read past the third when their count
  was out of its bounds): fixed in the reader, the same seed then passed, 598 million inputs over every reader, no fault.
- **Offline unchanged**: the penalty mass is 0 off line and every sum it enters is the same to the bit; the harness's 32 outputs identical in float and on the PC, the walls -222.82 and -222.27; the smoke's `sim`
  lines `f7f077e0a266` at 0 and 2 workers, as the reference; the rain smoke `701f7709247f`, as `main`'s `rfpc.exe`;
  `simscan`: `phys_ai_ahead` reaches no write (the car's own penalty mass is a field of the car it is given).

### The last points of step 2: the swap in motion, at a stop and to another car, the labels, the laps (1 December 2026)

The game's rule read on 1 December 2026 (`spec_multijoueur` §2, §6.2, §11.4) and the protocol's version 5
(`docs/MULTIPLAYER.md`, "Step 2: the last points"):

- **The hot swap in motion** (§6.2, "The swap's state", "The take-over in motion"). At the swap's time the driver's
  machine sends `SWAP` with the car's inner state as the game packs it (`phys_inner_get` into `NetInner`,
  `net_inner_pack`: the 120 bytes of `sub_56B270` with their quantisation) and its scoring (`race_net_score_get`), leaves
  the car (`race_net_hand_car`) and shows it at once as a remote car from its last state (`shown_from_own`: a field car,
  its netcar state seeded with the own car's last sample, the passenger's view in it). The co-driver's machine takes the
  car where it shows it at the session's clock (`remote_pose`, else its latest state extrapolated): `race_net_take_car`
  gets in, then `phys_take_moving` poses the full model there with the shown velocity (`pose_moving`, the game's
  `sub_5780E0`: every body that velocity and no spin, the wheels rolling, the gear from the speed) and puts the inner
  state back (`inner_put`, `sub_572CE0`: the bytes, the bends again by `sub_5728A0`'s rule, the tyres' zones, carcass and
  tread with the pressure that follows, the discs, the fuel, the aero damage, the engine's life). Every other machine
  keeps the car: a record whose new participant is one of the car's co-drivers is a driver change (`client_vehicle`),
  not a new car. The server's relay ranks a passenger's cars from the car it rides (`relay`): before, a spectator's cars
  came in the slots' order and, on an ISDN budget, the last never fitted, so a co-driver had not the car he rode.
- **The swap at a pit stop** (§6.2, "At a pit stop"). On the network the car's drivers are its record's
  (`race_net_drivers`: the participant, then the passengers riding it), which the pit menu's DRIVER line offers; a stop
  on one of them keeps the driver's time in the service but makes no local change (`service_time`: `g_net_pit_driver`),
  and its swap is asked at the release and half a second (`race_net_pit_swap`, net_swap.c `pit_swap_watch`: `SWAPAT` with
  the pit flag), then runs as the command's, the car standing in its stall; the server takes it without `Allow
  Hotswaps`.
- **A co-driver who chose another car** (§6.2, "What the co-driver needs"). The server lets the swap go ("his machine
  loads the slot's car"); at `SWAPAT` the co-driver's machine loads the slot's car as its own (`race_net_vehicle`: its VEH
  among the installed vehicles by its file name, `apps_net_vehicle_path`; its record's upgrade code for every reading,
  `phys_set_upgrade_code`; the sounds, the race model with its cockpit, the physics, the steering, the pieces, the
  cameras, the head, the pit group; the car in its garage), so the setup passed with `Driver Swap Setups` fits it.
- **Display Laggy Labels, Show Seating, Delay Vehicle Graphics** (§2, §11.4). A remote car's label ends with its latency
  " [n]" ms and, with the labels off and `Display Laggy Labels` on, the laggy remote cars alone are labelled, with
  `NetProblem.bmp` after the text faded over each second (`race_labels`, `net_car_latency`: the port's latency, the
  springs' own, against the server's `Collision Fade Thresh`; hud.c `labels_draw`). The game takes that picture from the
  interface's `uifont.mas` (`sub_4B7B40`); no archive of this installation holds it, so here neither the game nor the
  port draws the mark (the log says "hud: NetProblem.bmp found nowhere"), the label alone. `Show Seating` draws the
  seats of the car shown and "STATUS: " with the machine's role (`race_seating`, `net_seating`, hud.c `seating_draw`);
  the installation's `FTINGAME01` has 120 glyphs (codes 32 to 151, logged as "hud: FTINGAME01"), so its character 248,
  the seat, is not drawn here. `Delay Vehicle Graphics`: `race_net_temp_body` loads
  `<VehiclesDir>MultiplayerVehicle.SCN` as a body once a track (spin.c takes a scene file as its own GEN); a remote car
  added while the machine's player drives outside a race is drawn with it (`ai_net_temp_body`: `ai_body` gives it to the
  drawing, the effects, the sounds and the crews) until the player is back at the monitor or a session starts
  (`delayed_graphics_load`). The port still reads the car's own model at its join (its physics takes the wheels and the
  pieces from it), so the load's pause is not spared.
- **The laps after a swap** (§6.2, "The car's laps after a swap"). The old driver's machine gives the field car that
  shows the car the player's scoring (`ai_net_score_set`) and the player's results' laps (`race_net_results_take`,
  `results_car_take`); the co-driver's machine makes its player's results' entry, takes the field car's laps into it and
  the driver's scoring from `SWAP` (`race_net_score_set`). A car loaded during a session gets its record's laps and best
  lap, and every car the network adds goes through `race_add_ai` (its results' entry). The names of a car's drivers in
  each machine's results are its record's, the participant at the wheel first, then its co-drivers (net.c
  `results_names_watch`, given again whenever the entry holds others: `results_drivers_same`); until a fix of the same
  day the old driver's machine, after a hand-back, kept in the entry it gave the field car the player's names, its own
  first, and at the next session the VEH's driver.
- **A spectator's standings** (§6.1: a spectator has no slot). A client without a car of its own (a spectator, a
  passenger) has no row in its standings (`race_standings`), as it has none in its results; until 1 December 2026 its
  monitor listed its chosen car last, without a lap.

### How the last points of step 2 were tried (1 December 2026)

Three `rfpc` on one PC through the loopback (127.0.0.1 only; no firewall box appeared): a host with two AI cars, a driving
client and a spectator who rides it, OWChallenge06 on Brianza_JR; the clients' cars driven by the test word `mppilot`
(the player's own commands along the line, so that the car stays under the player's control as a hot swap needs), the
swap asked by `mpswap=T,V` above V km/h, the stop's swap by `mppitswap=T`; the logs' lines and the pictures kept
outside the repository (the maintainers' `captures/multiplayer/step2e`).

- **In motion**: the driver left the car at 168.3 km/h; the co-driver's machine took it 1.27 m away (its shown state at
  its clock) at 168.4 km/h in fourth gear and drove on; the host's shown car moved no more than 0.005 m beyond its speed
  from one tick to the next across the swap, 0.022 m from the driving machine's car on average (0.24 m at most), the old
  driver's shown car after the hand-over 0.037 m (0.40 m at most). At 93.6 km/h the same (0.015 m, 0.045 m).
- **At a stop** (the host's `Allow Hotswaps` 0): the service from 78.97 s to 95.66 s with "DRIVER: 12 sec", the swap at
  96.16 s, the co-driver taking the car standing in its stall.
- **Another car**: the co-driver had chosen a Formula ISI; his machine loaded the slot's rF3 (rF321.veh, its code) at the
  swap's time and took it with the driver's setup (83 settings).
- **The labels**: the host driving when the client joined drew the client's car as the temporary vehicle until it went
  back to its monitor ("1 car(s) shown with their own graphics now"); "STATUS: Driver" at the top left.
- **The laps**: in a qualifying, the car swapped after two laps (best 61.501 s) and driven two more by the co-driver is
  listed once on the three machines with 4 laps, the same times (61.5008, 66.0226, 65.3454) and the same best.
- **A weekend through the simulator** (`tools/netsim.py` between the driving client and the host: 300 ms more on the
  round trip, 30 ms of jitter, 10 % of the datagrams lost; the spectator direct): in the practice a hot swap at 168.4
  km/h (the co-driver took the car at 78.135 s, 5.59 m along its path from where the driver left it; the host's shown
  car moved no more than 0.100 m beyond its speed from one tick to the next across the swap, 0.180 m from the driving
  machine's car on average, 1.12 m at most; the old driver's shown car 0.49 m on average) and a stop's swap back at
  197.4 s with "Allow Hotswaps" ignored; then the qualifying, the warm-up and a race of 3 laps under the host: the
  race's classification the same on the three machines (2:39.359, +0.110 s, +28.853 s, the host three laps down), the
  qualifying's and the warm-up's laps, times and best laps the same in the three machines' results. The swapped car's
  gap in the race through the simulator: 0.454 m on average on the host (95 % under 0.98 m), 0.410 m on the spectator.
- **The names after a hand-back** (the fix above): a hot swap at 168.3 km/h then a stop's swap back; the practice's and
  the qualifying's results name the car after its participant with its two driver changes on the three machines.
- **The laggy labels**: a client behind the simulator with 1.8 s more on the round trip (its latency about 0.91 s, the
  server's `Collision Fade Thresh` 0.7 s), the host's car standing on the grid: the labels off, the laggy cars alone
  labelled with their latency ("Klause Goble [908]", "Host [911]"); the labels on, "STATUS: Driver" at the top left; the
  host's cars that joined while the client drove shown as the temporary vehicle. A spectator's monitor without a row
  of its own.

## Multiplayer (step 3)

Step 3 of `docs/MULTIPLAYER.md` (the mods downloaded when joining, the passwords); its first point corrects two defects
of step 2 seen at its end.

### Two defects of step 2 corrected (1 December 2026, `spec_multijoueur` §8.6)

- **A car's status outside a race differed between the machines** (the host's AI and its own car "Finished Normally" on
  the host, "None" on the clients). The port's host simulated the rest of a qualifying (Run Qualify) when it went to the
  next session, which gives status 1 to every car still running (`sub_46CC50`); the clients do not simulate a remote
  car. The game's server does not either: its next session goes straight to the session's change (`sub_4C21D0` ->
  `sub_529880` -> `sub_4647E0`); only the single-player monitor's buttons simulate a session's rest. Now no machine
  simulates in multiplayer (`race_results.c` `race_next_session`), and a car is finished outside a race by its crossing's own
  time against the session's end (`sub_46A5C0`'s second float, `ai_field.c` `session_done_test`), not the tick's clock, so a
  crossing received late is judged as on its machine.
- **A client that joined during a qualifying counted the laps differently**: the host's own car's vehicle record carried
  no laps (`net.c` `vehicle_of`: only the AI's had theirs), a lap whose start the joiner had not seen was untimed there
  (the lap opened from its machine's time into the lap in a race only: now in every session, as `sub_46A5C0` takes the
  lap's time from the event), its results' list numbered the laps from its join (now the laps before it come first
  without a time: `results_lap_pad`), and its order stayed its own until the next change of the server's standings (now
  sent to a joiner at its join).

### A server of another version in the list (1 December 2026, `spec_multijoueur` §3.2)

The game lists every server whose game is rFactor, whatever its version, and refuses its join ("Incompatible game
versions."). The port's list dropped an answer of another protocol's version without a word (its header read -2). Now
only that answer's header is read (its version: the payload's layout is another one's): the server is listed as
"Protocol N (this one M)" at its query port's address + 100, LOAD GAME gets the server's own refusal, and the log says
`net: list: 127.0.0.1:38297 answers with protocol 5 (this one 6): listed, its join will be refused (Incompatible game
versions.)`; a server answers a list's query of another version with its information too (logged once a second at
most). A version before this change ignores a newer list's query: both sides need this change. Tried on the loopback
between protocol 5 and 6, both ways: each listed the other and got "Incompatible game versions." at its join.
(4 December 2026: listed by its own name, series, circuit and players, without any mark, from the head of its
information that every version writes alike, `net_read_info_head`; `docs/MULTIPLAYER.md`, "The server list: the name
alone".)

### How the two defects were tried

Three `rfpc` on the loopback (Brianza_JR, the host with three AI cars, sessions of two minutes, a client joining 86 s into
the qualifying): before, the host's qualifying results said "Finished Normally" for its four cars and the clients "None",
the joiner "Host laps 1" against 2 and "Client best -" against 61.907; after, the three machines' results are the same
line for line (laps, best laps, statuses, lap numbers, order). The maintainers' `captures/multiplayer/step3`.

### The passwords (1 December 2026; `game/netauth.c`, `net.c`; protocol 6)

The game asks a server's password on `MULTI CLIENT PASSWORD ENTRY` and sends it in the clear with the join (`spec_multijoueur`
§3.5). The port's choice (`docs/MULTIPLAYER.md`, step 3): the password never travels and the server does not keep it.

- **The creation page's fields** are Multiplayer.ini's `Default Game Name`, `Join Password` and `MOTD`, as the game
  registers them (`sub_447130`): shown from the file when the page opens, written to it when the server opens (`main.c`,
  `net_server_texts_set`; the password's line is logged without its value). The running server keeps only its
  password's key: Argon2id (12 MiB, 3 passes, one lane: the OWASP Password Storage Cheat Sheet's minimum) of the
  password with a salt drawn at each opening, made in 14 ms on this PC; the clear password is wiped from its memory and
  never read again while it runs.
- **The channel**: `HELLO` carries the client's X25519 public key, made for that join; `CHALLENGE` the server's, made
  from the cookie and the client's key under the server's own secret (nothing is kept for an address before its `JOIN`,
  as before), its salt and whether it asks a password. Both sides hash the X25519 secret with both keys and both nonces
  (BLAKE2b) into the join's key. The client's proof is an HMAC-SHA-512 of the cookie (the server's nonce), its nonce and
  both public keys, keyed by the Argon2id key of the typed password and the server's salt; `JOIN` carries it sealed with
  XChaCha20-Poly1305 under the join's key (the cookie and the nonce as its additional data). The server opens it, makes
  the same HMAC with its own key and compares them in constant time. A low-order public key (an all-zero X25519 secret)
  is refused. The typed password is wiped once the join is accepted.
- **Three failures, then a growing wait**: from an address (its IP), the third bad proof makes its next join wait 10 s,
  each further one twice as long (15 min at most); a join while it waits is answered "Bad password." without being
  checked, a success or an hour without a try forgets the failures. Every refusal is the game's "Bad password.".
- **The library**: Monocypher 4.0.3 (`game/third_party/monocypher`, BSD-2-Clause or CC0-1.0, its release's SHA-512
  checked; `THIRD_PARTY_NOTICES.md`): small portable C99, no allocation, audited (Cure53, 2020), the same on the PC, the
  Vita and Android. Nothing of the cryptography is the port's: `netauth.c` only puts its functions together.
  `tools/netfuzz`'s self-test checks them against their published vectors (X25519: RFC 7748 §6.1, Argon2id: RFC 9106
  §5.3, HMAC-SHA-512: RFC 4231 test case 2) and the sealed proof (opened, then refused once a bit changes).
- **What it does not do**: the channel is not authenticated by a server key (step 5's administrators by a key bring
  one): a machine in the middle of the line could take the place of the server and get the material of an offline guess,
  which Argon2id makes costly; a listener on the line gets nothing.

**Tried** on the loopback (a host whose `Join Password` is "secret", six joins from 127.0.0.1): three wrong passwords,
"Bad password." each, the third making the next join wait 10 s; the right password 5 s later refused unchecked ("while
it waits (5 s left)"); the right password after the wait accepted; a join without a password ("the server asks a
password and none was typed") refused, its failures counted from one again after the success. The maintainers'
`captures/multiplayer/step3`.

### The downloads (1 December 2026; `game/netdl.c`, `net.c`, `modfs.c`, `apps.c`, `main.c`; protocol 7)

The game downloads a file a client lacks when the server's `Enable Autodownloads` and the client's `Request Autodownloads`
are both on, one file at a time, only of its listed types under the vehicles' and locations' folders, silently, without
a sum and into the game's folders (`spec_multijoueur` §14). The port keeps the two options and the folders, and its
choices (`docs/MULTIPLAYER.md`, step 3) make the rest safe:

- **On by default: the port choice `~Mod Downloads`** (the author's wish of 1 December 2026, "the Autodownloads must
  always be on by default"; PC and Vita 1; the launcher's Mods page, "Multiplayer", "Mod downloads"): with it, a server
  offers its files and a client asks for them whatever its `Multiplayer.ini` says (the game's two keys, both 0 by default:
  a file copied from the player's rFactor, or written by the rules page, needs no change), `net.c`
  `net_downloads_served` and `downloads_asked`; the server's information carries its bit as before. The box still asks
  the player at each join, with the same allow-list and checks below: never a silent download. At 0 the game's rule: both
  keys needed. The creation page's notice follows it ("Its players cannot download its files: Mod downloads is off").
- **The offer** (`FILES`, a new message type with its kinds, every field bounded in `netproto.c` and fuzzed): once a join
  is accepted (after its password: nothing is offered before it), the server sends its items: its series' rFm, its
  track (its GDB) and the field's cars (each VEH), with each item's file count and size. A client whose `Request
  Autodownloads` is on asks the manifests of the items whose key file it lacks (the rFm by its name, the track and the
  cars by the catalogue's names, `apps_net_track_known`, `apps_net_vehicle_known`); with it off, nothing is asked and the
  join goes on as before (the track missing: "Cannot find the current track").
- **An item's files** (`netdl_host.c` `item_walk`): the key file's folder and everything below it, the files of each folder
  above it up to the game's vehicles' or locations' folder (a mod's shared files, not its other subfolders), and the MAS
  files its GEN or SCN files name (`MASFile=`, found from their `SearchPath=` folders); an rFm: its file alone. The
  server hashes an item's files (SHA-256) when a client first asks it (Barcelona_GP's 11 files, 27.9 MiB: 71 ms) and keeps
  the manifest for the session.
- **The manifest** gives each file's path relative to the game's folder, its size and its SHA-256, and the mod's credit
  from its own files (the author's answer of 1 December 2026): the rFm's `Mod Name`, `Mod Version` and `Mod Url`, or the
  lines of a text file named for it (readme, credits, authors, licence, info) that give a credit, and the first address
  as its source. The client checks every entry (below) and refuses the whole item at the first one off the rules.
- **The box** (`main_mp.c` `dlbox_draw`, `dlbox_input`; the port's texts): once every manifest asked is here, the files this
  machine lacks (a file another item brings is counted once: a car's shared files), each item with its size, files,
  authors and source, the total and the free space, the server's name and address; **Download** or **Refuse** (the mouse,
  Start, Circle). Never a download without it. Without the free space (the archive, the largest file's temporary copy and
  64 MiB to spare) or outside the port's own folder (the player's installation), the box only says so and has **Close**.
- **The transfer**: one file at a time (FileTransfer.cpp's rule), asked by its index in the manifest (the client never
  names a path the server opens); the server sends its chunks of 1 KiB on the session's reliable layer within the
  client's budget (`spec_multijoueur` §10.3) after the session's own messages of that frame, and only while the peer's
  reliable window keeps half its room. The client writes each chunk at its offset (any other is ignored), its SHA-256
  and CRC-32 made as it comes; a file is kept only when its SHA-256 is the manifest's ("FILE_TRANSFER: Finished recieving
  ... (SHA-256 checked)"), else the item is refused and its files deleted (a file not finished is deleted too, as the
  game does).
- **Kept as the port's archives**: each item as one zip of stored members in `<game>/Mods` (`<name> (downloaded).zip`,
  the members at their paths under the game's folder), written as `.part` and named once complete, and only in a folder
  that is the port's own (`plat_own_root` is the game's folder: an Open-rFactor copy, the Vita's folder), never the
  player's own installation; the temporary files in `Mods/Downloading`, removed after. Then, as the game reloads its lists
  after a transfer, the archives are mounted again (`modfs_remount`: the index made again under a lock every reader on
  any thread now takes while it uses the index, made at the first mount) and the series and the catalogue read again
  (`apps_net_lists_reload`); the join then goes on with the server's series and track.
- **The creation page** says what opening a server means: its players may download everything it runs (the series, the
  track, the cars of the field), with `Enable Autodownloads` on.

**The rules a downloaded file follows** (`netdl_path_check`, `netdl_type_limit`; the client applies them to every entry,
the server to every file it offers):
- the path: relative, `/` or `\` between its parts, printable ASCII only, none of `<>"|?*`, no `:` (a drive, an
  alternate stream), no empty, `.` or `..` part, no part ending with a dot or a space, no reserved name of Windows (CON,
  PRN, AUX, NUL, COM1-9, LPT1-9, with any extension), at most 160 bytes, and under `GameData/Vehicles/`,
  `GameData/Locations/` (the game's two folders), `rFm/` (the series' file) or `ReplayFridge/` (the server's replay);
- the type, on the allow-list: the game's own (VCR, DDS, TBC, PM, TGA, VEH, HDV, GEN, SFX, MAS, INI, JPG, BMP, SCN, AIW,
  GDB, CAM) and the files a mod carries that the port reads (GMT, WAV, MP3, RFM, HLSL, FX, TDF, SVM, RCD) and its authors'
  text (TXT); never an executable, a library, a script or a plugin;
- the size, within its type's limit and its source: a MAS, a WAV, an MP3 or a replay 4 GiB less one byte (their formats'
  32-bit sizes), any other file 80 MiB (`fsutil.c` `read_file` reads no larger file: it would not be read anyway); no limit
  per server (the author's answer of 1 December 2026), the free space checked first.

The server names each of its files by its plain path before the check (`netdl_host.c` `rel_of`, `fsutil.c`
`path_tidy`: `/` between the parts, no empty or `.` part, a `..` taking back the part before it, as the game resolves a
path, `fsutil.c` `resolve_from`). A GEN's `SearchPath=<VEHDIR>\Rhez\2005Rhez\` before `MASFile=Rhez.mas` (the game's own
Rhez) made the candidate `GameData/Vehicles//Rhez/2005Rhez//Rhez.mas`; until 18 December 2026 the check refused its
empty parts, the item held a file it could not send and every client refused the join: the dedicated server on its
default series, `SRGrandPrix05`, took no player (`docs/MULTIPLAYER.md`, "The server's list: plain paths"). The check
itself is unchanged.

### The readers of a downloaded file, fuzzed (1 December 2026; `tools/filefuzz`)

A downloaded mod is read only through the readers that read an installed one; each of them now has a fuzz target
(`tools/filefuzz/filefuzz.c`, built by `tools/filefuzz/build.py`: zig cc with UndefinedBehaviorSanitizer and every input at
the end of a page whose next page is unreadable, or libFuzzer with AddressSanitizer under clang on Linux): the MAS
archive from memory, the GMT mesh and its decryption, the DDS, TGA, BMP, JPEG and PNG textures, the WAV sound, the SFX
and the sound scripts (INI-type), the shaders' assembly turned into HLSL. Its seeds are small files it writes, or the
player's own files given on its command line (never in the repository: a MAS's first GMT, DDS and TGA members are taken
as seeds too). It found four faults, fixed: a JPEG's 16-bit quantisation table cut at the file's end was read past it,
and a frame header or a restart interval shorter than its fields (`jpeg.c`); a JPEG's malformed Huffman size shifted an
integer past its width (`bits`, `extend`); a BMP's height of -2^31 negated (`image.c`); a WAV's 8-bit sample shifted
while negative (`sndfmt.c`, now a product: the same values). A valid file reads as before. Then 300 s from the game's
own files (about 630,000 inputs, every reader but PNG accepting some) and 300 s from the written seeds: no fault. The
SCN, AIW, HLSL and cockpit readers needed more of the port linked: targets since the same day ("The readers of a track,
a cockpit and a shader, fuzzed").

## The Internet list (step 4)

Step 4 of `docs/MULTIPLAYER.md`: the server list fills by itself from the Internet. The author's words of 1 December
2026, after a race with a friend who had to type an address: "avoid typing an IP, the list must fill by itself". The
game's Internet list came from ISI's matchmaker (`match.rfactor.net`, `spec_multijoueur` §16), closed. The port first
found its servers in BitTorrent's DHT (its own node, 1 to 13 December 2026); a list server of the project's own has
taken its place, since an antivirus takes the DHT's nodes for Trojans: "Multiplayer: the list server" (port choice
`~Internet List`, PC and Vita 1). The port asks each server directly, as the game asks its list's servers (§3.2): what a
row shows in the end is what its server answers. The code: `game/net_list.c` (the list), `game/netgate.c` (the player's
router), `game/net_internet.c` (the open servers that introduce a player).

### The list: filling fast (`Concurrent Server Updates`)

- **Opening** (the JOIN tab, Refresh; the game's update of the list's type, `sub_535950`, `Multiplayer Enum Type`: 1
  the Internet, the game's default, 0 the LAN alone): the LAN search, the favourites, the servers already seen and the
  list server, all at once (`net_list_refresh`). The game refreshes at the page's activation only with the LAN type and
  `Gamelist AutoRefresh (LAN)` (`sub_4DE380`); the port's Internet list fills by itself at the page's activation too.
- **The queries**: every address (the list server's, a favourite, a server seen, one typed) goes to one queue asked
  `Concurrent Server Updates` at a time (400 by default; more when three times the declared download rate exceeds it,
  65535 at most, the game's `sub_538AC0`), each asked again after a second, three times; a server's ping is measured
  from its own query. The list keeps the query address it answered from, the session port it gives, and where its
  address came from (the log: "from the list server", "from the servers already seen"...).
- **The first server shown** is logged with its delay and its source ("net: list: the first server shown 3 ms after the
  list opened (its address from ...)").
- **The servers seen** (`servers_seen.txt` in the port's folder, `plat_port_dir`: `run/` on the PC): the query addresses
  of the servers that answered, 128 at most, one forgotten after 10 list openings without an answer; read back bounded
  (64 KiB, lines of 200 bytes, an address and nothing else).

### The list: sorts, Stop, status, the platforms, other versions (`spec_multijoueur` §3.2)

- **The sorts**: GAME NAME, PING, CIRCUIT, PLAYERS, RACE SERIES (`Game List Sort Method` 0, 1, 2, 3, 4, kept in
  `Multiplayer.ini`), the game's rule (`sub_535BD0`): a click on the column already sorted turns its order round, a click
  on another sorts it in its first order; the list sorted again when its update is over (the game when its update
  completes). Which order the matchmaker's plugin took first is not in the executable: the port's first is A to Z, the
  lowest ping and the most players first. A row picked before a new sort is let go.
- **Stop** (`sub_4DE470`) ends the update where it is: the queue emptied, the lookups' answers no more listed.
- **The status line** (`sub_4DDBE0`'s texts): "Searching..." while the update runs without a server yet, "No Games
  Available" once it is over without any, else the count.
- **The platforms** a server accepts (`~Accept Platforms`, the creation page's boxes PC, PS Vita, Android, all ticked by
  default; the server information's bits): a filter, not a security (`docs/MULTIPLAYER.md`, "The decisions"): a list
  shows only the servers that take its own machine, a server refuses another's join ("This server does not take this
  platform.", the protocol's refusal 7).
- **Another version** (another protocol, or another network identity) shows its version after its name ("[protocol 7]",
  "[unofficial build]"); its join is refused as the game's.
- **REFRESH LIST TYPE** (`MPSETTINGS`) is `Multiplayer Enum Type`'s spinner ("LAN", "Internet").

### Home routers: the router's ports (`netgate.c`, `~Router Port`)

The creation page has the port's box "Open this server's ports on my router (UPnP, NAT-PMP or PCP)" (`~Router Port`,
ticked by default, kept in the profile's `rfvita_options.ini`; the author's decision of 1 December 2026), and the line
that says what it does ("The router is asked to forward UDP 34397 and 34297 to this PC, then given them back when the
server ends"; the box unticked: "Forward UDP 34397 and 34297 to this PC on your router by hand"). A server with the box
asks its **default gateway and no other machine** (`plat_net_gateway`: the routing table's route, nothing sent; this
machine's address on it), at once by PCP (RFC 6887, a MAP request) and NAT-PMP (RFC 6886: a router that answers PCP with
NAT-PMP's version is asked again in NAT-PMP) on its port 5351, and by UPnP IGD beside them (SSDP's M-SEARCH sent to the
gateway's own address on port 1900, never to the LAN's group; its device's description fetched over HTTP; its
`WANIPConnection` or `WANPPPConnection` service asked `AddPortMapping` for each UDP port, then `GetExternalIPAddress`),
whichever opens both ports first: a lease of an hour, renewed every half hour, given back at the server's end
(`DeletePortMapping`, a lifetime of 0). An answer from another address, a description or a control address that is not
the gateway's are refused; every reader is bounded (64 KiB, chunked bodies put back together within it, a fixed number of
services) and fuzzed. A router that only grants permanent leases (UPnP's error 725) is asked again with 0; a refusal is
logged with its code (718: another machine holds the port). A router whose own public address is private or shared
(10/8, 172.16/12, 192.168/16, 100.64/10: another router or the provider's NAT in front) is said: its ports are open on it,
not on the Internet.

### The Hosting Test, made by the list server

The game's Hosting Test (`MPSETTINGS`, `APP_BUTTON_TESTFIREWALL`, `sub_529A30`) opened its ports and asked its
matchmaker to connect back: "Your connection should work with rFactor", "Please verify that your firewall is setup
correctly", or "Could not determine the status of your connection". The port asks its list server, as the game did its matchmaker: from a socket of its own (so that the test opens no way
itself) it asks for a probe to its two ports at the address it is seen from; the list server sends them from a third
port, to which this machine never sent anything. Both probes arriving is "should work", the test taken without the
probes "Please verify...", no list server answering "Could not determine...". One test per address every 5 s. A server
runs it at its opening (after its router's answer), the network settings' button any time (the ports opened for the test
only, and the router asked with the box). Without a list server, a server whose router opened its ports is taken at its
router's word.

### UDP hole punching through a port node (introducers)

A server that cannot be reached (its Hosting Test failed) keeps in touch with up to three **introducers**: servers of the
port that can be reached, whose addresses the list server gives it; they go on when the list server stops. From both its
sockets it registers with them every 20 s (a home router keeps a UDP way open about 30 s), which tells them its two
addresses as the Internet sees them. A client whose query to a server goes unanswered asks its introducers known
(`INTRO_ASK`); the introducer that has the server registered tells the server the client's address (`INTRO_PEER`) and
the client the server's (`INTRO_OK`); the server sends empty datagrams towards the client from the socket asked (its
router opens the way back), the client queries again and the server answers. The join does the same from the client's
session socket. An introducer passes addresses only, never traffic; it keeps 64 registrations, each 60 s, gives 50
introductions a second at most, and answers nobody who has not returned its cookie; a server punches only towards an
address one of its own introducers gave. Since 13 December 2026 the list server does the same first ("Multiplayer: the
list server"); the introducers are the last way, tried after 6 s.

**When it fails** (said in the list's last line: "N server(s) found on the Internet could not be reached, not even
through another Open-rFactor PC: their router lets nobody in"):
- a NAT that gives a new port for each destination (symmetric: some mobile networks and carrier-grade NATs): the address
  the list server saw is not the one the client would reach; such a player can join servers that can be reached, not
  host for the Internet. The list server's two ports show it: the host's page and log say so ("Your router changes the
  port for each address: this server cannot be reached from the Internet").

### Security (step 4)

The router: the default gateway only, every answer bounded and fuzzed, its addresses checked against the gateway's; the
`NAT` message bounded (ports 1025 to 65535 for a probe), fuzzed; the introducers send only to the address that asked; no
address outside the loopback in a test run; nothing of it touches the simulation. The list server's part: "Multiplayer:
the list server". The fuzz targets (`tools/netfuzz`): `nat`, the router's SSDP, HTTP, XML, SOAP, NAT-PMP and PCP
readers, the list server's messages and its client.

### How the Internet list was tried (1 December 2026)

On this PC, on 127.0.0.1 only: no UPnP towards the real router (a test run binds every socket to the loopback, and
`net.c` drops any address outside it).
- **The router** (`tools/natsim.py` as the router alone, `mpgateway=127.0.0.1:P`, the Hosting Test `mpreach`): UPnP
  (SSDP, the description in chunks, AddPortMapping, GetExternalIPAddress, DeletePortMapping at the end), PCP, NAT-PMP
  (asked in PCP first, answered in NAT-PMP), a router that refuses (718 / not authorised) and one that does not answer.
- **NATs and hole punching** (`tools/natsim.py`'s NAT: `mpnat=127.0.0.1:P`, an `rfpc` behind it as behind a home router;
  cone or symmetric): an introducer whose router opened its ports; a server behind a NAT without its router (its Hosting
  Test "Please verify that your firewall is setup correctly", registered with the introducer); a client behind another
  NAT is introduced and joins it; a server whose router opens a NAT-PMP mapping joined at its router's public port;
  behind a symmetric NAT the introduction fails and both sides say so.
- **Fuzzing**: 300 s, 166 million inputs over every reader, no fault.
- The list server's trials: "Multiplayer: the list server".

## Multiplayer: the rest of steps 3 and 4

(1 December 2026; `docs/MULTIPLAYER.md`, "Step 3: the rest" and "Step 4: the rest"; protocol 9.) What steps 3 and 4 left:
the vote page's Setup, the server's fixed setups, the server's replay on request, the last readers fuzzed, the router's
public port, where IPv6 stands, and the port's own texts in the game's language. Read again in
a private copy of the executable (`spec_multijoueur` §3.6, §6.3, §14 completed; `spec_garage_moniteur` §3.8, §6.7).

### A test run never reaches the real router

A test host started without `mpgateway=` asked this PC's own default gateway (its PCP answered NO_RESOURCES, its UPnP
refused AddPortMapping with error 501): the loopback-only rule of a test run did not cover the router's client. Now
`netgate_loopback_only` (set with the test words) lets a test run ask only a gateway on the loopback (`tools/natsim.py`),
and without one the router is not asked at all ("router: not asked: a test run asks no router but a test's on the
loopback"); every datagram of `net.c` goes through one sender that drops a destination outside 127.0.0.0/8 in a test
run; a test run resolves no name and takes the loopback's addresses only (the join, the favourites, Add server). Every
run of the work below logged no address outside 127.0.0.1. The program's end (`main.c`'s leave, the test words' end) now
calls `net_shutdown`, which closes the session and waits up to 1.5 s for UPnP's DeletePortMapping (`net_close` alone
started it and never finished it: a server that quit left its router's mappings for their hour).

The SOAP request was read again against WANIPConnection v1 and v2 (its arguments in the services' order, NewRemoteHost
empty, NewInternalClient this machine, a lease of an hour, inside v2's 1 to 604800 s): nothing wrong; 725's retry with a
lease of 0 is v1's only. A SOAP fault's description is logged with its code; PCP's result is logged by its name. The
router's 501 and PCP's NO_RESOURCES are what a box whose public address is shared gives (below).

### The router's public port

A box whose public address is shared with other subscribers forwards only a range of ports, and a router may give
another public port than the one asked. The port now:
- asks PCP again with no preference (a suggested port of 0, RFC 6887 §11.1) after NO_RESOURCES or
  CANNOT_PROVIDE_EXTERNAL, and takes the port it gives;
- asks UPnP IGD v2's `AddAnyPortMapping` when `AddPortMapping` is refused, and takes its `NewReservedPort`;
- reads an `AddPortMapping` that succeeded back from the router's table (`GetSpecificPortMappingEntry`) and does not use
  it when the table does not send that public port to this machine (IGD v1 cannot say which port it gave): "the router's
  UPnP said public UDP N was open, but its table does not send it to this machine", what it may have opened given back; a
  router whose table cannot be read (an action it does not have) is taken at its word for that port;
- gives back the public ports at the server's end, and probes them from another node (the Hosting Test) before they are
  announced: the list gets the public port only once another node reached it.

`tools/natsim.py` has the cases: `--igd 2` (WANIPConnection:2, AddAnyPortMapping, an AddPortMapping it cannot give
refused), `--range LO-HI` (a shared address: 501 Action Failed and PCP's NO_RESOURCES outside the range),
`GetSpecificPortMappingEntry`. Tried on 127.0.0.1: a test host without a gateway (not asked); `--igd 2 --range
40000-40099` (UPnP 501, then AddAnyPortMapping 40000 and 40001; PCP NO_RESOURCES, then 40000 and 40001); `--igd 1`
behind its NAT (the table has no entry: refused and given back); `--igd 2` behind its NAT with
an introducer: AddAnyPortMapping 55838 and 55839, the Hosting Test reached them, the server announced, a client found it
and joined it at 127.0.0.1:55838; a server's quit gave its mappings back.

IPv6 was not built in this part (`plat.h`'s address was IPv4); it is since the same day, on the PC: "Multiplayer: the
connection without setting anything".

### The vote page's Setup

The game's `VOTE_REMOTE_SERVER` **Setup** (`sub_4C2540` code 167, `sub_526750`): the player's garage setup goes to the
server (class 5 subtype 38, its first byte the slot picked in the grid, 255 everybody), which relays it to the node of
every client's car but the sender's, or to the picked one only, and keeps it itself when it is the target or everybody
is; pressed again only 3 s later; "You sent a garage setup.". A receiver with `Keep Received Setups` (0 does not accept,
1 until the next track, 2 until the program's exit, 3 for ever) writes it into its `Settings\Received` folder (the
folder's name through the dictionary: `Reçu` with the French one) as the sender's name followed by the first free `NN` of
01 to 99, and says "<name> sent a garage setup (see Received folder)". The garage's FOLDERS list marks the received
folder with " [n]" (its setup files) and the current track's with "*", as the game draws that list. Keep Received Setups
1 empties the folder when the session is left (`sub_529D70`), 2 at the program's start (`sub_52C180`).

**The port's way** (its protocol is its own). The game sends the garage's notches, and its receiver writes them with the
sender's car's garage (its HDV); the port's receiver has no garage of another machine's car, so the sender's garage
writes the `.svm` and the text travels, its notes blanked (the game sends none). `NET_SVM` (protocol 9): parts of at most
1 KiB on the reliable layer, 8 KiB in all, the whole text's SHA-256 in every part (a setup changed on the way is
refused), one whole setup every 3 s from a client. The text is read by a bounded reader before it is relayed or kept
(`netsvm.c`: only the game's setup lines, sections and keys with their values' forms, 255 bytes a line, 400 lines; one
line off refuses the whole, as the game's "illegal .SVM"), written only under the profile's `Settings` folder, its name
made a file name (`netsvm_file_base`), never run.

### The server's fixed setups

The server with **Fixed Setups**, when it loads a client's car (`sub_5A71A0`), takes the setup its own
`FavoriteAndFixedSetups.gal` assigns to the track and that car's class (`sub_5BC880`, `sub_5BBAD0`) and sends it to the
car's node (`sub_526AE0`: class 5 subtype 39, slot 255), unless the last one sent there was the same; "Failed to send
fixed setup to" otherwise. The client keeps it for the session (forgotten when the session resets, `sub_52C3D0`) and
loads its car's setup again from it. The garage is held to the FreeSettings (`dword_B237B8`) only there: on a server
with Fixed Setups (its own car keeps its `.gal` favourite) and on a client holding the server's fixed setup; "<Fixed
Setup>" is the current setup (`sub_5BAB50`). Off line nothing holds it: the port held the garage whenever the profile's
Fixed Setups was 1, now only as the game.

The port: the server's `.svm` of that entry travels as `NET_SVM`'s fixed setup, its notes blanked, read by `netsvm.c` on
both sides; the client loads it into its garage over its car's factory setup at once and at each arrival on the track,
and its car takes it when it next leaves the garage (a setup given while the car drives waits for its next preparation,
`spec_garage_moniteur` §7.1); the server looks again at each session and sends again only another file. The server's
information carries Fixed Setups (its bit was never set). `ai_field.c`'s Classes reader is `ai_veh_classes`, shared with the
server.

### The server's replay on request

The game's **Request Replay** (`APP_Button_Multiplayer_Request_Replay`, `sub_4C2540` code 166, `sub_522C50`: a client
only) asks the server's file `REPLAYFILE`, the transfer's type 2, which the server turns into its current replay
(`sub_51F720`, `spec_multijoueur` §14). The game's own `VOTE_REMOTE_SERVER` does not place that button (a mod's page
may). The port:
- **the button**: a page that places the game's gizmo has it; the port draws it on `VOTE_REMOTE_SERVER`, below its left
  column, on a client, when the page has none (port choice `~Replay Request Button`, PC 1, Vita 1, hidden in the
  launcher), with the game's own words ("REPLAY", "Request Replay", from its dictionary); pressed again only 3 s later;
- **the file**: the session's replay this server wrote last (`replay_last_file`, the numbered `.Vcr` of `Number Track
  Replays`), offered under `ReplayFridge/<its name>`, opened by the server from that file only;
- **the client**: the download of the join's files (`netdl.c`: the manifest, the box, the file's SHA-256, the VCR type's
  limit), the box listing the replay alone ("The server ... sends its replay"), the file written in the port's own
  replays' folder (`replay_dir`, where the page of the replays lists it), never in the game's, under the server's name of
  it, " (2)" when this machine has one of that name; "The server's replay is in your replays" on the page.

### The readers of a track, a cockpit and a shader, fuzzed

`tools/filefuzz` now fuzzes the readers that need more of the port than their own file: the scene file and the AIW as
`track_scn.c` reads them (`parse_scn`: instances, views, lights, groups, IncludeFile; `parse_aiw`: waypoints, grid, pits),
the AIW as the AI reads it (`ai.c`), the cockpit information (`cockpit.c`) and a mod's HLSL shaders (`hlsl.c`: its
defines' conditionals, globals, registers, inputs, the port's entries). Each is built from the shipped file itself
(`tools/filefuzz/whole_*.c` include it, so its static readers are reached); what the file reaches beyond its readers
(drawing, sounds, simulation) is answered by stubs `build.py` writes at each build from the declarations of `game/*.h`
(a first link names what is missing, each missing function gets a body returning zero, the second link is the run's;
nothing generated is kept). A reader that opens its file by name (the AIW beside the GDB, a shader's VSH and PSH) is
given the input (`stubs.c`). A Windows run says a fault's offset in the program; `FILEFUZZ_FILES_ONLY` runs the files
given alone. The Linux CI (`.github/workflows/build-check.yml`) runs the readers' targets under libFuzzer with
AddressSanitizer and UBSan (120 s) and the standalone UBSan run (60 s), beside the protocol's. Tried: 60 s from the
written seeds (about 727,000 inputs per target) and 120 s, then 600 s, from the game's own Barcelona and Brianza scenes
and AIWs, two cockpit files and a VSH/PSH pair: no fault, nothing to correct. The protocol's new readers (`NET_SVM`'s
parts and their assembly, the setup's text, the SOAP value) are `tools/netfuzz` targets: 60 s, 19.9
million inputs, no fault.

### The port's texts in the game's language

The lines the port adds to the game's multiplayer pages were English whatever the game's language: the creation page's
boxes and their line, the list's last line, the download box with its buttons, the port's messages on the pages' line,
its join refusals, the list's marks of another version. `game/porttext.c` is the port's small dictionary of its own
texts (40) in the game's eight languages: English (UK and USA), French, German, Italian, Spanish, Brazilian Portuguese
and Czech (without its accents, as the game's Czech dictionary writes most of its texts), chosen by the game's own
dictionary file (its name starts with the language: `lang_file`), English for another language; written in UTF-8 and
given in the game's code page (850), as its dictionary's texts are, so the fonts draw the accents and the accented
capitals as the game's do. `port_tr` gives the port's texts and formats (a translation whose printf conversions differ
from the English's is never used); `port_ui_tr` any text a page shows: the game's dictionary's when it has it, else the
port's, so the game's texts stay its own (the join's refusals, the vote page's REPLAY and Request Replay). Port choice
`~Translated Port Texts` (PC 1, Vita 1, hidden in the launcher): 0, the port's texts in English. The themes' drawing
calls `port_ui_tr`.

The test word `porttexts` measures each text in its font against the room of its place in each language (long values
for its conversions): 40 texts, 0 that do not fit, the fullest place 98 % (English). Pictures of the creation page and
of the download box in a window of 1280 × 720: French and German translated; English identical to the previous build's
to the pixel.

### How the rest of steps 3 and 4 was tried (1 December 2026)

On this PC, on 127.0.0.1 only (no address outside it in any log), Brianza_JR, the Academy Racer:
- **The Setup** (a host and two clients): a client's setup relayed to the other client and kept by the host, the host's
  kept by both clients (`Settings/Reçu/Alice01.svm`, `Host01.svm`, 3529 bytes each), removed when each left (Keep
  Received Setups 1).
- **The fixed setup**: a host with Fixed Setups 1 whose `.gal` assigns a setup to Brianza_JR (fuel 7, front wing 2):
  "Fixed.svm sent to Alice", the client "the server's taken"; after the monitor and DRIVE, both machines' `tempGarage.svm`
  hold `FuelSetting=7` and `FWSetting=2` (the client's notes blank).
- **The replay**: a host recording its replays, Next Session, a client's Request Replay in the qualifying: the box,
  "Finished recieving ReplayFridge/Brianza Junior S1 2.Vcr (SHA-256 checked)", kept in the client's own replays.
- **Through `tools/netsim.py`** (a round trip of +300 ms, 10 % of the datagrams lost each way; a host and a client): the
  fixed setup taken, the host's and the client's setups each kept by the other (3521 bytes), the replay requested,
  shown in the box, received (5403 bytes, the same SHA-256 on both machines) and played: a fresh folder holding only
  that file, `studiotest replayscan`, the studio played it to its end (70 s at ×4).
- **Changed on the way** (`tools/netsim.py --alter 1 --alter-kind svm+data`: every setup's part and every file's data
  changed by one bit): the fixed setup, the host's and the client's setups refused ("its SHA-256 is not its parts'"),
  the replay refused ("its SHA-256 differs from the manifest's"), nothing kept.
- **The router**: above ("The router's public port").
- **The texts**: above (`porttexts`, the pictures).

## Multiplayer: the connection without setting anything

(1 December 2026; `docs/MULTIPLAYER.md`, "Step 4: the rendezvous", "Step 4: IPv6", "Step 4: Windows' firewall" and "Step
4: how the connection was tried"; protocol 10.) The author's request of the same evening: play with a friend, each at
home, without setting anything (no port to forward, no address to type), his box refusing UPnP (PCP "NO_RESOURCES",
UPnP IGD v2 error 501), his line having IPv6; no relay. Nothing of it touches the simulation: the harness, the smoke
run and the rain run are the same.

### The rendezvous (`net_rendezvous.c`)

Two machines behind two routers that let nobody in meet without a third player: the server sends a few empty datagrams
towards the client's address while the client asks it, and both routers let the other in (hole punching). The two found
each other in the DHT at first; the list server tells them of each other since 13 December 2026 ("Multiplayer: the list
server"). The join's session sockets meet the same way, through the list server and through the list's way just opened
(`RDV_JOIN`, `RDV_OK`). The ways are kept open at `~NAT Keepalive` (15 s). The order of the ways is said in the log:
directly (the router's opened port when the server's box opened one), the rendezvous, an introducer; or why none worked.
A router that changes the port for each address (a symmetric NAT) defeats it: said on both sides.

### IPv6 on the PC (port choice)

`~IPv6` (PC 1, Vita 0): every socket of the multiplayer has an IPv6 side beside its IPv4 one at the same port
(`plat.h`'s `PLAT_UDP_BOTH`; the PC manual's §54), the list server asked in each, the server known in both and listed
once (its identifier, `sid`), IPv6 tried first when both sides have it, the rendezvous in either family, the IPv6
firewall's pinholes asked of the router (PCP over IPv6, UPnP's `WANIPv6FirewallControl`), the Hosting Test per family.
The addresses' rules are one header, `game/netaddr.h`. The PS Vita's network library has no IPv6: the Vita stays IPv4
and its code builds as before.

### Windows' firewall (the launcher)

The launcher gives the copy's `rfpc.exe` an inbound rule when it installs or updates it (one confirmation, UAC) and
removes it with the copy; the PC manual's §54 and §40.2.

### How the connection was tried

On 127.0.0.1 and ::1 only (`tools/natsim.py` with the author's box, `--proto userbox`; two `rfpc`): two cone NATs without UPnP, the join accepted 1.0 s after JOIN, the session entered 2.9 s after; a symmetric NAT, the failure said; IPv6 beside IPv4,
the server listed once, IPv6 first, the same times; `tools/netfuzz` 180 s, 58 million inputs, no fault; the firewall's dry
run. The details: `docs/MULTIPLAYER.md`, "Step 4: how the connection was tried".

## Multiplayer: the downloads' speed

(2 December 2026; `docs/MULTIPLAYER.md`, "The downloads' speed"; protocol 11.) The author's trial with a friend: the
server was found, but a mod of 689 MiB would have come in 35 hours (5.6 KB/s: 1 KiB chunks of the reliable layer inside
the client's budget of `spec_multijoueur` §10.3, 64 kbit/s without `Upstream Rated KBPS`). The game's budget stays the
race's; the files have a flow of their own, an archive of the server's `Mods` folder arrives as the same archive, and
what the client has is never sent. Nothing of it touches the simulation: the harness, the smoke run and the rain run are
the same.

### The downloads' flow (port choice)

`game/netflow.c` (`~Download Rate Limit`, KiB/s: a server's ceiling for all its streams, a client's for its own; 0 none,
the default on the PC and the Vita). A stream's segments (`NET_FDATA`: 1152 bytes, its number, the sender's stamp, the
item or archive, the file or piece and the offset) are bare datagrams of the connection: its token, none of the
reliable layer's numbers. The receiver acknowledges once a frame (`NET_FACK`: its next expected segment, the runs it has
after it, 180 at most, the newest segment's stamp and how long it held it, whether it races). The sender's window: TCP's
slow start while the delay stays low, then LEDBAT's (RFC 6817): the round trip above the least of two minutes is the queue
the stream builds, the window grows by up to a quarter of itself a round trip while that queue is under the target (60
ms; 15 ms while somebody races: this machine drives, or a client's car moved within the last second) and recedes in
proportion past it, by 15 % at twice it; a loss, once a round trip: half the window when the queue had risen or more
than a tenth was lost, else twice the share lost (3 to 20 %: a line's random loss). A segment is lost when three later
sendings overtook it below the highest segment an acknowledgement said received, or when its retransmission time
(RFC 6298's, doubled at each try) passed. Each side keeps 8192 segments in its ring.

The server's segments go from netdl's sender thread (every quarter of a millisecond, under the lock every `netdl_host_*`
takes), paced at the window over the round trip (a quarter more while it grows), 512 a tick at most, 16 while somebody
races; the frame keeps the session's messages, which always go first, the offer, the manifests and the log. The client's
frame receives (16384 datagrams a frame at most; the PC's sockets have 8 MiB to receive and 2 MiB to send) and its
writer thread writes. A new stream to the same client takes the window and the round trip the one before left.

### An archive sent whole, the same as the server's

The author's decision: "the same ZIP as the server's at the end". The session's items' key files are found in the
archives the port reads them from (`modfs_archive_of`); each such zip is offered whole (`NET_FL_ARCHIVE`: its name, size,
SHA-256, its directory's SHA-256, its map's SHA-256 and pieces, the items it holds).

- `game/netzip.c` reads a zip's layout from its last bytes and its local headers, without unpacking anything (zip64 too;
  bounded: a million members, a directory of 512 MiB, names of 1024 bytes; fuzzed by `tools/filefuzz`), and checks it:
  every byte accounted for (members from byte 0 in order, a data descriptor where announced, the directory, its end, no
  byte hidden between them), each name a safe relative path (no drive, stream, root, `..`, control character or reserved
  name of Windows), stored with as many bytes each way or deflated within deflate's ratio (1032 to 1), not encrypted,
  256 GiB unpacked at most, and no program (`netzip_program`: .exe, .dll, .bat, .cmd, .ps1, .vbs, .js, .msi, .jar, .lnk,
  a plugin...; the game's `.scr` pit crew scripts are text and stay). An archive that fails, or holds a program, is not
  sent whole: its items' files go one by one as in step 3, and the box says why.
- `game/netarc.c` makes its map: the pieces of its layout (each member's local header; its data from its first byte in
  pieces of 4 MiB at most, so that the same member gives the same pieces in any archive; a descriptor; the directory),
  each with its SHA-256, and the whole file's, in one pass; the server's hasher thread makes it out of the frames and
  keeps it in the cache of the maps (`plat_cache_dir()/netdl/<the path's FNV-1a>.map`: the path, size and date, the blob
  read back against its SHA-256).
- The client: an archive of that name with the same size and directory is the same (its items covered); an older one of
  that name is updated; a missing one is asked when one of its items is missing here. (Protocol 21 replaced this choice:
  every archive not here the same is asked, kept apart from the player's of that name, "Multiplayer: same name, other
  content".) The map comes through the flow
  (`NET_GET_MAP`), checked against the SHA-256 announced and by `netarc_blob_read` (contiguous pieces of 1 to 4 MiB to the
  announced size); the plan takes each piece from the part a download that stopped kept (its journal), else from any
  archive of the client's index with the same count and SHA-256, else from the server (`NET_GET_PIECES`, runs of pieces,
  the directory's first). The directory's rules are checked on its bytes before the rest comes. The writer thread writes
  the archive in its file's order into `Mods/Downloading/<name>.<SHA-256's first bytes>.part`, each piece checked as its
  last byte comes, the whole file's SHA-256 computed on the way; the frame then checks the whole SHA-256, reads the layout
  and the rules once more on the whole file with each member's local header, and gives it its name in `Mods` (an older
  one of that name removed only then; since protocol 21 kept apart instead); the archives are mounted again and the lists read again (the series in use opened
  again over the new catalogue).
- A download that stops (the connection lost, the join left) keeps its part and a journal (the pieces written and
  checked, the whole SHA-256's state); the next join that asks the same archive goes on from there.

### Never sending what the client has

The client's indexer thread maps every zip of its `Mods` folder as an archive sent whole is mapped (the layout alone,
through the cache of the maps; since 7 December 2026 once the maps of the archives to download are here, and of a zip
without a map in the cache only its members of a compressed size the server's archives have: "Multiplayer: same name,
other content", "The wait before the box"): a piece of the server's archive found in any of them, by its count and
SHA-256, is copied from there by the writer. An update (a member changed, one added, one removed) receives those
members, their headers and the directory; a copy of the mod under another name or version gives every member it shares.

### Item by item

A mod installed as folders on the server, or an archive not sent whole: each item's missing files go as one stream of
the flow (`NET_GET_FILES`, the list of their indices), a file a zip's deflated member travels as the archive holds it
(`modfs_member_deflated`) and is inflated on the way by `game/netwire.c` within its announced size (the manifest's sizes
refused past deflate's ratio), checked by its SHA-256 and CRC-32, and kept deflated in the item's zip, written as it comes
(no temporary file); an item's zip and its journal stay in `Mods/Downloading` when the download stops. The server hashes
an item's files a slice a frame (1 MiB while somebody races, else 64 MiB; a deflated member from its compressed bytes,
never unpacked into the cache).

### The box and the band

The box gives an archive's name and real size, what comes and what this machine already has; the band of the download
("Downloading: %s ... %02.2f%c", the game's text) its speed and the time left at its right end (the port's texts in the
game's eight languages, `porttext.c`). A test with `mpdl=` takes a picture of the band (`netdl_band.tga`). Before the
box, the band gives the waiting line (`netdl_client_wait`: "The wait before the box").

### How it was tried

On the loopback only, two `rfpc` in windows, `tools/netsim.py` between them (`--latency`, `--loss`, `--alter-kind data`
now the flow's segments, `--rate` and `--queue` a home line's upload), the F1 2000 mod of the game's folders zipped (176.4
MiB, 510 members): `main` 5,600 B/s at 30 ms and 1 % lost (the budget); this change 47.2 MiB/s there (through the Python
relay), 18.6 MiB/s at 60 ms and 5 %, 172.6 MiB/s on the loopback without delay; an update of three members 0.1 MiB
received; a copy under another name without one team 23.0 of 176.4 MiB received; a race on the server during a download
over a line of 20 Mbit/s: the stream quiet (1.18 MiB/s, the queue under 23 ms), the server's frames at most 29 ms but one
of 0.79 s when its window changed; a cut download gone on from its 34th piece; a trapped archive refused on its
directory, a changed piece refused, an archive with a library item by item; `tools/netfuzz` (FDATA, FACK, GET's modes,
ARCHIVE, a script of the flow) and `tools/filefuzz` (the zip's layout, the file on its way). Test words: `mpdlbad=2` (a
server's trapped member in a manifest), `mpdlbad=3` (a server that offers an archive its own rules refuse).

The checks (2 December 2026, this branch): the harness in float and on the PC 32/32 identical, walls −222.82 and
−222.27; the smoke `f7f077e0a266` at 0 and 2 workers, as the reference; the rain smoke `701f7709247f` as `main`'s
`rfpc.exe`; the VPK and the PC built without a warning; `check_build --zlib` 140 sources; `gen_ui_data --check` 0 to
translate or to update, `--check-fit` 0 out of their box on 3,510 screens; `doc_refs` 0 broken; `make_public_release`
0 blocking. Nothing of the simulation changed.

## Multiplayer: the DHT made reliable

(History: 2 December 2026, protocol 12, removed on 13 December 2026; `docs/MULTIPLAYER.md`, "The DHT made reliable".) On
the author's first trial with a friend, each at home, the DHT's nodes did not keep the addresses given to them: the list
took seconds and the rendezvous failed. The port's node then read its stores back and made them again, watched its keys,
had the strangers' addresses proved and signed its servers' records (BEP 44); a join went from 1 of 10 to 10 of 10 on a
local DHT as faulty as the real one, the server shown 2.4 s after the list opened (median; 6.1 s at most), in the
session 2.5 s after JOIN. Its code is gone with the DHT. What stays of that day, in `game/netmet.c` and `net_list.c`:

- **The players who met**: each machine has a key (ed25519, made once: `player_key.txt` in the port's folder); the
  server's information carries it, JOIN the client's with its list socket's address as the Internet sees it. After a
  game each side remembers the other (`players_met.txt`: key, name, last addresses; 16 players): a list asks the hosts
  met within 30 days at their last addresses at once, and a server sends a datagram towards each player's list socket
  every 15 s (8 players), so that its router lets that player's queries in. Two friends find each other this way
  without any list server while their addresses do not change.
- **The list's socket keeps its port** from one run to the next (`list_port.txt`): a router that keeps a socket's port
  shows this machine at the same address again.
- **A join through a router of two public addresses** (`tools/natsim.py --mode pool`): the server sends towards both.
- **The user's requirement**: "two minutes for a rendezvous is far too long; the list must show within 10 seconds".

## Multiplayer: the list server

(13 December 2026; `docs/MULTIPLAYER.md`, "The list server", has the design, the messages and the security; protocol
25.) A server of the project's own, as the matchmaker rFactor had (`spec_multijoueur` §16), gives the list and brings
two machines behind their routers together. It is never on the way of a race. Its program is closed, like the dedicated
server; everything in the game is public. Nothing of it touches the simulation.

### Who does what (`game/`)

- `listproto.c`: every message, written and read once for both programs, each field bounded, a datagram read whole or
  not at all.
- `listclient.c`: the conversation of the game's side, without a socket: the cookies, the list and its changes, a
  server's announce and its signs of life, the rendezvous, the Hosting Test, what each socket looks like from outside.
  A question lost is asked again; four without an answer and the list server "does not respond".
- `net_listserver.c`: which list servers are asked (below), the session's sockets lent to the client, this machine's
  record, the Hosting Test.
- `net_list.c`: the rows. A server the list server names is asked directly at once; one behind a router that lets
  nobody in gets its rendezvous in the same instant, one that anybody reaches after a second of silence, then again at
  1.5, 4, 9 and 15 s. Its row shows when it answers, within half a second as a rule; a server that says it closes, or
  falls silent, leaves the list.
- `net_rendezvous.c`: the empty datagrams sent towards a player (a series of 4 s, 64 new ones in 10 s at most), the
  join's own rendezvous.
- `listfile.c`, `net_listfile.c`, `listkeys.h`: the signed file that says where the list server is (below).
- `netmet.c`: the player's key, the servers seen, the players met.

### Which list server is asked

Two sources, asked together (`net_listserver.c`, `places_choose`; four addresses at most): the place a player's
`Multiplayer.ini` names (`Alternate Matchmaker Address` and the two matchmaker ports, the game's own keys; ISI's closed
`match.rfactor.net`, the default of every file, is never asked) and those of the **signed file** of the project's site,
`servers.txt` (a test run's `listserver=` in its stead, the loopback only). The player's place never stands in for the
project's: it is often a community's matchmaker, which does not speak this protocol. One that never answers holds nobody
back, and its name is looked up once in a run, found or not. The file's last good copy is kept in the port's folder
(`servers_signed.txt`) and used at once; the site is asked meanwhile, once an hour at most, every minute while no list
server answers. A file is taken only when its signature holds under one of the two public keys of `listkeys.h` and its
number is higher than the kept one's. While `listkeys.h` has no key, no file is taken: the log and the page say that no
address is known, and the LAN, the favourites and the servers seen go on.

### Nothing while nobody plays online

No socket is opened, no name or address asked, before the player opens the Internet list, creates a server on the
Internet or presses Hosting Test. The last line of the PC's log counts it: "rfpc: network: not used in this run (no
socket opened, no datagram sent, no name or address asked)". Once he leaves the list for a session, no list question is
sent any more; a server shows itself every 15 s as long as it is open.

### The trials

Words of a test run: `listserver=127.0.0.1:P/Q` (a list server on this machine), `listsite=` and `listkey=` (a site on
the loopback and its key), beside `mpnat=`, `mplist`, `mphost`, `mpjoin=list[:NAME]`. What was tried and measured:
`docs/MULTIPLAYER.md`, "How it was tried". The fuzz targets: every message, the game's client, the signed file
(`tools/netfuzz/listfuzz.c`), and the list server itself where its sources are.

## Multiplayer: the host who leaves and his own server

(2 December 2026; `docs/MULTIPLAYER.md`, "The host who leaves, his own server, the boxes and the client's car";
`spec_multijoueur` §8.8.1; protocol 12, unchanged.) The author's trial with a friend over the Internet: they drove; the
author left the session for the menus, opened JOIN, found his own server in the list (from `servers_seen.txt`, at a
virtual private network's address and another of his IPv6 addresses) and chose it: the port closed his server under his
friend and joined the author's own addresses, "Join timed out.", on a page that could not be closed. His log also showed
his friend's car at 0.2 to 1 state a second, hidden and shown again every 2 s. Nothing of it touches the simulation.

### What the game does (H, private copy `mp_sj`)

- **Leaving the session closes the network**: `sub_4BDA30` (LEAVE TRACK, "Check, then goto Main", the delayed actions of
  `sub_4BE390` cases 15 and 16) calls in game mode 5 (`dword_755B88`) `sub_522940`: the helpers emptied, the file
  transfers ended, the transport's session left (`sub_615FF0`), the role 0. A host who leaves closes his server. No
  confirmation: "Check, then goto Main" asks only when the replay studio's edit flag is up (`byte_AEDFD4`), as off the
  network.
- **The clients**: `sub_533310` sees the transport's session gone (`sub_6162C0`), puts "Connection lost" in the chat
  (`sub_521680`) and 5 s later closes the network (`sub_4BB990(1)`, `sub_4BB500`), leaves the session (`sub_4BDA30`),
  runs "Reset Main Nav Menu" and opens MAIN MENU. "*** The server opened/closed" (`sub_5257A0`) is the session opened or
  closed to joiners, not the server's end.
- **The list while hosting**: the JOIN tab (`sub_4BE390` case 10) opens MONITORPAGE while a multiplayer session is
  loaded; once the host has left it, his server is closed. The game never lists a host's own running server.
- **The menu of Escape** (`sub_4BD440`): the session is paused under it (`sub_4634E0(1)`, the sound's pause
  `sub_54A5E0`) only when `sub_521C90` is 0, off the network; online it goes on, and with `Must Be Stopped` the box
  closes as Cancel once the car under the player's control goes faster than 4 m/s (its speed squared above 16) without
  falling faster than 20 m/s. The monitor's instant replay plays online at the monitor only, the session going on
  (`sub_44DDE0`).

### What the port does

- **The host who leaves** (`main_session.c`'s `leave_session`): `net_close("left")` when the network is on: the clients get the
  farewell (`NET_BYE`, reason 2), the router's pinholes are given back. A client whose accepted server is gone
  (`net.c`'s `server_gone`: the farewell, a boot, 25 s without a word) says "Connection lost" (a boot its own text) and
  `net_session_lost()` answers once 5 s later: the main loop leaves the session, runs "Reset Main Nav Menu" and opens
  MAIN MENU. It said "*** The server closed" and left the client in a dead session.
  (3 December 2026, step 5: with `~Host Migration` at 1, the port's default, leaving passes the server to its backup
  instead, and `/close` closes it as above; "Multiplayer: the server that moves and the driver who comes back".)
- **His own server** (`net.c`'s `own_server`): the server's information (`NET_INFO`) carries its opening's identifier
  (`sid`, drawn at each opening) and the host's key (`netmet_player_key`, one per run folder). The answer of a server
  whose identifier is this machine's running server's, whatever address answered, is the machine's own: shown "[your
  server]" (`net_list_way`, `port_tr`), never written to `servers_seen.txt` nor taken as an introducer. (Since 4 December 2026 not listed at all: it cannot be joined, and the game never shows a host
  his own server; `docs/MULTIPLAYER.md`, "The server list: the name alone".) An answer under this machine's key with
  another identifier (an old server of this machine) is not listed. LOAD GAME (`apps.c`) with a multiplayer session
  loaded opens MONITORPAGE, as the game's JOIN tab: the port never closes a server to join, its own or another.
- **The failure page** (`nav.c`'s `mark_network`): `UI.OSC`'s `JOIN FAILURE PAGE` has one button, Back
  (`GENERIC_BUTTON_NORMAL`, Do_Page `MPLOBBY_MINI_CHAT`: the server list with the IRC lobby's small chat), and no
  `EnterTarget` nor `EscTarget`. The port hides the buttons that open the lobby chat's pages (their tabs, the IRC being
  a closed service), so Back was hidden and nothing closed the page, in the game's menus or in a theme (a theme draws
  the page's shown gizmos). A generic button alone on its row (same y, same attribute) that opens such a page now opens
  the page without the chat (`plain_page`: `MPLOBBY_MINI_CHAT` becomes `MPLOBBY`) and is shown; the load logs it ("nav:
  JOIN FAILURE PAGE's button opens MPLOBBY in place of MPLOBBY_MINI_CHAT"), the only one of the game's menus.
- **The boxes' keys** (port choice `~MP Box Keys`, PC 1, Vita 1, hidden in the launcher; `main_menu_tests.c`'s `mp_box_key`): on
  `JOIN FAILURE PAGE`, `NO_PLAYER_CARS_PAGE` and `MULTI CLIENT PASSWORD ENTRY` (whose `UI.OSC` gives no key), Enter and
  the pad's Cross (A) press the page's shown button (`GENERIC_BUTTON_NORMAL`, `GENERIC_BOUNCER`; not on the password
  page, where Enter is the text's), Escape and Circle (B) open the server list; it runs before the game's menus and the
  themes read the frame, so every theme gets it. The port's download box (game's menus) takes Enter (Download), Escape
  (Refuse) and the pad's Cross at the pointer. 0: only the pages' own buttons.
- **The client's car states** (`race.c`): the menu of Escape pauses the session only off the network
  (`race_exit_request`); online the main loop runs the frame as in the car and draws the box over it (`exit_box_over`;
  with `~Exit Box Keys` the pad is the box's and the car gets none of it), and `race_exit_menu` closes it as Cancel
  under `Must Be Stopped` as the game. Port choice `~Online Monitor Replay` (PC 0, Vita 0, hidden): the monitor's
  instant replay (`Auto Monitor Replay`, the Instant Replay command there) is not played in a multiplayer session
  (`rp_monitor_frame`, `race_instant_replay`; the line "replay: the monitor's instant replay not played online"), the
  monitor staying live; 1 plays it with the session waiting, as before (the port's replay poses the player's car, which
  the network sends, so the session waits for it, where the game's goes on). Losing the focus never paused a multiplayer
  session (`focus_frame`).

### How it was tried

On this PC, 127.0.0.1 only, two `rfpc` (the host in a window of 1,280 × 720 or without one, the client without one),
Brianza_JR, `OWChallenge06`, `nopad`, sound at 2 %; the logs and pictures in the work's captures, outside the
repository.
- **Reproduced before** (`mpleavetrack=75 mpthenlist` on the host): the server ran on at the menus, the list showed it
  (the LAN search and `servers_seen.txt`), LOAD GAME closed it and joined itself: "Join timed out.", the page's button
  hidden.
- **After**: with the session loaded (`mpownlist=T`) the row says "[votre serveur]" and LOAD GAME goes back to
  MONITORPAGE, the server still up; the host leaving: the client's "Connection lost", MAIN MENU 5 s later; the host's
  list then empty, nothing remembered.
- **The failure page** (`mpboxtest`, the page opened again after each closing): the game's menus, by the mouse, Enter,
  Escape, A and B; the desk theme by Enter, Escape, A and B; the seven themes (`themeinputtest`): the pad's Cross on the
  Back each draws opens `MPLOBBY`.
- **The car states the host takes in** (the client `mpdrive recreplays`, `Exit Confirmation` 2, the menu of Escape from
  15 to 25 s, the monitor from 35 s; the host's "car states … in" line every 5 s): before, 2.6 and 0.8 a second under
  the menu, 1.0, 0.4 and 0.6 during the monitor's replay, the car hidden at 2.02 s old and shown again 0.05 s later four
  times in 10 s; after, 10.2 a second throughout (10.4 once), never hidden.

Test words (`main.c`):
- `mpleavetrack=T`: the session left at its clock T as LEAVE TRACK does ("Check, then goto Main", "Reset Main Nav
  Menu").
- `mpthenlist`: after it, the JOIN tab, the rows logged ("mpselfjoin: row N …"), LOAD GAME on the first one.
- `mpownlist=T`: from the monitor at T, the list opened, its rows logged, LOAD GAME on the first one.
- `mpboxtest`: every page change logged, `JOIN FAILURE PAGE` opened again 120 frames after the list.
- The line "mp: JOIN FAILURE PAGE: \"reason\"; its button shown|hidden" whenever the page opens.

## Multiplayer: the server that moves and the driver who comes back

(3 December 2026; `docs/MULTIPLAYER.md`, "Step 5: what is built" and "Step 5: how it was tried"; `spec_multijoueur`
§5.1, §8.8, §8.8.1; protocol 13.) The author's trial of 2 December 2026: he left his server believing that it would
pass to his friend, who got "server closed". The game has no migration, no hold of a departed driver's car and no
administrator by a key: these are the port's, each behind a port choice or a command the game does not have, the
game's behaviour given back at 0. Nothing of it touches the simulation outside a multiplayer session.

### What the game does (H)

- **The host who leaves** closes the network (`sub_4BDA30` → `sub_522940`), with no confirmation; the clients write
  "Connection lost" and go back to the main menu 5 s later (`sub_533310`; §8.8.1, "Multiplayer: the host who leaves and
  his own server").
- **A driver who leaves**: his car is unloaded at once; the server keeps his name, `Unique ID`, VEH, upgrade code and
  laps (`sub_52A480`), and a later join with the same four outside a race gets his laps back ("returned with matching
  vehicle/upgrades: restoring score", `sub_530820`); in a race he joins without a car ("Not Ready In Time For Race").
- **Administrators**: `/admin <Admin Password>` makes a regular one (three at most), `/admin <SuperAdminPassword>` the
  super-administrator (§5.1); their commands (§4.3) run where the session is decided (`sub_52DD70`). The chat, the
  password with it, travels in clear.

### What the port does

**The server that moves** (port choice `~Host Migration`, PC 1, Vita 1, hidden in the launcher; `net.c`'s "step 5: the
server that moves").
- The session key: an Ed25519 pair made at the server's opening, its public half in each client's `SESSION`; the
  private half never leaves the server.
- The backup (`mg_pick`): among the clients that passed the join's checks and drove in the session for 10 s, a PC first,
  then the shortest round trip. Asked (`BACKUP`), it makes its own Ed25519 key for the epoch and gives it each 2 s with
  the number of clients it hears (`BKEY`; it asks them, `ASK` and `TELL`); the server names it to every client (`NAME`,
  signed with the session key). A backup that never gives its key within 10 s, or hears fewer clients than there are for
  20 s, is replaced; one the server gave up receives no state and stands down 8 s later.
- Its state (`STATE`, each second, records sealed under the backup's channel key; `mg_send_state`): the other clients'
  connections (token, node, address, name, rates, platform, rights, reconnection secret, player key, and their channel
  key for the next epoch: a keyed BLAKE2b of their channel with the server, `mg_chan_next`, so that the channel itself
  never leaves the server), the field cars the server's AI drives (inner state, gear, scoring), the cars held for their
  drivers, the drivers who left, `Multiplayer.ini`'s options, the join password's Argon2id key, the administrators'
  passwords and keys, the hold. What every client already follows (the session, its clock, race control, standings,
  weather, grid, garages) it has.
- The take-over (`mg_backup_frame`, `mg_take_over`): the server silent for 1 s at the backup, it asks every client; when
  one says it does not hear the server either and none does, or when the host passed it on purpose (`GO`), it takes the
  server: the same session with its numbers, its clock, race control, standings and weather; the old server's field cars
  driven on from where they are shown (`ai_take_remote`: the inner state the server sent, the wheels rolling, the gear
  shown; a car hidden there, its latest state older than Extrapolation Time, from that latest state, `mg_take_ai`; on
  the AI's object its collision segments started where it is, as a placement, `phys_ai_resume_moving`; its
  CrashRecovery afresh: `docs/MULTIPLAYER.md`, "The field cars of a server taken over"); its own car stays its
  player's. A backup that no client can confirm (two machines: its own line cut and the
  server gone look alike) waits for 10 s of silence, and the server it then takes returns to the first one when the two
  see each other again ("Multiplayer: the two machines' return and the host's own car"); one that heard clients and gets
  no answer waits on (its own line is cut). It serves on its client socket (the server information's port is that
  socket's), opens its query port, announces itself to the list server and asks the router for its ports as a server's opening
  does. It announces itself to each client (`ANNOUNCE`, signed with its key of the epoch, again for 5 s to those not
  heard yet); a client checks it against the key the session key named, refuses an unsigned one or another key's, keeps
  a server it still hears, and follows (`HERE`) with its channel key derived for the epoch. Everyone reads one line,
  "<name> takes the server over: the session goes on." (`port_tr`): no menu, no load.
- **The host who leaves on purpose** passes the server (`GO` to the backup, `BYE` reason 6 to the others), with no box:
  the game asks nothing when its host leaves, and the author's trial showed a host who leaves meaning the session to go
  on. `/close` closes the server for everyone, as the game's leaving does. His car is held by the new server's AI as a
  departed driver's (below), from its inner state in the last `STATE`.
- **Only a server a player opened from the game moves** (the author's rule of 3 December 2026: "the migration is useful
  only for the servers made from the game, not from the dedicated one"; `mg_on`). A server of the dedicated program
  ("Multiplayer: the dedicated server and its votes") names no backup, sends no state and never passes itself on, and a
  client of a server whose information carries the dedicated bit never takes it over: when it stops (`/shutdownserver`,
  the launcher's Stop) or dies, its clients read "Connection lost" and go back to the main menu 5 s later, as the game's
  (§8.8.1). A dedicated server never joins a player's server as its backup either (the author, the same day: "no, we
  never migrate to a dedicated server"). Its held cars (`~MP Car Hold`) stay: a driver back on the same server takes his
  car again.

**The driver who comes back** (port choice `~MP Car Hold`, 300 s, hidden in the launcher; the host's `/carhold <s>`, 0 to
3600, "Car hold: N s"; `net_migrate.c`'s "step 5: the driver who comes back").
- At his join the server seals each driver a random 128-bit secret under the join's channel key (`SESSION`); his machine
  keeps it with his slot past the connection's end (`g_back`).
- **In a race only** (the author's rule of 3 December 2026; `hold_session`): a driver who leaves (`BYE`) or whose line
  is silent for 25 s keeps his car: the server's AI drives it from where it is shown (`car_hold`), "<name> left: the AI
  holds his car for N s."; the laps so far are marked his (`results_lap_control_fill`). In practice, qualifying, the
  warm-up and a test day the game's rule at once (`spec_multijoueur` §8.8, `sub_52A480`): the connection closed, the car
  removed, "<name> left the game.", its laps kept and given back to a join with the same name, `Unique ID`, VEH and upgrade
  code (`sub_530820`); a held car whose race ends by a session's change (the weekend again) goes the same way at once.
- His next join (`mg_join_retake`) names his slot and proves the secret: a keyed BLAKE2b of that join's cookie, nonce,
  X25519 key and slot (nothing to replay); or the server finds his player key among the held cars (proved by this join's
  Ed25519 signature, and at his first join). Never by the name: a wrong proof logs "claims the car of slot N: refused"
  and the join goes on as any other (in a race, "Not Ready In Time For Race"). A driver whose old connection is still
  open but silent for 3 s gets his car held and back at once.
- `back_ready`, `back_go`: the session's records as a joiner gets them, then a hot swap at the clock + 2 s (`SWAPAT`,
  `SWAP`, the co-driver's way of `sub_52D580`): his machine takes the car's state and laps where the AI left it, "<name>
  takes his car back."; a new secret for the next time. Until then he is a client without a car, which the relay gives
  the field's full states in turn (`relay`: in the slots' order its half in full went always to the same cars, and a
  short form needs a full one before it, so that the field's second half, his held car among it, was never shown to
  him).
- The results: the laps the AI drove `AIControl`, those of a change `MixedControl` (`ControlAndAids`); the server writes
  the words of a held car as of the player's.
- The hold over (`hold_frame`): the game's rule, the car removed, its laps kept for a join with the same name,
  `Unique ID`, VEH and upgrade code.

**The administrators** (`net.c`'s "step 5: the administrators by a key").
- Every slash command a client types travels sealed (`NET_SEAL`: XChaCha20-Poly1305 under the join's channel key, the
  additional data a tag, the connection's token and a count; a count not above the last one taken is refused):
  `/admin <password>` works as the game's (§5.1) and the password never travels in clear; a command in clear is refused.
- `admin_keys.txt` in the server's profile folder: a line a key, `super` or `admin`, the player key's 64 hexadecimal
  digits (`/mykey` shows this machine's), a name. A driver whose join proved one of them is that administrator at once
  ("has become an administrator", "Your new admin status is: Regular"). `/adminkey <name> [admin|super|none]` (the
  super-administrator, the host; the host's own key by his name) writes the file.
- Remote administration: an administrator's commands from his chat (§4.3's, and the port's `/boot <driver>`, `/addai`,
  `/restartrace`, `/restartweekend`, `/nextsession`, `/carhold`, `/adminkey`); on a client administrator the monitor's
  Boot, Add AI, Restart Race and Restart Weekend send them (`net_admin_button`), the server running them as its own
  buttons.
- The rights survive a migration: each client's in its `PEER` record, the passwords in `SERVER`, the keys in `ADMKEY`
  records; the new server keeps the list for the session, its own file untouched.

**Protocol 13** (`netproto.c`): `NET_MIGRATE` (its kinds and the state's records), `NET_SEAL`, `SESSION`'s session
key, hold and sealed secret, `JOIN`'s player key signature and reconnection proof; each reader bounded and fuzzed
(`tools/netfuzz`: `migrate`, `migrate: the server's state records`, `seal`).

### How it was tried

On this PC, 127.0.0.1 only, three `rfpc` without a window, Brianza_JR, `OWChallenge06`, 3 AI (`docs/MULTIPLAYER.md`,
"Step 5: how it was tried", the logs outside the repository):
- the host killed in the race: the backup the server 1.00 s after the host's last word, the other client following
  1.004 s after his last packet from it, the AI cars driven on; the new server leaving passed it on again at once;
- the host who leaves: the backup's server at once, the other client 3 ms later; the old host back through the list
  drove his car again from where the AI had it (132.4 km/h) and was super-administrator again by his key;
- a client's line cut for 27 s: his car held, he back through the list with his car where the AI left it; a claim with
  a wrong secret and another key under the same name refused ("Not Ready In Time For Race"), the hold over 40 s later
  as the game's;
- `/admin` sealed, a `/carhold` refused before `/adminkey` and taken after it, a client's monitor button Add AI run on
  the server;
- `tools/netfuzz` on the new readers (`migrate`, the state's records, `seal`);
- a dedicated server with two clients, gone without a word (`mpvanish`): no backup named in 166 s of practice; each
  client "Connection lost" 25 s later and the main menu 5 s after, neither taking the server.

Test words (`net.c`, `main.c`):
- `mpvanish=S`: S s (real time) after this machine's session began, the machine gone without a word (its program ends
  as a crash's would).
- `mpcut=T,D`: at its session clock T, a client's line cut for D s (27 by default): nothing sent, nothing received.
- `mpretake=S`: the next join claims the car of slot S with a wrong proof (a stolen return).
- `mpthenlist` (2 December 2026, extended): after the session is left or lost, the JOIN tab, LOAD GAME on the first row,
  then CLIENT TEAM SELECT's LOAD CIRCUIT.

## Multiplayer: the dedicated server and its votes

(3 December 2026; `docs/MULTIPLAYER.md`, "Step 5: the dedicated server and its votes"; `spec_multijoueur` §5.2,
§5.2.1, §7, §7.1, §8.6; protocol 14.) The game's dedicated server is a program of its own, `rFactor Dedicated.exe`; the
port's is `rfpc` itself started with the word `+dedicated`: the same session code without a player, the game's options
and votes, read in that program. Nothing of it touches the simulation outside a multiplayer session.

### What the game does (H)

- **The program** (`spec_multijoueur` §7, §7.1): `rFactor Dedicated.exe`, started by the game's own launch with
  `+dedicated` (`sub_4EFDE0`), a server without a car: role 1, the server information's dedicated bit, no local car
  commands. Its loop (`sub_50CA70`) runs at `Dedicated Target Rate` (250 Hz; 32 to 1024): each turn the queued commands
  (`sub_509700`), its state machine (`sub_509F60`: starting, restart race, warm-up or weekend, the next event
  `sub_503C60`, the next session, running, quit), then the rest of the period slept.
- **The circuit list**: "Dedicated" + the rFm's name + ".ini" in the profile's folder, its `[TRACKS]` one event a line
  (each written with its reminder " //callvote event <EventName>"); empty, every event of the series; circular
  (`sub_4FF720`, `sub_500060`, `sub_502480`).
- **The pause and the advance** (§8.6; `sub_502810`, `sub_501120`, `sub_5010A0`): with `Pause While Zero Players` the
  session waits paused while no client is connected or no human car is in it. A session is over with no client and no
  human car at once; outside the race at its end, the laps begun finished first when the session's bit of `Allow Hotlap
  Completion` is set (16: qualifying), for at most `min(3 B, max(B + 15 s, 600 s))`; the race when every car has
  finished, or from the first flag after 2.5 (cars still running) or 0.5 times that car's best lap held between 30 and
  600 s, or 300 s into it with no lap done and every car stopped. Then `Delay Between Sessions` (30 s; after the race
  `Delay After Race` more, 90 s), at once without a client: the race over, the next circuit of the list ("Dedicated
  server prepping event: %s"); another session over without a human car, the weekend again; otherwise the next session.
- **The votes** (§5.2, §5.2.1; only there: `rFactor.exe` answers "Voting not available on non-dedicated servers"
  without the dedicated bit, `sub_52DD70`, `sub_52B1D0`): `/vote yes|no`, `/callvote nextsession|nextrace|event
  <name>|restartrace|restartwarmup|restartweekend|addai|add5ai|kingme|kick <name>|ban <name>` (`sub_50A210`), and the
  pages' buttons (`VOTE_REMOTE_SERVER`'s ADD AI, ADD 5 AI, BOOT, BAN, SESSION, CIRCUIT, WEEKEND, RACE; the monitors'
  VOTE YES and VOTE NO). A call (`sub_500870`) is checked in ten steps (`Admin Functionality`, the percentage 100, a vote
  in progress, the 15 s after one with more than two humans, an active participant, the race's restarts, the warm-up,
  the session past the race, the driver named, the circuit named and `Allow Any Event`, the AI's room, `Vote Min
  Voters`); the vote lasts 45 s, needs `percentage x voters / 100 + 1` yes, the caller's counted; one vote per node and
  issue (`sub_5005C0`); the tick (`sub_508EE0`) passes or fails it. Every text of it is the game's.
- **The results** write `<Dedicated>1</Dedicated>`; the server is never a car (§7.1).

### What the port does

- **The start** (`game/main.c`, "Step 5: the dedicated server"): `rfpc --Headless 1 +dedicated` (the PC; `Headless=1`
  draws nothing and opens no window, as the game's `+nowindow`). It starts on **its own profile**, as the game's
  dedicated program: `UserData/DedicatedServer/DedicatedServer.plr`, made when it is missing (`apps_profile_want`; the
  profile lists leave it out), never the player's (`spec_multijoueur` §7.2). At the menus, after 30 frames, the program
  takes that profile's multiplayer series and its circuit list, puts the session in multiplayer mode without the
  player's car (the kiosk's way: `race_set_no_player`, `apps_set_no_player`), loads the list's first circuit (the
  program's order: the list's first is the next event) and opens the server on it (`net_host_start`) with the profile's
  `Multiplayer.ini`; nothing of it is asked on a page. The list's `[SETTINGS]` `MaxClients=` is the server's room in
  place of `Max MP Players` (the program's Players, `sub_502060`); its AI drive the classes it allows (the series'
  career's `MultiPlayerFilter`, else the profile's `MULTI Allowed Vehicles`: the program's "Available Opponents"); a
  server's practice 1, qualifying and warm-up last `Multiplayer.ini`'s `Practice 1 Time`, `Qualifying Time` and
  `Warmup Time`, qualifying's laps `Qualifying Laps` (0: the GDB's; `spec_seances` §3.1). Open-rFactor.exe's page
  "Dedicated server" sets all of it in those files, starts it and stops it, and sends it its administrator's commands
  through two files of its run folder (`dedicated.status`, `dedicated.cmd`; `docs/PORTING_PC.md` §61). Its loop runs at `Dedicated Target Rate` (`ded_pace`: the rest of the period slept, a turn
  more than 50 ms late starting the count again); the simulation's clock stays the real one.
- **The circuit list** (`dedicated_server.c` `dedsrv_list_load`, `game/netded.c`): the game's file and form, read
  bounded (128 circuits of 63 bytes at most, comments cut, a line with a control byte left out); a name is the event's
  name (`EventName`, else the track's) among the series' tracks **as the menus' catalogue lists them**
  (`apps_track_count`, `apps_track_event`: the same functions as the circuit page, so that whatever the catalogue leaves
  out, the dedicated server leaves out too; it never looks through a folder itself); a name the catalogue does not have
  is left out and said; an empty or missing list is every track of the series, and a missing file is written in the
  game's form.
- **The server** is the port's host without a car (`g_host_own` -1): its information carries the dedicated bit
  (`NET_SI_DEDICATED`), it announces itself in the Internet list and asks the router like any port server (step 4), it
  takes the administrators by password and by player key (step 5), and its field holds the clients and its AI only. It
  never moves (the author's rule of 3 December 2026, "Multiplayer: the server that moves and the driver who comes
  back"): no backup, and its stop or its end is its clients' "Connection lost", as the game's. A
  client sends `/vote` and `/callvote` to a server with that bit (sealed, as every slash command, `NET_SEAL`), and
  writes the game's "Voting not available on non-dedicated servers" otherwise.
- **The pause, the advance, the next circuit** (`net.c` `ded_frame`, `netded_over`): the game's rules above, said in
  the log ("dedicated: paused, no player in a car", "session N over", "the weekend again", "Dedicated server prepping
  event"). A car the server's AI holds for a driver who left (`~MP Car Hold`) is not a human car meanwhile: the
  server pauses without its driver as the game's, which unloads it. The next circuit is the port's way: the server closes for its clients with a reason of its own (`BYE` 7,
  "The server loads the next circuit: <event>"), loads the circuit and opens again; each client, told so, joins it
  again from the menus every 5 s for 2 minutes with its car kept (`net_rejoin_take`). The game sends the clients the
  next track without closing (§8.1, subtype 3): the port's session has no change of track under a live connection.
- **The votes** (`net.c` `ded_vote_call`, `ded_vote_cast`, `ded_vote_tick`, `ded_vote_pass`; the words read by
  `netded_command`): the game's checks in the game's order, its texts to the caller or to everyone, its timer, its
  needed yes (`netded_needed`), its circuit match (`netded_match`: the first letters, more than two, all of them
  matching, the shortest such name), its actions (next session, next or named circuit, restart race counted against
  `Vote Max Race Restarts`, warm-up, weekend, one or five AI within `Maximum AI`, kick, ban to `UserData/bans.txt` in
  the game's line). **A vote counts once per player proved**: the connection's token, the car's slot, the player key
  proved at the join; never a name. The game's pages send them: `VOTE_REMOTE_SERVER`'s buttons and the monitors' VOTE
  YES and VOTE NO (`apps.c` → `net_vote_button`), BOOT and BAN naming the driver picked in the grid; the seven themes
  draw these pages and buttons as they draw any page of the game (each its generic layout), the press going the same way.
- **Its administration**: `/shutdownserver` (an administrator) ends the program as the game's quit does, the server
  closed for everyone ("Server shutting down"), never passed to a backup (`net_ded_close`); the launcher's Stop writes
  `dedicated.stop` in the program's own folder, which the program looks for each second, with the same end.
- **The launcher** (`platforms/pc/launcher/settings.c` `app_dedicated`): the Play page's link "Dedicated server" starts
  `rfpc.exe --Headless --run dedicated +dedicated` in the copy, with no console window, its log in the copy's
  `dedicated/log.txt`; the same link then reads "Stop the dedicated server".

**The port's choices, none of them in `port.h`** (each is the only way the port has to do the game's thing): the
program is `rfpc` with a word rather than a program of its own; the next circuit closes and opens the server (the
clients join again by themselves); the results' `<Dedicated>` is 1 on it. The rest is the game's.

**Security.** The two new readers (the list's file, a vote's line) are bounded by their length and a NUL, reject any
control byte, and are fuzzed (`tools/netfuzz`'s targets "dedicated: the circuit list's file" and "dedicated: a vote's
command"); a vote's line reaches the server only inside the sealed channel; a vote counts once per proved player.
**Protocol 14** (13 before): `BYE`'s reason 7.

### A program of its own, closed (5 December 2026)

The author's rule of 5 December 2026, before the first publication: the engine's sources are given, what is around it
is given as a program. The dedicated server is now `dedicated.exe`, as the game's is `rFactor Dedicated.exe`: a closed
program of Open-rFactor's releases beside `rfpc.exe`, under the launcher's licence, made of the engine's objects and its
own files: the program above (its start, its pace, its circuit, the launcher's channel, its stop, its window),
the circuit list, the pause, the advance and the votes on the host's session, the rules without a session
(`netded.c`), its window. It takes the same words (`+dedicated`, `+profile`, `+nowindow`) and does what `rfpc
+dedicated` did, so the sections above describe it unchanged; the launcher's page starts it with the same arguments.
`rfpc.exe` links the public piece `game/dedicated_public.c` (the interface `game/dedicated.h`, no `#ifdef`): given
`+dedicated`, it writes in its log and in a box of the system that the dedicated server is `dedicated.exe`, and ends.
The engine keeps the server without a car of its own (`net_ded_set`: the dedicated bit, no host car, no migration), a
player's side of a dedicated server (the join again of `BYE` 7, `/vote` and `/callvote`, the votes' pages' buttons) and
the switches of a session without a player (`race.c`, `display.c`, `apps.c`); what the program reads of the session
goes through views of `net.h` (`net_peer_view`, `net_slot_view`...). The network's identity does not change: none of its
files moved. The split, piece by piece: `docs/MULTIPLAYER.md`, "Step 5: the dedicated server, a closed program".

## Multiplayer: back at the first try, the remote cars in sync

(3 December 2026; `docs/MULTIPLAYER.md`, "Step 5: in sync (3 December 2026)"; the author's trial with a friend the
same day.) Four things the author saw: a driver's car taken by the AI in practice (the port's hold now in a race only:
"Multiplayer: the server that moves and the driver who comes back"), a join back that failed the first time, the cars
jumping on the client, and the remote cars without their smoke, sparks and pit crew.

### Back at the first try

**What failed** (the author's `log.txt` of that day, his join to his friend's server, whose box lets nothing in
unasked): the list reached the server through the rendezvous (step 4); the join, from a new session socket as each join
opens one, asked three nodes of the DHT of that time its address as the Internet sees it, once, for 2 s. None answered,
so the join went on without its rendezvous, the server's box dropped its HELLO, and the join page's 8 s ended: "Join
timed out." (`sub_4C1CD0`, the game's page and its 8 s). His second try, 30 s later, found two nodes answering and
joined in 0.76 s. On this PC a second thing showed: a driver back reached the server's list directly (his list socket
had opened that way before), the server's session port not known open, and the join waited 3 s of silence before its
rendezvous (`rdv_join_late`).

**What the game does.** The join page and its 8 s, "Join timed out." (`sub_4C1CD0`); a driver who left is gone at once
and gets his laps back with the same name, `Unique ID`, VEH and upgrade code (`sub_52A480`, `sub_530820`). The game has
no rendezvous: the hole punching and the reconnection's secret are the port's (steps 4 and 5).

**What the port does now** (`net_rendezvous.c`; the list server in the DHT's place since 13 December 2026):
- **The rendezvous lasts the whole join wait.** The server is asked over the list's way (`RDV_JOIN`) every half second
  from the start, towards the best address this machine knows for its session socket: the one the list server told,
  else a guess (the host its list socket is seen under, at the session socket's own port: a router that keeps the
  inside port, as most home boxes do). The join's HELLO goes meanwhile. Once the server answers the rendezvous, it is
  asked again every second until the join itself is answered (a punch lost, the address learnt after the guess); 6 s
  without its answer (30 s for a row still connecting), the join goes on as it is (its own 8 s).
- **A server reached directly but whose session port is not known open** (its router's way or a public address not
  proved): the join's rendezvous at once beside its HELLO, the first of the two answers taken (before: after 3 s).
- **The server closes a returning driver's old connection at once** when his join proves his slot's secret (or his
  player key): his place is the secret's, never the old connection's (before: only after 3 s of its silence). In a race
  his car is held then given back (`~MP Car Hold`); in the other sessions it leaves as the game's, its laps kept for
  this join.

**How it was tried** (on this PC, 127.0.0.1 only; `tools/natsim.py` two cone NATs with 2 % of loss each way (`--loss`),
the server's box refusing everything unasked and its router offering no mapping (`--proto userbox`); two `rfpc` without
a window; the client `mpreturns=10,12`): before, the first return never came back (27 joins in 6.5 minutes, each "Join
timed out."); after, 10 returns of 10 at the first try, joined 1.2 to 1.8 s after JOIN. The closing of the old
connection was not tried apart (each return of this trial left by the menus, its connection closed by its `BYE`).

Test words (`main.c`, `net.c`):
- `mpreturns=N,G`: a client leaves its session G s after being in it (LEAVE TRACK's way, as `mpleavetrack`), joins
  again from the JOIN tab's first row 1 s after it shows a server, a failed join tried again from the main menu, N times;
  the log says each return and each failed join.

### The remote cars without jumps

**Measured first** (on this PC, 127.0.0.1 only: a host without a window, its car and two AI cars driven by the AI
(`mpaitoggle`, `cmd=Toggle_AI_Control@3`), a client in a window of 960 x 540 at the monitor watching the host's car
(`watchcar=0`), its own car driven by the AI; `tools/netsim.py` between them, 50 ms of round trip with 20 ms of jitter
and 1.5 % lost each way; Brianza_JR, OWChallenge06, practice, 110 s of the client's session, its first 15 s left out).
The test word `mpgap` now also writes every remote car as each frame draws it ("mpgap drawn", `net_gap_drawn`, at the
frame's game clock), and `tools/netgap.py` takes those frames as a screen of 60 Hz shows them: the gap to where its own
machine had the car at that instant, the change of that gap from one refresh to the next (a jump the car did not make),
and the drawn speed against the car's own over the same refresh. Three runs: the game's rules (the port choices below
at 0, the game's default 64 / 64 kbit/s), the same on the LAN class (`mpconn=5`), and the port now:

| | The game's rules, 64 kbit/s | The same, LAN class | The port now |
|---|---|---|---|
| The client's car: states a second sent (received by the server) | 8.7 (9.1) | 12.2 (12.5) | 17.5 (18.0) |
| The server's three cars: states a second the client receives | 34.2 | 89.5 | 89.8 |
| The client's clock: shifts after the join's | 92, 11.5 ms each on average | 74 | none (spread) |
| The server's car drawn by the client: gap mean / 95 % / largest (m) | 0.448 / 1.079 / 1.61 | 0.559 / 1.055 / 1.31 | **0.027 / 0.053** / 1.23 |
| the same: refreshes a minute jumping past 10 cm, 25 cm | 51.4, 33.1 | 39.9, 25.7 | **4.6, 1.7** |
| the same: refreshes a minute 5 m/s off its speed | 47.9 | 35.4 | **1.7** |
| The client's car drawn by the server: gap mean / 95 % / largest (m) | 0.081 / 0.287 / 1.20 | 0.054 / 0.233 / 0.97 | **0.034 / 0.127 / 0.22** |
| the same: refreshes a minute jumping past 10 cm, 25 cm | 87.9, 16.0 | 60.1, 16.6 | **0, 0** |
| the same: refreshes a minute 5 m/s off its speed | 105.3 | 78.7 | **0** |

(kept outside the repository, `captures/multiplayer/sync/p3_*.txt`, both logs of each run; `p3_game.mp4` and `p3_after.mp4`: 6 s of the
client's monitor, the host's car through the first chicane, by the game's rules and now.) The LAN class alone does not
take the jumps away: they came from three things, the rates the least of them.

**What the game does** (`spec_multijoueur` §10, §11):
- **The rates** (§10): a machine's declared connection (`Multiplayer.ini`'s `Upstream` and `Downstream Rated KBPS`,
  64 / 64 by default: the period's ISDN) makes what it can send (`sub_533760`, `sub_5337D0`), its car's states a second
  (`sub_52B900`: 15 a second at 64 kbit/s between two players, 4 to 35), the server's relay to it (its class's interval,
  `sub_533E20`: 1/12 s at 64 kbit/s; its car rate from its declared download, `sub_534180`: 16; the cars nearest first,
  `sub_534600`); a client holds its state while the server's extrapolation of the last one stays within 0.15 m and
  0.5 m/s (`sub_480780`). The port had these exactly, each next send due from the frame that sent (a frame's lateness lost every time):
  8.7 states a second of the client's car measured.
- **The clock** (§11.1, `sub_52A1C0`): each answer of the server's clock, once a second, moves the client's clock at once
  by a share of the gap (0.25 + 0.75 x the best round trip over this one's), at most half a round trip. With a jitter of
  20 ms the gap of one answer is mostly the jitter: the clock moved 92 times in 100 s, 11.5 ms each on average, and every
  remote car jumped with it by its speed times the shift (0.5 m at 160 km/h).
- **The remote car** (§11.2, §11.3): its last state extrapolated to the clock (`sub_5C0B30`), followed by springs in
  sub-steps of 0.025 s, the AI's tick (`sub_524DA0`, their factor `sub_524CD0`); the frame draws it carried to its own
  clock by the target's velocities (`sub_5BF780`, `sub_5A6500`).

**The port's own defect, fixed** (`netcar.c` `netcar_shown`): the springs' sub-steps kept the grid of their first one,
and the tick asked the pose at its own clock; once the clock had moved by a share of a sub-step, the pose was the last
sub-step's, up to 25 ms (10 ms on average) older than the tick that took it, and the frames carried it from the tick:
the client drew every remote car 0.4 m behind at 150 km/h, and by 25 ms more each time the clock's corrections crossed a
sub-step (the "refresh" jumps of 0.5 to 1.2 m in the first runs, one tick of travel). The pose between two sub-steps is
now the last one carried to the asked time by its own velocity and spin, as the game carries every car to its time
(`sub_5A6500`). A server's clock never moves: its picture of the clients' cars had no such lag.

**The port's choices** (`game/port.h`, both hidden in the launcher; PC 1, Vita 1: the Vita's cost is a few states a
second more to read):
- `~MP Modern Rates` (1024): this machine's declared connection read as at least 1024 kbit/s up and 8 times that down; a
  rate written above stays the player's, and the game's rules make the rest. 0: the rates as written. (Removed on
  4 December 2026 with the declared rates: "Multiplayer: the modern network", `~MP Net Rate`.)
- `~MP Smooth Cars` (1): the client's clock taken from the answer of the shortest round trip among its last 8 (the
  others carry the jitter; the latest taken when the two cannot both be true: the server's clock moved) and corrected at
  2 % of the time, 10 % while more than 100 ms is left (the join's first seconds): the remote cars seen 2 % faster or
  slower for a moment rather than jumping; the relay's and a client's sends on their due times (the rates kept); between
  two sub-steps the drawing carries a remote car by the shown car's own velocity (the springs' next sub-step moves it by
  it) rather than the target's, whose difference made a saw-tooth at 40 Hz while the springs pulled. 0: the game's.

**Not done: an interpolation buffer.** Drawing the remote cars some 100 ms in the past, between two states received,
would smooth them more but show every one of them where it was, not where it is: the contacts, the slipstream and the
gaps on the track would all be 100 ms late, and the game does not. The port keeps the game's extrapolation and springs.

Test words and tools: `mpgap` ("mpgap drawn" each frame as above); `tools/netgap.py` (the drawn frames: `--from`, `--to`).

### The remote cars on the ground

(21 December 2026, port choice `~MP Grounded Cars`.)

**What was seen**: a remote car whose machine fell silent for a moment (a cut of its line, datagrams lost) went down
into the road as its latest state aged: its wheels under the asphalt at half a second, the whole car under the road at
2 s. The cameras that watch it went down with it: Swingman showed a white world seen from under the track, a trackside
camera an empty road.

**What the game does** (`spec_multijoueur` §11.2, §11.5): the remote car's target is its latest state carried to the
common clock (`netcar_extrapolate`, `sub_5C0B30`): by its velocity, and on the vertical by the gravity's share,
-9.81 h / 2 dt with h = dt (1 - 1.25 dt) up to 0.4 s and 0.2 beyond (the record keeps no vertical acceleration): 0.28 m
lower at 0.3 s, 0.49 m at 0.5 s, 1.96 m at 2 s. The springs follow it (`sub_524DA0`). The game's remote cars collide with
the track only within `Remote Vehicle Collision` (200 m by default) of the machine's own car (`sub_5A7BD0`), which holds
them up there; farther nothing does, and the game shows them going down so. The port stands in for that collision with
`netcar_floor` (`remote_pose`: the shown car kept at its latest state's height over the ground beneath it), within the
same 200 m.

**What the port does now** (`game/net_cars.c` `remote_pose`; `~MP Grounded Cars`, PC 1, Vita 1, hidden in the
launcher; 0: the game's): the same floor at any distance. The machine that drives the car is not touched: its
simulation, its states and what it sends stay the same; only the pose the other machines draw of it (their cameras,
their replays) stays on the road. Its cost: one ground query per remote car at each AI tick (40 a second), as the cars
within 200 m already had.

**Measured** (this PC, 127.0.0.1 only: a host and two clients in windows beyond the screens, Brianza_JR, Panoz, first
practice; the clients through `tools/netsim.py`, 80 ms of round trip, 10 ms of jitter, 3 % lost each way; `steps=1`
with the profiles' `Max Framerate` at 60, so the session's clock keeps the pace of real time; client A's car driven by
the AI and silent (`mpsilent`) for 0.5 s and for 2 s in turn, 16 windows from 95 s to 187 s of the session; the host
watches it in its trackside cameras, client B with Swingman (`watchcar`). The test word `mpgap` now also writes each
drawn car's sinking, `sink=`: its height under its latest state's height over the ground beneath it. Two runs of the same
build: `~MP Grounded Cars` 0, then 1.) Client A's car as client B draws it, beyond 200 m of B's own car (the host's
figures: medians and lowest within 0.1 m of these, 65 % rather than 74 % at 0.4 to 0.8 s, and 0 % at every age now):

| The latest state's age | 0, the game's: sinking median, lowest, poses over 0.3 m low | 1, the port now |
|---|---|---|
| 0 to 0.2 s | -0.09 m, -0.44 m, 0.4 % | 0.00 m, -0.02 m, 0 % |
| 0.2 to 0.4 s | -0.14 m, -0.32 m, 0.3 % | 0.00 m, -0.01 m, 0 % |
| 0.4 to 0.8 s | -0.37 m, -0.59 m, 74 % | 0.00 m, -0.02 m, 0 % |
| 0.8 to 1.4 s | -0.87 m, -1.23 m, 100 % | 0.00 m, 0.00 m, 0 % |
| 1.4 s until hidden (2 s) | -1.43 m, -1.88 m, 97 % | 0.00 m, 0.00 m, 0 % |

Within 200 m of the watcher's own car: 0 % in both runs (the floor was there already). By the game's rule a young state
can still be drawn low: after a cut, the springs bring the car back up from where it went down (the -0.44 m at 0 to
0.2 s). Pictures (kept outside the repository, `captures/multiplayer/ground/`, with both runs' logs): each watcher took
one as A's latest state passed 0.45 s and 1.9 s of age (`shotstale`), the monitor's view zoomed twice (`cmp_*.png`: the
game's rule above, the port's below). By the game's rule the wheels are under the asphalt at 0.45 s; at 1.9 s the
Swingman camera is under the track (a white world, the tyre walls seen from below) and the trackside camera shows an
empty road. Now the car is on the road in every picture.

Test words: `mpsilent=T0,T1[,T2,T3...]` (several windows now, 16 at most); `shotstale=A1,A2,...` (a picture each time
the latest state of the remote car the cameras follow grows older than A1, A2... seconds, 8 of each at most); `mpgap`'s
`sink=`.

### The remote cars' effects

**What the game does** (`spec_multijoueur` §9.1, §10.4; `spec_effets` §3.3, §3.4; `spec_effets_restants` §2.3, §3): a
car's effects travel as its class 1 events, through the same queue as its states: its compact state of the effects (the
16 bytes of `spec_effets_restants` §2.1: each wheel's smoke and dirt intensities and skid, the discs' glow, the
engine's white and black smokes and flames, the sparks' count, spread, places and velocity; 6 bytes when the engine
byte and the sparks are nil), recorded at most every 0.125 s and only when it changed, or every 4 s; a backfire; a wall
skid. The server's relay to a client sends the waiting events of the other cars first, 6 bytes and their size each
(§10.4), then the cars. A machine emits every effect of a remote car itself from its last state, on the car as it shows
it, at the 40 Hz of its tick, as a replay does (`sub_59B9E0`, cases 2 and 3): the smoke and the dirt from each wheel's
intensities (a wheel touches when its centre less its radius is under the ground), the dust from the car's speed, the
rain's spray from the track's wetness there, the sparks at their places on the car, the engine's smokes and flames at
its exhaust; the skids from the same intensities. The thrown pieces (`particle`, type 12) are dead in rFactor 1.255
(the car's reaction is never set: `spec_effets_restants` §3): nothing to send; a part the car lost is in its state (the
present parts' word): the remote car is drawn without it.

**What the port did**: nothing of a car's effects left its machine (the recorder's records went to its replay only):
the remote cars had no smoke, dirt, spray, sparks, flames, backfires or skids.

**What it does now** (protocol 15; `netproto.c` `net_read_fx` / `net_make_fx`, `NET_EV_FX`; `net.c` "the cars'
effects"; `race_weather.c` `race_fx_remote`, `fx_remote_pass`): the recorder's records of this machine's own cars (`VfxRecord`)
go to the others, up to 8 in an event (a record: its slot, kind and time, then the state's 6 or 16 bytes or the wall
skid's point, normal and amount), unreliable as the car states are (a state lost comes again within 4 s): a client
sends its own car's at each frame; the server sends each client the records of its own cars and of the other clients
first in that client's relay budget, as the game. A receiver keeps each remote car's last state and passes it at 40 Hz
of the session's clock on the car as it shows it (`vfx_pass_replay`, the replay's pass), its sparks at their places
and its engine's smokes at its exhaust on its own car (`ai_fx_places`), its backfires and wall skids at once; a remote
car's records go into this machine's replay as its own cars' do. The wheels are the car's own, also while it is shown
with the temporary vehicle (`Delay Vehicle Graphics`, `sub_480B90`: in practice, qualifying and the warm-up a remote
car is drawn with `MultiplayerVehicle.SCN` until the monitor; its effects and skids come from its wheels, not from that
drawing: `ai_own_body`). A client's record must be its own car's (the server refuses another).

**Tried** (the loopback trial of "The remote cars without jumps": 50 ms, 20 ms of jitter, 1.5 % lost; the host's own
car driven by the test word `fxdrive` (full throttle, braking with a downshift, a slide on full lock: smoke, skids,
backfires, the pit wall), both at `Max Framerate` 60, the client watching it (`watchcar=0`)): the host's car's records
reached the client (43 of the 44 compact states sent after the join, both wall skids; the client's car's at the
server: 15 states of 16, 4 backfires of 4; a median of 44 to 77 ms between a record and its arrival), 0.3 to 0.9
records a second a car (a state every 4 s for a car without effects), under 0.5 kbit/s. Particles alive each second,
on the host from its own car and on the client from its records: 20 and 15 seconds with some, 277 and 184 in all,
75 and 48 at most (the client's are the compact state's, quantised as the game's, at its own frames). Before, none on
the client: nothing was sent; the protocol's first run still showed none, the remote car being shown with the
temporary vehicle, whose drawing has no wheels (fixed: `ai_own_body`). (Outside the repository, `captures/multiplayer/sync/p4_fx*`;
the cockpit view the client's monitor gave of the host's car showed none of the effects behind it: no video kept.)

Test words: `mpgap` also writes each effects record sent and received ("mpgap fx out", "mpgap fx in": slot, kind, time)
and the particles alive every second ("mpgap particles").

### The remote cars' pit crews

**What the game does** (manual, "The pit crew and the lane worker at the monitor and in a replay"; `spec_stands` §15)
[H]: the pit object of a car its machine runs moves its crew (`sub_563750` for the vehicle types 0 and 1); each change
of the crew's state is an event (`sub_562E30`, class 5, subtype 2) that goes out with the car's other events, and the
distributor applies it to a remote car (type 2) only (`sub_491C60`): a machine shows the crew of a remote car at its
stall at the moments its own machine served it.

**What the port did**: the port's animated crew of an AI car (`~AI Pit Crews`) follows that car's
stop as the AI runs it (`ai_crew_stop`); a remote car is not run here, so its crew never came out: the remote cars
stopped at an empty stall.

**What it does now** (protocol 15, `NET_EV_STOP`; `netproto.c` `net_read_stop` / `net_make_stop`; `net.c` "the pit
stops"; `ai_player.c` `ai_remote_stop`; `race_capture.c` `race_net_stop`): each machine sends the stops of its own cars as their crews
read them (a client its car's, from its player's crew, `crew_view_fill`; the server its player's car's and its AI
cars', `ai_crew_stop`): the state (heading for the stall, served there, leaving), the crew's call and the car's
approach, the service's start and release, each wheel's jacks up and down, the fuel's flow, the tyres changed and a
stop/go served alone; reliably, at each change (0.25 s apart at most within a state); the server passes a client's to
the others. Every time is on the session's clock, which the machines share. A receiver gives the remote car that stop
(`ai_remote_stop`): its crew is called, walks out, jacks the car, changes the tyres, fills it and lets it go at those
times, at the stall, the garage and the wheels' places this machine has for that car (the wheels measured from its
loaded car once a call: `crew_wheel`; its model's wheels, box and kind its own, also while it is shown with the
temporary vehicle). A client's stop must be its own car's (the server refuses another). The men's own steps (their
walk, their gestures within the service) are this machine's crew's, as for an AI car: the service's moments are the
car's machine's.

**Tried** (the loopback trial of "The remote cars without jumps", practice, both machines' cars driven by the AI;
`mppit=60` on both, `crewlogall`): the host's car and the client's asked at 60 s; each crew was called at 60.02 on both
machines, and served the car at the same times to the hundredth on both: the host's car from 111.09 to 119.16, the
client's from 122.38 to 130.45, each wheel's jacks and the fuel's flow the same; an AI car of the server called at
128.79 on both, its stop called off when the AI took it to its garage, its crew gone at 153.70 on the server and 153.76
on the client. Every stop message arrived (8 from the server, 4 from the client: reliable). Before, the remote cars'
crews never came out. (Outside the repository, `captures/multiplayer/sync/p5_pit*`.)

Test words: `mppit=T`: from the session's clock T, each of this machine's own cars asks for a stop once a session, the
first time it is on the track (the AI driving the player's car, and on the server its AI cars: `ai_test_pit_car`); the
log says each ("net: test: mppit"); `mpgap` writes each stop sent and received ("mpgap stop out", "mpgap stop in":
slot, state, call, approach, start, release, tyres, stop/go); `crewlogall` (the crews' journals, every crew's).

## Multiplayer: the two machines' return and the host's own car

The end of step 5 (3 December 2026; `docs/MULTIPLAYER.md`, "Step 5: the two machines' return" and "Step 5: the host's
own car"; protocol 16).

### The two machines' return

**What the game does**: no migration (§8.8.1: the server ends with its host, `sub_4BDA30` → `sub_522940`). The port's
choice `~Host Migration` ("Multiplayer: the server that moves and the driver who comes back") moves a player's server to
its backup; with two machines the backup cannot tell its own line cut from the server gone, takes the server after 10 s
of silence (`MG_SURE`) and two servers ran when only its line had been cut.

**What the port does** (`net_migrate.c`, "step 5's rest: the two machines' return"): the first server goes on.
- A backup that takes the server over alone (no client said the server was gone: `mg_backup_frame`) keeps the first
  server's address, the session's identifier, the session key that named it and the epoch (`mg_ret_arm`); its server
  asks that address each 2 s for 10 minutes whether the session is open there (`mg_ret_frame`: `MIGRATE` kind `PROBE`,
  the session, a fresh 24-byte nonce, 64 zero bytes).
- The first server, while it is the host of that session and a player's server (`mg_on`), answers (`mg_probe_in`:
  `HOME`, the nonce, session and epoch signed by the session key, `net_mg_signed`) only the address of a backup it named
  for that epoch (`g_named`, the last four), twice a second at most; the answer is no bigger than the question.
- The lone server checks the answer against the session key (`mg_home_in`; refused otherwise), closes with `BYE` reason
  8 carrying the first server's address (its own clients, a driver who joined it meanwhile, follow: `rejoin_to`), says
  "The first server is back: this machine joins it again." (`port_tr`) and goes to the main menu at once; `main.c`'s
  join again (`net_rejoin_take`, the dedicated server's next circuit's) joins the first server 3 s later. Its slot's
  secret or its player key proves its held car (`~MP Car Hold`), taken back where the first server's AI left it. The
  first server's join password is proved by its Argon2id key, which the backup's state carried (`NET_MR_SERVER`; never
  the password): kept 150 s for that join (`g_ret_pw`), wiped once the join is accepted. A client of the lone server
  reads "The server goes back to the first server: this machine joins it." and joins it too (the first server's password
  typed again if it has one).
- A take-over's state records are taken when younger than 5 s before the server's last word (`mg_stale`); until this
  part, 5 s before the take-over's own time, which left a lone backup (10 s after that word) none of them.

**Protocol 16** (`netproto.c`): `NET_BYE` reason 8 and the first server's address (its family 0 or 1, 16 bytes, a port 1
to 65535); `NET_MIGRATE` kinds `PROBE` (its signature only zeros) and `HOME` (the nonce in the signed bytes); fuzzed
(`tools/netfuzz`: `bye`, `migrate` and their round trips).

### The host's own car

**What the game does** (`spec_multijoueur` §6.2): the host of a server opened from the game is a participant node as the
others; Driver Hot Swap (`sub_461870`), the swap (`sub_528670`, `sub_528A10`, `sub_52D580`), the stop's DRIVER line
(`sub_560670`) and Passenger Select (`sub_52AE90`) test nothing of the host.

**What the port does** (`net_swap.c`, "passengers and driver swaps"): the port's server kept its own car (slot 0) out of the
swaps since step 2; now a spectator rides it, the host's Driver Hot Swap (`net_hotswap`, the server's `Allow Hotswaps`)
or his DRIVER line at a stop (`pit_swap_watch`; `race.c` leaves the driver's change to the network on any multiplayer
machine whose car's drivers the network gave, a client's only before) asks the swap (`host_hand_ask`), `swap_frame`
sends the state and the setup (the server's `Driver Swap Setups`) to that co-driver alone and the slot becomes his
(`slot_driver_change`): the host keeps his name, node, `Unique ID` and nation (`g_hp`) and rides the car, without a car
of his own (`net_spectating`, `race_can_drive`). The co-driver's Driver Hot Swap naming the host gives it back: the
server's machine takes it as a client's does (`client_swap_in`, `host_swap`). The setup's parts go to the co-driver the
swap named (`Slot.swap_to`).

### How it was tried

On this PC, 127.0.0.1 only, two `rfpc` without a window each time, Brianza_JR, `OWChallenge06` (the logs outside the
repository, `captures/multiplayer/step5_rest`):
- the client's line cut 40 s in the race (`mpcut=60,40`), a join password: the client took the server alone 10 s after
  the host's last word while the host's AI held its car; the line back at 100 s, the first server answered 2.1 s later,
  the lone server closed, its machine joined again (the password proved by the kept key) and took its car back at 108.27
  s, 93.2 km/h, where the AI had it; no "Connection lost";
- the host's own car (the host's `Allow Hotswaps` 1, the client a spectator riding it, both cars driven by `mppilot`):
  handed over in motion at 164.7 km/h (the client's machine took it 0.01 m from where the host's left it), given back at
  165.1 km/h (0.76 m), handed over again at the host's stop (the DRIVER line, the swap at the release and 0.5 s, the car
  at rest in its stall); three driver changes.

Test words: `mpride=T,host` (a spectator rides the host's car at the session's clock T); `mpswap=T[,V]` and
`mppitswap=T` now on the host too (its own car).

## Multiplayer: the cheating checks

The cheating step's first part (3 December 2026; `docs/MULTIPLAYER.md`, "Cheating"; port choices `~MP Cheat Checks` and
`~MP Cheat Kick`; the protocol stays 16: nothing new travels).

**What the game does** (`spec_multijoueur` §12.1, §12.2): each machine simulates its own car and sends its state; the
server takes a received state when the sender drives that slot (`sub_532800`, `sub_5217C0`: the slot's byte from the
sender's own node) and when it is newer than the one it holds (`sub_533AC0`), and checks none of its values: no speed,
no move, no position on the track, no lap time. A lap is the crossing its machine sends (`sub_491C60` → `sub_46A5C0`),
taken by the steward's own rule (`spec_commissaire` §3: the lap counts once sector 1 was crossed). The game has no rule
against a cheater: the administrators' `/kick` and `/ban` (§5.3), the dedicated server's votes (§5.2); its
`Report Mismatches` and `Mismatch Response` (§13.4) are about the files, not a car.

**What the port does** (`game/netcheat.c`, `net_race.c` "the cheating checks"): with `~MP Cheat Checks` (PC 1; the Vita never
hosts, 0), the server reads each state a client sends of its own car, and each line it says the car crossed, against
what a car can do; the bounds are wide enough that a car driven honestly never reaches them, and their margins are
logged.
- **A move** longer than its larger speed (bounded by the speed cap) plus 30 m/s allows over its time, × 1.25, + 15 m
  (its time the larger of the stamps' gap and the server's wall clock's, so that a server that stalled never sees a
  jump): reported, unless the car lands within 30 m of a place the game puts a car (a garage: Escape, a tow; a grid
  place; an AIW teleport place; the pit lane, an AIW branch other than the lap's), where its watch starts again.
- **A speed** above its gearing's top speed (`ai_top_speed`: `phys_top_speed` of its vehicle with the AI's setup, the
  car the server holds for it) × 1.5 + 10 m/s, 5 states in a row (160 m/s when its top speed is unknown).
- **Its positions against its speeds**: over windows of 2 s of states at most 0.35 s apart, the displacement the speeds
  give (trapezoids) against the one the positions show, within 3 m + 6 % of the path; a window with a change of speed no
  tyre gives (past 25 m/s² + 4 m/s: a contact, a landing, a rollover), or with a state in the pits at a place of the
  game (the stall's placement), is not judged; two windows in a row past it (each one past it logged).
- **Over the ground** (the AI's ground probe, `track_ground_mt`): 25 m over it, or over none, without falling faster
  than 3 m/s, for 3 s.
- **Its clock**: its states stamped more than 3 s + its round trip ahead of the server's clock, for 5 s of the server's
  wall clock (a state is sampled before it arrives: an honest stamp is behind).
- **The lap's line** crossed more than 60 m + a quarter second of its speed from the line (its position at the
  crossing's time taken from its states, its distance into the lap from the nearest AIW waypoint, `track_nearest_wp`).
- **A lap** watched whole (begun at the lap's line with nothing moved since, sector 1 crossed, no gap above 2 s in its
  states) whose states' path is under 70 % of the lap's length (the AIW's, or its dry line's when shorter); a lap under
  60 % of the lap's length at the speed cap.
- **A state with numbers no car has** (not finite, past 1,000 km or 10 km/s): reported and never kept.

What the game allows stays allowed: Escape to the garage and back, the pits, a tow, the grid, contacts, rollovers,
landings, lost or late states (an older state is not judged), a car taken over by another driver (a swap, a driver who
comes back, the AI that held it: another connection's token starts the watch afresh), a new session (every watch ended,
2 s of quiet). A car a client does not drive (the server's AI, a held car) is not watched.

**The response** (the port's choice: the game has none): each report, one per kind each 10 s, goes to the server's log
(`net: cheat: Alice (slot 4) reported: jump: moved 301 m in 0.04 s, at most 19 m at 60.00 s (report 1)`), to the host's
screen (a server opened from the game) and to every administrator's chat
(`Check: Alice: moved 301 m in 0.04 s, at most 19 m [1]`, the port's texts in the host's language, `porttext.c`).
`~MP Cheat Kick` (0 by default: never) kicks a driver once his car was reported that many times, as `/kick` does
(`net_boot_ai`); the people decide, as in the game. The host sets both in the game's multiplayer page (Create: "Check
the cars for cheating", "Kick a driver at N reports", drawn over the 7 themes too), the launcher's "Dedicated server"
page in its 27 languages. At the end of each watch the log gives its margins: the largest share of each bound a measure
reached (`net: cheat: margins of Alice (slot 4, another driver): jump 0.09 speed 0.38 ...`), under 1 for an honest car.

What plausibility cannot see is left to the step's second part, the re-simulation by sampling (`docs/MULTIPLAYER.md`,
"Cheating: what remains"): more power, more grip, a lighter car, falsified commands, all of them within what a car can
do.

### How the checks were tried

On this PC, 127.0.0.1 only, three `rfpc` without a window, Brianza_JR, `OWChallenge06`, the host and two clients each
driving their own car (`mppilot=170`, or the AI by Toggle AI Control), three AI cars (the logs outside the repository,
`captures/multiplayer/cheating`):

- the cheats (`mpcheat=KIND,60` on a client): a jump of 300 m reported at once (then over no ground, then its lap's line
  302 m from the line); its speeds sent × 1.5 reported by its positions 4.35 s later; its clock 25 % fast by its
  positions 4.3 s later and by its clock 17 s later; a lap's line faked at its first false crossing (the line, the cut
  and the lap time); with the host's `~MP Cheat Kick` 3, the jumping client kicked at its third report, 13 s after its
  cheat began; the client that took the server over when the host left (step 5) went on checking;
- honest: a 25-minute session (practice, then a 10-lap race) with one client through `tools/netsim.py` (150 ms, 40 ms of
  jitter, 3 % lost, 2 % reordered, 1 % doubled) and its Escape to the monitor and back in the car (its watch started
  again in the garage), the other's line cut 12 s, 88 wall and 23 cone contacts and 2 between cars: nothing reported;
  the host's car handed to a client in motion at 164.7 km/h, given back at 166.9 km/h and handed over again at the
  host's stop: nothing; the clients' cars driven by the AI (Toggle AI Control) with a stop each: nothing reported, but
  one window each 6.7 m and 6.3 m off its speeds at rest in the pits (the stall's placement): since then a state in the
  pits at a place of the game leaves its window unjudged, and the same trial gave 0.02 and 0.05 of the bound. The
  largest shares of their bounds an honest car reached in all the runs: a move 0.41, a speed 0.58, positions against
  speeds 0.27, a lap's length 0.69 (the bound's share of the lap driven), a lap's time 0.24, the line 0.06, the clock
  0.03, the height 0.01. No car rolled over in these runs (a rollover's speed change leaves its window unjudged as a
  contact's). The checks' own arithmetic costs 32 ns a state (2,000,000 states of a car on a circle), with one ground
  probe per state on the server; nothing new travels.

Test words: `mpcheat=KIND,T` (a client's cheat in what it sends of its own car from its session clock T, its simulation
untouched: `jump` its positions 300 m ahead along its heading, `speed` its speeds × 1.5, `clock` its stamps running 25 %
fast, `line` sector 1 and the lap's line sent every 30 s where the car is). `tools/netfuzz` (`cheat`): the checks fed
any bytes as states and crossings, and its self-test (an honest car on a circle never reported; a jump, a motion, a
clock, a line and a cut, a hover each reported).

## Multiplayer: the re-simulation

The cheating step's second part (3 December 2026; `docs/MULTIPLAYER.md`, "Cheating: the re-simulation"; protocol 17;
under `~MP Cheat Checks`, the first part's switch, and its reports and `~MP Cheat Kick`).

**What the game does** (`spec_multijoueur` §12.1, §12.2): each machine simulates its own car and sends its state; the
server keeps it (`sub_532800`, `sub_5217C0`, `sub_533AC0`) and never runs a car of another machine; no command travels.
A client made stronger within what a car can do (more power, more grip, less mass) or whose commands are made up
afterwards cannot be told from an honest one by its states.

**What the port does** (`game/netreplay.c`, `game/netrpwin.c`, `game/physrp.c`, `game/physrp_mb.c`; `net.c`, "the
re-simulation"). Now and then the server asks a client for a short stretch of its driving, runs the same steps again in
its own copy of the player's physics with the car's files and setup as the server has them, and compares where the car
went with the states the client sent while it drove.

- **The copy** (`physrp.c`, `physrp_mb.c`): `physics.c` and the multibody's files (`mbody.c`, `mbody_unrolled.c`,
  `mbody_vector.c`) compiled once more, every name they give the rest of the program renamed with `rp_` before it
  (`physrp_names.h`, written by `tools/gen_physrp.py` from those files; `--check` in the checks): its car, multibody,
  tables, aids and settings are its own, in the build's precision. Its questions to the rest of the game (the track's
  ground and walls, the aids' line, the weather, the field's wake) are answered by `netreplay.c` from the window; the
  game's randomness it draws is put back (`thread_rand_state`), so that nothing of the game's simulation moves. The
  car's files are loaded once per car (`phys_load` of the client's VEH with its upgrade code and its race model's
  collision body, the ballast the server gave it); the player file's keys and the port's choices the physics reads come
  from the window (`physrp_keys.h`). Built on the PC only (`cmake/sources.cmake`: `RFV_SOURCES_RESIM`,
  `RFV_RESIM_COPY`): the Vita never hosts and keeps the 2.2 MiB its code and tables would take there (760 KB of code,
  1.5 MB of tables); its recorder answers a server all the same.
- **The car's state** (`physics_resim.c`, "the re-simulation"): what the steps change, walked field by field (`rp_walk`: the
  pose, the steering, the aids' state, the engine, the gearbox, the tyres, the brakes, the fuel, the damage, the
  object's aero as the hits left it, the multibody's bodies, links and the hubs' geometry, the wheels' ground cache) and
  never what the files and the setup make: `phys_rp_take` writes it (25,164 bytes for the rTrainer), `phys_rp_give`
  reads it back, each number held to its bounds (a state past them is refused: no honest client sends one). Taking a
  state, hashing the car, giving a state to the copy change nothing of the game's car (the bench and the smoke the
  same).
- **The recorder** (the client, while it drives its own car in a server's session): around each call of `phys_step`
  (`race.c`) the call's environment (`phys_rp_env_take`: the weather, the aids' context, the wake, the surfaces' state;
  272 bytes, or "the same as the call before"), the commands of each step of 1/360 s as the physics takes them
  (`race_pass_input`), the session's clock after the call, the car's state every 0.5 s, the hash of the whole car before
  and after each call (`phys_rp_car_hash`: a car touched between two calls by anything but the steps, a pit stop, a
  repair, a placement, starts a new run). 4,096 calls are kept (68 s), 48 states (3,776 KiB in all).
- **The ask and the window** (protocol 17): the server's `RPASK` names a past span of the client's session clock (2 to
  3 s, ending 0.3 to 2.5 s before its newest state), every 15 to 30 s for each client (the first 8 to 15 s after its
  watch starts); the client answers with its window (`netrpwin.c`: its physics' signature, the player file's keys and
  the port's choices, the setup, the car's state at the first call, each call's clock, time step, environment and
  commands, the hash of the state after the last call), deflated, in `RPWIN` parts of 1 KiB on the reliable layer at a
  tenth of its usable upload (at most 4 KiB/s); or with a refusal and its reason (below). The reader holds every number
  to its bounds (`rpw_read`: 600 calls, 18 steps a call, 512 KiB of state, the environment's own bounds).
- **The judge** (the server): one window at a time, the clients in turn, its replay sliced in each frame (1.5 ms at
  most); each state the client sent of its car (the server keeps 14 s of them) stamped inside the span is compared with
  the copy's car after the call it follows (the stamp at the call's end, or between it and the next call's start when
  the client's clock was moved to the server's between the two: `race_clock_shift`): 0.05 m and 0.1 m/s at most (the
  speeds travel to 1/32 m/s); then the hash of the whole car after the last call against the client's. **Equal**, or
  **apart**: two states past those bounds, two states stamped where no call ends, a state the copy refuses, or the hash
  at the end apart. A report (`NETCHEAT_RESIM`, the first part's channel: the server's log, the host's screen, the
  administrators' chat, the kick after `~MP Cheat Kick` reports) when two of the last four judged windows are apart:
  `Check: Alice: its own commands put its car 3.12 m from its states in 2.5 s [1]`, or
  `... do not give its car's state after 2.5 s` when only the hash differs.
- **Not judged**: what the copy cannot replay. The client refuses a span with a contact with anything but the track's
  walls and ground (another car, an object), a draw of the game's tables (damage, failures, the starter, misfires),
  water on the track (the port's standing water or a wet surface's cells: the weather itself, rain included, is
  replayed), the pit lane, Brake Help (its brakes are the client's own AI's), nothing recorded (not driving: the
  monitor, the garage) or a car touched between two calls. The server skips a window of another physics (precision or
  version: a Vita's float build on a PC server), whose car it could not load, whose setup is not the copy's, whose
  replay met something but the track or drew from the tables, whose states are too few, or whose calls' clocks go back
  over one another. A refusal the server's own view confirms (another car within 15 m or a track object within its reach
  for a contact or a draw, the pits in its states, water on its own track, a car at rest or in the pits for "nothing
  recorded") is left alone; six refusals, timeouts (90 s) or windows whose clock goes back in a row that it cannot
  confirm are reported (`NETCHEAT_UNCHECKED`: `Check: Alice: 6 checks of its driving refused in a row [1]`). A broken
  car (a piece, a wheel or a tyre lost, a hub moved) replays as it broke: judged.
- **The log**: each verdict (`net: resim: 27.0 s: Alice (slot 4): equal, 18.202 .. 20.709 s, 150 calls (900 steps), 57
  states compared, the largest gap 0.0000 m, 0.028 m/s (0 past 0.05 m), the state at the end equal; 14391 B (95240 raw),
  load 3.8 ms, replay 59.1 ms`), each refusal with its reason, each slot's totals at the end of its watch and the
  server's at the session's end.

**The cost** (this PC): the server replays a window of 1.5 to 2.5 s (90 to 152 calls) in 48 ms on average (11 to 66 ms;
`RH1`: 56 windows, 2,664 ms), about 40 times faster than it was driven, sliced at 1.5 ms a frame (30 to 45 frames); it
loads a car's files once (3.8 ms). A client asked every 15 to 30 s after its last verdict costs it about 2 ms a second,
0.2 % of a core (20 clients, 4 %); the judge keeps 36 kB a client (its last 14 s of states) and one window at a time;
the copy takes 1.7 MiB of tables and 0.9 MiB of code. The client: the recorder 22 µs a call of 1/60 s (1.3 ms a second,
its 3,776 KiB while it drives), a window made and deflated in 0.4 to 0.6 ms when asked; 12.8 to 15.0 kB a window (68 to
97 kB raw), sent at `~MP Modern Rates`' 4 KiB/s in 3 to 4 s, so about 0.55 kB/s on average beside its states (2.1 kB/s,
the median of these runs; 5 to 6.6 kB/s at most while a window goes). At the game's 64 kbit/s (`~MP Modern Rates` 0) the
client's states go at 10 a second instead of 23, its upload 1.4 kB/s (2.0 at most) of its 8; a window's tenth of it,
about 530 B/s, takes 24 s, so a window each 40 s or so, 15 to 28 states compared in it instead of 47 to 59; nothing
timed out and the states' rate did not change.

### How the re-simulation was tried

On this PC, 127.0.0.1 only, two `rfpc` without a window (`Headless=1`), Brianza_JR, `OWChallenge06` (the rTrainer),
three AI cars, the host and a client each driving their own car (`mppilot=170`); the logs, each verdict and each report
kept with the work's captures, outside the repository (`SW1` to `SW6` the self-test, `RH1` and `RH2` honest, `RCP`,
`RCG`, `RCM`, `RCC` the cheats, `R64` the game's rates).

- **The replay's exactness** (`mprpself`: one machine's 1,000 s alone, practice then race, 63 incidents with walls,
  cones and a lost wing): 151 windows of 2.5 s replayed, all 151 exact to the bit (each pose after each call and the
  whole car's state at the end equal), 6 draws of the tables and 9 stops refused. The first runs found the fields not
  yet walked (the object's aero after a hit, the hubs' geometry after a bend, a wheel's ground cache over no ground):
  walked since.
- **Honest**: a 15-minute session (practice, then a 10-lap race) with the client through `tools/netsim.py` (150 ms,
  40 ms of jitter, 3 % lost, 2 % reordered, 1 % doubled), its Escape to the monitor and back in the car, its car's 59
  contacts (33 walls, 21 cones, 5 with a lost wing): 56 windows judged, all equal (every state 0.0000 m from the copy's
  car, the speeds within 0.031 m/s, their quantisation), 4 refused and confirmed (2 in the pits, 2 contacts), no report.
  The host's car taken by the client at 164.7 km/h, given back at 166.9 km/h and taken again at the host's stop: 9
  windows equal, 3 refused and confirmed, no report; the ask outstanding when the host took his car back timed out 90 s
  later against a driver never asked: since then a watch ends with its driver (the host's own car, the AI's hold, a
  driver gone), and the same run again (`RH2b`) ended the watch when the host took his car back (2 windows equal), then
  5 windows equal and a stop refused and confirmed: nothing timed out, no report. `RH1` and `RH2` asked twice as often
  as now (a second window was asked while the first was replayed: fixed since).
- **The cheats** (`mpcheat=KIND,60` on the client, from 60 s): each judged window after the cheat apart, and the cheater
  reported at the second one: the engine's torque × 1.2 after 43 s (a first window 0.65 m apart, the second by the hash
  of its state only), the tyres' forces × 1.5 after 69 s (its first window not judged, another car near), the car 0.8
  times as heavy after 45 s (0.42 m, then 0.24 m), the commands made up afterwards after 78 s (4.79 m, then a refused
  contact, then 0.21 m); then again at every second window apart (3 reports each in 4 minutes). The reports' text:
  `Check: Alice: its own commands put its car 0.24 m from its states in 2.0 s [1]`.
- **The game's rates** (`~MP Modern Rates` 0 on both machines, the cheat `power`): the client's states at 10 a second,
  its upload 1.4 kB/s (2.0 at most), each window 24 s on the way and one each 40 s or so, 15 to 28 states in it; the
  honest window before the cheat equal, the 5 after it apart, the cheater reported 115 s after it began; no window timed
  out.
- **Fuzzing** (`tools/netfuzz`, UBSan, 300 s): `RPASK` 964,548 inputs (27,846 read), `RPWIN` 1,424,143 (136,793), the
  inflated window 965,351 (51,167): nothing past its bounds.

Test words: `mprpself` (this machine's own windows replayed on its own copy every 6 s, single player too: the replay's
exactness, the first field apart named); `mpcheat=power,T`, `grip`, `mass`, `cmd` (a client's car made stronger on its
machine alone from its session clock T, as a cheat writing into the game's memory would, what it sends being what its
car does: the engine's torque × 1.2, the tyres' forces × 1.5, the car × 0.8 as heavy; or its windows' commands made up:
a hair more lock and less throttle than it drove). `tools/netfuzz` (`rpask`, `rpwin` and the re-simulation's window):
the two messages' readers and the window's fed any bytes, and its self-test (each message written, read back the same
and refused when cut short).

## Multiplayer: the modern network

(4 December 2026; `docs/MULTIPLAYER.md`, "The modern network (4 December 2026)"; protocol 18; the port choice
`~MP Net Rate`.) The author's request after his trial with a friend that day: the game's connection types (28k, 56k,
ISDN...) gone, one modern and fast network instead, for the dedicated server as for the game; the 2048 kbit/s he had
typed up and down had changed nothing. His choice of the same day: no switch back to the game's rule, the modern network
is the only one, on the PC as on the Vita.

**What the game does** (`spec_multijoueur` §10, kept there for the record): nothing is measured. A machine's declared
connection (`Multiplayer.ini`'s `Net Connection Type`, `Upstream` and `Downstream Rated KBPS`, the network settings'
Connection Type; `/set upload`, `/set download`) makes everything: a client's car at 4 to 35 states a second from its
upload and its server's (`sub_52B900`), the server's relay to it at its class's interval (`sub_533E20`) with each
other car at 6 to 32 a second from its download (`sub_534180`), the bytes of each client's budget (§10.3, `sub_533760`,
`sub_5337D0`), the list's queries in flight (§10.5). The port's former choice `~MP Modern Rates` read every declared
connection as at least 1024 kbit/s up and 8 times that down: the multiplayer already ran at the game's ceilings, 35 and
32 a second, which is why a higher declared rate changed nothing.

**What the port does now** (`net.c`, "the rates: the modern network"; `netflow.c`, `NetFlowRate`; `netrel.c`, the
datagrams' fates):
- **One rate, the port's** (`~MP Net Rate`, states a second: PC 60, Vita 30, the lightest; hidden in the launcher, 4 to
  100). The server announces its own in its information (`NetServerInfo.hz`), a client its own in its join
  (`NetJoin.hz`); each stream goes at the lower of its two machines': a client's car to its server, and every other car
  from the server to each client.
- **The line's measure.** Each stream has its own controller of the bytes a second it may send (`NetFlowRate`; the
  server: one per client; a client: its own car). It starts at what the stream needs at its full rate. Its measures:
  the datagrams lost (the reliable layer's acknowledgements say which arrived: one sent 30 ms or more before one the
  other side acknowledges without it is lost, the jitter's reordering of a frame's datagrams left out; a receiver
  acknowledges at least every 16 datagrams), the round trips (the reliable layer's and the clock's questions, answered
  at once) and the queue: the least round trip of the last 2 s over the least of 2 minutes (`netflow.c`'s meter, the
  downloads' base), which leaves out the jitter and the frames' waits. Once a round trip at most it drops: by a quarter
  at losses with a queue past 20 ms (a full queue's drops), by half when more than a tenth is lost, by 15 % at a queue
  past 40 ms; else it moves by up to a tenth of the full rate a second, up while the queue stays under 20 ms (slower as
  it nears it), down above. A line's random losses without a queue are counted, not followed (a first version that cut
  at every loss and took the reliable layer's round trips alone, which carry the other end's wait before its next
  datagram, fell to the floor on the loopback with 1 % lost and 10 ms of jitter). The rate is never under the game's
  slowest: 4 a second a client's car, 6 a second the relay, the relay's bytes at least those of the game's slowest
  class (14 kbit/s usable).
- **A client's car at the rate, every state** (the game's hold dropped, `sub_480780`: it held a state back half an
  interval while the server's extrapolation of the last one stayed within 0.15 m and 0.5 m/s). Kept with the modern
  rate, it halved the client's states (17.7 a second against 36 on the same race) and the server's picture of the
  client's car was further off: gap mean 0.062 m against 0.038, 95 % 0.217 against 0.118.
- **When the bytes run short, the game's order** (§10.4, `sub_534600`): the other cars nearest first, the first half
  of what fits in full and the rest in the short form; when every car fits, every car in full at the stream's rate. The
  server's `Max Data Per Client` and its unthrottled clients stay the game's (§10.3).
- **The declared connection is ignored**: `Net Connection Type` and both `Rated KBPS` are read and said ignored in the
  log, `/set upload` and `/set download` answer that they are ignored, the network settings' Connection Type (with its
  upload and download) is hidden, the launcher's dedicated page has no such row. The list's queries in flight are
  `Concurrent Server Updates` alone.
- **The other regular messages** (none is a rule of the race): the clock's questions 4 a second (the game's 1: they
  give the line's measure a round trip without waits; the client's clock still picks the shortest round trip of the
  last 8 s, 32 answers: over 8 answers, 2 s, it corrected itself 304 times in a race against 57 on `main`, 119 over
  8 s), the standings at a change 0.1 s at most (0.5), the
  local yellows 0.1 s (0.25); the effects go with each relay as before; the weather, the backup's state and the
  re-simulation's windows keep their pace (the windows' bytes a second follow the line's measure).
- **What else follows the rate**: the plausibility checks hold 400 states a car (`netcheat.c`, 4 s at 100 a second)
  and time their speed runs as well as count them; the re-simulation's window and its ring take 512 and 1024 states
  (`netreplay.c`); `~MP Smooth Cars` sends on the due times of whatever rate; the dedicated server's window shows the
  data rate as measured, in kbit/s (`main.c` `ded_window_view`).
- **Protocol 18**: the rates in the server's information, the join and the migration's records; a client of 17 is
  refused as before ("Incompatible game versions.").

**How it was tried** (127.0.0.1 only; a test root of junctions to a clean copy; Brianza_JR, OWChallenge06, the host's
car on the line at 170 km/h and three AI cars on the server, the client's car driven by the AI, a race of 4 laps;
`tools/netsim.py` between them, 50 ms of round trip, 10 ms of jitter, 1 % lost; `tools/netgap.py`; kept outside the
repository, `captures/modern_net_rate/`):

| | `main` (protocol 17) | first run (the clock over 2 s) | this branch |
|---|---|---|---|
| each other car to the client, a second | 32 (160 states for 5 cars) | 60 (300) | 60 (300) |
| the client's car to the server, a second | 18.3 (the hold) | 29.3 (its frames) | 26.2 (its frames) |
| the client's frames a second | 38 | 39 | 25 (the machine shared) |
| bytes a second, server to client / client to server | 9324 / 2168 | 20195 / 3379 | 20172 / 3043 |
| the host's car on the client: gap mean / 95 % / max (m) | 0.025 / 0.099 / 0.835 | 0.011 / 0.017 / 0.839 | 0.024 / 0.099 / 0.891 |
| the AI cars on the client: gap mean / 95 % (m) | 0.042-0.048 / 0.135-0.165 | 0.018-0.020 / 0.039-0.041 | 0.028-0.029 / 0.075-0.080 |
| the client's car on the server: gap mean / 95 % / max (m) | 0.032 / 0.086 / 1.404 | 0.031 / 0.108 / 1.767 | 0.023 / 0.104 / 1.297 |
| jumps past 10 cm a minute on the frames: the host's car on the client / the client's car on the server | 22.7 / 10.1 | 17.6 / 31.4 | 31.2 / 21.7 |
| the client's clock corrections in the race | 57 | 304 | 119 |

The AI cars' largest gaps, 6.5 to 7 m, are the start's contacts on every run. The client's own frames bound its car's
rate and its picture of the others: the last run's client drew 25 frames a second (the machine was shared with other
work) against 38 and 39, and its gaps on the client side are those of its frames. The client's car on the server
jumps more often by small steps than with the game's hold (each state a new start for the server's extrapolation): a
point for a trial on two machines.

**A home line** (the same race, `tools/netsim.py --rate 64 --queue 200 --rate-from 150 --rate-until 250`: the server's
line to the client held to 64 kbit/s, 8000 B/s, with a queue of 200 ms, for 100 s of the race, then free; no other
loss or jitter). At 60 a second the relay needs 20 kB/s. In the first 5 s of the hold 32 datagrams were lost and the
stream dropped three times, to 10 a second; then not one lost in the 95 s left, between 6 and 20 a second (2.8 to
6.5 kB/s out, a queue of 9 to 29 ms, a round trip near 120 ms against 60 free). Freed, 44 a second within 5 s and 60
within 10; 0.3 % of the race's datagrams lost in all. What it holds is under the line's 8000 B/s (from a third to four
fifths of it): what it gives up for no lasting loss and a short queue.

Test words and tools: `mpgap`; the rate lines of the log ("net: rate: to NAME ...", "net: rate: this machine's car to
the server ...", each statistics window); `tools/netsim.py --rate-from S --rate-until S` (the line held to `--rate` for
a while, then free); `tools/netfuzz` (the information, the join and the migration's records with their rates; the
reliable layer's script feeding a `NetFlowRate` with the fates it counts).

## Multiplayer: the cars in use

(4 December 2026; `docs/MULTIPLAYER.md`, "The cars in use (4 December 2026)"; protocol 19; the port choice
`~MP Used Cars`.) The author's request of that day: with a server's `Unique Vehicle Check`, the vehicle list says which
cars are in use and refuses one with a message, so that a player does not join to be kicked.

**What the game does** (`spec_multijoueur` §13.5, `sub_530820`): nothing before. The server compares a driver's VEH with
every car of its session when his ready message comes, once his track is loaded, and sends him away with "Unique Vehicle
Check"; the port's server does the same (`net_cars.c` `host_ready`).

**Where the player chooses his car**: CLIENT TEAM SELECT (§3.5), opened by the join once the server accepted it and
before LOAD CIRCUIT loads the track (`apps_mp.c` `apps_mp_team_select`); its tree and its vehicle list are the vehicle
page's (`APP_SELBOX_VEHICLETREELIST_MP`, `APP_UNIQUE_SELBOX_VEHICLEFILELIST_MP`). The JOIN tab has no vehicle list.

**What the port does** (`~MP Used Cars`, PC 1, Vita 1, hidden in the launcher; 0: the game's exactly, nothing asked,
sent or marked):
- **The server** (`net_cars.c`, "protocol 19: the cars in use"): with `Unique Vehicle Check` its information carries the bit
  `NET_SI_USED_CARS`, and its list of the cars in use is the check's own (`used_build`: every used slot with a VEH, a
  client's, the host's own car, an AI's), each car with its slot, its VEH file's name and its driver's name. A list's
  query that asks for them (`NetQuery.ask`, `NET_ASK_USED`) gets them after the information on the query port, bare
  `USED` parts of 16 cars with the query's nonce, counted in the same 20 answers a second as the information. In the
  session each client gets them reliably at its acceptance and again at each change (`used_frame`, every 0.5 s; a new
  serial). A held car (`~MP Car Hold`) carries a tag, the first 8 bytes of `netauth_derive` (keyed BLAKE2b) of the
  server's identifier under its driver's player key, the key he proved at his join (`used_tag`).
- **The reader** (`netproto.c` `net_read_used`): the parts' framing as the total needs (one empty part for none), each
  car's slot within the field, a VEH's name never empty, a tag only on a held car; the target "used" of `tools/netfuzz`
  with its seeds (a full list's first and last parts, an empty one, a held car, and two lists refused).
- **The client** (`net_cars.c` `net_used_ask`, `net_used_car`; `apps_mp.c` `mp_used`): the JOIN tab's row clicked asks its
  server when its information has the bit; the joined server's own list replaces it (a list of another server is
  forgotten at the acceptance). On CLIENT TEAM SELECT a car another driver has is drawn in red, its driver's name in its
  price's column; a team whose cars are all in use is red in the tree, and a click on a team chooses its first free
  car. Clicking a car in use, or LOAD CIRCUIT with it, is refused on the page's message line (the game's line of its
  refusals): "%s drives this vehicle on this server: choose another one.", or "This vehicle is already in use on this
  server: choose another one." when its driver is not known (`porttext.c`, the seven languages); the page that opens
  with the profile's car in use says so at once. The player's own car is never in use for him: his slot in the session,
  or his held car whose tag his own player key gives.
- **Two drivers at once**: the list shows the cars of the session, so two players may still choose the same free car on
  their pages before either has loaded. The server's check is then the last word, the game's. A client of this version
  told "Unique Vehicle Check" (BYE 5) leaves the session at once (1 s, not the 5 s of a lost server), joins the same
  server again 1 s later (`net_rejoin_take` gives 2; `main.c` `g_rejoin.pick`), proving a password server's password
  with the key kept from its first join (as the two machines' return does, `g_ret_pw`), and CLIENT TEAM SELECT opens
  with the refusal and nothing pressed: the driver chooses again.

**How it was tried** (4 December 2026, the loopback only, `captures/mp_used_cars/` outside the repository): a server
with `Unique Vehicle Check` (its own car rF301 and one AI) read by a query of protocol 19 at each step; a client
through the pages (`mpusedtest`): the JOIN tab's row asked its two cars, CLIENT TEAM SELECT drew rF301 in red with
"Host" and refused it by a click and by LOAD CIRCUIT with the message, rF302 joined after 90 s on the page; he left
the practice (his car gone from the list) and came back; with `~MP Used Cars 0` nothing was kept or marked and the
server's check sent the client away as the game's; with `mpusedskip` the server's refusal brought the client back to
CLIENT TEAM SELECT 1 s later with the refusal, then another car joined; in a race the held car was known by its tag
as its driver's own and given back to him; a server without the check sent nothing and the host's car was taken
(the game's rule). The protocol's fuzzer: 240 s, no fault. Noted on the way: a car the server's AI drove and
`/boot` took off the track stays in the list, as the server's check still counts its slot.

Test words: `mpusedtest` (the client's pages: the JOIN tab, the list's row, LOAD GAME, CLIENT TEAM SELECT's clicks and
LOAD CIRCUIT, a picture at each step), `mpusedveh=FILE.veh` (a car in use to try), `mpusedfree=FILE.veh` (the free car
then), `mpusedhold=S` (the page kept S s), `mpusedskip` (LOAD CIRCUIT not refused here: the server's own refusal);
the log's "net: the server's cars in use" and "mpusedtest:" lines.

## Multiplayer: the sound, the damaged AI cars and their hubs

(4 December 2026; `docs/MULTIPLAYER.md`, "The remote cars' sound and the AI after a hit (4 December 2026)" and "The
damaged cars seen by the others (4 December 2026)"; protocol 20.) The author's game of that evening, his dedicated
server from the launcher (F1 2000, Brianza_ItalianGP, 15 AI cars), he and a friend as its clients: the sound "out of
sync, or the stereo inverted, not 3D at all"; "several bots bent a suspension, then crawled and made a queue; I did not
see that in solo"; "the others with a bent suspension are seen with a wheel locked for good". His two logs were read;
every figure below is the port's, on the loopback only (a marked test copy, the F1 2000 archive copied there; a
dedicated server `rfpc --Headless 1 +dedicated` and one client whose car the AI drove; logs and pictures in
`captures/mp_sound_ai_damage/`, outside the repository).

### The sound

**Measured** with the test word `soundlog` (each car that sounds: its distance, its side of the image, each voice's
volume, pitch, gain and pan; the side from the renderer's right, `track_draw.c` `view_frame`'s up × forward), in solo (the
practice at the monitor, `steps=2`) and on the client:

| | Before | After |
|---|---|---|
| Each car's first voice (its engine's) panned past ±0.1, on the image's side (solo) | 7 of 3,017 | 3,004 of 3,014 (the 10 others: backfires of cars 1.6 to 1.9 km away, gain under 0.01) |
| The same on the client | 0 of 3,318 | 2,296 of 2,296 |
| Lines of the other cars with a tyre voice (client) | 0 of 3,928 | 446 of 2,880 |
| The same in solo (an AI car's tyres sound when it is watched, §3) | 0 of 3,038 | 0 of 3,035 |

- **The stereo**, in solo as on a client: `spec_son` §2.3 pans by the listener's horizontal right D, right share
  (0.6 (u·D) + 1) / 2. `sound.c` `sound_listener` took D = (−fz, 0, fx) for the heading (fx, fz): a right-handed frame's
  right, which is the image's left in the game's axes (a car's +x is its left; the renderer's right is up × forward,
  (fz, 0, −fx)). Every car was heard on the other side. Now (fz, 0, −fx); the rule is unchanged.
- **The tyres of a remote car**: the game gives every replayed and remote car (control types 3 and 2), watched or not,
  its skid and its road noise (`spec_son` §3.5, `sub_59F260`): each wheel's contact from its height over the ground,
  the skid's volume from the hard mark of its compact state. The port gave them to a replay's cars (`rp_tyre_sound`);
  a remote car was an AI car to the sound, and an AI car's tyres sound only when watched (§3). Now one function for
  both (`race_sound.c` `tyre_sound_at`): `field_sound` for every remote car (its wheels' heights `ai_wheels`, the hard mark
  from the effects' state its machine sends, `g_fx_net_state`, protocol 15) and `car_sound` for a remote car watched
  (its brakes as a replayed car's).
- **The gearbox of a remote car**: `spec_son` §4.4 takes the shaft's rotation of an AI or replayed car from the mean
  spin of its driven wheels × the gear, its torque from the bounded throttle (replay). A remote car's stayed 0
  (`ai_sound` read the AI's own fields, never set for a remote car). Now `ai_tick.c` `remote_tick` fills them from the state
  its machine sent (`physics.c` `phys_sound_remote`: the driven wheels' mean spin × the final drive, the throttle held
  to [0, 1], the share of the top speed). Sound only: nothing of the simulation reads them. F1 2000 has no gearbox
  sound, so this one was not heard in the author's game.
- **Where and when**: a remote car sounds at the pose it is drawn with at the frame's clock (`ai_shown`, `pose_now`), as
  an AI car in solo (`ai_rival`); the drawn pose differs by the display's lead only (`g_disp_lead`, under a frame). The
  attenuation, the Doppler (the velocity its state gives) and the voices' pool are solo's: no lag or rule of the
  multiplayer's own was found.

### The AI after a hit

**The game's rule** (`spec_degats_ia` §1, §2): an AI car never bends a wheel; an aerodynamic hit or a lost wing puts it
in state 1, and it comes in at its next decision (the line + 2 s); a lost wheel retires it ("Accident", 6). A hub
moved, rubbing or locked, is the port's choice `~Hub Damage` ("The deformation's suspension and hub (port choice)"): an
AI car whose hub moved has to pit (state 1), in solo as on a server.

**Counted** (`mechlog`, `hubwatch`: each AI car with a moved hub every 2 s, its line, the AI cars within 150 m behind it
and those that passed it since), F1 2000, 15 AI cars, Brianza_ItalianGP, a practice:

| | Solo (the monitor) | Dedicated server, one client |
|---|---|---|
| Changes of state (810 s; 713 s) | 16: 8 wings lost, 8 repairs | 19: 10 wings lost, 9 repairs |
| Hubs moved, retirements | 0, 0 | 0, 0 (4 contacts with the client's car, its share 0.9 to 3.5 m/s) |
| AI car 0 hit at its front left hub (`aipart=0.71,0.32,-1.11,9500`) | at 262 s: set 0.44 (rubbing), its front wing off | at 150 s: the same |
| Its crawl to the pits | 14.4 m/s on average, 359 s to its stall, mended | 14.5 m/s, 258 s (hit further on the lap), mended |
| The AI cars that passed it; within 150 m behind it | 3; at most 1 | 7; at most 2, for 4 of 128 samples |
| The same hit at the same place (its waypoint 462; 456 at 112 s on the server, `aiat=100`), the 138 s after | 13.4 m/s on average, to its waypoint 804; passed by 1; at most 1 behind it | 14.9 m/s, to its waypoint 846; passed by 9 (8 counted on the client); at most 1 behind it |

The server's AI after a hit is the solo's: the same rule, the same counters, the same crawl and the same passes, no
queue that lasts. The author's server log: in 640 s three contacts of its AI cars with a driver's car, two of them big
(the driver's share 6.39 and 7.41 m/s), each followed by that AI car's retirement 41 s and 5 s later; a third AI car
waited for its stop from 309 s to the end (its pit's other car held behind it by the game's queue). The damage that was
more came from the drivers' hits, which damage an AI car on a server as the player's do in solo. The wheel seen locked
is the server's: the AI model's spin, which every state carries (`spec_multijoueur` §9.2), of a hub rubbing at 0.44 of
its range (0.76 of the brake torque); its moved hub is what the others did not see (below).

### The damaged cars seen by the others (protocol 20)

**What the game sends** (`spec_multijoueur` §9.1, §9.2): each car's compact state (each wheel's rotation, the presence
of its 18 parts) and its class 1 events, the dents among them (`sub_5A5250`: class 1 sub-type 7, the point and the
vector in the car's axes), so that a car is dented on every machine. The port sent the states (`replay_car_pack`: the
wheels' spins, the parts torn off) and, since protocol 15, the effects; no dent and no hub: a remote car's moved hub was
drawn straight, its body whole.

**Protocol 20** (`netproto.h` `NET_EV_DAMAGE`, `NetDamage`; `net_cars.c`, "the damaged cars seen by the others"):
- A car's damage as its own machine's physics leaves it, reliable: kind 0, up to 5 operations of its body in their
  order (`DeformOp`: the game's dent with its point, vector and time; a trim; a full repair), the replay's event; kind
  1, its hubs (`PhysHub`: each wheel's shift, toe and camber turns and set; the pieces hanging and the halves torn off,
  2 bits a piece). `race_replay.c` `dents_take` and `hubs_take` give `net_damage_local` this machine's cars' (a client its own
  car, the server its host's car and its AI cars); `damage_frame` sends them once a frame (the operations of a car
  merged up to 5 an event; a ring of 256, a lost change said in the log).
- The server checks a client's events are his car's (the event's slot), passes them to the other clients and gives a
  joiner every car's hubs as they stand (`host_hubs`, after the weather at his ready, a spectator's too; `race_replay.c`
  `race_net_hubs`: a car's latest history entry with a hub moved). A dent before his join he does not see, as in the
  game.
- The receiver (`damage_in` → `race_replay.c` `race_damage_remote`): the operations into the car's drawn body (with
  `~Deform AI Cars`, as its own machine's dents), the hubs into the car's history (drawn by `hub_draw` as on its own
  machine); the replay records both as the car's own (`replay_deform`, `replay_hub`).
- **The dedicated program's hubs** (`race_replay.c` `race_dedicated_frame`, `main.c`): the hubs' changes of the steps enter each
  car's history at the frame's drawing (`dents_frame`), which the dedicated program never runs: its history stayed empty
  (what `hubwatch` and a joiner read) and the queues of the hubs and of the AI cars' dents grew for the whole session.
  Now its loop moves the hubs into the history and drops the dents (no body is drawn there) between its frames' steps.
- The reader (`netproto.c` `net_read_damage`): kind 0 or 1; 1 to 5 operations, each type 0 to 2, time within 1e7 s,
  point and vector within 50 m; each shift within 1 m, each turn within π, each set within 1,000, the time within 1e7 s;
  nothing left over. `tools/netfuzz`: the event target reads it, the self-test's round trips (5 operations; the hubs)
  and refusals (6 operations, kind 2).
- A server of protocol 19 stays listed by its own name (`net_read_info_head`, the information's head the same in every
  version); a join between 19 and 20 gives the game's "Incompatible game versions.".

**The rate** (`~MP Net Rate` unchanged; the statistics' line of `net.c`, "damage out ... in ..."): AI car 0's hit, 3
events and 270 bytes to the client (0.6 events and 54 bytes a second over that 5 s window, then nothing), against
about 53 kB/s of car states to the same client.

**Tried** (the loopback only): a dedicated server (`mechlog hubwatch aipart=0.71,0.32,-1.11,9500 aiat=100`) and one
client (`hubwatch watchcar=hub shots=...`): AI car 0's hub moved at 111.8 s on the server; the client's first `hubwatch`
sample (113.1 s) held the same hubs (set 0.44, rubbing, stamped 111.8 s) and the same crawl (14.6 m/s on average over
the 138 s after, 14.9 m/s on the server); its pictures show the car with its front wing off and its body dented. A
game-hosted race (`mphost race drive ... aipart=... aiat=30`) and a client joining it 76 s after AI car 0's hit: with
`Spectator Mode` 1 he joins as a spectator and his first sample holds its hubs (set 0.44, stamped 30.0 s: `host_ready`'s
spectator path gives them too); without it he gets the game's "Not Ready In Time For Race". A client of protocol 19
(main's build, `mpjoin=list mplist`): "Open-rFactor" at 127.0.0.1 "answers with protocol 20 (this one 19 ...): listed by
its name, its join will be refused (Incompatible game versions.)". `tools/netfuzz`: the self-test passed (the damage's
round trips and refusals), then 180 s, 58,304,003 inputs, no fault.

**Checks**: the harness's 32 outputs identical in float and in double (the walls -222.82 and -222.27); the PC smoke's
`sim` lines identical at 0 and 2 workers and to `main`'s (f7f077e0a266, 3,320 lines), the rain's identical to `main`'s
(701f7709247f); the VPK and the PC built without a warning; `tools/check_build.py` 165 compiled, 0 failed;
`tools/doc_refs.py` 0 broken; `gen_ui_data --check` 0; `tools/make_public_release.py` 0 blocking. In solo only the
sound's side changed (the sound reads the simulation and writes nothing to it).

## Multiplayer: same name, other content

(5 December 2026; `docs/MULTIPLAYER.md`, "Same name, other content"; protocol 21.) The user's tester joined a server
whose track, C1, he had in another version under the same name, and drove his own: the client decided by names (an
archive asked only when one of its items' key files was missing by name; the track picked as the first visible one
whose path held the server's name; an archive of the server's name written over the player's). The server's distribution
now wins for the session, compared by content; a client that cannot have it does not join. Nothing of it touches the
simulation, a game without a server or the menus offline: the harness, the smoke run and the rain run are the same.

### The server's archives, by their name and their fingerprint

The host (`netdl_host.c` `host_items`) finds the archive of every file of an item (`modfs_archive_file`: its name and its file,
a session's copy under `Mods/Servers` too), not only of its key file. An archive not sent whole is announced with its
size and its central directory's SHA-256 all the same (`netarc_cd_sha`, once): its fingerprint. `item_add` counts an
item's files that it holds back: a type of the allow-list whose path fails `netdl_path_check` or whose size passes its
type's limit; the credit gives their count and the first one (`NetFiles.held`, `held_text`).

The client (`client_want`) looks for each archive announced at `Mods/<name>`, then at
`Mods/Servers/<the first 8 bytes of its directory's SHA-256 in hex>/<name>` (`arc_same_at`: the same size and directory
SHA-256): found, it is `same`, its path under `Mods` its `rel`. Else, sent whole, it is asked: to `Mods/<name>` when no
file has that name (`NET_DL_ARCHIVE`), else to the `Servers` path (`NET_DL_UPDATE`, the box's "Server's copy"); `arc_step`
makes its folder and gives the checked part its name there, and never removes the player's file. Not sent whole: with an
archive of that name here, `clash` 1 when the server gave a fingerprint (the join refused at once, `client_refuse`), 2
without one (its items' files decide); without one, its items' files. An item is covered when it has an archive and every
archive of it is the same or asked; any other item is asked (its manifest), whatever its key file.

### The files compared by their content

`client_box` compares each file of an item asked with the file `plat_open` gives at its path (`local_same`): its size
(`plat_stat`), then its CRC-32: a zip member's from its central directory (`modfs_member_crc`, nothing read), any other
file read through (zlib's `crc32`). The same: left out; missing or different: in the item's download, `differs` counting
the latter. An item with a difference keeps its zip in `Mods/Servers/<its download's key>/<item> (downloaded).zip`
(`item_copy_rel`, `client_zip_names`), taken again when it is there (nothing downloaded); one with missing files only in
`Mods/<item> (downloaded).zip` as before. An item with files held back refuses the join (the file's name and the item's
archive); so does a difference in an item of a `clash` 2 archive. The comparison of a client with the server's car read
22.4 MiB in 8 ms.

### The session's archives

`netdl_client_session` gives the archives the same or kept (their `rel`) in the server's order (by name, `name_fs_cmp`;
the one that holds the series' rFm last), then the items' zips (`zrel`). `modfs_session` keeps them (`MODFS_SESSION_MAX`
80 paths of 112 bytes under `Mods`); a copy under `Mods/Servers` is mounted only while it is listed (`mount_idx` adds it
after every archive, its cache by its path; `own_folder`: `Servers` is never a mod), and a copy to mount or to leave
asks for a remount. `resolve`: a file a session's archive has is read from the last of them that has it (UIData aside),
the game's own file first except under the session's series' archive, as the server reads them; `series_arc` takes the
session's archive that holds the rFm. `modfs_session_has` lets `content_filter`'s rule of the scenes of the same name
keep the session's, and `apps_net_pick_track` picks the track whose GDB's name is the server's exactly, the session's
first (the part of a name of `apps_pick_track` is the tests' only).

`main.c`: `dl_pending` while the files come; then `dl_refused` (`netdl_client_refusal`: the first reason, or the verdict
at the end: an archive asked and not kept, an item asked and not whole) closes the session and keeps the reason for JOIN
FAILURE PAGE (`net_join_why`, 128 bytes); else `dl_session` (`apps_net_session`: `modfs_session`; the archives mounted
again when a copy comes or goes or a download added one, else the lists only read again) before the series and the
track. At the menus out of a session (no role on the network, no race) `apps_net_session` with none ends it. The four
reasons and the box's "Server's copy" are port texts (`porttext.c`) in the game's languages.

### How it was tried

On the loopback, a dedicated server (`+dedicated`, `DedicatedMPName.ini`: the circuit C1) and one client (`mpjoin=`,
`mpdl=accept` or `refuse`), two copies marked by the installer, the user's `C1.zip` copied (412.1 MiB, 16 members), the
other C1 made of Brianza_JR's files under `C1/C1/`, a copy of the server's with a member `C1/tools/readme.exe` (not sent
whole), another with `C1/C1/con.tga` too (a file held back); each load of a track logs its GDB and SCN, their sizes,
SHA-256 and archive (`track.c`). `main` loaded the other C1 with another `ZZ_C1.zip` beside the server's own `C1.zip`,
with `ZZ_C1.zip` alone, with the other C1 in the series' archive and with another `C1.zip` when the server's was not sent
whole, and wrote the server's over the player's `C1.zip`; this change loads the server's C1 (GDB `f958b77a…`, SCN
`4de5b9fc…`) in nine cases (the copies found again at a second join, nothing downloaded) and refuses three with their
reason (another `C1.zip` the server cannot send whole, the box refused, a file held back). `tools/netfuzz`: the credit's
new fields checked, its round trip a seed; the self-test passed, 30 s of fuzzing without a fault.

### The servers' copies: their note and their cleaning

(5 December 2026, the author's request; `docs/MULTIPLAYER.md`, "The servers' copies cleaned"; port choices `~MP Server
Copies Days` and `~MP Server Copies Max`, hidden in the launcher; the protocol unchanged.) The copies above were never
deleted. Each one now has a note, and `rfpc` deletes those it no longer needs.

**The note** (`srvnote.h`, `srvnote.c`: plain C without `plat.h`, built as it is by `rfpc`, the launcher and
`tools/filefuzz`): `copy.ini` in the copy's folder, `[Server copy]` then `Version=1`, `Kind` (`archive`: the server's
archive whole; `files`: an item's files that differ), `Key` (the folder's name), `Archive` (the file's name),
`Size`, `Directory SHA-256` (`netarc_cd_sha`), `Server` (`C.server`: its name and address; empty when not known),
`Downloaded` and `Last read` (`YYYY-MM-DD hh:mm:ss UTC`, from `plat_unix_time`). `srvnote_read` takes at most
`SRVNOTE_MAX` bytes, lines bounded, every key required, an unknown key passed over, and refuses (its output zeroed) a
note that `srvnote_valid` does not take: a key of 16 lowercase hex digits (an archive's: its directory's SHA-256's first
8 bytes), a name `srvnote_name_ok` takes (printable ASCII ending in `.zip`, no separator), a server's name without a
control character, dates from 1970 to 9999. `srvnote_write` writes back what it reads: its fuzz target reads, writes
and reads again to the same note.

**Written and read** (`srvcopy.c`). `netdl.c` calls `srvcopy_made` when a download gives a copy its name under
`Mods/Servers` (`arc_step` for an archive whole, `client_advance` for an item's `differs` zip): the fingerprint read
from the file, both dates now. `apps_mp.c` `apps_net_session` calls `srvcopy_session` with the paths `modfs_session` mounts:
each one under `Servers` is in use until the next call (none: the session over) and its note's last read is set to now
(a note's name not the archive's: left; no note: adopted). A note is saved as `copy.ini.tmp` then renamed over the
old one; the archive and its date are never touched (`modfs.c`'s cache knows an archive by its size and date).

**Cleaned** (`srvcopy_clean`, main thread). `main_mp.c` `srvcopy_menus`: at the start before `modfs_mount`, and at the
menus once after an online session (`g_srvcopy_due`, set while the machine has a role on the network), when no race
runs, no join is pending (`apps_mp_join_pending`), no session's archives are mounted, no join again (`g_rejoin`) and no
download (`dl_pending`); never for the dedicated program (`g_ded.on`). It also returns at once when `netdl_client_state`
is waiting, asking or downloading, and does nothing out of `plat_own_root`'s folder. It reads `Mods/Servers`: a file or
a folder not named by 16 hex digits is left; a folder's note that does not read (or names another folder) is left; a
folder without a note is adopted only when it holds one archive of a copy's name whose recomputed fingerprint is a
copy's (`adopt`: the folder its fingerprint's first 8 bytes, `Kind=archive`, else an item's copy's name,
`srvnote_item_name`, `Kind=files`; its file's date as its last read); a note whose archive is gone is removed; an archive
not at its note's size is left. Then, a copy in use aside: (a) `Mods/<its name>` the same size and directory SHA-256;
(b) `~MP Server Copies Days` > 0 and its last read older than that; (c) `~MP Server Copies Max` > 0 and the total above
it, the least recently read first (its key next), until under it. `copy_delete` reads the fingerprint again, removes the
archive, the note and its temporary file, then the folder when empty, and logs what, how big, from where, its last read
and why; a summary line follows.

**The launcher** (`mods_servers.c` `mods_servers*`, `settings_pages.c` `R_MODS_SERVERS`): in an Open-rFactor copy, the card "The Mods
folder" counts the folders with a valid note whose archive is at the note's size (read again at most every 2 s) and
**Empty…** (enabled when there are some and `app_game_state` is not 1) asks the question, then deletes those (the
archive, the note, the temporary file, the folder when empty) after checking again that the game does not run.

**Tried** (5 December 2026; `docs/MULTIPLAYER.md`, "The servers' copies cleaned", its trials): on a copy marked by
hand with `~MP Server Copies Max` 0.001, `rfpc`'s start deleted the copy the same as the player's, the one read 40 days
ago and the two least recently read by the size, adopted and kept a copy from before the notes, and left the player's
files and a note whose archive changed size; the launcher's Empty deleted the two copies left and was refused while the
copy's game ran; on the loopback a download wrote a copy's note and each session set its last read (20 days old, then
the session's date), the archive's date unchanged. `tools/filefuzz`: the note's target, 60 s with all the targets, no
fault. Nothing of it touches the simulation, a game without a server or the menus offline: the harness, the smoke run
and the rain run are the same.

### The members that differ (protocol 22)

(5 December 2026; `docs/MULTIPLAYER.md`, "The members that differ (protocol 22, 5 December 2026)".) The user's real
trial of the same day: his dedicated server ran a `rFactor SSTR.zip` that holds a program (`4gb_patch.exe`), his tester
a newer one of that name (105,332 files against 101,921): protocol 21 refused the join (`clash` 1). Such an archive is
now compared member by member and only what differs travels. Nothing of it touches the simulation, a game without a
server or the menus offline: the harness, the smoke run and the rain run are the same.

**The directory offered** (the host, `netdl.c`). `host_dir_make` (on the hasher thread with the fingerprint, in the
frame without one) reads the archive's central directory once with `netarc_cd_load` (its bytes, at most
`NET_DL_DIR_MAX` 64 MiB, whose SHA-256 is the fingerprint; larger, the fingerprint alone, `netarc_cd_sha`, and no
directory offered) and makes its table, `dir_table`: `netzip_dir`'s checks (`netzip.c`, a bounded reader of the
directory alone: the end records, ZIP64's included, the members' count within `NET_DL_MEMBERS` 1,000,000 and the
directory's bytes, each record and its name within them, no `..`, no absolute path, no drive), then each member's path as
`modfs.c` mounts the archive (`arc_list_zip` and `arc_mounts` of `modarc.c` over the same bytes: the archive's own
layout, `Gamedata/` and the like), whether it lies under `GameData` or `rFm`, and its right to travel (`dir_sendable`:
`DM_OK`; `DM_HELD`, a type the port reads whose name, size or compression fails the download's rules; `DM_OFF`, a type off
the allow-list: a program, `Thumbs.db`). `ARCHIVE` then carries `dirlen`, and `GET` with `NET_GET_DIR` streams those
bytes as the archive's map is streamed (`stream_file`, the archive's own item 64 + a).

**The members asked** (the host). `NET_FL_MEMBERS` names a part (its item, `NET_DL_CHUNK0` 80 to `NET_DL_IDS` 208), the
archive and runs of places in its directory, `NET_DL_RANGES` runs a message (part k of n). `host_chunk` takes every run
within the table, at most `NET_DL_FILES` members, none twice (a bitmap), each under `GameData` or `rFm` and `DM_OK`, else
refuses; the part is an item whose manifest is those members as the directory gives them (path, size, CRC-32, the
compression and its size), each one read raw at its local header (`raw_lh`: never inflated on the server, hashed in the
frames as any item's), then goes the way of every item (`CREDIT`, `MANIFEST`, `GET`, the files' flow).

**The comparison** (the client, `diff_plan`). `client_want` marks `diff` an archive announced with a `dirlen` that this
machine has otherwise under its name (protocol 21's `clash` 1 when there is no directory). Its directory is read from
the downloads' cache (`<cache>/netdl/<the fingerprint's first 16 bytes in hex>-<size>.dir`) or asked (`arc_maps_next`),
and its SHA-256 must be the fingerprint. Its table is made as the server's; the player's archive is listed through the
same mounts (`zip_keys`: `modfs_keep_key`, the path as mounted with its case aside, the size, the CRC-32). Each member of
the server's under `GameData` or `rFm`: the same key here, kept (`keep`); else `DM_OK`, wanted (differing when its path is
here, missing else); `DM_HELD`, the join refused (`client_refuse`: "con.tga of C1.zip cannot be sent by the server.");
`DM_OFF`, logged and never asked. The wanted members, in the directory's order, make parts of at most `NET_DL_FILES`
4,096 members and `NET_DL_CHUNK_BYTES` 256 MiB of content (at most `NET_DL_CHUNKS` 128 parts, else refused as before),
each a `CItem` with `chunk`, its key `diff_key` (the SHA-256 of the fingerprint and of its members as the directory gives
them), its copy `Mods/Servers/<key>/<name> (downloaded).zip` (`item_copy_rel`). A copy that holds exactly its members
(`diff_copy_same`) is taken again; else the part is asked (`diff_pump`: its `MEMBERS` messages in order, as the reliable
layer's window takes them, 16 a frame). The manifest is checked against the table before anything is received
(`path_check`, the path, the size, the CRC-32, a compression the port reads within its ratio, the type's limit), each
file against its CRC-32 and SHA-256 on the way (`netwire.c`); the zip is written and noted as an item's
(`srvcopy_made`), and a part that stopped goes on from its journal.

**The box** (`client_box`, `main.c`): one line per archive, `NET_DL_DIFF`, "Differences in MPSame.zip: 16 files,
2.0 MiB" then "only the files that differ from yours, kept apart (yours untouched)" (port texts, the game's languages).
`~Mod Downloads` 0: no box, nothing asked, the join by the names. The verdict refuses a `diff` archive not planned and a
part not received, with the reason JOIN FAILURE PAGE shows.

**The session** (`netdl_client_session`, `apps_net_session`, `modfs.h`'s views). A `diff` archive is given by its name,
its parts right after it, and a view (`ModfsView`: its `rel`, its parts' places, `keep` sorted, their digest `sum`).
`modfs_rules.c` `mount_entries` leaves out of the tree the archive's entries under `GameData` and `rFm` whose key is not in
`keep` (`view_hides`; an entry without a CRC-32 too), its parts read above it, the series' archive their group; a view
that comes, changes or goes mounts again. `UIData` and the archive's other folders are not compared: the player's. At the
menus out of a session, no view.

**Host migration** (a game's server only: never on or to a dedicated one, `mg_on`). A client that becomes the host
offers a `diff` archive with the first server's fingerprint and directory (`view_dir`), never whole, and places each
member where it is here (`host_dir_make` with `view`: its parts, `view_parts`, before its own archive, by key; `msrc`,
`mlh`), sending it as that file holds it (`mmeth`, `mcsz`: a part's or the own archive's compression, not always the first
server's; the client checks the content, not the compression). A member found nowhere here refuses that part.

**Protocol 22** (`NET_PROTOCOL`): `ARCHIVE.dirlen`, `NET_GET_DIR`, `NET_FL_MEMBERS`, the items' ids to `NET_DL_IDS`; a
program of protocol 21 is refused at the join ("Incompatible game versions."). `tools/netfuzz`: the target `zipdir`
(`netzip_dir` alone, its self-test with a sound directory and two forged ones) and `MEMBERS`' bounds in the files'
target, a round trip of each new message a seed.

**Tried** (5 December 2026, on the loopback; `docs/MULTIPLAYER.md`, its table): two unmarked roots of rFactor 1's
own content (`--run` their root), a mod made of a subset of a series (211 members, 71.3 MiB) in two versions of one name,
`MPSame.zip`, both with a program at the top: the second without one car (15 members), with 3 members changed and 2 added.
The client with the newer one: its directory asked once (20.1 KiB), 134 members kept, 3 that differ and 13 missing
received (2.0 MiB of 71.3: 11.2 MiB of content as the server's zip holds it), the car changed read from the part
(`mpjoin: the car's VEH read from`), 5 of its own hidden; the second join read the directory from the cache and the part
again, nothing downloaded; the box refused gave "Joining needs the server's MPSame.zip.". The client with the older
one: 3 that differ and 2 missing received (4.3 KiB), 16 of its own hidden (the car the newer one dropped and the 3
changed), the changed car read from the part, the second join nothing downloaded. A client of `main` (protocol 21):
"Incompatible game versions.". Not tried: a host migration with such an archive (three programs, more than the trials
run at once). The logs and the box's picture outside the repository (`captures/mp_same_name/`).

### The wait before the box

(7 December 2026; `docs/MULTIPLAYER.md`, "The wait before the box (7 December 2026)".) The tester's real trial of 5
December 2026: a join with an archive of the server's name (its members that differ, one part) and a track sent whole;
the server made the track's map and the part's manifest, then nothing more went, and the client showed no box. Protocol
22 and the network's identity are unchanged (`netdl.c`, `netarc.c`, `netzip.c`, `main.c`, `theme.c` and `porttext.c`
are not in it); nothing of it touches the simulation.

**The cause** (the client, `netdl.c`). The indexer thread began at the join (`netdl_client_start`) and mapped every zip
of `Mods` whole (`netarc_map_begin`, `netarc_map_step` 32 MiB at a time, `netarc_map_save`); `netdl_client_frame`
planned an archive sent whole (`arc_plan`, from `CA_DIGEST`) only once the index was done (`idone`), and the box waited
for the plans (`client_check_ready`). A zip of 47,911 MiB is minutes of SHA-256, and a join left before the end saved
nothing.

**The index** (`idx_start`, `indexer_main`). It begins once every archive to download has its map (`maps_here`: none
wanted at `CA_NONE` or `CA_MAP`, one at least at `CA_DIGEST`): the server's members' compressed sizes from the maps (a
`NETZIP_HEAD` record and the `NETZIP_DATA` records after it, their lengths summed), sorted, each once (`isize`); then
the thread (none without the writer's thread: everything comes from the server then). Each zip: `netarc_map_cached`
(`netarc.c`: its map from the cache of the maps, as `netarc_map_begin` reads it, which now calls it), else
`netarc_map_some` with `idx_keep` (`u64_has` on the member's compressed size): `netzip_read` without the local headers,
then for each member kept `netzip_member_pieces` (`netzip.c`: its local header read and checked by `member_place`, the
checks `netzip_read` makes on every local header; its pieces as `netzip_pieces` gives them in the whole file,
`member_pieces`), each piece's SHA-256 (`piece_sha`, 1 MiB at a time). Such a map covers part of the file: it is never
saved nor sent. Given up: a member that grew at its end (its first slices the same, its size not), whose slices now
come from the server. The log: `netdl: this machine's archives indexed: N (C read from the cache of the maps; of the
others, only the members of a compressed size the server's archives have (S sizes): P pieces, X MiB read) in T s`.
While a plan waits for the index, the wait's clock (`C.t0`) stands still: this machine's own time does not count in the
server's 30 s.

**The waiting line** (`netdl_client_wait`; drawn by `main_mp.c` `dlbox_wait_draw`). While the state is `NETDL_WAIT`, the
step: the index (the zip k of those listed, `ilisted`, `imapped`), a directory's stream (`NET_GET_DIR`), a map's stream
(`NET_GET_MAP`), an item or a part whose credit or manifest is not here (by its archive's name, `item_where`, or the
part's), else the server's offer. It is drawn in the download's band before the box, logged when it changes (`netdl:
the waiting line: ...`), and a test's picture of it is taken after a second (`netdl_wait.tga`); a theme's
`ui.download()` counts it as busy (`th_download`).

**A server that stops sending.** In `NETDL_WAIT`, 30 s without a message of the server's files: `client_refuse` with
"The server stopped sending its files: nothing came for %d s." (the server's replay asked after a race excepted: its log
line alone). In `NETDL_GET`, 60 s without data: the archive or the item named ("The server stopped sending %.40s:
nothing came for %d s."), then `client_give_up`: every archive and item still to come refused, the downloads over at
once. JOIN FAILURE PAGE gives the reason (`dl_refused`). The seven texts (the two reasons, the five steps) are in
`porttext.c`, in the game's languages.

**The box's keys under a theme** (`theme.c` `theme_input`). What the theme's `on_input` leaves while the box asks
(`NETDL_ASK`): Enter (and the keypad's) and Escape answer it with `~MP Box Keys` (the host's `download_answer`), the
pad's Start and Circle always, as `main.c`'s box takes them (`dlbox_input`); never the page's EnterTarget, the page
before or the EXIT button. Among the themes, `paddock`, `pitwall`, `retro` and `telemetry` took Enter and Escape and
answered nothing: they answer them now, as `engineer` did; `desk` and `timing` leave them to these defaults; `retro`'s
click no longer reaches its own widgets under the box (`dl_first`); each
theme declares its two buttons, `ui.region("dl:yes", ...)` and `ui.region("dl:no", ...)` (`docs/MODDING_THEMES.md`),
which `theme_region` gives `main.c`.

**Test words.** `mpdlbad=4`: a server that stops sending its files after its offer and its archives' announcements
(`host_frame`); `mpdlbad=5`: one that stops a stream of an archive's pieces halfway (`stream_pump`). `mpdlprobe` (with
`mpdl=`): the box answered six times in turn without being closed, the mouse on Download, Enter, the pad's Start, the
mouse on Refuse, Escape, the pad's Circle (`dlbox_probe`: three frames each, the pointer on the theme's `dl:yes` and
`dl:no` regions or the box's buttons), each answer logged (`netdl: test: the box answered by ...`), then `mpdl=`'s
answer. `tools/filefuzz`'s zip target also reads each member's pieces alone (`netzip_member_pieces`: the first a header,
contiguous from it, each 1 byte to `NET_ZIP_PIECE`, none past the directory).

**Tried** (7 December 2026, on the loopback; `docs/MULTIPLAYER.md`, its table; the logs and pictures outside the
repository, `captures/mp_download_stall/`): two unmarked roots of rFactor 1's own content, a server and a client; a mod
of the F1 2000 series in two versions of one name with a program (`MPDiff.zip`: A 211 members, 71.3 MiB; B 198), B
again with a stored member of 24 GiB of zeros (a sparse file), and the Bryce Canyon track (108.4 MiB) on the server
alone. `main` with the large B: no box in 45 s, its index 134.3 s; this change: its index 0.0 s (30 pieces of the 22
sizes, 0.0 MiB read), 110.4 MiB in 1.4 s, on track, with this change's server and with `main`'s. Client newer and
older: on track, joined again nothing downloaded; two archives sent whole and two of the same name: one box, 167.6 MiB
in 1.0 s, joined again nothing; `mpdlbad=4`: the reason after 30 s; `mpdlbad=5`: the reason after 60 s, nothing more
asked; `mpdlprobe` without a theme and under the seven: the six answers each. `tools/filefuzz --only 17 --run 60` (the
zip's target: 17,282,560 inputs, 1,671,773 read) and `tools/netfuzz --run 30`: no failure.

## Multiplayer: the pages' options as the game's (issue 5)

(10 December 2026; the repository's issue 5; `spec_multijoueur` §3.4, §3.9, §4.3, §5.2.1.) A player with more than
32 series saw 32 of them; on the multiplayer's pages the rules page's first three rows were blank, and the server's
monitor had no Add AI, Boot or Next Session. Every gizmo of the multiplayer's pages was then gone through against the
game (`spec_multijoueur` §3.9). Nothing of it touches the simulation or the protocol: the harness, the smoke run and the
rain run are unchanged, and so is the network's identity.

### Every series, without a bound

The game's scan of `GamesDir` (its recursive finder of `*.rfm`) and its `KnownRFMs.ini` keep linked lists: no bound, in
the finder's order (the port's: by name without case, as NTFS gives it). The port held 32 series in a fixed table
(`RFM_MAX`, 1.7 MB whatever the player had). `RfmList` (`game/rfm.h`) is now a list grown with `LIST_ROOM`, its block
kept from one scan to the next; the current series is found again by its file after a scan, since a series' address
moves when more are found. The additional seasons (`*.aos`, 64 at most before) are a growing list too, and so are the
launcher's Dedicated page's series (`DS_SERIES`, 128 before). On the Vita a series is 53 KB: the list starts at 16
(861 KB, half the old table) and doubles.

Verified on a test root whose `Mods` holds a zip of 40 more series (copies of `OWChallenge06.rfm` under other names and
`Mod Name`s): Customize > Race Series lists 46 rows (rFactor's own five, "All Tracks and Vehicles" and the 40),
`KnownRFMs.ini` 46 entries, the list scrolled to its end.

### The rules page's RaceCast rank

The rules page's first three rows (`MPRULESSETTINGS`: `APP_SpinBox_GameOpt_MP_RCRankType`, `_RCRankMin`, `_RCRankMax`)
had no setting behind them. They now edit `Multiplayer.ini`'s `RC Rank Type` ("None", "Overall", "Series", "Vehicle",
wrapping), `RC Rank Minimum` (0 to 0.99, "None" at 0) and `RC Rank Maximum` (0.01 to 1, "None" at 1), by 0.01 a press,
each written "%.5f" as the file's other decimals (`net.c` `Opt.real`). The game asks its RaceCast plugin for a joiner's
rank of that type and refuses no one without it; RaceCast, a closed service, is gone: the server says the three values
in its log at its opening (`net.c` `host_rank_rule`) and every driver joins. The launcher's Dedicated page has the same
three rows (its "Drivers" card, written to the server's profile's `Multiplayer.ini`).

### The monitor's Next Session, Boot and Add AI on the server

The game shows them on the multiplayer's server (`sub_4D9110`): Next Session in sessions 1 to 6, Boot once a row of the
grid is chosen, Add AI outside the race while an AI slot is free, the field under the rFm's `Max Opponents` plus one and
the server's AI under `Maximum AI`; Finish stays hidden in multiplayer, and a client sees none of them. The port showed
them offline only (`apps_input.c` `apps_widget_state`); the server's room for one more AI is now one rule
(`net_admin.c` `net_ai_room`), shared with the dedicated server's `/addai` and its vote. Add AI's failure on the server
says the game's own words ("Could not generate multiplayer AI opponent with filter ...").

### The server list, RACE SETTINGS and SPECTATE

- The list's texts of the server picked (`APP_TextValues_MPInfo_*`): the session by its name ("Practice" the first,
  then "Practice 2"...), the laps and the time left or "N/A", the flag rules by name, the series by the installed rFm's
  own name (the list's column too), as the game draws them: set in English, each whole text looked up in the player's
  dictionary at its drawing, as the `APP_TextValue_*` texts (`apps_draw.c` `value_relooked`; before, only the session
  was, so "Full" stayed English in Italian).
- The list's twelve check boxes (`APP_CheckBox_DrivingAid_*`, `APP_CheckBox_FreeDrivingViews`): read only, they were
  drawn as the player's own settings. They now show the server picked as the game: an aid it allows at any level lit
  (the attribute's frame 1, green), one it forbids dark (frame 0), the free views lit when no view is forced; no server
  picked, all dark.
- The client's RACE SETTINGS (`MP CLIENT SETTINGS VIEW`, 23 rows `APP_TextValue_MPSetting_*`) were blank: each now says
  the server's rule in the game's words (`apps_mp.c` `apps_mp_setting_text`: the aids' allowed levels, damage, flags,
  fuel, tyres, failures, data rate, weather, the race's length, start, start time and time scale), drawn with the
  attribute's two fonts and offsets (`apps_draw.c` `draw_mp_setting`), each word through the dictionary.
- SPECTATE (`MPSETTINGS`, `APP_SpinBox_MultiGameSpectate`) edits `Multiplayer.ini`'s `Spectator Mode`.

### In every language

None of these texts depends on a language in the code: a caption of the menus' file is looked up in the player's
dictionary when the file is read (spec_langue 2.2), a spinner's value, a text value's and the list's texts at each
drawing, the words of RACE SETTINGS one by one ("laps", "mins", "AM"...) when the text is made, then whole again. Every
dictionary the game reads (`LanguagesFile` of `Config.ini`, or the rFm's) is served the same way, so what a player sees
in his language is what the game's own file translates. Read with the game's reader in its eight files (Czech, Deutsch,
English-UK, English-USA, French, Italian, Portuguese-BR, Spanish):

- the rules page's captions "RC RANK TYPE", "RC MINIMUM RANK" and "RC MAXIMUM RANK" are in none: English in every
  language, as in the game; of their values "None" and "Vehicle" are in the six translated files, "Overall" and
  "Series" in none;
- "Add AI" and "Boot" are in the six; "Next Session" in Deutsch, French and Portuguese-BR only (Italian's line has
  typographic quotes, which the game's reader does not take: English there, as in the game);
- the list's eleven aid captions are in the six, "FREE DRIVING VIEW" in none; of the list's values "Practice", "Race",
  "None", "Black Only" and "Full" are in the six, "N/A" in Deutsch, French and Spanish (the others keep "N/A"), "Test
  Day", "Practice 2" to "4", "Qualifying" and "Warmup" in none; RACE SETTINGS' 22 captions are in the six, its values in most (Spanish and Czech miss the aid levels but
  "Allowed" and "Disallowed", Italian "Off" and "On"...).

The test word `langdic=` loads a dictionary after the menus' file is read, so it does not reach the captions: the
proofs below name the language in the test root's `Config.ini`, as a player does.

### What the game does not have, and what stays open

The game's chat has no `/addai`, `/addai <N>`, `/nextsession`, `/boot` or `/bootai` (§4.3's list is whole); its
dedicated program's votes have `addai`, `add5ai` and `nextsession` (§5.2.1), which the port's dedicated server has.
None was added. Left as they are, each for its reason:

- the list's data rate and upgrade credits (`APP_TextValues_MPInfo_DataRate`, `_Credits`): the port's server
  information does not carry them (a protocol change);
- `MPLOBBY_EXPANDED`'s session description, `MPLOBBY_ADVANCED_TAB`'s generic check box, `AUTOJOIN WAIT PAGE`'s status:
  pages the port's menus do not open;
- RaceCast, the matchmaker's announce, the friends' list status and the results' posting (`MPSETTINGS`): closed
  services that are gone.

### Proofs and test words

The test words gained what the proofs needed: `menushots=` logs every list of the page with its rows; `mpsay=K,T,TEXT`
takes `#page:NAME` (a page opened), `#row:KIND:N` (row N of a list pressed, the page's or its layer's) and
`#shot:NAME` (`<port dir>/mp_NAME.tga`, then the page's buttons shown, greyed or hidden and its RACE SETTINGS texts in
the log).

Verified on 10 December 2026, `rfpc.exe` built with `-FuelTrolley`, on a test root (junctions to the game's folders,
its own `Config.ini` naming the language) in English, Italian and French, on the loopback only:

- Customize > Race Series: 46 rows in each language (`menushots=`), `KnownRFMs.ini` 46 entries;
- the rules page (`mpcreatetest mprules`): the three rows step "None" to "Overall", 0 to 0.01, 1 to 0.99;
  `Multiplayer.ini` holds `RC Rank Type="1"`, `RC Rank Minimum="0.01000"`, `RC Rank Maximum="0.99000"`, and the server's
  log says them at its opening; the captions stay English in Italian and French, their files having no entry;
- a server of the menus (CREATE) and a client of its LAN list: on the server's monitor Next Session and Add AI shown,
  Finish hidden; Add AI pressed loads an AI car; row 1 chosen shows Boot, pressed removes that car and hides Boot again
  ("Aggiungi AI", "Elimina", "Next Session" in Italian; "Ajouter une IA", "Rejeter", "Session Suiv." in French). A first
  English run, whose client joined before the AI was added, booted the client itself ("You have been booted"): Boot
  reaches a remote driver as well;
- the client's list, its server picked: "OW Challenge 2006", "Practice" / "Pratica" / "Essais", "N/A" / "N/A" / "ND",
  "Full" / "Pieno" / "Complet", "50%"; the server's `Allowed Invulnerability` is 0: its box dark, the eleven others lit;
  RACE SETTINGS gives the 22 rules ("Disallowed" / "Disattivato" / "Interdit" for the invulnerability, "Medium Allowed" /
  "Medio Permesso" / "Moyen autorisé" for the steering help). Two Italian captions are wider than their box
  ("CONDIZIONI ATMOSFERICHE", "MOLTIPLICATORE DANNI") and pass its left edge, right-aligned as the game places them;
- the launcher's Dedicated page in English, Italian and French (`--shot`): the three rows and their note in the "Drivers
  and spectators" card; the 26 languages' files hold the 8 new texts, `--check-texts` finds no character a font lacks;
  a dedicated server started by that page on the marked test copy (the Internet list and the router's ports off),
  after `RC Rank Type` 2, `RC Rank Minimum` 0.25 and `RC Rank Maximum` 0.75 were set and saved there: the profile's
  `Multiplayer.ini` holds them ("%.5f"), and the server's log says "RC Rank Type 2 (Series), RC Rank Minimum 0.25, RC Rank
  Maximum 0.75: no RaceCast ranking here, every driver may join" before it opens.

## Multiplayer: the race's joiner and the start when every driver is ready

(11 December 2026; `docs/MULTIPLAYER.md`, "The time of day and the weather: always the server's (11 December 2026)"
and "The start when every driver is ready (11 December 2026)"; protocol 23; the port choices `~MP Ready Start` and
`~MP Ready Countdown`.) The author's notes of 7 December 2026: the time is not the same for every player during a
race; a Ready button, the race started when every driver is ready, a countdown, the late ones disqualified.

**What the game does** (`spec_multijoueur` §8.3, §8.9, §9.1): the session's weather, time of day and clock are the
server's, sent to every machine. The race starts on the session's clock whoever is in his car (a formation or a rolling
start at 35 s, a standing start's lights once 32 s have passed, the walkthrough's phase 2 at once); a driver who joins
during the race gets no car ("Not Ready In Time For Race") until the next session. No Ready, no countdown, no setting.

**Two port bugs fixed**:
- **The race's joiner under his own weather**: the server refused him a car as the game does, then sent him nothing,
  neither the cars nor the weather; he watched an empty track under his own profile's weather (the server raining,
  clouds 1.00, rain 0.31; the client dry). He now gets what a spectator gets (`net_cars.c` `send_watcher_state`): the
  cars, the session, race control, the server's weather and the wait below.
- **The dedicated server's start at the race's load**: the rule of a session without a player (the port's offline runs
  without a driver begin the race's procedure at once) ran on the dedicated server too, so its lights came at the race's
  load and a client still at his monitor was left behind. The dedicated server now follows the game's clock rule
  (`race_session.c`, `race_net.c` `net_host_rule`).

**What the port does** (`~MP Ready Start`, PC 1, Vita 1; `~MP Ready Countdown`, PC 90, Vita 90, 10 to 600 s; both
hidden in the launcher's port choices, set on the host's page MULTIPLAYER_CREATEGAME and on the launcher's Dedicated
page): the server waits for the session's human drivers with a machine in it. Each says he is ready (DRIVE at the
monitor, or the READY button of a small band on the monitor and grid pages; a driver already in his car is ready). The
band stands where none of the game's controls or texts is, the title bar's middle between the track's name and LEAVE
TRACK, both kept seen and usable; a press on READY is its own and a press elsewhere never reaches it; the chat box says
once what it means. Once every one is ready, and not before 3 s ahead of the game's own start, every ready driver gets into his car
at the same moment and the game's procedure begins 3 s later, never before its 32 or 35 s. At the countdown's end the
ready ones get in and the others stay in their garages, disqualified ("Not ready for the start"). A joiner during the
countdown gets a car and is waited for; after the outcome the game's refusal is back. The server's own choice and
countdown decide for every platform; a server taken over (`~Host Migration`) goes on with the wait its backup last
received, its drivers given 10 s; a driver back for his held car (`~MP Car Hold`) is waited for again. The dedicated
server's window says READY or not ready after each driver's name, and its status line how many are ready and the
latest start. The texts in the game's seven languages (`porttext.c`); the launcher's in its 26.

Test word: `mpready=T` (this machine's driver says Ready at the race's clock T); the log's "net: ready start:" lines.

## Multiplayer: the AI the server chooses

(17 December 2026; `docs/MULTIPLAYER.md`, "The AI the server chooses"; `docs/AI_PLAYER_PHYSICS.md`, "The choice";
protocol 26; the port choice `~AI Player Physics`.) The author's words of 17 December 2026, reading the 0.8.2
changelog: the player turns Martino's AI on or off in the launcher, but online the server decides whether it uses it;
the same choice will include the plugin he is making; this AI must drive any car, a mod's or not.

**What the game does** (`spec_multijoueur` §8, §11, §12): the server drives the AI cars of its session and sends their
states; a client shows them, it never simulates them. The game has one AI: nothing is to be decided.

**Before**: `~AI Player Physics` applied to local sessions only; a network session ran without it on every machine,
the server's AI on the AI's model whatever the server's choice, and no plugin was loaded online.

**What the port does**:
- **The server's choice for its session.** At its opening the server (the host who plays, or the dedicated server)
  takes its own `~AI Player Physics` for the session (`net.c` `net_host_start`, `race_net_ai_set`), and its
  information says it (`NetServerInfo.ai_physics`, protocol 26: 0 on a machine that cannot run it, the Vita). The AI
  cars it drives run on the player's physics or on the AI's model as it chose; a client's own choice changes nothing in
  a session it joins (`race.c` `start_field`: offline the player's choice, online the session's).
- **Every machine of the session plans on it.** A client takes the session's choice at its join (`net_client.c`); its
  field's tables are made as the server's (on the player's tyre with the choice: `ai_field.c` `bot_make`,
  `load_params`), so that a client that takes the server over (`~Host Migration`) drives the AI on the session's
  choice. **A car a machine shows is never on the player's model**: it is posed by the states it receives and never
  stepped, and a model's wheels would be read for its contacts (`wheel40`). A client plants every car of its field on
  the AI's object (`plant`: `g_sc_remote`, the client's mark), a server plants its clients' cars so (`plant`:
  `Bot.remote`, set before it by `bot_make` from the weekend's `g_wk_remote`; a joiner's car by `race_add_remote`,
  `ai_add_remote`). A car that becomes shown leaves its model for the AI's object at its pose (`ai_set_remote` →
  `plant_shown`: a held car given back, an old host's car at his return). A car this machine's AI takes over in motion
  (a departed driver's car, `~MP Car Hold`; the field of a server taken over) is made again on the player's model from
  its vehicle's template at the pose and speed it was shown with, its inner state put back (`ai_take_remote` →
  `plant_taken`, `phys_full_take_moving`, which poses it as the human's car is at a driver swap, `pose_moving`); its
  launch draws are its own, drawn once at its first placement (`Bot.launch_u`, `launch_nu`). Its inner state reaches
  the backup and the returning driver from the player's model too (`phys_ai_inner_get`).
- **A migration keeps it.** The machine that takes the server over goes on with the session's choice, which its
  information sends, not its own; a session that goes back to its first server has that server's. A machine that
  cannot run the player's model (the Vita) drives on the AI's model what it takes over, and its information says so.
- **Seen by the drivers**: the server list's foot line says the picked server's AI at its right end ("AI: on the
  player's physics", "AI: original"; `main_mp.c` `mplobby_line`, `net_list_ai`; nothing for a server of another
  version or one that has not answered yet), and the chat box says it at the join (`net_client.c`); the texts in the
  game's seven languages (`porttext.c`). The log: `net: the session's AI: on the player's physics (this server's ~AI
  Player Physics)` at the opening, `(the server's ~AI Player Physics)` at a join.
- **The dedicated server** reads it like its other port choices: its own profile's `rfvita_options.ini`, which the
  launcher's Dedicated page writes (card "AI drivers", switch "AI on the player's physics": `dedicated.c`), and its
  command line, the machine's value that a line of that file replaces (`--"~AI Player Physics" 0`, PORTING_PC §6.1
  and §61).
- **The plugin** (docs/AI_PLUGIN.md, "Where a plugin comes from"): the machine that drives the AI (the host, the
  dedicated server) loads the plugin its own profile names, by the same rules of the path; a client loads none
  (`library_allowed`). The cars told to it are those its AI drives (`Bot.plugin_told`): never a car shown (a client's
  car on the server), a held car from its take to its return (`ai_take_remote`, `ai_set_remote`). A machine that takes
  a server over loads its own from the session after.
- **The launcher**: the choice's short sentence ends "Online, the server decides." (it said "Offline races only."),
  its long description with it, in its 26 languages too.

**Checked**: see `docs/MULTIPLAYER.md`, "The AI the server chooses".

## The pad's steering by the force feedback (port choice)

(1 December 2026; the user's request of the same day, and his feel of the first version the same day: "The second version" below; `~Pad FFB Steering`, `~Pad Stick Force`, `~Pad Steering Feedback`, `~Pad Grip Limit`; `padsteer.h`, `padsteer.c`, `stepin.c` (`pad_pass`, `stepin_pad_gate`), `physics_ffb.c` (`phys_pad_step`, `pad_push`, `PhysInput.pad_column`), `ffb.c`; the harness's `padsteer` mode; the test word `padline` (`inputtest.c`); PC manual §55)

**The request.** "A plugin for the pads, switched on and off in the launcher, that would pass the force feedback into the pad; it would give an effect a bit like CarX: the steering would use the FFB forces, softer than an ON/OFF input, and you would feel the shocks and the counter-steer too." The user gave a behaviour reference: the "joypad assist" of Custom Shaders Patch for Assetto Corsa (a third party's Lua script, `assist.lua`, without a licence or an author, kept out of the repository). It was read for its behaviour only and nothing of it is copied: its steering angle integrates a rate made of the stick's push (stronger against the force feedback, weaker with it, cut when the front tyres slide), the car's own force feedback and the yaw rate (a drift car's gyro); it also works the clutch at a standstill and with the handbrake, which is not taken (the game has its own Auto Clutch aid). Not a DLL nor a plugin: the port's own code, common to the machines.

**What the game does with a pad** (`spec_reglages` §2, §5.2 to §5.6): the stick's axis, through the controller file's curve (dead zone, sensitivity), is the steering command u at once; Steer Ratio Speed opens the lock at low speed, Speed Sensitive Steering scales the command down with the speed (S = 0.95 × the key, φ = 1 − S (1 − cos(π v / 64)) / 2), Opposite Lock lets a counter-steer reach the slide's angle past φ, Steering Help steers towards the line; the rack takes u φ L(v) at once. Nothing of the car comes back into the steering: the car's forces reach a pad only through its motors (`FFB Device Type` 3, the game's rumble pad: `spec_pc_entrees` §5.2, §14.3; PC manual §6.9.6). The stick is an input that knows nothing of the car: no softness, no counter-steer of its own.

**The port's choice `~Pad FFB Steering`** (`port.h`; PC 0, Vita 0; the launcher's switch, Controls page, "Controllers": "Pad steering by force feedback", with `~Pad Stick Force` and `~Pad Steering Feedback`, 1 each, and `~Pad Grip Limit`, 1, below). It applies only when the choice is on, **the controller file's force feedback type is the game's rumble pad** (`FFB Device Type` 3, "Game Pad" on the force feedback page; the user's condition, so that it never comes on with a wheel, whose type is 1, "Wheel") and the steering is one axis of a controller (Steer Left and Steer Right the two halves of one axis X to RZ of a controller that is there: `controls_steer_one_axis`); never for a test word that drives the car (`walldrive`), never without the car's reference (the multibody car). `stepin_pad_gate`; the log says each change: `padsteer: the pad's steering column on (~Pad FFB Steering 1, FFB Device Type 3, the steering one axis of a controller)`. Off, or with any other type, nothing changes, to the bit (below).

**The rule** (the second version's; `padsteer.c`, at each pass of 1/360 s before its step, on the steps' thread: `stepin_pass`). A virtual steering column sits between the stick and the rack. Its position u is the steering command (−1..1, the share of the lock, + to the right). Its torques are in levels of the car's torque, **the level 1 for the car's reference R** (`ffbm_reference` with a half rotation of 1: the car's steering torque per unit of the command at the front tyres' grip limit without downforce: 52 N m for the Hammer, 55 N m for the AE86, 10.9 N m for the BMW F1 2007, 7.9 N m for the rF3): the behaviour reference's force feedback is its car's torque brought to its whole range, −1 to 1, which the car fills near its grip limit (its push's factor, 2 ∓ that force, spans 1 to 3 over that range). The first version took the level 1 for 2 R, the scale the port's force feedback gives a wheel whose force it does not know (`padsteer_full`, `ffbm_full_m`, which the pad's motors keep): the car's torque in the column was half the reference's. The column is **of the first order**, as the reference, without inertia:

    c u' = hands + car + yaw

- **car**: the car's own torque on the steering, the port's force feedback model (`ffbm_step` on the player's last step, `PhysPadStep`: the front tyres' and the geometry's moments about the steering axes, the patch's twist) with a half rotation of 1 (per unit of the command), through the force feedback's soft clip (`ffbm_level`, the level 1 for R: linear to 0.6, then a knee to 1: the parking effort and the hits held there), at full strength whatever the force feedback's settings and whatever the wheel (`~Pad Steering Feedback` scales it, 0.25 to 2); its stiffness (the torque's change with u, `stiff_u`) and the tyres' own damping of the steering (`stiff_rate`), through the clip's slope, are taken implicitly;
- **hands**: the stick x pushes through the game's own axis curve (`spec_reglages` §2: g(x) = s x + (1 − s) x |x|) with s = 1 / F, F the launcher's `~Pad Stick Force` (0.5 to 2): 2.2 F g(x) (`PAD_HAND_PUSH`), so that its slope at the centre is 2.2 levels whatever F and its push fully over 2.2 F: F sets the turn in and never the straight line's small corrections; firmer against the car's level q and lighter with it, × (1 + q/2) or (1 − q/2), q held to 1 (the arms stiffen as they oppose a torque: Pick and Cole, "Dynamic properties of a driver's arms holding a steering wheel", Proc. IMechE Part D 221, 2007); eased off as the front tyres slide (their combined slip over their peak slip, `tyre_use`): by 0.7 × slip × (1 ± u) / 5, more when the column is already turned the stick's way, at most 70 % (a driver stops turning in a front that slides); held at the front tyres' peak (the front's grip limit, below); the stick released, the hands let go;
- **yaw**: the column turned back against the car's yaw r, r shares of the lock a second per rad/s, more as the car's level grows (× (1 + |q|)): a drift car's gyro, the reference's. Without it the car's torque alone does not counter-steer a slide (the bench: 0.3° against 20° for the AE86's drift below): the pneumatic trail falls past the tyres' peak;
- **c**, the column's damping: the hands' (the level 1 turns the column through its whole lock in one second, the reference's unit: `PAD_DAMPING`, 1 s) plus the controller file's `FFB steer damper coefficient` (the game's damper effect of a wheel's column, in the same levels per lock a second: 0.1 by default, 0.175 in the game's presets). The game's `FFB steer friction coefficient` is not taken: a dry friction held the column off the centre once the stick was released (3 % of the lock at 80 km/h with the default 0.1) and gave the stick a dead zone at rest.

The first version had an inertia besides, a steering wheel of 0.03 kg m² through the car's rotation (the rig of Schenk, Chugh, Bruzelius, Shyrokau, "Musculoskeletal Driver Model for the Steering Feedback Controller", Vehicles 2021, 3, 111–126): the column and a light open-wheeler wove once released at 150 to 200 km/h, which the reference does less (the second version's measures). The integration is implicit in u (the car's stiffness and the tyres' damping included): the column cannot swing on its own whatever the pass (the bench: no overshoot against a spring of 1 to 1,000 levels whose torque comes a pass late, at passes of 1/1000 to 1/20 s). The car's torque is the last step's, 1/360 s before, its change since predicted by its stiffness. The column starts at the command the car has; the drawn steering wheel turns with it (`stepin_steer`). At rest the car's torque is the tyres' twist, held to the level 1: the stick fully over turns the wheels to 90 % of the lock in about half a second (`~Pad Stick Force` 1), a stick under a third of its travel barely moves them (the parking effort), and they stay where the stick leaves them.

**The front's grip limit** (port choice `~Pad Grip Limit`, the second version's; PC 1, Vita 1: the Vita has no column, `~Pad FFB Steering` 0; the launcher's slider "Pad grip limit", 0 to 100 %, under the switch; `padsteer.c`, `physics_ffb.c` `pad_push`). The user: "take the front's grip into account, to understeer less often: limit the steering when the grip starts to go". The physics gives the column, while it drives and for it only (the simulation reads none of it), each front tyre's slips along and across its plane and its peak slip as its step read them (`tyre_eval`'s sx, sy and sp: the peak of its TBC at its load and speed) and its force across it (`PhysPadStep.room`, `pull`): its whole slip √(sx² + sy²) reaches the peak when its slip across does √(sp² − sx²) (none left when its slip along is already past the peak), the slip across follows the wheel's angle one for one, and the wheel's angle is the command times the bars' ratio and the rack's travel per command, so the command left to the peak is (√(sp² − sx²) − |sy|) over that angle per command, the two tyres weighted by their grip. The hands push the column the way the front tyres' force pulls (towards more of their slip) no further than that: the column stops there, the share G of what they would have taken it past given up; past the peak (the car's motion took the slip there), G of the hands' push that way is given up and the car's own torque brings the column back. The stick fully over takes the column to the angle at which the front tyres work at their peak slip and not beyond: an angle that follows the speed, the load, the wet and the car, since it is the tyre's own. Nothing changes before the peak: the steering answers as before. Towards less front slip nothing is held: a counter-steer that lines the front wheels up with their path is free, and at a manoeuvre's speed the full lock leaves the front under its peak; the car's own torque and the yaw's are never held. G is `~Pad Grip Limit` (0 none: the column turns on past the peak, as in the first version; 1 the whole). A first try scaled the whole drive by the front tyres' curve's slope where their slip was (their LatCurve, its slope over its slope at no slip): rF1's curves bend from the start (the AE86's slope 0.68 at a fifth of its peak slip), so the column slowed down in every corner (90 % of the command in 1.18 s instead of 0.20 s, the AE86 at 80 km/h with the stick fully over) and lost its answer; the stop at the peak keeps it.

**The game's aids with the column.** Speed Sensitive Steering is left out (`PhysInput.pad_column`): the car's torque holds the column back at speed, which is the rule's point, and the scale would keep a counter-steer from the slide's angle (the reference has none either). Opposite Lock then has nothing left to let through (φ = 1). Steer Ratio Speed (the lock at low speed) stays: the column works in shares of L(v). Steering Help stays (it acts after the column, on the rack's command, as for a wheel); every other aid is untouched.

**The pad's motors** (`ffb.c`, with the port's model; PC manual §55.2). The column shows the car's torque as the steering's motion, so the rumble pad's steering motor (Y, the light one) no longer plays the whole torque, whose steady load would fill it, but its quick part, what the column cannot follow (`padsteer_shock`: the torque in levels of 2 R less its first order low-pass at the column's corner, its stiffness in the column's levels (of R since the second version), at least 1, over its damping, / 2π; its peak over a frame through the soft clip): a front wheel's knock, a landing, the bumps, the front scrubbing past its grip. The game's jolt (the collisions, the surfaces' change: both motors) and its rumble strip effect (kerbs; dirt and gravel on the rumble pad), which the port's model leaves to the torque for a wheel, are made again for the pad: the model's torque is low-passed at the front wheels' vertical mode (12 to 20 Hz) and its quick part on the bench's kerb stays under 0.04. The engine and the brakes stay the game's (X, the heavy motor). No doubled effect: the kerbs come from the game's effect alone, the body's hits from the jolt, the front wheel's own knock from the torque. Nothing fills the motor in a steady corner (0.002 to 0.03 at 0.7 to 2.4 g). The loss of grip is in the steering, as in the reference: the front's as the column going light, the rear's as the column counter-steering.

**Measured on the bench, the first version** (`tools/simtest`, `padsteer` mode, 1 December 2026: the column with the controller file's damper at its default 0.1; against the game's rule, the stick the command with Speed Sensitive Steering 0.6; and against the reference's law written from its description in a local build of the harness, kept out of the repository, its force feedback the same levels; the outputs and their traces outside the repository):

| Measure | The game's stick | The column | The reference's law |
|---|---|---|---|
| At rest, stick fully over: 90 % of the lock (AE86, Hammer, BMW) | at once | 0.45 to 0.47 s | 0.40 to 0.42 s |
| At rest, the stick released | back to the centre at once | stays (0.81 to 0.90) | stays |
| AE86, 80 km/h, stick 0.3 | 0.30, 1.08 g | 0.10 (3.4°), 0.69 g | 0.10 (3.3°), 0.69 g |
| AE86, 80 km/h, stick 0.6 | 0.60, 1.06 g | 0.53 (17.5°), 1.05 g | 0.54, 1.05 g |
| Hammer, 80 km/h, stick 0.3 / 0.6 | 0.61 / 0.77 g | 3.8° 0.61 g / 10.3° 0.77 g | the same |
| BMW F1, 150 km/h, stick 0.3 / 0.6 | 1.78 / 2.42 g | 1.7° 1.20 g / 4.8° 2.39 g | the same |
| Stick released after the corner: under 10 % | at once | 0.25 to 0.57 s (AE86, Hammer), 0 crossings of the centre; 0.8 to 1.4 s from 0.6 and more | 0.22 to 0.52 s |
| AE86, slalom ±0.5 at 0.5 Hz, 80 km/h | ±0.5: the car spins | ±5.9°, 133 ms behind the stick | ±5.9°, 133 ms |
| AE86's drift (60 km/h, a 21° slide), stick released | wheels straight: under 5° after 1.92 s, the car turned 75° | counter-steer 20° at 0.92 s; under 5° after 1.27 s, the car turned 42° | 20° at 0.83 s; 1.18 s, 38° |
| The same, the stick at 0.8 before | 1.88 s, 79° | 18° at 1.13 s; 1.43 s, 51° | 1.37 s, 48° |
| The steering motor: steady corner / kerb / a wall at 80 km/h, 12° | the whole torque | 0.002 to 0.03 / under 0.04 / 0.34 to 0.86 | none |

Without the column's damper (the key at 0) the figures are the reference's within a few hundredths. Every car is stable once released, the column coming back without a crossing or with one under 3 % of its travel, but one: the rF3 at 150 and 200 km/h (1.7 to 2.2 g), where releasing the stick leaves a damped weave of the car and the free column (0.65 s a swing, each swing about half the one before: 2 to 5 crossings, at most 0.19 of the lock after 0.14); the reference's law does the same (3 crossings, 0.16), and neither a larger damper (up to 0.5), a smaller yaw term (0.5: 6 crossings; 0: one swing of 0.48) nor the yaw term without its growth with the car's level removed it. The game's rule there, the stick at 0.6 at 200 km/h, spins the car.

**Verified** (PC, 1 December 2026):

- **The gate, to the bit.** In the game (`rfpc` on Brianza_JR, the OWChallenge06 series' rF3 car; a pad given by the test word `padsim` under `nopad`, `~Frame Inputs` 1, one script: full throttle at the green, the stick at 0.3 from 6 s, released at 9 s, at −0.3 from 12 s, released at 15 s; 3,000 frames): the switch off with the type "Game Pad", off with "Wheel", **on with "Wheel"**, and the first case again give the same 490 `sim` lines to the byte (`b2992e838cfe`), the log saying `padsteer: the pad's steering column off (~Pad FFB Steering 1, FFB Device Type 1, the steering one axis of a controller)` in the third; the switch on with "Game Pad": the column on (the log's line), its own `sim` lines (`f9a9fb1c8e78`), the same at 0 and 2 workers. Without `~Frame Inputs` the input thread samples the given pad at real instants and two runs of one case differ: the test's, not the choice's.
- **The column in the game** (`padlog=3`): the stick at 0.3 at about 140 km/h, the column at 0.07 to 0.09 of the lock (the car's level −0.45, the hands 0.78, the yaw term −0.31); the stick released while the front slid past its peak (the column at 0.53), the column back at the centre 1.35 s later, a swing of 0.04 the other way, still 0.9 s after; the steering motor (`ffbpad`) at 0.003 on average on the straight (at most 0.02), 0.17 while turning and sliding (at most 1, the front scrubbing).
- **The smoke** (`tools/smoke.py`, the words of AGENTS.md, the choice at its default, off): 3,320 `sim` lines at 0 and 2 workers identical to the byte to `main`'s reference (`f7f077e0a266`); in the rain (`wsteps=0.88 wseed=7`) the same as `main`'s `rfpc.exe` (`701f7709247f`). The cost: the player's step 0.25 ms a frame with the column against 0.23 ms without (the front wheels' detail of the force feedback; 12,000 frames of the same script)
- **The harness** (`tools/simtest`): 32 outputs of 32 identical in float and with the PC's definitions, walls −222.82 and −222.27: with the choice off the steps compute what they did (the front wheels' detail only while the column or the force feedback asks for it, and it writes nothing the steps read).
- **Thread safety**: `simscan.py query phys_ai_ahead`: no write, no escape; the column's state and the pad's step are the player's, on the steps' thread.
- **The builds**: the VPK and the PC without a warning; `check_build --zlib` 117 common sources and the harness compiled; `doc_refs` 0 broken; `gen_ui_data --check` 0 to translate or to update; `--check-fit` 0 in the 27 languages at 100 % and 150 %; `make_public_release` 0 blocking.
- **Not tried**: a real pad (none on the machine; nothing was sent to any device: `nopad`), the feel (the user's); the Vita (built only: the choice is 0 there, and its pad path has no controller file's pairs, so the gate stays shut).

**The second version** (1 December 2026, the same day). The user, driving the first version with a pad (the Ka of RallyWorld, `~Pad Stick Force` 2, his controller file's steering on one axis of an XInput pad with no dead zone and a linear sensitivity, `Speed Sensitive Steering` 0, `FFB Device Type` 3): "it is hard to keep the wheel straight, not as intuitive as in the script I sent you; and the front's grip should be taken into account to understeer less often: limit the steering when the grip starts to go". What made the straight line hard was measured, not guessed, on the harness's new `straight` scenario (`padsteer straight`, 100, 150 and 200 km/h: a flick of the stick, then 20 s with a simulated driver holding the lane, a compensatory tracker after McRuer and Jex, "A review of quasi-linear pilot models", IEEE Trans. HFE-8, 1967: the stick from the heading's error, the offset from the lane a second ahead and the yaw rate, all seen 0.2 s late, their effective delay, plus the stick's own noise, 0.02 rms; for each car and speed the driver's gain K at 0.5, 1, 2 and 4 of the stick per radian; or the stick released). The behaviour reference's law, written from its description in a local build of the harness (kept out of the repository), was run with its force at the first version's scale and at its own (its force filling its range at the car's grip limit), and the game's rule (the stick the command, `Speed Sensitive Steering` at the user's 0 and at the game's 0.6) beside them:

- **The stick force at 2 doubled the column's gain at the centre.** The first version's push was linear in the stick, `~Pad Stick Force` a factor on it: at 2 a stick's small offset or noise turned the column twice as far. A stick held at 0.03 (released, the pad's rest error), 6 s at 100 km/h: the AE86 turned 9.4° with the force at 1, 18.9° at 2; the Ka at 150 km/h 9.4° and 18.7°. With the simulated driver at its natural gain (K 1) the first version at force 2 diverged (the car and the column swinging wider until the car left the lane) with the AE86 and the Ka at 150 and 200 km/h and the rF3 at 200 km/h, where it held at force 1 (heading 0.79 to 1.28° rms).
- **The car's torque in the column was half the reference's.** The first version's level 1 was 2 R (the port's force feedback's scale for a wheel whose force it does not know: room for the load transfer and the hits); the reference's force feedback is its car's torque brought to its whole range, −1 to 1, which the car fills near its grip limit (its push's factor 2 ∓ that force spans 1 to 3: it is made for a force that reaches 1). With its own scale the reference's law turned the AE86 6.0° in the same 6 s (the first version 9.4°), held the straight with 0.62° rms instead of 0.88° (150 km/h, K 1, 1 correction against 3), and stayed stable to K 2 where the first version diverged at 200 km/h; with the first version's scale it gave the first version's figures within 0.05° at the driver's gain 1.
- **The inertia made the light open-wheelers weave.** Released after a flick at 200 km/h, the rF3 with the first version crossed the centre 6 times and settled after 1.57 s; without the column's inertia, 3 crossings and 0.82 s, the reference's law's 3 and 0.78 s.
- **The yaw term and its step's delay** are the reference's and the same in both laws (removing the inertia and taking the reference's scale gives the reference's law's figures): not a cause. The stick's path (the game's axis curve, the controller file's dead zone, the XInput pad) is the game's and the same with the reference; the user's dead zone of 0 lets the pad's rest error through to the column (above), which the centre's halved gain divides by two to three.

What changed: the column's level 1 is R (the reference's scale), the column is of the first order (no inertia), and `~Pad Stick Force` scales the push at full travel only, through the game's own axis curve with s = 1/F (the centre's slope 2.2 whatever F). Measured the same way (heading's rms in degrees / the driver's corrections in 20 s, the driver's gain K 1; ✗: diverged):

| Car, speed | The first version, force 1 | The first version, force 2 | The second, force 1 | The second, force 2 | The reference's law | The game's stick, SSS 0 / 0.6 |
|---|---|---|---|---|---|---|
| AE86, 150 km/h | 0.88 / 3 | ✗ | 0.62 / 1 | 0.74 / 1 | 0.62 / 1 | 7.19 / 42, 1.28 / 16 |
| AE86, 200 km/h | 0.80 / 5 | ✗ | 0.58 / 3 | 0.70 / 5 | 0.58 / 3 | ✗, 1.29 / 14 |
| rF3, 150 km/h | 0.85 / 3 | 1.93 / 34 | 0.60 / 1 | 0.72 / 1 | 0.60 / 1 | ✗, 1.61 / 10 |
| rF3, 200 km/h | 0.79 / 8 | ✗ | 0.53 / 2 | 0.65 / 3 | 0.54 / 3 | ✗, 1.70 / 10 |
| BMW F1 2007, 200 km/h | 0.83 / 1 | 1.26 / 6 | 0.59 / 1 | 0.71 / 1 | 0.59 / 1 | 1.77 / 48, 1.20 / 6 |
| Ka, 150 km/h | 1.28 / 10 | ✗ | 0.98 / 6 | 1.21 / 12 | 0.97 / 8 | 1.63 / 12, 1.23 / 3 |
| Ka, 200 km/h | 1.17 / 9 | ✗ | 0.94 / 3 | 1.17 / 11 | 1.18 / 25 | 1.47 / 14, 1.00 / 2 |

The second version at force 1 is the reference's law within 0.02° on the AE86, the rF3 and the BMW, and as calm or calmer on the Ka; at force 2 it stays near it (the push at the centre unchanged; the stick's small corrections a little larger on the curve's x |x| part), where the first version diverged. The stick held at 0.03: the AE86 at 100 km/h 6.0° (force 1) and 6.2° (force 2), the Ka at 150 km/h 6.2° and 6.4°, against 9.4 and 18.7° before. The largest stable driver's gain is the reference's, one step above the first version's on the AE86 and the rF3 at most speeds; the Ka stays the most sensitive car (stable to K 1 at 150 and 200 km/h, as the reference's law: its quick yaw), where the game's rule with Speed Sensitive Steering 0.6 holds to K 2. The rest of the first version's figures stay: the AE86's drift caught with the stick released (the stick at 0.8: counter-steer 19.6° at 0.87 s, under 5° after 1.22 s, the car turned 41°: the first version's 18.4° at 1.13 s, 1.45 s, 52°; the reference's law 19.6° at 0.80 s, 1.15 s, 38°); at rest 90 % of the lock in 0.45 s; the slalom ±4.3° at 80 km/h (stick ±0.5 at 0.5 Hz), 83 ms behind the stick (the reference's 67 ms); the steering motor on the kerb, the grass and the wall as before (0.009, 0.028, 0.41 at most); the stability against a late spring, no overshoot. A stick at 0.3 in a corner gives a smaller command (the AE86 at 80 km/h 2.3° of the wheels against 3.3°, 0.50 g against 0.70 g): the car's torque counts twice; the stick covers the grip over more of its travel.

**The front's grip limit, measured** (the corner scenario: the speed held, the stick fully over for 4 s; the steady command, the front tyres' slip over their peak, the lateral acceleration, the slide, the time to 90 % of the command; beside it, the game's rule at fixed commands, the car's best steady lateral acceleration without a slide past 8°):

| Car, speed | The first version | The second, the limit off | The second, the limit on | The best fixed command |
|---|---|---|---|---|
| AE86, 60 km/h | 2.78 × the peak, 1.57 g, slide 17° (0.30 s) | 1.88 ×, 1.00 g (1.22 s) | 1.02 ×, 1.05 g (0.27 s) | 0.35: 1.05 g |
| AE86, 100 km/h | 5.17 ×, spins (slide 71°) | 4.37 ×, spins (58°) | 1.01 ×, 1.10 g, slide 2° (0.17 s) | 0.22: 1.11 g |
| AE86, 140 km/h | 4.65 ×, spins (44°) | 4.17 ×, spins (46°) | 1.00 ×, 1.20 g, slide 8° (0.05 s) | 0.12: 1.05 g |
| rF3, 100 km/h | 2.29 ×, 1.40 g (1.20 s) | 1.88 ×, 1.43 g (1.20 s) | 1.12 ×, 1.47 g (0.22 s) | 0.30: 1.47 g |
| rF3, 140 km/h | 2.41 ×, 1.61 g (1.33 s) | 2.09 ×, 1.64 g (1.37 s) | 1.16 ×, 1.47 g (0.13 s) | 0.26: 1.69 g |
| BMW F1 2007, 100 km/h | 1.48 ×, 2.03 g (1.23 s) | 1.23 ×, 2.06 g (1.57 s) | 1.01 ×, 2.08 g (0.93 s) | 0.40 (the sweep's largest): 1.88 g |
| BMW F1 2007, 140 km/h | 1.67 ×, 2.32 g (1.30 s) | 1.42 ×, 2.35 g (1.50 s) | 1.01 ×, 2.39 g (0.67 s) | 0.40 (the sweep's largest): 2.36 g |
| Ka, 100 km/h | 1.32 ×, 1.54 g, slide 8° (2.27 s) | 1.44 ×, 1.67 g, slide 13° | 1.04 ×, 1.39 g, slide 17° (0.17 s) | 0.18: 0.94 g |

The stick fully over now holds the front at its peak (1.00 to 1.16 × the peak slip, the two tyres' mean) and gets the car's best steady lateral acceleration within a few hundredths on the AE86, the BMW and the rF3 to 100 km/h (the rF3 at 140 km/h is the exception: its best is at 1.17 × the mean peak, its outer tyre loaded past the inner's peak, 1.47 g against 1.69 g; the Ka, a rally car, slides 11 to 24° with the stick fully over, its rear letting go once its front grips); before, the front ran at 1.3 to 5 times its peak and the AE86 spun. The command comes sooner (the rF3 and the BMW: 0.13 to 0.93 s, against 1.2 to 1.6 s with the limit off). The first version's column went on turning past the peak because nothing in it knew where the peak was: the old cut eases the push by 14 % at the peak only. Unchanged: the drift with the stick released (the counter-steer is towards less front slip and never held: the same 19.6° at 0.87 s with the limit off and on), the corners under the peak (the stick at 0.3: the same figures off and on), and the manoeuvres: at 15 km/h the full lock with the stick fully over, the front at 0.2 of its peak. At 30 km/h the AE86 takes 19° of its 33° (the first version 23°; 25° at force 2): the car's torque and the yaw's, not the limit (the front at 0.46 of its peak, the same with the limit off). With the stick held fully over at 140 km/h and the throttle holding the speed, the rF3 at force 2 spins: its front now grips and the rear, under power, lets go; the first version ploughed on at 3.5 times the front's peak. Releasing the stick counter-steers as before.

**In the game** (PC, 1 December 2026; `rfpc` on Brianza_JR with the OWChallenge06 series' rF3, the test word `padline`: a simulated driver of the given pad round the lap, its stick from the AI's dry line, its triggers from the game's Brake Help speeds times a share; a copy of the frozen profile with `FFB Device Type` 3, Traction Control and ABS on, Auto Clutch, damage off; `~Frame Inputs` 1; `nopad`):

- The gate, to the bit: the same `padline` drive with the switch off and the type "Game Pad", off with "Wheel", **on with "Wheel"**: the same 490 `sim` lines (`9fd3979fca34`), the log saying `padsteer: the pad's steering column off (~Pad FFB Steering 1, FFB Device Type 1, ...)` in the third; on with "Game Pad": the column on, its own lines (`c14dde0e5703`), the same at 0 and 2 workers.
- Laps at 70 % of the line's speeds: lap times 73.03, 71.59, 73.00 s with the limit on and 73.02, 72.22, 72.95 s off (the front tyres at most 1.19 to 1.29 times their peak with the limit, 1.20 to 1.40 without); at 80 %: the clean fourth lap 69.85 s on and 69.84 s off, the front at most 1.32 and 1.68 times its peak; at 75 % with a thumb that pushes the stick fully over whenever the steering misses: the front never reaches its peak (at most 0.88), the same laps to the millisecond on and off. The simulated driver goes off the track and spins in some laps at 80 % and in most above (with the limit on and off alike: it is not a driver for the limit's speed), so the in-game laps show the limit's effect only where the front passes its peak: less of it, the same lap times.
- The cost: the player's step 0.24 ms a frame with the column against 0.23 ms without (12,000 frames of `padline`).

**The third change: the car's rotation and its power steering** (1 December 2026, the user's report: "the rotation and power steering files do not seem to be taken into account outside a wheel"; `steering.h`, `stepin.c`, `padsteer.c`; PC manual §55.7). The column was given the rotation the car's wheel was drawn with, the car's inside `Steering Wheel Range` (270° for the Shift Street mod's Ferrari 360 Modena, whose HDV says 900°), and no power steering, which only a wheel's force feedback took. A pad is not a wheel ("The steering wheel's rotation and the power steering of each car", 11.): the column now gets the car's own rotation and its power steering (`steering_power`, through the frame's `StepInFrame`).

- **The rotation** changes nothing in the column, which works in shares of the lock: the bench gives the same figures at 270° and 900°, and the game the same `sim` lines (the Ferrari 360 without its power steering file, the column on: 820 lines alike on `main`, drawn at 270°, and on the branch, drawn at 900°). Only the drawn wheel turns through the car's own.
- **The power steering**, by the force feedback's rule for a wheel (`steer_assist`, `ffbp_power`: the share a of the effort at the car's reference R, halved at its speed, times what the engine drives of it, `PhysFfbStep.assist_lost`): the car's torque F on the column is the effort T the hands hold, the whole car (its torque, its stiffness, the tyres' damping) scaled before the soft clip. The column's level 1 is what the hands hold at the car's grip limit, (1 − a) R, as R is without an assistance: the column brings every car's grip limit to its level 1 (the behaviour reference's "car's torque brought to its whole range", so that the stick covers the grip over the same travel whatever the car's weight), and an assisted car's limit is the effort its driver holds there. The scale is T / F / (1 − a) (`padsteer_power_scale`): 1 at the grip limit, 1 / (1 − a) around the centre, where the valve is closed and the hands hold the car's whole torque. The pad's motors keep the car's torque as it is (`ffb.c` unchanged).
- **Why not the wheel's levels over R** (the force feedback's own scale without a known wheel torque, lighter everywhere but at the centre): a wheel is turned to an angle and its force is felt; the pad's stick is an effort, and a lighter car takes the column further for the same stick. Measured on the Ferrari 360 at 60 %: the stick at 0.3 at 200 km/h took the wheels to 3.78° instead of 0.99° (the front at 1.04 of its peak, a 7.7° slide), the column crossed the centre 7 times once released (4 before), the straight line's heading error rose from 0.61° to 0.88° rms with 13 corrections instead of 5 (the simulated driver of the second version), the drift's counter-steer came 0.18 s later. With the level 1 at (1 − a) R: the same parking (0.9 of the lock at rest in 0.433 s), hairpins (36.6° and 21.1° of the wheels at 15 and 30 km/h, 36.4° and 20.9° before), stick fully over at 80 km/h (11.5°, the front at 1.18 of its peak) and drift (6.2° of counter-steer at 0.45 s, caught at 0.50 s; 5.9° at 0.47 s before); around the centre firmer: the stick at 0.3 gives 1.27°, 0.83°, 0.72° of the wheels at 80, 150, 200 km/h against 1.72°, 1.10°, 0.99° (0.98°, 0.58°, 0.47° against 1.50°, 0.89°, 0.75° at the user's `~Pad Stick Force` 2 and `~Pad Steering Feedback` 2); the straight line's heading 0.54°, 0.46°, 0.40° rms at 100, 150, 200 km/h against 0.66°, 0.60°, 0.61°, its offset from the lane 0.52, 0.78, 0.99 m against 0.43, 0.65, 0.87 m; the driver at twice the gain no longer diverges at 200 km/h (0.34° against 8.7° rms). The AE86 (no power steering) the same to the digit in every scenario. Given the column's scale, the steering motor rumbled 2.5 times as much at the front's peak (0.10 of the motor against 0.04): not taken.
- **The gate** (the game, `padline` on Brianza_JR, `~Frame Inputs` 1): the rF3 (no power steering) the same `sim` lines on `main` and the branch in the four cases (off with "Game Pad", off and on with "Wheel", on with "Game Pad"); the Ferrari 360 the same off with "Game Pad", off and on with "Wheel", its own with the column on (its power steering), the same at 0 and 2 workers.

## The rFm's seasons and starting vehicles: no bound

(14 December 2026; `spec_petits_systemes` §5.4; `rfm.h`, `rfm.c`, `apps_career.c` `season_state`, `career.c`
`CCH_LINE_MAX`, `common.c` `str_unquote`, `apps_field.c` `class_listed`, `pool_fill`.) A GT mod
asks for 39 to 45 seasons in one rFm (four a year) and one starting vehicle a year; the port held 24 seasons and 8
`StartingVehicle` lines, and it cut a career's opponents' filter at 254 letters.

**What the game does** (read in the executable, `spec_petits_systemes` §5.4): it walks every `Season` node of the rFm
and every `StartingVehicle` key, with no count and no bound; its menu's list of seasons grows with them. It reads the
career file (`.cch`) a line at a time, 767 bytes at most, the line's CR and LF counted (a longer line is cut, its rest
read as the next line; when only the line's end is left, that next line is empty, and an empty line among the career's
keys ends the reading of the file), a value up to its closing double quote. With the CR LF the game writes, a
`SinglePlayerFilter` of 744 letters is read whole; of 745 or 746, it is whole but nothing after it is read (the owned
vehicles, the seasons: the career is as new); longer, it is cut at 747 and the rest of the file is read (the author's
`VLM_PTC.cch`, a mod of 61 classes, has 743). A new career's filter is every class of the series' cars, a "|" before
each (`apps_field.c` `classes_all`): a mod keeps all its classes, those bars counted, to 744 letters. Its vehicle
filters keep up to 4,095 terms of each kind, words of any length.

**What the port did**: seasons in a table of 24 inside each rFm (a 25th was dropped), 8 starting vehicles, 96 numeric
keys of the Season blocks for all the seasons together; the filter cut at 254 letters by `str_unquote`'s and
`class_listed`'s own buffers of 256, at 599 by the possible opponents' (`pool_fill`), and the filters' grammar kept 48
terms of 47 letters (`VLM_PTC`'s last 13 classes were lost).

**Now**: the seasons, the starting vehicles and the seasons' keys are lists grown on the heap (`LIST_ROOM`), kept from
one scan to the next with the rFm's slot (`rfm_clear`); the seasons' states of the menu (`season_state`) follow them.
Nothing is added to the Vita's `.bss` (the table of states became a list). The career file is read in lines of 767
bytes, CR and LF counted, as the game reads it, a cut's empty line among the career's keys ending the reading as in
the game (14 December 2026: before, the port counted the characters before the line's end, and read on after a line of
745 or 746 letters' filter); `str_unquote` and `class_listed` work on the text in place, the possible opponents'
filter has the career's filter's size, and the filters' grammar (`rfm_filter_match`) walks the text itself: every term,
every word, of any length.

**Verified** (`wt` test roots, the PC build; the game's installation only read):
- `VLM_PTC.cch` read and written again by the port (test word `cchsave`): identical to the byte (2,488 bytes;
  `SinglePlayerFilter` 743 letters, `MultiPlayerFilter` the same); on `main` both were cut to 254 letters and the file
  shrank to 1,510 bytes.
- The same file with a filter of 1,143 letters: the port keeps its first 747 letters, as the game.
- The same file with filters of 744, 745, 746, 747 and 760 letters, read and written again (14 December 2026): 744,
  747 and 760 as before (the filter whole, or its first 747 letters, the rest of the file read: 2,489 to 2,492
  bytes); 745 and 746 now as the game, nothing after the filter read (1,325 and 1,326 bytes, the owned vehicles and
  the seasons gone); before, the port read those two files whole (2,490 and 2,491 bytes).
- A test rFm of 30 seasons, five numeric keys each, and ten `StartingVehicle` lines whose ninth and tenth name cars the
  first eight do not: the championship of its 27th season created and both of its races run (test word `champtest`
  `season=Hammer_27`), the ninth and tenth cars given to the new career; on `main` the 27th season is not in the list
  ("season not found or not pickable") and the career owns the first car only.

## The career's AI realism and strengths at its loading

A career file (`.cch`) keeps the AI realism and the single and multiplayer AI strengths of the player file, but the
port did not give them back to the player file when it loaded the career.

**What the game does** (read in the executable, `spec_reglages` §4 "Application", point 6, `spec_carriere` §3.3): its
reset before the reading of a career sets `AIRealism` and both strengths to −1 (`sub_4738D0`); after the reading, the
loading of the mod puts `AIRealism`, when it is 0 or more, into the player file's `AI Realism`, and each strength, when
it is above 0, into `QUICK AI Driver Strength` (single player) and `MULTI AI Driver Strength`, each kept within its
option's bounds (`sub_4654D0`, `sub_436110`, `sub_457C50`). Each save of the career copies them back from the player
file (`sub_4599B0`). A key the file lacks keeps −1 and the player file's value stays.

**What the port did**: it read and wrote the three values, but kept the player file's own at the loading: the next save
wrote the player file's values over the career's.

**Now**: the reading starts from −1, as the game's reset (`career_open`); after a career read from its file, `open_mod`
gives its values to the three options as the game does (`career_ai_to_settings`, through `settings_slider_snap`, which
keeps them within the options' ranges). A new career holds −1, as in the game, and gives nothing.

**Verified** (test root `root_e4`, the PC build; the profile's AI realism 0.25, strengths 95): a GT mod's
career files read and written again by the port (test word `cchsave`) against the files rFactor 1 wrote from the same
inputs (14 December 2026):
- filters of 744 and 747 letters, AI realism 0.75 and single player strength 77 in the file: the port's file identical
  to rFactor's to the byte (2,478 and 2,481 bytes), the player file's `AI Realism` 0.75 and `QUICK AI Driver Strength`
  77 as rFactor's; on `main` the port wrote 0.25 and 95 into the career.
- a filter of 746 letters (nothing after it read, the three keys lost): the player file keeps 0.25 and 95, as rFactor.
- the smoke (`tools/smoke.py`, `OWChallenge06`) differs from `main` from step 8,580 (8,400 in the rain): its profile's
  career holds `AIRealism=0.2483` (a slider's pixel written by an older session) and its player file 0.25; the port
  now races with the career's 0.2483, as the game. The same frozen profile with that one value set to 0.2500 gives
  `main`'s simulation lines byte for byte, dry and in the rain.

## The opponents' filters checked at the career's loading

An empty opponents' filter in a career file, or a player file's filter that takes none of the series' cars, made the
port's sessions without opponents; the game puts every class of the series there.

**What the game does** (read in the executable, `spec_reglages` §4 "Application", point 6, `spec_carriere` §3.3): a new
career given a starting vehicle has every class of the rFm's cars as both its filters (single and multiplayer), empty
ones without one (`sub_474BE0`). At each loading of the mod, the career's single player filter, when not empty, is
copied into the player file's `PRACT`, `QUICK` and `GPRIX Allowed Vehicles`, its multiplayer filter into `MULTI`; then
each of the seven modes' filters (`CURNT` to `RPLAY`) that takes no car of the rFm (an empty one takes none) becomes
the list of the rFm's classes, a "|" before each (`sub_4654D0`, `sub_47C580`, `sub_47C090`). Each save of the career
copies `GPRIX` and `MULTI` back into it (`sub_4599B0`).

**What the port did**: a new career had every class as its single player filter whatever its starting vehicles, and
the player file's `MULTI` as its multiplayer one; at the loading, an empty single player filter of the career gave the
player file's `PRACT` unchecked, and no other filter was checked: an empty filter stayed empty (no opponent), and the
empty filter was written back to the career.

**Now**: `career_filters_loaded` does the game's copies and checks after each loading (`open_mod`): the port's single
player filter (`g_sp_filter`, mirrored in `CURNT`, `PRACT`, `QUICK` and `GPRIX`), `MULTI`, `CHAMP` and `RPLAY`, each
replaced by every class (`classes_all`) when it takes no car (`filter_count`); the career takes the single player and
`MULTI` filters at once, as the game's next save would. A new career is given every class only with a starting
vehicle. The championship's filter without a season's or the rFm's `Vehicle Filter` reads `CHAMP Allowed Vehicles`
whole from the player file (`season_vehicle_filter`), as every class of a series is longer than a setting's text.
Not followed: the game copies the player file's `GPRIX` back into the career at each save, so the menus' changes of the
opponents (the ticks, Auto-change Opponent List) last into the career; the port's career keeps the filter of its
loading. The list of the classes is in the port's order (`classes_all`: the cars' order, then each car's `Classes`),
not the game's (its table of classes sorted by a key it takes from each car, not established): the same classes.

**Verified** (test root `root_e4`, the PC build; the profile's filters those of another series, taking no GT car;
14 December 2026), the GT mod's career files read and written again by the port (test word `cchsave`) against
the files rFactor 1 wrote from the same inputs:
- filters of 744 and 747 letters: the career files identical to the byte; the player file's `CURNT` to `GPRIX` the
  career's filter, `CHAMP`, `MULTI` and `RPLAY` the 38 classes, as rFactor's (in the port's order); on `main` those
  three kept the other series' filter.
- a filter of 746 letters (nothing after it read: an empty multiplayer filter), a career whose multiplayer filter is
  empty, one whose single player filter is empty: the empty filter becomes the 38 classes in the career file and the
  player file, as rFactor's (the files of the same size, only that line's order of the classes differing); on `main`
  the career kept an empty filter and the player file the other series'.

## The AI's plugin point (a port tool)

*Written by Martino Cesaratto (hotak92), who offered it with the AI on the player's physics in [discussion #10](https://github.com/retromodding90/Open-rFactor/discussions/10); part of the engine since 0.8.2.*

**This is not a feature of the game.** rFactor 1 has its own plugins, 32-bit, which the 64-bit port does not load. The port can hand what its AI cars are to a library the player names in his profile (`External AI Plugin`, in the player file): each session's cars, and the state of a car after each step of its physics while it runs on the player's full model (`~AI Player Physics`, docs/AI_PLAYER_PHYSICS.md). It may also be given the track and each car's merged data (`AI_PLUGIN_CAP_DATA`) and give a car's controls back before each step (`AI_PLUGIN_CAP_CONTROL`); a plugin that gives nothing leaves the AI the port's own, and the race is then the same with or without it. The interface (version 2: the structures, the rule of the sizes, the capabilities), the checks at the load, the lines of the log and the example plugin (`tools/aiplugin`) are in `docs/AI_PLUGIN.md` (`game/ai_plugin_abi.h`, `game/ai_plugin.c`). A library is code the game runs: only a whole path the profile's own files on the disk name is loaded, online only on the machine that drives the AI (the host, the dedicated server: "Multiplayer: the AI the server chooses") and never on a client, never one in `Mods` or the port's cache, never on the Vita (`ai_plugin.c` `library_allowed`; docs/AI_PLUGIN.md, "Where a plugin comes from").

**The physics' step hook, and AI Player Physics.** The steps a plugin receives are the steps of 1/360 s of the AI cars on the player's full model, the port choice `~AI Player Physics` (docs/AI_PLAYER_PHYSICS.md): without it (online, the server's at 0), a plugin that asks for them is told the sessions and their cars only, and the log says so in one line a session (`no steps`). With it, the plugin point sets the physics' own step hook for the session (`phys_set_step_hook`, `PhysStepHook` in `physics.h`) and clears it at the session's end and when the plugin fails; the physics stays generic. The hook names a car by its model's id (`phys_full_id`), which the plugin point finds in a small table filled as each car is told to the plugin (no search at a step), and gives the car's physics clock. Before the car's first step since it was told, that clock is noted as its zero (and at every step the controls are handed back as they are); after each step, the snapshot's number and rate come from the clock alone, nothing counted: h the clock's advance over the step, `physics_hz` the whole number nearest 1 / h (360), `step` = (clock - zero) / h to the nearest whole, `physics_time` = `step` / `physics_hz`. A parked car takes no step: its count and its physics time wait. `session_time`, the session's clock shared by all the cars, is the clock of the AI's pass the step runs in (`ai_plugin_tick`, from `ai_tick`) plus the car's steps of that call so far, (clock - the call's start) / h to the nearest whole, over `physics_hz`. The snapshot is read by the functions of the physics that write nothing: never by `phys_wheels`, which on that model takes the model into the car; `phys_steer_angles` gives the road wheels' angles. A library goes through `plat_lib_open`, `plat_lib_symbol` and `plat_lib_close` (`plat.h`, PC manual §6.3).

**Checked** (13 December 2026; `rfpc` built by the PC's build with zig cc 0.16.0 for x86_64 Windows, 0 warnings, run under Wine 9.0 on a Linux host, `--Headless`, 20,000 frames; `tools/smoke.py`'s words at Brianza_JR with 3 AI cars of the rTrainer, a frozen profile): with `~AI Player Physics` off, the same 1,328 `sim` lines as `main` (`31e16e2db904`) with no plugin and with the example plugin named, at 0, 2 and 8 workers, and in the rain (`wsteps=0.88 wseed=7`, `51402097af4d`); the example told the five sessions and the three cars of each, no snapshot, and the log's `no steps` line once a session. With the choice on (`aiphysics=1`), the same `sim` lines with and without the example (`7741e7fb8f25` at 0, 2 and 8 workers; `bb874083793b` in the rain), the AI Player Physics branch's own; in the race, each of the three cars received 119,142 snapshots, one per step of its physics: `step` 1 to 119,142 in order, none missing and none twice, `physics_time` each one's `step` / 360 exactly (1/360 s to 330.95 s), `dt` the float of 1/360 s and `physics_hz` 360 at every one, `session_time` strictly increasing and the same for the three cars at each pass, the same CSV at 0, 2 and 8 workers. A library that cannot be opened, a library that is not a plugin and a plugin whose snapshot structure is not the engine's size: one line, and the same `sim` lines as without a plugin, the choice off and on; a plugin that refuses its 1,000th snapshot: one line, the hook cleared mid-race, the same `sim` lines. The physics bench: its 32 outputs identical to `main`'s in both precisions.

## Large scenes: regions, shared meshes, scaled instances and height grids (port choices)

(15 December 2026; `track_stream.c`, `track_hgt.c`, `track_scn.c` `scn_mesh_line`, `scn_scene_line`, `track.c`
`load_mesh`, `track_gdb.c` `ground_load`, `port.h`.) A very large scene
(nothing of it is in this repository, nor any track's name in the code) is 2,860 squares of 768 m,
a terrain of one height every 3 m, 4.6 million placed models of 732 kinds (91 % of the placements scaled), and the
source's files take 7.05 GB. Written the rFactor way, every placement baked into GMT files and the terrain a GMT, the
scene would take about 70 GB (the objects 59 GB, the terrain 12.4 GB compressed) and could not load in one piece. The
bound set: the whole scene converted in **10 GB at most** on the disk. The choices below are generic: any scene
may use them, and a scene that does not is read as before (the last one, `~Merge LOD Lots`, joins any scene's lots of
meshes with a LOD range for the drawing, what is drawn unchanged).

**What the game does**: it reads its whole SCN at the track's load; each `MeshFile` line is a mesh read from its file, a
file named by several instances read again for each; `Pos` / `Orient` give an instance's pose, with no scale; the ground
(HAT) is built from every `HATTarget` triangle; the keys it does not know are ignored ("7. Runtime conventions": unknown
keys ignored). A scene using the keys below therefore still loads in rFactor, which shows what it understands (the
models at scale 1, no height grids, no regions).

### The choices

| What | Choice | Vita | PC | Where |
|---|---|---|---|---|
| `Scale=` on an instance's line: the instance's pose scaled along the model's own axes | `~Instance Scale` | 1 | 1 | `track_scn.c` `scn_scale_line`, `scn_instance_line`, `mesh_move` |
| A GMT file named by several `MeshFile` lines read and parsed once at the load | `~Shared Mesh Files` | 1 | 1 | `track.c` `load_mesh`, `track_stream.c` |
| `HeightFile=` lines: a grid of 16-bit heights made into triangles at the load | `~Height Grids` | 1 | 1 | `track_hgt.c`, `track_scn.c` `scn_mesh_key` |
| `DepthPush=(k)` on a `MeshFile` or `HeightFile` line: its materials' depth taken (1 + k) times farther in a perspective view | `~Depth Push` | 1 | 1 | `track_scn.c` `scn_depth_push`, `shaders.c` `prog_frame`, `track_draw.c` `material_states` |
| `SkyFogDistance=(d)` of the scene: the dynamic and light skies' veil by the scene's fog taken at d metres, not at the dome's distance | `~Sky Fog Distance` | 1 | 1 | `track_scn.c`, `track_sky.c` (`g_dyn_dome_dist`) |
| `StreamRegion=` lines: the scene's regions loaded around the layout's path | `~Stream Regions`, `~Stream Margin` | 0, 0 | 1, 800 | `track_stream.c` |
| The draw order's lots put in cells of the ground at the load, each view testing a cell before its lots | `~Draw Cells` | 0 | 1 | `track_cells.c`, `track_draw.c` `walk_next` |
| The lots of meshes with a LOD range that share a cell, a range, a material and VisGroups joined into one at the load, each mesh still drawn by its own LOD | `~Merge LOD Lots` | 0 | 1 | `track_build.c` `merge_lod_lots`, `track_draw.c` `members_reach`, `lot_ranges` |
| `DriveRegion=` lines: regions of plain ground whose collision is built around the cars during the session | `~Drive Regions`, `~Drive Regions Ahead` | 0, 500 | 1, 500 | `track_drive.c`, `track_ground.c` `ground_find` |
| `ViewRegion=` lines: regions of plain scenery read, made and drawn around the camera during the session | `~View Regions`, `~View Regions Ahead` | 0, 0 | 1, 400 | `track_view.c`, `track_draw.c` `draw_view_classes` |
| The static buffers of a loaded scene written once to a file of the port's cache and filled from it after a lost device, the graphics' copies let go of | `~Scene Cache` | 0 | 8 | `track_cache.c` |
| The ground built on several threads when the port's cache has none (the same ground to the byte) | `~Ground Build Workers` | 0 | -1 | `hat.c` `hat_pieces`, `track_gdb.c` `ground_load` |

**`Scale=(s)` or `Scale=(sx,sy,sz)`**, on an instance's own line beside `Pos` and `Orient`, and like them after the
block's `MeshFile` lines (a `MeshFile` line puts the instance back at its GMT's own pivot, the game's rule, so a pose
given before it is undone): the model is scaled along its own axes before its turn. The pose's three rows are multiplied
by the factors (row vectors, as the game), so the vertices, the pivot and the sphere follow (the sphere's radius times
the largest factor); the normals are moved by the inverse transpose (each component divided by its factor before the
turn) and made unit again, the bump vectors made unit again. The ground's cache key hashes the pose: a scale changes the
key. A factor of 0 or less, or a line the choice is off for, leaves the scale at 1.

**Shared mesh files.** Before the meshes load, the lines are counted by file; a file named by two lines or more is
read and parsed at its first line and kept; each line takes a copy of that parse (`gmt_copy`), moved to its own pose
and adopted as before; the parse is freed after its last line. A parse kept for the game's geometry (collision,
ground, trigger: the mesh's triangle list kept, `gmt_need_geometry`) and one for drawing only are two entries. The
meshes adopted are the same as one parse a line (checked below), so the drawing, the shadows, the collision and the
ground are the same code. This is instancing at the load: on the disk a model is stored once and each placement is an
instance; in memory and on the GPU each copy is a mesh of the scene as any instance's. A mesh with a LOD range keeps
its own batches (its LOD is its own; small batches merge only without one), so the drawing's cost on the processor
grows with the placements in view (measured below). A drawing by GPU instances (one buffer of poses a model and LOD)
would be a change of both renderers; a converter may also merge a cell's distant placements into one mesh.

**Height grids.** `HeightFile=<name>.hgt`, a line of an instance block read like a `MeshFile` line (the same keys:
`CollTarget`, `HATTarget`, `LODIn`, `LODOut`, `ShadowReceiver`...). The file (little-endian; inside a MAS it is
compressed by the MAS's own zlib members):

| Offset | Field |
|---|---|
| 0 | `"HGT1"` |
| 4 | columns, rows (32 bits each; 2 to 4,097, columns × rows at most 4,194,304) |
| 12 | x0, z0: the first height's place; dx, dz: the step along the columns and along the rows (metres, either sign) |
| 28 | y0, dy: a height is y0 + q × dy, q the 16-bit value |
| 36 | u0, v0, du, dv: the first height's uv (set 0) and the steps along the columns and the rows |
| 52 | flags (32 bits): bit 0, one alpha byte a height follows the heights (the vertices' alpha); bit 1, uv sets 1 to 3 of their own follow; bit 2, the skirts' depths follow |
| 56 | the GMT file whose first material and header flags (lit by the omni lights...) the grid takes (64 bytes, NUL-ended), read through the scene's window |
| 120 | the heights, rows × columns × 16 bits, row by row; then the alpha bytes when bit 0 is set; then, when bit 1 is set, uv sets 1, 2 and 3: each its u0, v0, du, dv (48 bytes); then, when bit 2 is set, a skirt depth a border cell (16 bits, centimetres; 0 none): the first row's columns − 1 cells, the last row's, the first column's rows − 1 cells, the last column's |

Each cell is two triangles cut along its diagonal from (c, r) to (c + 1, r + 1), front faces up; a primitive takes at
most 128 × 128 cells (16,641 vertices, under the GMT's 65,535); the normals come from the heights (central differences,
one-sided at the edges); uv set 0 is the header's, sets 1 to 3 their own when bit 1 is set (a detail map tiled across
the grid: a material's stage n reads set n), else the header's too; the vertex colour white, its alpha the alpha byte
(255 without). The triangles are game geometry as a GMT's: the same ground (HAT), collision and drawing
(`req_mesh_parse` gives the load, the ground and the water map a grid's mesh where a GMT's would be). A file the reader
refuses (another magic, a size out of bounds, fewer bytes than its header says, no material) is a mesh not read, as a
GMT not read. The file fuzzer reads the grids too (`tools/filefuzz`, "a height grid"), and its scene target the three
keys. A square's 257 × 257 heights (four grids of 129 × 129, a quarter each, so that the near and the far terrain change
at the same distances as four GMT meshes would) take 134 KB, 16.3 KB in a MAS (measured on twelve squares of the
island), against 4.3 MB for the same terrain as compressed GMT files (15.6 MB raw).

**Skirts** (bit 2 of the flags, 18 December 2026). A terrain drawn as grids of several steps (a near grid of 3 m beside a
farther one of 12 m, a grid beside a mesh that follows the ground's own heights in its place) meets them in
T-junctions: along their common line each edge is straight between its own vertices, the fine one follows the ground
between the coarse one's, and the two part; the slot between them shows the sky or what lies behind, a thin bright line
along the seam (measured on the converted island: 41,845 of the 44,312 seams of a 3 m and a 12 m grid open by more than
a centimetre, up to tens of metres at cliffs between the coarser steps). A grid whose file has bit 2 gets, under each
border cell of a depth, a wall of two triangles hung from the cell's edge down that depth (a skirt, the usual cure of
terrains drawn in levels of detail): its corners copies of the edge's two vertices (their normal, uv and colour, the
ground's own look) and the same lowered, its front out of the grid (`track_hgt.c` `hgt_skirt_prim`: a primitive a side,
after the grid's own). Seen from the lower side the slot is then the wall, the colour of the higher ground's edge; seen
from above it lies under the other surface. A wall is drawn only: the drawing's meshes have it (`hgt_mesh` with `skirts`
for a line that is no game geometry, `hgt_mesh_full_plain` for the view regions); the ground, the collision and the
drive regions never (`hgt_mesh` of a game line, `hgt_mesh_plain`, the ground's parse). It stays out of the grid's
sphere, of its triangles counted for the collision check and of its LOD box (`GmtPrim.skirt`, `lod_centre`), so a
grid changes its LOD at the same distances with or without skirts. The depths are the converter's: as deep as the
neighbour that can be drawn at once can be lower there, a little more where another surface meets the side. An
older port ignores the bit and the bytes after (the reader takes a file longer than its header says).

**Depth push** (`~Depth Push`, 18 December 2026). A very large scene draws its terrain and the roads laid on it as
separate meshes, the road a few centimetres over the ground or on it; seen from afar, the depth buffer's step (about
d² / (near × 2^24) with 24 bits: 2.4 cm at 200 m and 24 cm at 2 km for a camera whose near plane is 10 cm) grows past
that gap and the ground shows through the road in patches. The island's source game settles it in its terrain's own
vertex shader: it adds a constant to the clip-space depth of the terrain alone (no road, ground or building shader does),
which in a perspective view gives each terrain point the depth of a point a fixed fraction farther; the road then wins
at every distance, where it covers the ground. `DepthPush=(k)` on a `MeshFile` or `HeightFile` line (of the scene or of
a region's file) gives its materials that rule: drawn with the projection's constant depth term divided by 1 + k
(`shaders.c` `prog_frame`: in a perspective view the depth of a point at the distance d is A + B / d, B the
projection's [3][2]), each of their points has the depth of the point (1 + k) times farther on the same line of sight.
Its place on the screen, its light, its fog and its shadows are unchanged; only the depth test sees it farther. The
material is a scene material of its own (`TMat.depth_push`: the same GMT material drawn by a line without the key is
another), so its lots never join those of an unpushed one. The view's other passes over it (the headlights' beams, the
shadows' blots) draw it at its own depth, nearer than the pushed one: they still land where it shows. A parallel
projection (the sun's cascades) is never pushed, so the shadows it casts and receives are its own. A part buried in
the pushed ground less than k × d deep shows through it at the distance d, as in the source game: a small k (a few
thousandths) is enough for the depth buffer's step up to several kilometres. The key needs a program (the materials of
the basic program and the mods' shaders keep their own depth); rFactor ignores it, and `~Depth Push` 0 leaves it out.

**Sky fog distance** (`~Sky Fog Distance`, 18 December 2026). The dynamic sky and the light sky veil the dome with the
scene's fog as the game fogs it, at the dome's distance (its batches' far corner over the root of three); a scene whose
dome is small beside a scenery that reaches far (a converted island: a dome of 6.6 km, the sea out to a far plane of
25 km under a linear fog of 800 to 30,000 m) shows a band at the horizon, the dome's foot veiled at 16 % between the
far sea veiled at 83 % and the sky above. The island's source game hazes its picture by the depth after drawing it,
the sky's pixels at the far plane's haze. `SkyFogDistance=(d)` on a line of the scene, outside any block, takes the
veil at d metres instead (`track_sky.c`: the dome's distance given to `sky_params` and `sky_lite_params`): the far
plane's distance makes the horizon's haze of the scenery and of the sky one. The game's own sky pictures
(`~Dynamic Sky` 0 with `~Light Sky` 0) keep the game's fog of the dome's mesh. rFactor ignores the key, and
`~Sky Fog Distance` 0 leaves it out.

**Regions.** `StreamRegion=<name>.scn Box=(x0,z0,x1,z1)`, on a line outside any block, with `Within=(d)` and
`Beyond=(d)` optional: a region of the scene, an SCN file of its own read through the scene's window (from a MAS as any
file); a line without its box's four numbers is ignored. Which regions load: at the track's load, before the scene's
meshes, the layout's AIW is read for its path (every waypoint's `wp_pos`, the grid's, pits' and garages' places); a
region loads when its box comes within `Within` (default `~Stream Margin`) of a point of that path and not within
`Beyond` (default: none); a loaded region is read in place exactly as an `IncludeFile` (a region file missing is said
and left out; the load goes on). `Beyond` lets a scene give two versions of each region: the full one near the path and
a light one farther (the coarse terrain, the large objects). The log's `track regions:` line gives the regions declared,
loaded, left out, and the path's points.

- **When, on which thread**: everything at the track's load, on the loading thread, as any scene: nothing loads
  during a session, the GPU upload at the load's end as today. The choice of the regions depends on the files alone:
  the same scene whatever the workers, the window, the camera or the machine, for the simulation and the drawing.
- **The simulation**: the collision and the ground are the scene's, built once. Every car of a session runs on the
  layout's path, its run-offs, pits and grid; `~Stream Margin` (800 m on the PC) holds all of them with room. A car
  that leaves the loaded regions finds no ground, as beyond any rFactor track's edge: `CrashRecovery` puts it back
  (bit 1, its last sound pose; "Car replacements (the game's rule)" above), and the respawn below would put it on a road.
- **The Vita**: `~Stream Regions` 0 leaves the `StreamRegion` lines out (only the scene's own lines load): one square
  of the island's objects alone fills several tens of MiB of vertices. The three other choices stay on: they only make
  the files smaller and the loads shorter.

**Merged LOD lots** (`~Merge LOD Lots`). The game groups a scene's triangles by material into lots, one a mesh when the
mesh has a LOD range: its LOD is measured from its own centre, so its lot cannot be joined to another's. A scene of
many small placed models (a placement is an instance of its own) therefore has as many lots a frame to test, cull and
join, in the main view and in each of the sun's cascades. At the upload (`upload_batches`, after the small lots'
merge), the lots of meshes with a LOD range are grouped by the cell of their LOD centre, their range, their material
and their VisGroups, opaque and alpha-tested only (the depth test makes their order moot), with no lamp, map, omni
set, receiver, pit or group of their own; a group is closed at 65,535 vertices. Each group's lots are joined into its
first one, one group after the other (the heap holds one group's room at a time); each mesh's stretch stays a member
(`LotMember`: its LOD centre, its box, its first index and count). At the drawing (`visible_sides`, `members_reach`):
a joined lot whose members' centres all lie within their range is drawn whole, one whose members all lie outside it
not at all, one that straddles it has each member tested by its own centre as its mesh was, and its members wholly
outside the view's sides left out (`lot_ranges`, `LOT_SPLIT`). What is drawn is therefore the same triangles as
without the choice; only the number of lots changes. The Vita keeps it off: a group's join takes its room on the lots'
heap while its members still hold theirs, and its tracks were not measured with it.

The lots that each frame visits by themselves, the starting lights' (their lit or unlit map) and those animated by a
steward's lamp, are listed at the upload (`frame_lots_make`): the visits walked every lot of the scene before, once a
view, which a scene of tens of thousands of lots paid in every view and cascade.

### The draw cells

(16 December 2026; `track_cells.c`, `track_draw.c` `draw_range`, `walk_next`, `track_shadow_receive`, `track_project`,
`project_pieces`; port choice `~Draw Cells`: Vita 0, PC 1.) The game tests each lot of the scene in each view: its
LOD range, then the view's sides (`visible_sides`, spec_perf 3.2). A scene of tens of thousands of lots pays that test
in the main view, the mirror, each of the sun's cascades and each lamp's beam, for lots most of which are far away.
With the choice, the lots of the draw order are put at the load in loose cells of the ground: a lot goes to the cell
of its centre at the smallest level whose cells are as wide as its box (192 m, then 384 m, each level twice the one
below, 16 levels), and each cell keeps the box of its lots' boxes, the box of their LOD centres (a merged lot's: its
members') and the widest LOD range among them, each box widened by a little more than the tests' rounding. A view
tests each cell first as `visible_sides` tests a lot (the view's five sides; its LOD reach with a margin of 0.2 %, but
in a reflection mapper's view, which takes its lots whatever their LOD), and walks only the lots of the cells that
pass, in the draw order. A lot that its cell leaves out would have failed its own test (its box inside the cell's, its
LOD centre inside the cell's LOD box, its range inside the cell's), so the same lots are drawn in the same order; the
one change is that a run of lots of one buffer and one material, which an unseen lot of another material cut in two,
may now be one draw (the same triangles in the same order). A view's candidates are kept while the next view is the
same (the main view's classes, a cascade's walks). The Vita keeps the choice off: its tracks were not measured with
it.

The load writes `track cells: N lots of the draw order in C cells`, and after `merge_lod_lots` the lots that stay
apart by their first reason (`track lots apart`: without a LOD range, alone in their cell and material, alone by
their LOD range, blended or sky, lit by lamps, with a map of their own, in a group, shadow receivers): what a scene's
maker can change to have fewer lots a frame. The test word `cellcheck` tests in each view every lot its cells leave
out, as the walks test it, and writes every 2,000 views `track cells check: V views, L lots left out by their cells, S
of them seen by their own test`; S must stay 0.

**Proofs** (16 December 2026; the PC with an RTX 4090, a window of 1280 x 720, the same build with the choice on
and off; the frame lines are the test word `log`'s `perf drive` lines, one a 5 s block):

- a large test scene (23,266 lots of the draw order in 1,142 cells), a race of 8 cars over 2 laps watched by car 3's
  cameras (420 s): the frame 7.00 ms on average without the cells (the blocks from 4.94 to 10.38 ms), 2.04 ms with
  them (1.08 to 4.46 ms); the drawing on the processor 6.34 then 1.74 ms; the longest frame 127.8 then 12.2 ms, the
  median of the blocks' longest 12.4 then 5.0 ms; 866 then 745 track batches a frame (the runs of one material that
  an unseen lot cut now one) and 1,004 then 989 draws; the load 6.0 then 6.5 s, the largest working set 3,594 then
  3,612 MB;
- Brianza_JR, the same race with the cells (OWChallenge06, 643 lots in 53 cells): the frame 2.34 ms on average (the
  blocks from 1.24 to 7.96 ms), the median of the blocks' longest 5.0 ms, nine frames of 73 ms to 7.5 s, each spent
  before the frame's steps or in its swap, its drawing 1.7 to 2.4 ms (the `perf long` lines; the island's race has
  none);
- the test word `cellcheck`: 178,000 views of the island's race, 664,000 of a fixed view over Brianza_JR, 286,000 of
  one over Essington_Long: 0 lots left out by their cells and seen by their own test;
- those fixed views with the choice on and off, compared outside the pixels that move from one picture to the next of
  a run: Brianza_JR at most 17 pixels of 698,186 differ by more than 2 (the largest 3), Essington_Long none of 901,647
  (the largest 2).

### Memory and disk

The circuit of the island, 12 squares baked the rFactor way (no choice used): 392 MiB of GPU vertices, 3.4 GB for the
process, a load of 31 s (22.8 s of them the ground's build; 8.0 s with the ground read from its cache), 342 MB of MAS
files. The same squares with the choices: measured below ("Checked").

The island's budget (the source's sizes by kind, read from its banks; the converted sizes from the twelve squares,
times 2,860 / 12 where it is per square):

| Item | Source | Converted | How |
|---|---|---|---|
| Terrain (3 m squares, 24 m areas, 264 m island) | 2.27 GB | 0.07 GB | height grids in zlib members |
| Colour and shadow maps | 1.86 + 1.88 GB | 1.70 GB | one DXT1 map a square, the source's size (colour times shadow, brought to the area's light), zlib (85 %) |
| Models' library (meshes, maps) | 0.06 GB | 0.08 GB | one GMT a model and level of detail, its maps as the source's DXT |
| Placements (4.6 million) | 0.17 GB | 0.13 GB | instance lines (`Pos`, `Orient`, `Scale`, `MeshFile`) in each region's SCN, 28 bytes a placement in a MAS (measured, "Checked") |
| Unique objects (bridges, buildings) | 0.24 GB | 0.35 GB | GMT, zlib |
| Grass | 0.23 GB | 0.25 GB at most | not converted yet |
| Roads' surfaces | (in the squares) | 0.30 GB | one GMT a square, zlib |
| Collision | 0.25 GB | 0 | the meshes' own triangles (`CollTarget`, `HATTarget`); the ground built at the load |
| Traffic network | 0.02 GB | 0.02 GB | the decoded network, an INI beside the track |
| Backdrop, ocean, the rest | 0.06 GB | 0.10 GB | |
| **Total** | **7.05 GB** | **under 3.5 GB** | |

### Checked

The island's circuit (12 squares, 12,976 placements of 724 model files, the same layout written both ways by the
converter: baked, and with the large scenes' choices), on the PC, 7 AI cars:

- **Disk**: 342 MB of MAS files baked, 59 MB with the choices. The squares and their objects: 295 MB baked against
  19.1 MB (the squares' 11.0 MB: maps 7.0, roads 2.0, their own objects 0.7, far terrain 0.6, the regions' SCN 0.36,
  the grids 0.20; the models 8.1 MB), 15.4 times smaller. A placement takes 28 bytes in a MAS.
- **Load** (the ground read from its cache): 8.0 s baked (the reading 3.5 s, of it 3.3 s inflating), 2.3 s with the
  choices (the reading 0.33 s; 535 model files parsed once for 31,427 lines). The ground's first build: 21 s (22.8 s
  baked). `~Shared Mesh Files` off, the same load reads 1.5 s longer (3.6 s against 2.1 s, with the ground built).
- **The same scene, shared or not**: `~Shared Mesh Files` on and off, a run of the smoke's words on that layout gives
  the same 2,656 simulation lines byte for byte and the same figures (32,011 meshes, 34,565 batches, 391,762 KiB of
  vertices, collision 4,585,738 triangles, ground 3,875,087).
- **Memory**: the same as baked: 390 MiB of GPU vertices (392 baked), 3.38 GB for the process after the load (3.37),
  a peak working set of 2.64 to 2.74 GB (2.68); the lots' peak during the load 569 MiB (483: the copies wait for the
  upload).
- **Simulation**: a race of two laps, the same winner in 5:43.69 (5:43.45 baked); the grids have no skirts (the baked
  meshes' 49,000 triangles of skirts are not in the ground).
- **Drawing, the cost**: each placement's meshes keep their batches (34,565 against 14,047). Seen from 1,250 m above
  the circuit: 13,170 batches a frame against 3,644, the processor's drawing 4.2 ms against 3.0 ms (the graphics card
  1.4 ms both); in the race's TV cameras: 4.5 to 5.1 ms against 2.4 to 2.7 ms, of which the sun's cascades 3.1 ms
  against 1.6 ms. Taken back by `~Merge LOD Lots` and the frame's own lists (above), measured on the race of two
  laps, the same TV cameras, means of the 84 periodic lines: the processor's drawing 5.27 ms with the choices alone,
  3.59 ms with the lots merged (30,307 lots of meshes with a LOD range made 5,647; 691 batches a frame against 2,344),
  **3.05 ms** with the frame's lists as well, against 3.09 ms baked; the sun's cascades 3.91, 2.42, then 2.22 ms
  against 2.17 ms; Vulkan's recording 5.55, 3.89, then 3.28 ms against 3.36 ms; the graphics card 1.72 to 1.15 ms. A
  merged lot switched by its own centre (the members' LOD not kept, tried) saved only 0.1 ms more: the members keep
  their LOD.
- **Choices off**: the smoke on Brianza_JR gives `main`'s simulation lines, choices on and off, at 0 and 2 workers.

### Regions while driving

(16 December 2026; `track_drive.c`, `track_regions.c`, `track_ground.c` `ground_find`, `track_collide`,
`feelers_query`, `track_feelers_game`, `hat.c` `hat_hint_kept`, `hat_query_cells`, `race.c` `drive_regions_step`,
`main_drive.c`.) The collision part of the design below; its drawing part is the regions seen while driving (next
section).

**The line.** `DriveRegion=<file>.scn Box=(x0, z0, x1, z1) [Within=(w)] [Beyond=(b)] [Reach=(r)]`, a line of the scene
the game does not know (ignored by rFactor and by the port with `~Drive Regions` off). The box passes the layout path's
rule of `StreamRegion` (`Within`, `Beyond`; neither: no limit); a region kept is not loaded at the load: its file is
read when the region is built (below). Its file holds instances of `HeightFile` and `MeshFile` lines (with
`CollTarget`, `HATTarget`; `Render`, `LODIn`, `LODOut` and the other keys of a mesh's line are read and left: a region
is collision only), each instance at the pose its own lines give (`Pos`, `Orient`, and `Scale` with `~Instance Scale`,
as the scene reads them: `instance_pose`; a GMT's own pose undone first, `mesh_pose_move`); `Moveable=True`,
`VisGroups` or an instance inside another refuses the region (the log names the first refused and why).
`Reach=` (300 m without it): how near a car makes the region part of the ground.

**The set of a step.** At the start of each step (`race.c` `drive_regions_step`, before `race_update`), every car's
place (the player's, `phys_pose`; every car the AI moves, `ai_places`: its cars, the player's under the AI, the safety
car) gives the regions within their reach of one of them, in the order of their lines: the set every query of the step
sees. A region of the set not built yet is built before the step goes on: the step asks it first of the builder and
waits. So the queries' answers are a function of the cars' places alone, never of what was built ahead or when: the
same at 0 or 2 workers, with or without the builder ahead, on any machine. A query between steps (the drawing's thread,
the cameras) reads the set of the last step.

**The queries.** The game's ground (`ground_find`, behind `track_height`, `track_surface`, `track_ground`): without a
region in the set, `hat_query` on the scene's ground exactly as before. With some, the triangle hint first in whichever
ground holds it, kept as `hat_query` keeps it; else the scene's cells, then each region's in the set's order, each going
on from the nearest surface found so far (a tie keeps the first). A region's triangles are numbered after the scene's
(the scene's `count`, then a band of `(INT_MAX - count) / regions` numbers each), so a hint names one ground. The walls
and the feelers (`track_collide`, `feelers_query`, `track_feelers_game`): the scene's grids, then each region's walls and
ground grids. A region's fixed collision instances (an instance whose first mesh is `CollTarget`, as the scene's) take
places in the game's order after the scene's own (`ScnInst` count, then a band per region), and their cells in the
scene's search grid (`sg_inst_cells`), which the regions do not change. A region's triangles are sorted as the load sorts
a mesh's (`tri_append_one`): a `HATTarget` mesh's to its ground, a `CollTarget` mesh's ground faces to its ground grid
and its steep ones to its walls.

**The builder.** A thread of its own (`plat.h` threads; the steps' floating-point state taken at the start) builds one
region at a time from its queue (`track_regions.c` `region_queue_put`, shared with the seen regions, as are the view of
the window, the walk of a region's file `region_walk` and the cells). At the load, while the scene's window is open, it
gets its own view of the window:
the window's folders, and its archives in their order opened again for it alone (`mas_index_open`). A region's build
reads its file and each file it names through that view (the window's folders first, then its archives in their
order, as `mas_search_where`; `mas_index_extract_plain`: blocks of `malloc`, no counter of the load's), each file once
for all the instances that name it; makes each height grid into triangles (`hgt_mesh_plain`; its material file's
first material gives its terrain block, looked up once) and each GMT (`gmt_parse_plain`: the parse of `gmt.c` with its
arrays from `malloc` alone and the mesh's own triangle list always read; each material's terrain block), puts it at its
instance's pose (`mesh_move`), takes its triangles in the order the load takes them (the mesh's own list, else its
primitives'); then its ground (`hat_build`, the scene's planes choice, dry and sink tables) and its two grids
(`grid_cells`). Every
`DRIVE_AHEAD_STEPS` (30) steps, the regions within `~Drive Regions Ahead` metres more than their reach of a car are
queued behind any a step waits for; a built region farther than twice that from every car leaves the set's candidates
and is freed between two frames (`track_drive_frame`, after the steps' wait, when nothing reads the ground), as are the
sets replaced. A region asked again before its freeing is kept. `~Drive Regions Ahead` is 500 m on the PC since the
regions are drawn (1,500 m before: with the island's v1.3, regions of 80 MB each, that distance held 5 GB; below).

**What it does not do yet.** The water map (puddles) and the track's survey see the scene's ground only; a driving
region is never drawn itself (a scene draws the same files with `ViewRegion` lines: next section). A region's ground is
built alone: the game builds the
scene's ground in one piece, joining the corners that meet and raising or lowering each corner by up to 2.5 cm from the
triangles around it, whatever mesh they belong to (`hat.c` `node_smooth`), so where a region touches another or the
scene's ground, a corner is not smoothed by the other side's triangles as it is when the same grids are loaded at the
load (below): up to 2.5 cm of difference at a seam. Joining them would build a region with its neighbours' triangles
along its edges, so that a region's ground would depend on which neighbours are built: the same ground on every machine
then needs every neighbour of the set built too (9 regions for 1); not done.

**The log's lines.** "track regions while driving: N regions; the builder searches F folders and A archives" at the
load; then at most every 10 s when something changed, and at the track's end: the regions built (their meshes, their
time, the longest, those built with nothing), how often and how long the steps waited, the regions freed, the memory
they hold, the set's size; the first region refused, once, and why.

**Test word `roam`** (`main_drive_tests.c`): once the race is green, the player's car is put on the first point of
`roam.txt` (the port's folder: one point a line, `x z [km/h]`) and driven along the points by a pursuit 12 m and 0.7 s
ahead, at the points' speed and what the route's turns allow, the game's automatic box shifting (`Shift Mode` 3 for the
run); a car that went less than 3 m in 3 s backs up 4 s; every second a line gives the place and the height of the car
over the ground under it (`no ground`: none). With `steps=1` the commands are the same at every run.

**Proofs** (16 December 2026; a large test scene, its 2,860 squares of far ground, 24 m height grids, as `DriveRegion`
lines, 2,836 kept by `Beyond`; `roam` over a route of 12.2 km from the circuit's roads to the town, up a hill's road to
64 m and 1.5 km across the slopes: 13.0 km driven in 717 s, 613 of its 717 lines more than 800 m from the path):

- the car's origin 0.06 to 0.88 m over the ground all along, never without ground;
- the same `sim` lines byte for byte (731 lines, to step 43,860) at 2 workers with the builder 1,500 m ahead, at 0
  workers with `~Drive Regions Ahead` 0 (built at need only), and with every region in every step's set (a copy with
  `Reach=(100000)`: the whole far ground built at the first steps, 6.2 GB);
- the builder ahead: 90 regions built (1.16 s, the longest 16 ms), the steps waited at the session's second step only
  (the 3 regions around the car standing on its grid, 66 ms), 22 freed, at most 148 MB held, the set 3 to 7 regions;
  built at need only: 20 built, 20 waits of 16 ms at most;
- the load 5.7 to 7.6 s and the largest working set 3.6 GB, against 6.2 s and 3.8 GB with the same far ground within
  6 km of the path loaded at the load as `StreamRegion` lines (43 s the first time, its cache made);
- that last copy, the scene's ground built in one piece, gives other `sim` lines from step 14,460, where the car, 1.1 km
  from the path, has just crossed the seam of two squares, whose corners that build smooths with both squares'
  triangles (above): the car 9 cm higher there.

With the GMTs (the same day; the island's v1.3: each square's region its 3 m ground, its road and the solid parts of
its placed models at their poses, 4.52 million instances in 2,860 regions, 130.6 MB of SCN in an archive of their own;
the same route):

- the same `sim` lines byte for byte at 2 workers with the builder 1,500 m ahead and at 0 workers built at need only
  (934 lines, to step 56,040); the v1.2 island on this build gives the lines of the build before (731 lines, identical
  byte for byte);
- the car stops 2.0 km before the route's end against a building's wall the scene did not draw then: what the regions
  add to the collision was not drawn (the regions seen while driving, next section, draw it since);
- built ahead: 87 regions in 124.7 s (1.4 s each, the longest 3.2 s), the steps waited 3 times (the regions around the
  car on its grid, 4.6 s at the second step), 5.2 GB held at the end, the largest working set 8.2 GB: the 1,500 m of
  `~Drive Regions Ahead` hold too many regions of that weight (80 MB each); built at need only: 17 built, 17 waits of
  2.4 s at most, the largest working set 4.1 GB.

The rest of the design, for a later step: a region's content restricted to plain scenery (instances with `MeshFile` or `HeightFile`, `Pos`, `Orient`,
`Scale`, `CollTarget`, `HATTarget`, `LODIn`, `LODOut`, `ShadowCaster`; no trigger, pit, light, sky, group, water,
moveable or animated map, refused at its read and said); each region its own batches (own buffers, as the Dyn
batches), its own collision grid and its own ground, built from the region alone; the boxes tile the plane, a point on
a border belongs to the lower x and z. **The simulation's set**: the regions within 300 m of each car at the start of
a step (every car, remote ones too in a network session); a query at a point consults the scene's own geometry and the
region of the set that holds the point, never a region outside the set: a spark or a part far from every car finds the
scene's own geometry only, whatever is loaded for drawing. **The drawing's set**: the simulation's plus the regions
within the view's distance of the camera (drawing only). **Threads**: a worker (`jobs.h`) reads, parses and builds a
region (meshes, grids, ground); the main thread uploads its buffers at a frame's start (a budget a frame) and frees the
regions out of both sets for 10 s; before a step, every region of the simulation's set is built, the step waiting for
the worker when one is not (300 m is 3.6 s at 300 km/h, a square builds in about 1 s). The results are then the same
whatever the workers, the window or the camera. What it changes: the batches are indexed once today (the draw order,
the chunks, the pieces, the receivers' ranges, the beams' lists), the sun's casters list, the water map and the
ground's cache are made for a scene built once: about 1,500 lines more.

### Regions seen while driving

(16 December 2026; `track_view.c`, `track_regions.c`, `track_draw.c` `draw_classes`, `draw_view_classes`,
`track_sun.c`, `track_stream.c` `load_region_note`, `track_build.c` `batch_key`, `track_groups.c` `lot_off`,
`main_drive.c`.) The drawing's half of the design: a scene too large to load whole draws its detail around the camera,
wherever the camera goes, so that a car that leaves the path drives through the scenery the regions while driving give
it to collide with. Port choice `~View Regions` (PC 1, Vita 0), read when a track loads; never read by the simulation.

**The line.** `ViewRegion=<file>.scn Box=(x0, z0, x1, z1) [Within=(w)] [Beyond=(b)] [Reach=(r)] [Hides=(a.scn,...)]`,
a line the game does not know (ignored by rFactor and by the port with the choice off). The box passes the layout
path's rule of `StreamRegion` (`Within`, `Beyond`); a region kept is not loaded at the load: it is read, made and drawn
while the camera is within `Reach` metres of its box (800 m without the key). Its file holds instances of `MeshFile` and
`HeightFile` lines with their pose (`Pos`, `Orient`, `Scale` with `~Instance Scale`, as the regions while driving read
them: `region_walk`), drawn as the scene draws them: a line with `Visible=False`, `Render=False` or `ShadowObject`, or
after its instance's own `Render` line other than `TRUE`, is passed over; `LODIn` and `LODOut` as the scene's (none:
from 0, to no end); a block that is not an instance (a light) is passed over (a scene's lights are its layout's and
its loaded regions': all read at the load, see "Omni lights and glows" below); `Moveable=True`, `VisGroups` or an
instance inside another refuses the region (the log names the first refused and why). `Hides=` names up to four region
files that are not drawn while this one is: regions the load reads (`StreamRegion` lines, which must come after the
`ViewRegion` line that names them) or other seen regions, a name being either or both. A scene gives the full region of
a square a `ViewRegion` line with the rule of its `StreamRegion` line turned round (`Beyond` its `Within`), so that the
square is drawn in full near the camera wherever the path is, and hides there the square's coarser regions.

**What is read and where.** The files are found as the regions while driving find theirs (`track_regions.c`: the
scene's window seen again by the thread, folders first, then the archives in their order; each file read once a
region; the cells over the regions' boxes). A thread of its own (`region_queue_put`) reads a region asked: its file,
its meshes' files, and the files of its materials' maps as `load_base` and `load_stage` look for them (the window is
closed once the race is loaded). The main thread makes its materials (`mat_for`, the files given to `pull` by
`pull_given`: the textures go to the scene's registry as the load's). The thread then parses each mesh in full
(`gmt_parse_full_plain`, `hgt_mesh_full_plain`: `malloc` alone, no triangle list), puts it at its pose and appends its
primitives to its material's lot (one lot a material and a quarter of the region, up to 65,535 vertices, in the
material's vertex layout, `rvert_write`, as the load's `batch_append`); the main thread gives each lot to the graphics
card (`gfx_buf_data`, its vertices back to the heap). The main thread's part runs between two frames, after the steps
(`track_view_frame`), within 2 ms a frame, a piece at a time: a material; a lot whose upload fits what is left of the
2 ms at the rate of the uploads so far (the frame's first piece always); a lot of a region no longer wanted given back
(its buffers and their copies, some 50 µs a lot: a region of a hundred lots freed at once took 7 ms).

**When.** The camera is the main view's of the last frame drawn (`track_view_eye`, told by `track_draw` once
`view_begin` has said which view it draws: never a mirror's, a reflection mapper's or the wet road's; told before,
until 16 December 2026, it read the last view's flag, and the rear view, drawn before the main view, kept the
regions around the car's mirror whatever the camera). When it has moved 16 m, the regions within their reach and
`~View Regions Ahead` metres more (PC 400) are asked, nearest to their reach first; a region shown is drawn while the
camera is within its reach;
one farther than its reach and twice that distance is no longer wanted: no longer drawn at once, its lots given back
by the next frames (the textures stay in the scene's registry until the track's end). The camera is the view's, not a
car's: a trackside camera far from the cars reads the regions around it.

**Ready at the start; the TV cameras ahead** (16 December 2026, the author's small machines). At the load's end, after
the AIW and the wet fog (`track.c`, `view_regions_ready_load`), the regions within their reach of the grid's slots and
of the garages are read, made and given to the graphics card before the load ends (the builder waited for, the main
thread's part without the 2 ms budget), and at the session's first frame those within their reach of the camera
(`ready_around`), so that the first picture finds its scenery drawn. Between frames (`main_drive.c`
`view_regions_frame`), besides the camera, the regions are asked and kept, never drawn for them, around two more
places (`track_view_warm`): the TV camera the followed car calls now and the next one on its way (`race_cameras.c`
`tcam_ahead_places`: the camera the car's place 1, 2, 3, 4, 6 or 8 s ahead at its speed calls first when it is another
one, by the game's own rule `tcam_pick_at`), so that a cut to a trackside camera finds its regions made. The regions are
looked at again when the camera or one of these places has moved 16 m (`plan_due`). `~View Regions Ahead` is set by the
launcher's presets (Very low 100, Low 150, Medium 250, High and above 400; PORTING_PC §73): less memory on a small
machine, the detail made later. None of this is read by the simulation.

**The drawing.** Each region's meshes, sorted by quarter of the region, LOD range and place, give each lot members (one
mesh's primitives in the lot, its LOD centre `lod_centre`, its box) and groups (its members of one LOD range, one after
the other). Every view of the track (the main one, the rear view, the sun's cascades; never a reflection mapper's view
nor the wet road's) draws them after its own lots of the same order classes (`draw_classes`: `draw_range`, then
`draw_view_classes`): a region whose box is outside the view or beyond its farthest LOD is passed; a lot outside the
view is passed; a group is drawn whole when it lies in its LOD range and inside the view, else its members in their
range and not outside the sides of the view it reaches across (the merged lots' rule: `lod_box_reach`, `lod_point_in`,
`box_sides`, the tests of `visible_sides`, written once); stretches that follow each other are one draw. The sun's kept
cascades add what they draw to their signature (the region's build, the lot, each stretch), so a region shown or hidden
draws a kept map again.

**Omni lights and glows** (16 December 2026; `track_view.c` `region_set`, `view_line`, `track_draw.c`
`view_group_draw`, `view_run_set`, `view_set_list`; "Lighting of the scene and at night"). A seen region's meshes are
lit by the scene's omni lights as the scene's are (spec_eclairage 2): the builder gives each mesh that asks for them
(GMT flag 0x4000000) its set, the lights whose sphere touches the mesh's at its pose, through the lights' index
(`omni_candidates`: all of them, in the scene's order); six candidates or fewer are shared by the region's meshes with
the same ones, more make a set of the mesh's own (the six nearest its centre). The main thread makes a set's list of
the lights on when it draws it after a light went on or off (`omni_epoch`), as the scene's `oset_list`; each set has
its own key for the bound material's lights (`lit_key`). A mesh of an instance `NIGHTLIGHT<suffix>GLOW` is its lamp's
glow (spec_eclairage 5; `omni_glow_lamp` on the builder, through the index's names): drawn only while that lamp is on,
so not by day. The meshes are sorted by quarter, LOD range, glow and place, as before but for the glow (glows have
materials of their own, so their own lots); a group is of one LOD range and one glow, and a group whose lamp is off is
passed. Without a light on (by day, or a scene without lights) a group is drawn as before, the same stretches and
draws; with a light on and the lot's material a program with them, a group whose members have several sets is drawn
member by member, and a member whose set gives other lights than the stretch being drawn ends it and binds the
material again with its list (`draw_range`'s rule for the scene's sets; members side by side with the same lights are
one stretch). The game gives an instance of several meshes the list of its last visible mesh (the scene's groups,
`OSet.group`); a seen region gives each mesh its own (a converter's instances have one mesh each). A large mesh, a
height grid's quarter for one, takes only the six lights nearest its centre, as any mesh in the game: a ground meant to
be lit by many lamps must be cut finer.

- **Checked** (a large test scene with its 11,038 street lamps in its layout's SCN, its roads cut in pieces of 64 m,
  three of its areas made again for the test; a fixed camera along a lit street, PC release, 1280 x 720): at 22:00 the
  road, the pavements and the fronts lit warm where the island without lamps leaves them dark, the far lamps' glows
  drawn; through dusk at 60 times (`timescale=60`) the street dark, then lit as the lamps come on; at noon the glows
  passed (main draws them) and the main view's draws 715 against main's 730 on the same track, the drawing's
  processor time 2.11 against 2.13 ms a frame. At night, the cost of the game's rule (a list a mesh): 2,285 draws in
  the main view against 713 at dusk before the lamps, the processor's drawing 3.0 to 3.2 ms a frame against 2.1, the
  track's graphics time 1.32 to 1.38 ms (1.40 at noon), 243 to 257 frames a second against 259 at noon.

**`NIGHT_` materials of a region read while driving** (17 December 2026; `track_tod.c` `night_material_state`,
`track_textures.c` `mat_for`; "Lighting of the scene and at night"). What the game does: it reads a track's whole
scene at the load, before the session; at the session's start it lists the loaded materials whose name contains
`NIGHT_`, and when the sun crosses the horizon (and at a session's start) it gives each of them its emissive, white at
night and black by day (spec_eclairage 6). Every material of the scene is in that list: once a session runs, no
`NIGHT_` material is drawn with its file's own emissive. The port reads the regions seen while driving after the
session's start, so their materials are made after the switch: they kept their file's emissive (black, the exporters'
value) at night, and a `NIGHT_` material read again after a switch no longer matched its switched copy in the scene's
table (`mat_for` compares the whole resolved material) and was made a second time with its file's emissive. The port
must give such a material the state the game would have given it: a `NIGHT_` material made after the session's switch
takes the current emissive at once (white at night, black by day; before a session's first switch its file's, as the
game's materials at the load), and the switch gives the materials already made their state through the same rule
(`night_materials`). The game's own scenes are read whole at the load, no material made after the switch: they are
drawn as before.
- **Checked** (17 December 2026, PC release, 1,280 x 720): the smoke's 3,320 `sim` lines at 0 and 2 workers identical
  to the byte to `main`'s reference; Brianza_JR and Essington_Long, a fixed view at 12:00 and at 22:00 (`viewworld=`,
  `timescale=0`, `steps=1`), the same pictures as `main`'s pixel for pixel (at Essington by day the HUD's message box
  aside: a message come by the real time in one run only); a large test scene at 22:00, its shop fronts, signs and
  traffic lights read while driving with `NIGHT_` names: dark with `main`, lit with this change.

**Animated maps of a region read while driving** (18 December 2026; `track_view.c` `region_maps`, `material_make`,
`lot_upload`, `track_textures.c` `banim_images`, `banim_take`, `track_draw.c` `view_run_flush`; spec_circuits 11.0).
What the game does: a material whose base stage has several images loads every one of them, `<base>00` to the last
(numbered with two digits at least), and each primitive drawn steps its counter when the stage's clock is due; there is
no limit on the images or on the entries of the order. Until this date the port loaded the images of the scene's
batches only, 16 at most (the 17th and later shown as the 16th), the 9th and later without the stage's mips and colour
keys, and a region read while driving read only the plain map: its lots never played (a large test scene showed its
water, waterfalls, foam and neons still). Now every image is loaded with the stage's settings and the whole order
kept, for the scene and the cars alike (stock Lienz's `WATER` plays its 60 images over 60 entries, where the port
played 16); the builder reads every `<base>NN` of a region's animated stages, the main thread loads them as it makes
the material, and each lot of an animated material gets its own animation at its upload (`Batch.anim`, given back with
the lot), playing from its first image as a primitive the game loads. A lot is all the instances of one material in a
quarter of the region: they step together, once a view, at the lot's first stretch drawn (the game: each primitive
apart). In the sun's kept cascades such a lot is a moving caster, drawn every frame, as the scene's animated batches.
A track without animated materials in its seen regions draws the same lots, the same stretches and the same pictures.

**Hiding.** A region of the load named by a `Hides=` keeps its lots apart from the others' (`Batch.region`, in the lots'
key, out of `merge_small`, `~Merge LOD Lots` merging only lots of one region); `lot_off` leaves out the lots of a region
that a drawn seen region hides. A seen region hidden is made but not drawn.

**The log's lines.** At the load, "track regions seen while driving: N regions; the builder searches F folders and A
archives" and "... N kept, M left out by their distance to the path; R regions of the load they may hide"; then at most
every 10 s when a region was shown or freed, and at the track's end: the regions read and made (their meshes, the
builder's time, its longest turn), shown, freed and refused, the main thread's time (the longest frame's, and the
longest plan, material, upload and freeing), the lots uploaded, the memory on the card, the regions drawn; the first
region refused, once, and why.

**Proofs** (16 December 2026, a large test scene: 10,557 `ViewRegion` lines, each square's full detail, its
near models and its grass seen within 800, 550 and 150 m and hiding the square's coarser regions, 6,268 regions of the
load hidden at times; the 13.0 km roam route of "Regions while driving" and a race of eight cars on the layout):

- the roam's `sim` lines are those of the island v1.3 without seen regions, byte for byte (935 lines, to step 56,100,
  at 2 workers), and the same at 0 workers (937 lines); the car is 0.07 to 2.99 m over the ground at its 927 positions
  (823 of them farther than 800 m from the path), never without ground, as on v1.3, and stops at the same place, between
  two trees its region makes solid;
- the captures far from the circuit show the roads, the houses, the town and the trees the regions draw where v1.3 had
  bare 24 m ground;
- the roam reads and makes 155 regions (202,176 meshes, the builder's longest turn 107 ms), frees 80, refuses none;
  the seen regions hold up to 1.13 GB of the card (the vertex buffers 1.05 GB after the load, 2.14 GB at most);
- the main thread's part: 885 ms over the roam, the longest frame's 8.6 ms, of which a single lot given back 8.4 ms
  (its buffers and their copies; a whole region freed at once took 9 ms before the freeing went a lot at a time, and
  the race's longest frame fell from 31.9 to 10.4 ms); the plan 0.04 ms, a material 0.47 ms, an upload 2.7 ms at
  most;
- the race (seven AI cars, two laps, cockpit, chase and trackside cameras): median 655 fps against 709 on v1.3, the
  lowest block 229 against 231, the graphics card 0.96 against 1.12 ms a frame, the same draw calls (991 against 990),
  the longest frame of each block 5.6 ms on average against 5.4, 9 blocks over 8 ms against 13; the process 6.4 to
  7.1 GB against 6.5 to 6.8; the track's load 5.6 s with its cache (33.8 s without, 34.2 on v1.3).

**What it does not do.** A seen region's lots cast the sun's shadows as the scene's (the cascades draw them) but its
`ShadowObject` meshes are passed over, so it draws none of the game's shadow objects; its lots get no reflection map; its blended lots are drawn after the scene's of their
bucket, not sorted with them; they are not in the draw cells (each view tests a region, then a lot). Its textures stay
loaded until the track's end.

### The scene cache: the graphics' copies of a loaded scene let go of

(16 December 2026; `track_cache.c`, `track_build.c` `upload_batches`, `track_view.c` `view_regions_device_lost`,
`track.c` `upload_scene`, `gfx.h` `gfx_buf_copy`, `gfx_buf_drop_copy`, `fsutil.h` `fs_open_held`, `plat.h`
`plat_open_held`; PC manual, "The lost device, made again".) Port choice `~Scene Cache` (PC 8, Vita 0): the count
of scene files the cache keeps; 0 the game's way.

**What the game does**: its engine keeps every mesh of a loaded track in Direct3D 9's managed pool, a copy in the
process's memory beside the card's, so that a lost device is made again from it (PC manual, "The lost device, made
again"). The PC renderer does the same for every buffer. On a large test scene the scene's static buffers are 633 MiB:
held twice, they took about 820 MiB of the process's memory more than the card needs.

**In the port**: at the end of the scene's upload, the bytes of its static buffers (the chunks, the lots with buffers of
their own, the shadow casters; a sky's vertices, which the sky rewrites, keep their copy) go to one file under
`plat_cache_dir()/scenes`, each with its size and its hash. The file is read back and checked against the buffers, then
held open for the track's time (`fs_open_held`: read by others, never written, renamed or deleted), and the graphics let
go of their copies (`gfx_buf_drop_copy`). After a lost device, before the next frame's first draw
(`track_device_check`, at the start of the frame's work), each buffer is filled again from the file; one whose bytes no
longer match their hash, or cannot be read, is logged and left empty: not drawn, never a fault. The regions seen while
driving keep no copy either: they are freed and read again from their own files, then made ready around the camera
before the frame is drawn; each keeps its number for the sun's kept cascades, so that the shadows' texels do not move
("Regions seen while driving").

- **Identity**: the build's, the scene's GDB and folder, its archives (each one's path, size and dates) and folders,
  then every buffer's kind, size and hash. A file of the same identity is kept from one load to the next (read and
  checked); any other is written again (a new name, checked, then renamed over the old one). The folder keeps the
  `~Scene Cache` most recently written files; the older ones are removed.
- **When the file cannot be had** (no room, the test word `scenecachefail`, or `~Scene Cache` 0): the graphics keep
  their copies, as the game. The test word `scenecachedamage` alters one buffer in four as it is read back after a loss.
- **Journal**: `scene cache: 1032 buffers (633.0 MiB) written and checked in 456 ms; ...`, `... kept ...`, `... filled
  again after the lost device in 206 ms; 0 damaged or unread, left empty (not drawn)`; the renderer's line after a loss
  counts the buffers `left to their owner`.

**Checked** (the race frozen by `cmd=Pause@8`, two losses by the `window.txt` word `devicelost`, lossless captures
before and after; the release build, 1280 x 720):

| | Brianza_JR | A large test scene |
|---|---|---|
| The file | 16 MiB, written in 13 ms, kept in 8 ms | 633 MiB, 1,032 buffers, written in 449 to 456 ms, kept in 279 ms |
| Filled again after a loss | 7 to 12 ms | 206 to 210 ms (and 15 seen regions freed, 8 made ready in 260 ms) |
| The process after the track's load | 1,014 MiB before, 998 to 1,002 after | 4,291 MiB before, 3,466 to 3,472 after |
| The process while driving | | 5,095 MiB before, 4,295 after |
| The picture after a loss against before (the port before the change: 27,840 and 145,850 pixels at 1 level) | 1,417 to 2,417 pixels at 1 level, the file written or kept | 14 to 309 pixels at 1 level, the file written or kept |
| `scenecachefail` | the copies kept, 4,529 pixels at 1 level | the copies kept, 167,253 pixels at 1 level |
| `scenecachedamage` | 156 of 622 buffers logged and left empty, no fault | 258 of 1,032 logged and left empty, no fault |

Six losses in a row on the island: the process after each 4,128 to 4,231 MiB, no growth (with `scenecachefail`, 4,753 to
4,808). The differences of 1 level are the renderer's own after any loss; the simulation lines are those of the port
before the change (smoke, the island's race at 0 and 2 workers).

### The ground built on several threads

(16 December 2026; `hat.c` `hat_pieces`, `list_smooth`, `list_flags`, `track_gdb.c` `ground_load`, `jobs.h`
`jobs_create_for_load`.) Port choice `~Ground Build Workers` (PC -1: the machine's cores but one, 15 at most; Vita 0).

The ground (HAT, "Curved ground (the game's rule)") is built at a track's first load and then read from the port's
cache. On a large test scene it took 23.9 s on one thread: the smoothing of the heights (twice, 7.7 s) and the search
of the triangles that overlap (9.1 s) were most of it. Both are spread over the threads in pieces of 4,096 items: a node's
smoothed height reads its neighbours' first heights and writes only its own; two triangles that overlap are both
flagged, a flag only ever set, so any order gives the same flags. The rest stays in its order on the calling thread: the
cut into quarters (shared points), the groups' kinds (a fit that fails keeps the surface before, the game's rule), the
heights of the quarters, the final lists. The regions while driving build their pieces of ground on their own thread
alone.

**Checked**: the island's ground file, 348,921,980 bytes, and Brianza_JR's identical to the byte with 16 threads and with
one; the island's build 23.9 s on one thread, 9.5 s on 16; Brianza_JR's 65 ms.

### The respawn on a road (proposed, not coded)

What rFactor does ("Car replacements (the game's rule)" above): `CrashRecovery` bit 2 puts a car upside down for 4 s
back on its wheels on the spot; bit 1 puts a car whose wheels find no ground triangle back to its last sound pose (kept
every metre); `Vehicle Removal` takes a car stuck for 30 s out of use; Escape takes the player to his garage. On an
island crossed by roads, the last sound pose may be far behind, in the bush or under the water, and a car on its roof
off the layout is left there. The proposal, a port choice `~Respawn On Roads` (off by default, read when a track loads):
a track may give its roads' network (a file named by a GDB key, `RoadsFile=`; an INI of lanes: each lane's points, its
direction, its width, its links at the junctions, its speed, as the island's decoded network is written). When bit 1 or
bit 2 of `CrashRecovery` moves a car that is farther than 50 m from the layout's path, the car is put instead on the
nearest point of a lane (by the distance on the ground), facing the lane's direction (a two-way road: the direction
nearest the car's heading, on that side's lane), stopped, its wheels on the ground (`track_height`), with a journal line
`reloc: … why=road`. An AI car put so drives back to the layout's path by the lanes (the AIW's nearest waypoint), or,
simpler at first, is put on its path's nearest waypoint as bit 1 does. Nothing else changes: engine, damage, fuel and
timers stay as they are, as for `CrashRecovery`.

## Files read ahead on the load threads (port choices)

The game reads a car's files on its one thread when the car is loaded: the GEN, then each GMT its window names, then
each texture its materials name, each member inflated from its MAS as it is asked for. The port keeps that order and
those bytes, and has the files read before they are asked for on threads of their own (`game/readahead.c`), so that
the main thread finds them ready (2026-12-19, the author's request: "toute les optimisation possible", thousands of
cars about the player).

**The machine's limits** (`plat_read_ahead`): the threads (the PC: `rfpc.ini`'s `ReadAheadThreads`, -1 by default:
the logical cores but the game's own two busy threads, the frame's and the steps', one at least and 16 at most; half
the cores, 8 at most, until 21 December 2026) and the memory the files read may hold before they are asked for (`ReadAheadMemory`,
768 MiB). The Vita has none (its memory is the console's, and its loads were not measured with threads). Read when the
threads start (the first load that wants them); 0 for either is the game's way, every file read by its asker. Not a
port choice: the same bytes are read, by other threads, and nothing of the game changes (the network identity, which
covers `port.c`, stays the same).

**The service** (`readahead.h`). A file is put with its archive's path and identity (`MasIndex.ident`: its size and
dates) and its member's name, or a loose file's path, a priority (lower first; `READAHEAD_NOW` for a load under way)
and a group. The threads (below-normal priority, 256 KiB stacks) take the most urgent file waiting, read it with their
own view of its archive (`mas_index_open`, `mas_index_extract_plain`: `malloc` only, each thread its 8 archives kept
open) and leave its bytes in the list. The main thread's readers (`mas.c`'s extraction, `mas_search_read_alloc`, and
`readahead_read_file` for loose files: the GMTs, the textures, `pull_tex_path`) first ask the list for the file:
- read: its bytes are handed over (`mas_search_read_alloc` copies them into its caller's block);
- being read: the asker waits for it (counted, "waited for");
- not begun: it leaves the list and the asker reads it itself, as the game does;
- read before a change of the mounted archives (`modfs_generation`): not the file the path gives now, read again.
So a load reads exactly the bytes it read before; only who inflated them changes. The list is under one lock: a file
is found by its hash (chained buckets), the most urgent file waiting and the least urgent file read are the tops of two
heaps, so that thousands of files put at once (a crowd of cars) cost the main thread nothing. Past the memory
only a file a load waits for is read, and a file read for later gives its room to a more urgent one and waits to be
read again ("read again for want of room"). A group let go (`readahead_cancel`) frees its files; one being read is
freed when its reader ends, unless someone asked for it meanwhile.

**The plans** (`game/spin_plans.c`). A car model's load records the files it read (`readahead_record`, every reader's
`readahead_note`), in their order, under its key (the kind of load and the VEH's path, without case), in memory and in
`model_plans.txt` of the port's cache folder (`plat_cache_dir`): `P key`, then `A ident archive member` for a member,
`L path` for a loose file, tab-separated; a plan that changed is added at the end of the file, which is written again
with the live plans alone when it holds twice their lines. A plan is only a list of files to read sooner: a file the
next load does not ask for is let go when that load ends (`read_ahead_close`).
- Within a load: the GMTs its GEN names as soon as its window is open (`read_ahead_meshes`), then the textures its
  materials name before they are planned (`read_ahead_textures`); the field's textures, bound once the whole field's
  geometry is in (`bodies_finish`), model after model.

**The opponents' models.** The table of the opponents' models (`g_models`, `g_body_slots`) starts at the race's
`BODY_MODELS` and doubles when every model is still wanted (`body_slots_grow`; the old table kept until
`spin_shutdown`): the race never needs more, a closed program's mode (`game/addon.h`) as many as its memory holds.
`spin_drop_body` frees one model (its buffers and textures, on the main thread between frames: the renderer frees them
when the frames using them are done), `spin_body_find` finds a model already loaded from a VEH, `spin_body_live` tells
that a body still has its model, `spin_body_bytes` gives what it holds on the card.

**Threads and their safety.** The threads read only what was put: the paths and identities never change once put, the
bytes they read are theirs until the list holds them; everything shared is under the lock; only the main thread and the
models' load thread take, note, record and cancel (`owner_thread`; the recording's notes come from the thread that
records: "Models loaded without holding a frame"); `modfs.c`'s reading functions are safe on any thread. The
threads write nothing of the game, allocate with `malloc` only and log nothing. The simulation reads none of it: the
harness, the smoke's simulation lines and the network identity are those of `main`.

**The log.** `readahead: N threads; files put, read ahead in ms of the threads, taken (MiB; waited for, ms), read by
their asker, let go, read again for want of room, not read; MiB held` once the field's loads are done (with the
texture cache's line), and in a closed program's `perf`; `body N load: VEH, ms: gen, window, meshes read, parse, adopt,
finish, measures, upload, textures (read, made), logs; archives io, zlib (opened)` for each opponent model (port tool:
where a load's time goes), and `body N (name): textures, KiB, ms (read, made)` for a field's textures.

**Measured** (2026-12-19, RTX 4090, i9-13900KS with 32 logical cores; the caches warm; `main` 2e073b62, then with the
threads):

| | `main` | read ahead |
|---|---|---|
| race, 19 opponents (`ANY_DEV_ONLY.rfm`), High: to the first session | 5.8-6.0 s | 5.6 s |
| the same, the 17 car models' load | 2562-2569 ms | 2206-2212 ms |
| the same in Low | 5.8-6.0 s, 2537-2561 ms | 5.4 s, 2204 ms |
| the same in Low on 4 logical cores (2 threads) | 5.8-6.0 s, 2578-2589 ms | 5.8 s, 2453-2467 ms |

The race's longest frame does not change (31-39 ms in both, one frame at the session's start). The threads read 1242
files of the race's field (195 MiB) in 0.5 s of their time; the main thread waited for 22 of them (34 ms). What is
left of a model's load on the main thread is its meshes' adoption, its upload and its textures' making (a crowd
of cars: 63 ms a model on average), and in the race the deformation's tables (`dent_prepare`, `soft_prepare`: 65 ms a
model, 1 s of the field's 1.3 s): those are not read, they are computed on the model, and stay where they are.

What was tried and left: the field's plans put before its first model (every entry's, in the grid's order: 40 ms of
the field's 2.2 s, not worth a change in `ai_field.c`, which the network identity covers); the read-ahead's bytes handed to `mas_search_read_alloc` when its caller had no block (the
usual case: the track keeps none now) were lost and the member inflated again on the main thread; a list scanned whole
at each file put and taken made the threads and the main thread wait on the lock as soon as thousands of files were put
(a crowd of 300 cars was slower with the threads than without: 4.1 fps); both fixed before measuring.

## Models loaded without holding a frame

The game makes a car's model on its one thread between two frames: the frame waits for it. At a session's load that
is under the loading screen; but a car added while others drive (a driver who joins online, a crowd's cars)
holds every frame of the machine for as long as its model takes (86 ms on average in a crowd of cars, seconds for a
detailed one, the frames of the drivers on the track with it). The port makes such a model on a thread of its own,
`rfv_models` (`game/spin_async.c`, `spin_body_ask`), while the frames go on (2026-12-21, the author's request: "on ne
doit avoir aucune saccade, meme sur une petite config"). The same files, the same model and the same bytes on the card:
only the thread that makes it and the moment it is drawn change; the simulation reads none of it.

**Where.** A car that joins online while others drive (below), and the cars a closed program's mode asks for
(`game/addon.h`).
The race's field is loaded at the session's load as before, under its screen, on
the main thread: its grid's load is unchanged.

**The machine** (`plat_async_loads`): the PC with `rfpc.ini`'s `AsyncLoads` (1 by default, the author's decision of 19
December 2026; 0, the game's way); the Vita never (vitaGL makes its objects on the main thread). Without it
`spin_body_ask` loads the model at once, as `spin_load_body` does.

**The split.**
- The main thread reads what only it may read (the VEH, its GEN, the upgrade levels and their key as `spin_load_body`
  takes them, a model already loaded, the cockpit's file and the driver's eye, which the physics' and the cameras'
  readers keep), and holds a body for the model: its place in `g_models`, marked asked, wanted, its GEN named, so that
  no other car takes it and nothing is drawn of it. Those reads take 3 to 22 ms for a car (measured in a crowd of cars:
  its GEN 0.4 ms, its upgrades 0.4, its levels 0.4, its cockpit 0.6, its eye 0.5, its key and model 0.2): they are
  made in steps between frames (`body_ask_step`: one read a step, 0.5 ms of them at most a frame while the game is
  driven, 8 ms under a loading screen), the ask kept meanwhile (`spin_body_ask` answers `SPIN_ASKING` until its steps
  are done; asked again, the same ask is found), so that no frame holds a car's reads. Their files are read before
  the first step on a thread of their own (below, "A car's files read ahead"): the steps open no file.
- The load thread (below-normal priority) makes the model into a model of its own (`body_fill`): the GEN, the meshes,
  the textures (their encoding on a pool of its own, below normal too), the materials, the programs, the rain's
  exposure, the deformation's tables and the soft pieces (`dent_prepare`, `soft_prepare`), the measures; then the
  livery's textures of a car asked with its paint (`livery_warm`: the livery's lines of its folder and its maps, the
  ones `livery_tex` takes at the car's first draw, made in the texture cache; the first draw then finds them).
- The main thread puts it in its body between two frames (`spin_bodies_frame`: one model a frame, once its GPU part is
  done; the place it replaces freed at the next frame, a step having read it just before).

One model is made at a time, on the load thread or on the main thread: the main thread's own load (`spin_load_body`,
the race's field) waits for the model being made (`async_loads_hold`), and a model asked that the main thread then
loads itself is waited for, never made twice (`async_body_waited`). Every model asked is put in its body first
(`spin_bodies_settle`) when a field's models are planted, when models are dropped (the series' refresh, a session's
end), when a session's archives are mounted and at the program's end.

**Threads and their safety.** The load's state is one copy per thread (`PLAT_THREAD_LOCAL`: the folders, the load's
lists, the instances' scratch, the cockpit set it fills, the rain's survey, the plans' recording). What the frames share
with a load is behind the locks of `game/loadlock.h`, each held for a search or an add, never over a file's read: the
textures' registry, the materials, the textures' clocks, the texture cache's counts, the plans, the programs, the
cockpit sets, the livery's lines of a folder (`livery_warm` keeps them for the car's first draw), the track's texture
names (a copy that follows the track's table index by index at each frame, `game/scenetex.c`: a streamed track's regions
come and go while the cars load, and a copy made whole each time took up to 7 ms of a frame) and the shaders' log; taken
in one order (the plans before the read-ahead's lock, the programs before the log). A background thread holds such a
lock at the game's priority (`plat.h` `thread_hold_begin`), so that a frame never waits for a thread the system set
aside. What only the main thread may do is asked of it and the load thread waits (`load_on_main`, done when the next
frame's drawing begins, `glview_set_frame_begun`: its frame then open): a track's texture borrowed or given back, the
scene's mirror made. A cockpit face's render target is made on the load thread as its textures are (PC manual, "The
models' load thread and the GPU"). The lines a load writes are kept and written by the main
thread (`glview_log_flush`, all of a frame's at once). The GPU: Vulkan's queue stays the main
thread's; PC manual, "The models' load thread and the GPU".

**Online.** Without the load thread, the game's way: a driver's car is added at his join, its model loaded at once,
and with the server's Delay Vehicle Graphics the temporary vehicle (`MultiplayerVehicle.SCN`) stands for it until the
monitor. With it (`game/net_models.c`): the server gives a joining driver his slot once his car's model is in its
body, and every machine adds another machine's car once its model is in; the car appears with its own model when it
is ready, never the temporary vehicle, and no frame of anyone is held. The messages and their order are the game's;
only the moment the car is added moves (a fraction of a second, a few seconds for a detailed model). That change of
the game's behaviour is the port choice `~MP Car When Ready` since protocol 28 (21 December 2026; "A car's arrival
prepared on another thread", below). A driver's swap (`net_swap.c`) still loads at once.

**What stays on the main thread.** The race's field at its load; an ask's and a joining car's reads whenever the
thread that prepares cars gives them back ("A car's arrival prepared on another thread", below).

**A car's files read ahead** (21 December 2026, `game/carwarm.c`). The steps of an ask and a car's addition online
read files the game's way on the main thread: with a cold cache a step unpacked a 7z block there (the GEN's step 28.6
ms in a crowd of cars), and warm each open and each folder's listing still took part of a frame. A thread of their own,
`rfv_carfiles` (the background's priority), reads a car's files as soon as its model is asked: the VEH, its GEN (only
read through: the load thread reads it), its upgrade, cockpit and camera files and the game's `Config.ini`; for a car
that joins online also its HDV, the gear, damage, body, engine and tyre files the HDV names and every `.rcd` of the
`Talent` folder (each found from the car's folder upward, as the game's walk finds them closely enough: a file missed
there is only read later, on the main thread, as before). The members of the mods' archives are unpacked into their
cache there. It keeps the listings of the folders its lookups walked and the bytes of the files the main thread will
read (`fsutil.h` `FsKeep`, `fs_keep_file`: a thread's listings are its own, `PLAT_THREAD_LOCAL`); the main thread
takes them (`fs_keep_take`) before an ask's first step (waiting for them 4 s at most, then reading them itself) and at
the car's addition, and reads the game's way from them: `read_file` copies a kept file's bytes, a lookup walks a kept
listing. The same files, the same bytes, the same listings in the same order; nothing is decided on that thread. The
asks' listings and files are kept from one ask to the next while the mounted archives stay the same
(`modfs_generation`) and freed 600 frames after the last step. Measured without a window (the main thread's work alone,
the big PC), a crowd of cars with the mods' cache emptied: the GEN's step 0.02 to 0.16 ms, no file opened by a
step; what is left of a step is the game's reading of the upgrade file, in the network identity (`physics_load.c`
`phys_veh_levels`, `phys_cockpit_text`; `race_cameras.c` `race_vehicle_eye`): 0.3 to 1.8 ms, 4.3 ms for a car
whose upgrade file is 270 KB, read three times (levels, cockpit, eye). Online, a car's addition opens no
file (15 to 24 ms before); left, 8 ms of the game's own work on its vehicle's tables (`ai_field.c` `veh_for`:
`phys_def_load_setup` 2 to 3 ms, `load_params` 5 ms), in the network identity too.

**A car's arrival on a machine where others drive.** Its model made, the car added (`net_field_add_remote`) still
takes the game's own work on the main thread: its physics' files read and its tables made (`phys_def_load_setup`),
its AI's performance tables (`load_params`), and the talent's files of the whole field read again (Add AI's rule,
`ai_field.c` `add_car`), all in the network identity. Each talent file was found by a listing of its folder (70 to
86 ms of one frame on the big PC); the folders are now listed once for the addition (`fs_cache_begin`, the same
answers): 15 to 19 ms. Its crew's colours (~Pit Crew Team Colours: the livery's colours and three coloured maps of
1024 x 1024, 11 to 15 ms of the drawing when the car came) are made on the load thread with its paint
(`crew_team_ahead`, from `livery_warm`; the maps of every set a car's kind can take, kept until the main thread asks
for them, `LOCK_TEAM_AHEAD`) and taken by `crew_team_livery` when it is given the same file: 0 ms. The log says
`net: slot N (name) added on this machine in X ms: its entry, its car in the field, the rest`. The online trial
(a host and a client driving, a third machine joining with another model; the client's frames): main 2544 ms at the
join on the big PC in High, 8306 ms on four logical cores in Low (the client alone on them); with the models made on
their thread 17 ms and 16 ms (the addition 14 to 16 ms); with the car's files read ahead (21 December 2026, above),
10.8 ms and 10.0 ms (frames of 3.7 and 3.0 ms around it; the addition 8 to 9 ms, no file read). What was left, in the
network identity (`ai_field.c` `veh_for`: `phys_def_load_setup` 2 to 3 ms, `load_params` 5 ms), is read on another
thread since protocol 28: the next section.

**The main thread's share.** `prof models: N frames, the main thread's time on the models asked X ms a frame,
the longest frame of the game Y ms; by part (a frame, the longest): frees, log lines, calls, track names, GPU,
installs, asks; the asks' longest step: GEN, upgrades, levels, cockpit, eye; the main thread's waits for the load
locks: the longest W ms (its lock), K of 1 ms or more` every 5 s while driving: what the models cost the main thread,
part by part (the GPU's part: PC manual, "The models' load thread and the GPU").

**The log.** `spin: opponent models asked for load on their own thread (AsyncLoads)` at the first ask; `models asked:
N made on the load thread, N installed (ms, the longest ms), N dropped before` with the texture cache's line; `prof
vk: the load thread's GPU work: ...`; online `net: <driver>'s car <VEH>: its model made on the load thread first`.

## A car's arrival prepared on another thread

21 December 2026, the author's request: a driver who joins a race of the normal game while the others drive has his
real car on every machine, no temporary car, and nobody's frame is held. Port choice `~MP Car When Ready` (`port.h`;
PC 1, PS Vita 0, hidden in the launcher), protocol 28 (`netproto.h`).

**What the game does** (spec_multijoueur): the joining driver's car is added at once on each machine (Add AI's rule):
its model loaded, its vehicle read (its physics' files, its setup, its AI's tables) and its sounds read when it first
sounds, all on the main thread, in the frame; with the server's Delay Vehicle Graphics the temporary vehicle
(`MultiplayerVehicle.SCN`) stands for it until the monitor.

**What the port does.** Each machine adds the car once its model is made ("Models loaded without holding a frame",
above), its vehicle read and its sounds decoded on threads, then takes them in one frame: no temporary vehicle, the
addition 0.5 to 0.7 ms of the main thread (8 to 10 ms before). The messages, their order and the values read are the
game's; only the moment the car is added moves (the reads' time, tens of milliseconds after its model).
- **The thread that prepares cars** (`game/carprep.c`, `rfv_carprep`): one thread at the background's priority, its
  jobs in the order put. A job runs with the main thread's floating-point state and random word at its put
  (`plat.h` `ThreadState`) and with the listings and files read ahead for it (`fsutil.h` `FsKeep`: `carwarm.c`). The
  main thread follows a job (`car_prep_state`) and takes its result (`car_prep_take`); `car_prep_quiet`, at the
  session's reset (`ai_reset`) and when the bodies are settled, gives up the jobs not begun and waits for the running
  one: a job given up is read again on the main thread, the game's way.
- **Its own working state.** The physics' and the AI's loads read and write through a working state
  (`physics_internal.h` `PhysWork`: the car `g_car`, its definition `D`, the load's status and notes; `ai_internal.h`
  `AiWork`: the vehicle `AV`, the tables `PT`), and the tables a vehicle's reading fills are a thread's own
  (`physics_load.c` `LoadTables`, `physics_files.c` `FilesTables` and its tyres, `garage.c`'s setup and rules, the
  cameras' parse of `race_cameras.c`, the body load's flags of `spin.c`): on the PC thread-local variables, which the
  thread makes its own at its start (`phys_work_private`, `ai_work_private`, `garage_tables_private`); every other
  thread shares the program's. The PS Vita and the harness have no thread-local variables: the one shared state, the
  same code (`plat.h` `PLAT_HAS_THREAD_LOCAL`), and no thread that prepares cars.
- **What only the main thread may do** is never done there. A value of the session a load would set (the AI's
  calibration, its lines, the hub rule, the aquaplaning switch...) is compared instead (`phys_session_int`,
  `phys_session_float`): one that would change gives the reads back. A garage file not synced to the track, a camera
  block of the track (`TrackingCam`, `StaticCam`), the shaders not made yet, the AI's lines being built
  (`bake_speeds`): refused (`phys_work_refuse`), the reads given back. Reads given back are read on the main thread
  the game's way (its log: `net: <driver>'s car <VEH>: its vehicle read at its addition (its reads given back)`).
- **An ask's reads** (the GEN, its upgrade file and levels and their key, the cockpit's text, the driver's eye:
  `spin_load.c` `body_ask_reads`) are one job; the main thread then only searches the models it has and gives the
  load thread its job (`body_ask_search`, `spin_async.c` `ask_answer_read`): 0.05 to 0.3 ms in place of 0.3 to 4.3 ms
  of steps.
- **The joining car's vehicle** (`ai_field.c` `ai_vehicle_prepare`), once its model is made (`net_models.c`
  `vehicle_put`, its files read ahead first, 4 s at most): its setup file (`ai_setup_file`), its definition read into
  a definition and a car of its own, not the live car (`physics_load.c` `phys_def_prepare`), its AI's values and
  tables (`load_params`) and its body's reads (`spin_body_read`). At the addition the main thread offers it
  (`ai_vehicle_offer`); `bot_make` takes its body's reads (`spin_load_body_read`) and `veh_for` its definition
  (`phys_def_adopt`: entered among the session's, or a definition of the same files, upgrade and setup met first and
  kept) and its AI's values, instead of reading them. Not offered: ~AI Player Physics, the fixed setups (the garage's
  list), an upgrade code or a session's kind that changed meanwhile (`offer_match`).
- **The AI's speed profile** depends on the lines the wet line moves on the main thread (`ai_lines.c`): `g_line_seq`,
  odd while they change (the wet line's passes, the lines' and the free lanes' building), is noted when the profile is
  baked; when it moved since, `veh_for` bakes it again (`veh_rebake`). The car's values are those of a reading at its
  addition.
- **Its sounds** (`sound.c` `sound_ahead_*`, `audio.c` `audio_reads_*`): when no bank of its .sfx and upgrade lines
  is made yet, its bank made on that thread as `bank_get` makes it (on copies of the main thread's defaults, distance
  groups and names of the samples read, with the car's upgrade levels as its first sound reads them: `race_replay.c`
  `other_sound_load`), its samples' files found and decoded there. The main thread puts the samples into the sound
  system's cache before the car is added and keeps the bank; the car's first sound takes it (`bank_ahead`: the same
  bank, the same samples), unless the distance groups it was read on changed meanwhile (another car's new bank read
  first): then it is made the game's way, its samples found in the cache. Before, a new .sfx's bank was read and
  decoded in the frame the car first sounded: 26 samples (7.3 MiB), 11.8 ms of the big PC's frame. Not with a limit
  on the opponents' banks (~Opponent Sound Banks: the car may take the player's).
- **A driver back for his held car** (~MP Car Hold, in a race) takes it from where it is (`net_migrate.c`
  `back_ready`, a hot swap's way): it never left the field on the others' machines, nothing is added there. On his
  own machine the cars come as to any spectator who joins, each added once its model is made; at his car's time the
  take-over places his car where the server's states put it, whether the field's copy is in yet or not, and a copy
  still waiting is not added afterwards (`net_models.c` `car_still`: never this machine's own slot).
- **The dedicated server** makes the models and reads the vehicles on its threads too (its log: `its model made on
  the load thread first`, `its vehicle read on the thread that prepares cars first`): its ticks are not held for a
  joining car either.
- **Off** (`~MP Car When Ready` 0, or without the models' load thread: `rfpc.ini` `AsyncLoads=0`, the technical
  switch): the game's way, the car added at once with its model loaded in that frame, the temporary vehicle with Delay
  Vehicle Graphics. The PS Vita keeps it: its models load on its main thread, the real car would hold the race for its
  load.
- **A model's upgrade names** (found with this work): a model's job copied its ask whole, and its picks still named
  their types in the ask, freed once its asker took the answer; the model was then made with whatever those bytes
  held (`body 2: r_Trainer12.veh, its upgrade levels ����=1` on the client where `Dashboard=1` was meant). The copy now
  names them from its own (`body_ask_picks_own`).

**The log.** `net: <driver>'s car <VEH>: its vehicle read on the thread that prepares cars first` (or `read at its
addition (...)`), `sound: <sfx>: its bank and N samples of a joining car read on the thread that prepares cars (KiB)`,
`net: slot N (name) added on this machine in X ms: ...`; the threads' census names `rfv_carprep`.

**How it was tried** (21 December 2026, the loopback, three `rfpc` with the smoke's frozen profile, windows beyond the
screens, `tools/` of the test folder `join_run.sh`: a host and a client A driving, their cars to the AI, then a client
B joining; client A's frames from 5 ms logged; before: the branch's HEAD c0ad8c63, after: this work; High on the big
PC, Low with the process held to four logical cores). Client A, the frames of the 5 s holding B's arrival (median,
p99.9, longest, in ms):

| the trial | before | after |
|---|---|---|
| OWChallenge06, B in another Trainer, High | 3.51, 5.07, 11.01 (the addition) | 3.63, 4.98, 4.98 |
| the same, Low on four cores | 3.08, 7.84, 10.49 (the addition) | 3.01, 4.30, 4.72 |
| Panoz, B in a GTS whose car and sounds A had not loaded, High | 2.16, 13.27, 13.65 (the addition, its first sound) | 3.66, 6.68, 7.03 (the model put in) |
| the same, Low on four cores | 2.94, 12.98, 13.04 (the addition, its first sound) | 2.65, 9.41, 11.24 (the model made) |
| a dedicated server, B in a Trainer, High | 2.47, 4.43, 4.63 | 2.75, 4.42, 4.51 |

B's addition on A took 8.6 to 10.2 ms before and 0.5 to 0.7 ms after; the GTS's first sound 11.8 ms of the steps
before, nothing after. The frames left over the median + 2 ms come from the model's making and putting in (the drawing,
0.08 ms of the main thread's own work on the models), as before: B's machine, on the same card in these trials, shows
the same frames at its own models; spreading the textures' copies over the frames (4 MiB a frame) was tried and
changed nothing (7.0 ms), so it was not kept. Harness 32/32 identical, smoke 544179a9f69b (3,320 lines, 0 and 2
workers): the same values, only where they are read moved.

### The joiner's own car at its garage (21 December 2026)

Seen in the trials above: a player joining a session already under way appeared at another player's garage, then
drove from there, and his test AI did not leave the garage. The author's answer: corrected before 0.8.3.

**The game** (`spec_multijoueur` 8.10). Each machine searches a car's garage when the car loads there, seeing the cars
loaded before it. A client loads its own car with the record of its own slot (`sub_530560` → `sub_52FA50` →
`sub_480B90`, `sub_480D90`; `sub_45F6C0` makes it the player's vehicle), after the records of the slots before it:
its search sees them, and its loading screen stays until then. Its car is never placed before its record.

**The port's defect.** A client's own car is loaded at the track's load and placed by its own search, no other car
loaded yet: the first free garage of its pit group, where the host's or an earlier client's car stands. Getting in
(DRIVE pressed at once, or the test's `drive`) came before its own record; the record, the car driven, set only its
garage for the stops (`race_net_garage`): the car stayed at its own search's garage, and every machine drew it there.
The same trial on five revisions (Brianza_JR, a host and client A, then client B 30 s later; the server gave A 0/0
and B 2/0; A's own search found 7/0, the host's garage, and B's 0/0, A's; the first position of each car on its own
machine, on the host and on the other client, from the log's `mpgap` lines, `tools/garage_first.py` of the test
folder):

| revision | A first seen at (own / host) | B first seen at (own / host / A) | B's test AI |
|---|---|---|---|
| public 0.8.2 (f7e2563d) | 7/0, x 343.27, the host's garage | 0/0, x 289.80, A's garage | stays in the garage |
| 2e073b62 (before the loads in the background) | the same | the same | the same |
| 58c1e2f9 (the loads in the background) | the same | the same | the same |
| e894e8d1 (the joining car without a temporary car) | the same | the same | the same |
| f76370fc (main) | the same | the same | the same |
| this work | 0/0, x 289.80 | 2/0, x 304.90 | out of its garage, on the track |

The defect was there before the 0.8.2; the work of December 19 to 21 did not change it.

**The correction** (no port choice: the game's order). From its ready message (a driver's, not a spectator's) until
its own record, or the server's "no slot", 15 s at most, a client waits for its own car's garage
(`net_client.c` `net_own_garage_pending`): getting in is held (`race_start_drive` → `net_drive_waits_garage`) and done
at the frame the record comes, after `client_garages` has placed the car at the server's garage at the monitor
(`client_drive_held`); the monitor shows no picture meanwhile (`main_draw.c`, a theme's `gfx.view`), as the game's
loading screen. A car taken over (hot swap, a held car taken back with `~MP Car Hold`) is never held: its slot's record
came before. The protocol and the network's identity are unchanged. The log says "net: getting in held at T s until
this car's garage comes from the server", then "net: in the car at T s, at the server's garage P/S".

**The AI in its garage: a port defect, not the test bench.** B's AI stood at 0/0 before; after the correction A's AI,
whose garage is 0/0, stopped the same way, and so did an AI car of an offline practice in 0/0 (eight AI cars: 6 m out,
then put back in its garage by the stuck car's way out, "garage-retired"). The port's choice `~AI Careful In Pit Lane`
(`ai_traffic.c` `lane_care`) measures "ahead" along the car's heading and "in its path" across the lane: a car leaving
its garage heads across the lane, both measure the same direction, and the safety car parked at its place 8 m along
the lane (281.45, -247.56) was "1.3 m ahead in its path": a ceiling of 0. A car more than 0.8 rad across its
waypoint's heading (the lane's file angle, `pit_file`) now follows no one until it turns along the lane. The offline
practice's car of 0/0 then went 729 m round, A's and B's AI too.

**How it was tried** (21 December 2026, the loopback, three `rfpc` with the smoke's frozen profile, Max Framerate 60,
`tools/join_garage.sh` of the test folder; harness 32/32 identical, smoke 544179a9f69b of 3,320 lines with 0 and 2
workers). After: A first at 289.80 / -242.57 on its machine (4.99 s), the host (5.05 s) and B; B first at
304.90 / -242.83 on its machine (59.98 s), the host (60.02 s) and A (60.46 s). Pictures: B's monitor without a picture
while it waits (59.69 s), B in its car at 2/0 (62.00 s), the host watching B at its first images (33.00 s).

## Track animations of the port (port choices)

(18 December 2026; `game/track_motion.c`, `game/track_fx.c`, `game/texanim.c` `timed_drawn`, `game/shaders.c`
`port_name`, the PC's `vk_prog_glsl.c` `motion_glsl`.) The game draws a track's scenery still, apart from its animated
maps (spec_circuits 11.0, "Animated maps of a region read while driving") and the objects its scene moves. Large scenes
need more to look alive: trees and grass that bend in the wind and lean
away from the cars, flags that wave, smoke and spray placed by the track, a ground that blends three details at each
texel, traffic lights that keep their cycle. The port adds them as its own choices, read from generic data of the track:
lines of its scene and a shader name, which the game ignores (a track that carries them still loads in the game). No
name of a material, a file or another game is in the code. A track without these data draws the same pictures, to the
pixel, with the choices on or off.

| Choice | PC | Vita | What it reads |
|---|---|---|---|
| `~Foliage Wind` | 1 | 0 | `SwayMaterial=` |
| `~Grass Pushed By Cars` | 1 | 0 | the `Push=` of a `SwayMaterial=` line |
| `~Waving Flags` | 1 | 0 | `FlagMaterial=` |
| `~Track Effects` | 1 | 0 | `EffectKind=`, `Effect=` |
| `~Terrain Detail Blend` | 1 | 0 | the shader name `L2TerrainT0T1T2T3` |
| `~Timed Texture Animations` | 1 | 1 | an animated stage of kind 7 |

The launcher shows the first, the third and the fourth in its Graphics page (Advanced, "Track animations"); the others
are a line of `rfpc.ini` (`~Name=0`). Every graphics preset keeps them on: what they cost is small (below), and the
effects follow the game's Special FX as its own smokes do.

**The scene's lines.** Lines outside any block of the scene's file, read with its other keys (an `IncludeFile=` works as
for them), one material a line, the last line naming a material taken:

- `SwayMaterial=<material> Fact=(x, y) [Push=(radius, strength)] [Weight=Height|U|-U|V|-V]`: each vertex of the
  material's meshes moves along the wind's direction by `s x Fact.x x 0.02 x w^Fact.y x (1 + sin(t + phase))`, the rule
  of the island's foliage, where `s` is the weather's wind at the ground (`sky_ground_wind`, a third of the clouds'
  wind) over 3 m/s, a light breeze being the formula's unit, held to 3; `t` the session's time in seconds; `w` the
  vertex's weight; `phase` its mesh's pivot's x + z (each instance its own), or a tenth of the vertex's own x + z for a
  mesh placed in the world (its pivot the world's origin: a gust going through the trees). The weight: `Height` (the
  default) the vertex's height above its mesh's pivot along the mesh's up axis, an instance placed at its foot (for a
  mesh placed in the world, above its primitive's lowest vertex); `U` or `V` the coordinate of its base uv pair, held to
  0..1; `-U` or `-V` one less it (a billboard whose top has v = 0: `-V`). With `~Grass Pushed By Cars`, `Push=` bends the
  vertex away from each of the eight cars nearest the camera within `radius` metres (measured across the up axis) by
  `strength x w x (1 - d / radius)^2`: the grass a car drives over lies down around it.
- `FlagMaterial=<material> Wave=(amplitude, waves, speed) [Weight=U|-U|V|-V]`: each vertex moves along its normal by
  `amplitude x w x s' x sin(2 pi x waves x w - speed x t + phase)`, `w` the weight (`U` by default: u = 0 at the pole),
  `s'` the ground's wind over 3 m/s held to 2, `phase` as above. Both faces of a cloth move together (the weight is
  signed by the side a face looks to). A flag needs vertices along its length (a cloth of 30 x 10 cells waves; a quad
  of two triangles cannot).
- `EffectKind=<name> Reaction=<a TDF reaction line>`: a look, written as a TDF's `Reaction=` line of a smoke's kind
  (`dust`, `dirt` or `tiresmoke`, with its `Tex=`, `Max=`, `Scale=`, `Growth=`, `ASDEnvelope=`, blending...); its
  texture is found as the track's are (the track's MAS files, then the game's). No car takes such a reaction: it is the
  track's own (`particles_add_own`, never shared with a reaction of the game's, even an equal one), in the table of
  the reactions the TDF fills (96 in all).
- `Effect=<kind> Pos=(x, y, z) Rate=<puffs a second> [Vel=(x, y, z)] [Spread=<m>] [Intensity=<0..1>] [Reach=<m>]`: a
  place that emits its kind's puffs, `Rate` a second, each within `Spread` metres of `Pos` in x and in z, at `Vel`
  (m/s, a tenth of it apart either way), its alpha times `Intensity`, while the camera is within `Reach` metres (600 by
  default); at most 64 puffs a place a frame. The puffs are drawn as the game draws its smokes; every draw of them is
  the port's own sequence (`xorshift_unit`), never the game's random tables: the simulation is the same with them.

**The terrain shader.** `L2TerrainT0T1T2T3`, a DX9 shader name of level 2 (ShaderLevel 3) that the port knows with
`~Terrain Detail Blend`: four stages, each on the uv set its stage names as the game's stages do: t0 the colour map,
whose alpha picks the detail, and t1, t2, t3 three detail maps. The pixel is
`t0.rgb x lerp(lerp(t1, t2, sat(2a)), t3, sat(2a - 1)) x 2`, a = t0's alpha (0: t1, 0.5: t2, 1: t3, blended between
them), opaque, lit as the game's DX9 diffuse; a detail map at mid-grey (128) leaves the colour as it is, as rFactor's
detail maps. Without the choice (the Vita: four maps in a program) the name is unknown, as to the game: the material
falls to its level 1, as for any shader the card cannot make.

**Timed animated maps.** An animated stage whose mode's low four bits are 7, a kind the game never steps (it shows its
order's first entry), plays by the clock alone with `~Timed Texture Animations`: entry `floor(t / period) mod n` of its
order, `t` the session's time, `period` one over the stage's rate, whether the mesh was drawn before or not. Two
materials whose orders are shifted keep their phase: the lights of a crossing (two images, off and on, and an order of
30 entries a second: the green `[1]*12 + [0]*18`, the amber `[0]*12 + [1]*3 + [0]*15`, the red `[0]*15 + [1]*15`, the
crossing road's shifted by 15). No stock file has a stage of kind 7 (the survey of every GMT of the installation:
kinds 0, 1, 2, 3, 5 and 6 only).

**Where it runs.** On the PC, in the vertex program (`GfxProgFeat.motion`, 1 a sway, 2 a flag): a moving material's
program reads one more uv pair, its motion pair (the weight and the phase) written at the lot's upload over the
layout's last pair (`motion_write`), and at each bind eleven rows of numbers (`motion_rows`: the wind and the time's
phase, the up axis, the line's numbers, the eight cars, all in eye space), written only for such a program and given
by `GfxMatParams.mo`, a pointer: every other material's block, cleared at each bind, stays its size. The depth prepass
leaves moving materials to the main pass; the sun's cascades draw them still (their shadows do not move); a moving
material takes no headlight projection. A material of a mod's own program, or already with four uv pairs, stays still.
The Vita's programs have no motion: its choices are 0, and the timed kind (one division a draw) is on.

**The log.** Only when the scene has such lines: "track motion: N materials sway (pushed by the cars), M wave, K lines
not kept" and "track effects: N kinds, P places, K lines not kept (~Track Effects)". A line not kept is a weight word,
a kind or a reaction the port does not take; with a choice off its lines are passed over without a word.

**Proofs** (18 December 2026, PC release, 1,280 x 720):

- a test layout of Essington_Long (its scene with the lines, four test objects of a folder mod): the trees' canopies
  sway and their trunks stay (weighted by `-V`, then by their height in a mesh placed in the world); the grass at the
  player's start lies down around his car; the flags wave seen from the side; two lamps of opposite orders (kind 7,
  2 s a step, `NIGHT_` materials) alternate red and green by day and at 22:00, lit at night; steam and a fountain's
  spray rise where placed; the test ground shows its three details blended by its colour map's alpha;
- a large test scene with the lines (68 foliage materials and 10 grass materials swaying, three placed
  effects): its palms, trees and hedges sway (the frames' differences: only the canopies), the steam rises at the
  start line by day and at night;
- the same pictures as without these data, to the byte, on Brianza_JR and Essington_Long (viewworld, `timescale=0`,
  mips off), the choices on and off; the smoke's 3,320 `sim` lines at 0 and 2 workers identical to `main`'s
  (`5b41c3defaf9`), the harness's 32 outputs identical to `main`'s;
- the cost (`tools/perf_bench.py`, RTX 4090, 1,920 x 1,080 for High and 1,248 x 702 for Low with the presets' own
  settings, seven AI cars, cockpit, TV and trackside views, by day and at 22:00, one run each): on the island the
  six choices on against off, a frame +0.00 to +0.05 ms (3.2 to 4.6 ms), the card's time +0.01 to +0.08 ms, the
  longest driving frame 9.2 to 11.2 ms off and 10.0 to 12.8 ms on, no frame above 50 ms; its 78 swaying
  materials' motion pairs are 40 MiB more vertices (647 MiB against 607) and the track's loading takes 0.1 to
  1.5 s more (20 s); on Essington_Long, which has none of these lines, by day, three passes each, `main`'s and this
  branch's in turn: a frame 2.78 to 2.79 ms against 2.80 to 2.81 (High) and 2.65 to 2.71 against 2.64 to 2.65 (Low),
  the card's time and the loading (2.1 s) the same, the longest driving frame 6.5 to 6.8 ms against 6.2 to 8.0 (High)
  and 6.5 to 13.3 against 6.1 to 7.0 (Low, the 13.3 a pass slower throughout, the card too): within each side's own
  spread. A first measure, in another window, gave this branch +0.03 to +0.04 ms a frame, `main`'s own frame moving
  as much from one window to the next (2.77 to 2.80 ms); the motion's rows, which made every material's block 176
  bytes larger (cleared at each bind), are apart since (`GfxMatParams.mo`).

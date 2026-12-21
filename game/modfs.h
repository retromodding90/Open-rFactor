/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Mod archives (a port feature, the player's wish; port choice ~Mod Archives, PORTING "Mod
   archives (port choice)"). The .zip files of the game's Mods folder (<game>/Mods, read only; a folder at its
   top is read as a mod too, below, nothing deeper) are mounted, at the start, as if their content were unpacked under
   the game's folder: every reader of the game sees their files through plat.h's file functions, which this layer
   implements over the machine's own (plat_sys_*): a file's search, a folder's listing (the vehicles, the tracks, the
   rFm, the talents, the sounds...), the MAS of a SearchPath, the names compared as name_fs_cmp compares them. A folder
   of Mods is read the same way (~Mod Folders, below).

   - Where an archive's content starts: modarc.h, arc_mounts (GameData\, rFactor\GameData\, Vehicles\, Locations\...).
   - Conflicts (the player's rule): the archive that holds the rFm of the series in use (the
     selected mod, modfs_select) is read first, before the game's folder and the other archives, as the game reads the
     files of a mod unpacked over its folder; an archive without an rFm never is. For the other files a file of the
     game's folder is read before any archive's (the machine's file functions are asked first; with Mods folder only,
     below, only a file of the game's own content or one outside the catalogue's folders), and between two
     archives the one last in alphabetical order (the names without case) is read: zz_patch.zip replaces what it holds.
     An entry made over another archive's file (modarc.h ArcOver: the launcher's rain tyres) is read above the file
     the rule gives only when that file is the very one it was made over. The log lists the conflicts.
   - A stored member is read where it is, inside the archive; a deflated one is unpacked once into the port's cache
     (plat_cache_dir()/mods/<the archive's key>/), never into the game's folders, at the first time it is opened. The
     cache of an archive is made again when the archive's size or date changes, and removed when the archive is gone.
   - A 7z is never mounted (the author's decision of 8 December 2026: its blocks are unpacked whole before any of its
     files is read, minutes at a first start on a laptop): the log says so; Open-rFactor.exe converts it to a zip at
     its start.
   - Nothing is ever written in an archive or under its files: a write goes to the machine as before (plat_sys_open).
   - A RAR archive is not read (the UnRAR licence is not an open-source licence): the log says so and asks for a
     .zip.
   - Mods folder only (port.h PORT_MODS_FOLDER_ONLY, without a key: always on; the user's wish; PORTING "Mods folder
     only (port choice)"): under rFm, GameData\Vehicles, GameData\Locations and GameData\Talent a loose file or folder
     of the game's folder that is not the game's own content (stocklist.h) is not there for the port: not listed, not
     opened, not stat'ed, never read before an archive's file of the same path (the archives' rule below it is
     unchanged). The rest of the game's folder is read as before.
   Without an archive in Mods (or with ~Mod Archives 0) nothing is mounted, and every call is then the machine's own,
   but for the loose files Mods folder only leaves out. */
#pragma once

#include "common.h"

#include <stddef.h>
#include <stdint.h>

typedef void (*ModfsLog)(const char *line);

/* Mods folder only (port.h PORT_MODS_FOLDER_ONLY; called at the start, before modfs_mount): on 1, the loose files and
   folders of root that are not the game's own content under the catalogue's four folders are left out (above). The
   log gets one line for each item left out (the top-most: a mod's folder once, not its files), then a count. Returns
   the items left out (0 when off). Called once, on the main thread, before any other thread reads a file. */
int modfs_only_mods(const char *root, int on, ModfsLog log);
/* 1 when the loose file or folder at path (absolute) is left out by Mods folder only. */
int modfs_loose_ignored(const char *path);

/* Mounts the archives of <root>/Mods. mode: 0 none, else the .zip files (port_value of PORT_MOD_ARCHIVES, read at
   the start). disabled: the archives' file names the player turned off, '|' between them
   (plat_mods_disabled()). The log gets one line per archive, the conflicts, the index and the cache. Returns the
   number of archives mounted. Called once, on the main thread, before any other thread reads a file. */
int modfs_mount(const char *root, int mode, const char *disabled, ModfsLog log);
/* The archives of the Mods folder mounted again (a download added one there, netdl.h): the index made again under its
   lock (every reader on any thread waits meanwhile), the series' archive chosen again for rfm_path. The number of
   archives mounted, -1 when the mod archives are off (~Mod Archives 0: no archive is read). */
int modfs_remount(const char *root, const char *disabled, const char *rfm_path, ModfsLog log);
/* The lines kept since the last call (the unpacking done on any thread: what, how long, how big) written to the log
   by the calling thread. */
void modfs_flush(ModfsLog log);
/* The number of archives mounted. */
int modfs_count(void);

/* What a change of the series' archive changed: the files read from another place than before, and of them those
   under GameData\Vehicles, GameData\Locations or rFm (or a VEH, GDB, rFm anywhere: the catalogue's), the sounds (.wav,
   .mp3, .sfx), the MAS files and those under UIData; the time the change took. */
typedef struct ModfsChange {
    int files, catalog, sounds, mas, ui;
    unsigned us;
} ModfsChange;
/* The series in use (PORTING "Mod archives (port choice)"): rfm_path, the full path of its rFm file ("" none). The
   archive whose member is that file (the game's folder does not have it) becomes the series' archive: its files are
   read before the game's own and the other archives'. At the start with the profile's series, before the menus read
   their files, and each time the game opens a mod (apps.c open_mod); on the main thread, while nothing is loading.
   Returns the series' archive (-1 none); out (may be 0) tells what changed, and the log gets one line when it did. */
int modfs_select(const char *rfm_path, ModfsLog log, ModfsChange *out);
/* ~Mod Menus (port.h; read at the start, before the first modfs_select): 1 the series' archive's files under UIData
   (the menus: UI.OSC, its MAS files) read first too, as the game with the mod unpacked over its folder; 0 (the default)
   every file under UIData read as without a series' archive: the game's menus whatever the series. */
void modfs_set_menus(int on);
/* ~Mod Series Apart (port.h; read at the start, before the first modfs_select), while a mod's series is chosen:
   2 (the default) another series' mod (an archive with an rFm) is not read at all, neither in its own folders nor in
   the game's (its folders that hold nothing read are not there either): the series sees the game, its own archive
   and the archives without an rFm, as with its mod alone in the game's folder; 1 only its files in the game's own
   folders (GameData\Shared, GameData\Talent, GameData\Vehicles' common files, UIData with ~Mod Menus 1, a stock
   folder...) are not read; 0 every archive's file read by the rule above. rFm's files are every series'. The game's
   own series (no series' archive) read every archive. */
void modfs_set_apart(int mode);
/* The folders of Mods (port choice ~Mod Folders; docs/MODS.md, "A mod as a folder (for modders)"; PORTING "A folder of
   Mods as a mod"). A folder at the top of Mods or of a category (Mods\<name>\, Mods\Series\<name>\...; Set aside,
   Downloading, Showrooms, Servers and the categories, Open-rFactor's own, and a name starting with a dot are never
   mods) is mounted as an archive would be: its walk is its list (modarc.h
   ARC_DIR), its content found where an archive's is, in the archives' order as the zip it is packed into (<name>.zip,
   just before an archive of that name), with the same rules of conflicts and of the series' archive. Its files are
   opened, stat'ed and read where they are, as they are at that moment (a file changed is seen at its next opening: the
   next session's load), never cached, never written; the names (a file added or removed) are read again at the next
   mount (the next start). An archive whose name without its extension is a mounted folder's is left for it (the log
   says so). Offline only (the user's decision): modfs_set_folders(0) before a mount or a remount (the multiplayer, the
   dedicated server) reads the archives alone, the folders not even walked; -1 the same for the port choice ~Mod Folders
   0 (the log says which). 1 (the default) reads them. */
void modfs_set_folders(int mode);
int modfs_folders(void);
/* The folders of Mods that may be mods at the last mount (mounted, empty, turned off, or not read because the rule is
   off: the remount that switches the rule changes nothing without one). */
int modfs_folder_count(void);
/* A session loads (main.c): with a folder mounted, the generation changes (modfs_generation), so that what a reader
   keeps of a file (a MAS's directory) is checked against the file as it is now, the modder's changes read. */
void modfs_folders_fresh(void);
/* A folder of root's Mods (mounted or not) holding a series' rFm of that file name (under an rFm folder at most 4
   folders down, the folders GameData, UIData, Vehicles and Locations not walked): 1 and the folder's name. The
   multiplayer's message ("This mod is a folder"). */
int modfs_folder_has(const char *root, const char *file, char *folder, size_t cap);
/* The categories of Mods (game/modplace.h; docs/MODS.md, "The categories of the Mods folder"; PORTING "Mod archives
   (port choice)"): Mods/Series and Mods/Locations hold archives and mods' folders read exactly as those of its top:
   the same order (their names, wherever they are), the same conflicts, DisabledMods and the cache by name. A name is
   one mod: when two places have it, the first of the top, Series and Locations is read, the others are not (the log
   says so). The place in root's Mods of the archive file named name (its path under Mods: name at the top,
   "Series/<name>" or "Locations/<name>" in a category; rel may be 0): 1, 0 none. The multiplayer finds the player's
   own archive of a server's name with it (netdl_client.c), and a name taken for a download. */
int modfs_find_archive(const char *root, const char *name, char *rel, size_t cap);
/* 1 when rel, a path under Mods, is a server's copy kept apart (under Mods/Servers, MODFS_SERVERS below), not the
   player's own archive. */
int modfs_session_copy(const char *rel);
/* Changed each time modfs_select changes a file read: what a reader keeps of a file (a MAS's directory) is read
   again when it changed (mas.c). */
unsigned modfs_generation(void);
/* The series' archive's file name, "" none. */
const char *modfs_selected(void);
/* 1 when the port reads the file at path from a mod archive (the series' archive's file before the game's own, or a
   file the game's folder does not have): the steering pack is for the game's own cars only (steering.c). */
int modfs_from_archive(const char *path);
/* 1 when an archive has a file at path (its full path under the game's root) that the series in use does not read
   (~Mod Series Apart: another series' mod's, none read in its place), 0 else: the catalogue keeps its cache's record
   for the series that reads it. */
int modfs_unseen(const char *path);
/* Port tool (the track survey): the file name of the archive the port reads the file at path from (as
   modfs_from_archive decides it), 1; 0 when it is read from the machine's folders. */
int modfs_archive_of(const char *path, char *name, size_t cap);
/* The same, and the archive's file (its full path: a session's copy is under Mods/Servers; fcap 0 none). */
int modfs_archive_file(const char *path, char *name, size_t cap, char *file, size_t fcap);

/* The multiplayer session's archives (docs/MULTIPLAYER.md, "Same name, other content"; netdl.h): during a session the
   track and the cars are the server's archives, each known by its name and its fingerprint. paths: the archives, under
   Mods, that hold them on this machine, in the server's order (the series' archive last): the player's own when it is
   the same (its name and its fingerprint), else the copy a download made (Mods/<name> when that name was free, else
   Mods/Servers/<its fingerprint>/<its name>, never over the player's file), then the items' archives a download made.
   Their files are read before the series' archive and every other archive (UIData aside: the menus stay the player's),
   by the server's own rule among them (the last in this order) and with the game's folder (the game's file first,
   except under the session's series' archive); the series' archive becomes the session's one that holds the series'
   rFm. A copy under Mods/Servers is mounted only while it is
   in the session (MODFS_SERVERS is never a mod, offline or online). n 0 ends the session (the player's own rules
   again). Returns the files read from another place than before (out may be 0), 0 when the set is the same, -1 when
   the index must be made again (a server's copy to mount or to leave): the caller calls modfs_remount. Main thread,
   while nothing loads.
   Protocol 22 (the views): a session's archive the player has otherwise than the server (another of its name, which the
   server cannot send whole) is read as the server's: views[v] names it (rel, one of paths), the parts that follow it in
   paths (parts_first, parts_n: the server's members it lacked or had otherwise, kept apart under Mods/Servers, read
   above it) and keep, the server's members under GameData and rFm it has the same (modfs_keep_key of each one's path
   as mounted, size and CRC-32; sorted, copied here): its other members there are hidden while the session lasts (the
   server's archive has them otherwise or not at all), its parts and it read as one archive (the series' archive one of
   them holds is the group). A view that comes, changes (its digest sum) or goes makes the index again (-1). */
#define MODFS_SESSION_MAX 128
#define MODFS_SESSION_PATH 112
#define MODFS_SERVERS "Servers"
#define MODFS_VIEWS 16
typedef struct ModfsView {
    char rel[MODFS_SESSION_PATH];
    int parts_first, parts_n;
    const uint64_t *keep;
    int nkeep;
    uint64_t sum;
} ModfsView;
/* A member's key for a view: its path under the game's folder as mounted (the archive's name through its mounts, in
   UTF-8, before the machine's code page; its case aside), its size and CRC-32. */
uint64_t modfs_keep_key(const char *rel, uint64_t size, uint32_t crc);
int modfs_session(const char *const *paths, int n, const ModfsView *views, int nviews, ModfsLog log, ModfsChange *out);
/* 1 when the file at path is read from one of the session's archives (the catalogue keeps that track of a name). */
int modfs_session_has(const char *path);
/* The size and CRC-32 of the file plat_open gives at path when it is a zip's member (its central directory's record,
   nothing read), 1; 0 otherwise (the caller reads the file). The multiplayer's comparison of a server's files (netdl.c). */
int modfs_member_crc(const char *path, uint64_t *size, uint32_t *crc);
/* The downloads' zip members sent as they are (docs/MULTIPLAYER.md, "The downloads' speed"; netdl.c): when the file
   plat_open gives at path is a deflated member of a zip of the Mods folder, its archive's path, its compressed bytes'
   first byte in it and their count, its unpacked size and its CRC-32 (the archive's central directory's), 1; 0 for a
   file of the machine's folders, a stored member or none. The compressed bytes are then read from the
   archive with plat_open and plat_pread, never unpacked. */
typedef struct ModfsRaw {
    char archive[PATH_CAP];
    uint64_t at, packed, size;
    uint32_t crc;
} ModfsRaw;
int modfs_member_deflated(const char *path, ModfsRaw *out);
/* Port tool ("carsurvey"): the first n bytes of the file plat_open gives at path, without unpacking a compressed member
   into the cache (its start inflated in memory). The count read. */
size_t modfs_peek(const char *path, void *buf, size_t n);
/* The showrooms (a port feature, the user's wish; docs/MODS.md, "Showrooms"; PORTING "The showroom picked (port
   choice)"). Mods/Showrooms is Open-rFactor's own folder (never a mod: not mounted as one offline, online or by the
   dedicated server): each zip or folder in it that holds a Vview.scn somewhere (any depth, without case) is a
   showroom pack, named by its file's or folder's name (an archive's without its extension). The folder of its
   shallowest Vview.scn is its base: a folder's is read in place, an archive's files under that folder are mounted at
   each mount (modfs_mount, modfs_remount) as <root>/Mods/Showrooms/<its name>/, nowhere else; the log gets one line per
   pack. modfs_showroom: the base of the pack of that name (without case), absolute, 1; 0 when the last mount found none
   (none there, no Vview.scn in it, a 7z, ~Mod Archives 0: nothing of Mods is read). */
int modfs_showroom(const char *name, char *base, size_t cap);
/* The pit crews (a port feature, the author's wish of 16 December 2026; docs/MODS.md, "Pit crews"; PORTING "Pit crews
   from the Mods folder"). Mods/PitCrew is Open-rFactor's own folder (never a mod, as Mods/Showrooms), with a folder
   per kind of car: GT, F1 and NASCAR (kind k of modfs_crew_kind, in that order). Each zip or folder in a kind's folder
   that holds a crew.ini somewhere (any depth, without case) is a crew set's pack, named by its file's or folder's name
   (an archive's without its extension); the folder of its shallowest crew.ini is its base, read and mounted as a
   showroom's (above) as <root>/Mods/PitCrew/<kind>/<its name>/. A kind's folder that holds a crew.ini itself is its
   own pack (the set's files put there loose), named by its kind. modfs_pit_crew: kind k's pack (its own, else the
   first by name), its name and its base (absolute), 1; 0 when the last mount found none. */
#define MODFS_PIT_CREW "PitCrew"
#define MODFS_CREW_KINDS 3
/* Its kinds' folders, in the order of modfs_crew_kind (the launcher names them too). */
#define MODFS_CREW_GT "GT"
#define MODFS_CREW_F1 "F1"
#define MODFS_CREW_NASCAR "NASCAR"
/* The HUD widgets of the players (a port feature; docs/MODDING_WIDGETS.md, "A widget's folder"; hudwidgets.h).
   Mods/Widgets is Open-rFactor's own folder (never a mod, as Mods/Showrooms): each zip or folder in it that holds a
   widget.ini somewhere (any depth, without case) is a widget's pack, named by its file's or folder's name (an
   archive's without its extension), its base the folder of its shallowest widget.ini, read and mounted as a
   showroom's (above) as <root>/Mods/Widgets/<its name>/. modfs_widget: pack i (folders first, then archives, each by
   name), its name and its base (absolute), 1; 0 past the last. modfs_widgets_changed: 1 when Mods/Widgets' listing (its
   names, an archive's size and date) is no longer the one the last mount read (a pack added, changed or taken out). */
#define MODFS_WIDGETS "Widgets"
/* The shelves of Open-rFactor's own packs: Mods/Showrooms, Mods/PitCrew's kinds, Mods/Widgets (modfs_rooms.c). */
enum {
    MODFS_SHELF_SHOWROOMS = 0,
    MODFS_SHELF_CREW = 1,
    MODFS_SHELF_WIDGETS = MODFS_SHELF_CREW + MODFS_CREW_KINDS,
    MODFS_SHELVES
};
int modfs_widget(int i, char *name, size_t name_cap, char *base, size_t cap);
int modfs_widgets_changed(void);
/* Kind k's folder's name under Mods/PitCrew ("GT", "F1", "NASCAR"), "" past them. */
const char *modfs_crew_kind(int k);
int modfs_pit_crew(int k, char *name, size_t name_cap, char *base, size_t cap);
/* Kind k's pack's print (docs/MULTIPLAYER.md, "The pit crews online"), read now: SHA-256 of an archive's bytes; of a
   folder's files under its base (the folder of its crew.ini; names starting with a dot left out, 16 levels and 4096
   files at most), by their names relative to it in byte order, '/' between folders, each its name, a zero byte, its
   bytes and their count (8 bytes, least significant first). 1 made; -1 made of what could be read (a file not read
   whole, too many files); 0 no pack (out all zero). */
int modfs_pit_crew_print(int k, uint8_t out[32]);
/* Port tool (test word "modcheck"): every name the archives and the game's folder both have, read now through
   plat_open: its bytes' CRC-32 against the member the rule gives and against the game's loose file, one line for each
   file whose two versions differ, then the counts. */
void modfs_check(ModfsLog log);

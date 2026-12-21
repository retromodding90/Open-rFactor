# Mods as archives: a player's guide

Open-rFactor reads a mod from its archive, without unpacking it into the game's folders: one `.zip` file per mod in a
folder called `Mods`, at the root of your game's folder (a `.7z` is converted to a zip by the launcher: below, "The Mods
folder repaired at the start"). Your `GameData` stays as it is, and removing a mod is
taking its archive out. This is a feature of Open-rFactor, not of rFactor itself: the original game does not see these
archives. How it works, for developers: [PORTING.md](PORTING.md), "Mod archives (port choice)".

**Only the `Mods` folder counts** (since 3 December 2026; always since 8 December 2026: no setting turns it off). rFactor's own
content stays as it is: its six series (OWChallenge06, NSCRS06, SRGrandPrix05, Panoz, Lienz2006, ANY_DEV_ONLY), their
cars and their tracks. A mod unpacked into the game's folders ("installed loose": its folder in `GameData\Vehicles`
or `GameData\Locations`, its file in `rFm`, a car or a track added to one of the game's folders, talents added to
`GameData\Talent`) is ignored: its series, cars and tracks do not appear, offline, online and on a dedicated server.
`log.txt` names each one (`mods: GameData/Vehicles/MyCar/: not in Mods: ignored (a folder installed loose; Mods
folder only)`), and the launcher's Mods page lists them under **Mods installed loose**. To play it, put it in `Mods` as
an archive (the launcher's **Pack a mod from a folder** makes one from its folder). In an Open-rFactor copy, a track
installed loose becomes a zip of `Mods\Locations` by itself when the launcher starts (below, "The categories of the
Mods folder"). For developers: PORTING.md, "Mods folder only (port choice)".

## Adding a mod

1. Find the `Mods` folder at the root of your game's folder (beside `GameData`, `UIData`, `rFm`). An Open-rFactor copy
   made by the installer has one already; in your own rFactor installation, make it yourself.
2. Put the mod's archive there as you downloaded it: `Mods\MyMod.zip`. Nothing to unpack. You may also put it in one
   of the two categories, `Mods\Series` or `Mods\Locations` (below, "The categories of the Mods folder"); in an
   Open-rFactor copy the launcher puts it there itself at its next start.
3. Start Open-rFactor. Its cars, tracks and series appear in the menus as if the mod were installed.

The archive may start where mods usually start: `GameData\…` (with `rFm\…` beside it), `rFactor\GameData\…`,
`Vehicles\…` or `Locations\…`, a folder around them (`MyMod v1.2\GameData\…`), or a car's or a track's own folder.
Open-rFactor finds where its content begins. `log.txt` (Open-rFactor's log, in its `run` folder) says how each archive
was read, for example:

```
mods: MyMod.zip: zip, 412.0 MiB, 1830 files mounted (...), "rFactor/" as the game's folder; brings 24 VEH, 1 GDB, 1 rFm
```

## The categories of the Mods folder

`Mods` has two folders to sort the mods in, **`Mods\Series`** and **`Mods\Locations`** (since 10 December 2026): an
Open-rFactor copy has them, and you may make them in your own installation. Open-rFactor reads the archives and the
mods' folders in them exactly as those at the top of `Mods`:

- **`Mods\Series`**: the mods that bring a series (an rFm) or cars;
- **`Mods\Locations`**: the mods that bring tracks only.

Where a mod lies changes nothing in the game:

- **A name is one mod, wherever it is in `Mods`.** The order of the archives (which one wins a conflict: below) is the
  alphabetical order of their names, whatever their folder: `zz_MyMod_patch.zip` in `Mods\Series` still comes after
  `MyMod.zip` at the top. An archive turned off stays off when it moves (`DisabledMods=` keeps names), and its cache is
  kept.
- **Two mods of the same name in two places**: only the first of the top of `Mods`, then `Mods\Series`, then
  `Mods\Locations` is read; the other is not (`log.txt`: `mods: Series/MyMod.zip: not read: MyMod.zip of the same name
  is ...`, and the Mods page says so under it). Rename one of them.
- A category holds archives and mods' folders as the top does: a folder in it is a mod's folder (below, "A mod as a
  folder (for modders)"), and nothing deeper is a mod of its own (`Mods\Series\Old\MyMod.zip` is ignored).
  `Mods\Showrooms`, `Mods\PitCrew` and `Mods\Servers` keep their own roles; `Series` and `Locations` are never a mod's
  name.
- **Online** a server's archives are found in any of the three places, and the protocol is the same: a player whose
  mods lie in the categories plays with a server of an earlier version, and the other way round.

**In an Open-rFactor copy, the launcher sorts `Mods` at each start** (the author's decision of 10 December 2026), after
the conversions (below, "The Mods folder repaired at the start"), without a question:

- every **track installed loose** in the copy's `GameData\Locations` (a folder there that is not one of rFactor's own
  tracks and holds a GDB) becomes `Mods\Locations\<its folder>.zip`: its files packed at their game paths (the MAS files
  stored), the zip read back whole and every file compared with its loose file (its size and CRC-32), then its loose
  files are deleted, track by track. rFactor's own tracks are never zipped nor touched, nor a mod's file added inside
  one of them (the Mods page lists it under **Mods installed loose**). A track is left as it is, with the reason said at
  the end, when `Mods` already has its name, when one of its files is in use or cannot be read, when it holds a link to
  a file elsewhere, when the disc lacks room, or when the check fails: then nothing is written and nothing deleted.
  Each track zipped is written, dated, in the copy's `rfpc\mods.log`, with its files' count;
- every zip and mod's folder at the top of `Mods` that brings an rFm or a car moves into `Mods\Series`, one that
  brings tracks only into `Mods\Locations`. A mod in which nothing tells (textures or sounds alone, a patch of menus)
  stays at the top, and the Mods page says why under it; Open-rFactor's own archives (`~Open-rFactor rain tyres.zip`,
  Car Tool's zips of wipers, any name starting with `~`), a showroom, an archive the port does not read as it is, and
  a mod whose name is already in a category stay at the top too. Nothing moves while the copy's game, Car Tool or
  dedicated server runs.

**The cars and series installed loose are not zipped by themselves**: a series' rFm is joined to its cars by a guess
(its name, its Vehicle Filter), its cars often lie in several folders of `GameData\Vehicles` or inside rFactor's own,
and a deletion cannot be undone. Put their archive in `Mods` as you downloaded it, or make one with **Pack a mod from a
folder**.

In your own rFactor installation the launcher moves nothing and zips nothing: put each mod where you like.

## What works and what does not

| Archive | Read? |
|---|---|
| `.zip`, stored or compressed (deflate, the usual zip), larger than 4 GB too | yes, on the PC and the PS Vita |
| `.7z` | **no** (since 8 December 2026): its blocks are unpacked whole before any of its files can be read, minutes at a first start on a laptop. In an Open-rFactor copy the launcher converts it to a zip by itself when it starts (below, "The Mods folder repaired at the start"); in your own rFactor installation it says so: pack the mod again as a zip |
| `.zip` with another compression (bzip2, LZMA, zstd...) or a password | no: the log names the files, and the launcher says so when it starts; unpack the mod with your archiver, then pack its folder again (the Mods page's **Pack a mod from a folder**) |
| `.rar` | **no**: the licence of the RAR decoder does not allow it in Open-rFactor. In an Open-rFactor copy the launcher converts it to a zip by itself when it starts, with an unpacker of your PC (below, "The Mods folder repaired at the start"); in your own rFactor installation, unpack it with any archiver, then pack its folder again as `.zip` |

- **The mod of the series you chose wins.** The archive that holds the rFm of the series in use (the one picked in
  the game's series list, or your profile's when the game starts) is read first: its files replace the game's own and
  those of the other archives, as if it were unpacked over the game. Choose another series and its own archive (or the
  game's files) wins instead.
- **Each series sees its own mod only** (since 21 December 2026). While you choose a mod's series, no file of another
  series' mod (another archive with an rFm) is read: not its cars, its tracks, its drivers, its sounds or its menus,
  nor what it puts into rFactor's own folders (shaders in `GameData\Shared`, drivers in `GameData\Talent`...). The
  series sees rFactor's own files, its own mod and the mods without a series of their own (the tracks of
  `Mods\Locations`, the showrooms, a patch), as if its mod were the only one in the game. A mod made to need another
  series' files shows what it holds alone: EnduRacers' SP3, a service pack of their Endurance Series, lists no car
  unless the base mod's files are in the same archive (or the same folder of `Mods`), and the log's `rFm scan:` line
  names the files its cars miss.
  rFactor's own series see every mod's files, as before. Online, the server's series follows the same rule. For
  developers: PORTING.md, "Each series' mod apart (port choice)" (`~Mod Series Apart`, 2).
- **The menus stay the game's** unless you turn on *Mod menus* (the launcher's Mods page, or `~Mod Menus=1` in
  `rfpc.ini`): a mod that brings its own menus (its files under `UIData`, such as a different `UI.OSC`, or a menus'
  folder of its own that its rFm names, as GTPC's `UIData\PTC`) then shows them while its series is chosen, from the start or as soon as you choose the series in the menus (no restart: you stay on
  the same page when its menus have it). Off (the default), the game's menus whatever the series.
- **For the other archives, a file of rFactor's own in the game's folders wins.** If `GameData` already holds one of
  rFactor's own files an archive also has, the game's file is read, except while that archive's series is chosen (the
  log and the launcher's Mods page list such conflicts). A loose mod's file never wins: it is ignored (above).
- **Between two archives, the one last in alphabetical order wins** (except the series' archive, which wins while its
  series is chosen). To patch a mod, put the patch in an archive whose name sorts after it: `zz_MyMod_patch.zip`
  replaces the files it holds.
- **Nothing is written in an archive.** Your setups, profiles and results go where they always went.
- **A mod's `RealFeelPlugin.ini`** (the settings of the Real Feel force feedback, at the root of its archive) is read
  only while that mod's series is chosen, and a `RealFeelPlugin.ini` you put yourself at the root of your game's folder
  is always read instead (since 14 December 2026; for developers: PORTING.md, "Force feedback: Real Feel", point 8).
- **A compressed file is unpacked once** into Open-rFactor's cache (its `run\cache\mods` folder), the first time the
  game opens it, never into `GameData`. The first start after adding a big compressed mod takes longer (a few seconds
  for hundreds of MB); the next ones do not. A changed archive is unpacked again, a removed one has its cache removed.
  The files stored without compression (as `.mas` files usually are in a packed mod) are read where they are, with no
  cache at all.
- A folder at the top of `Mods` (or of one of its categories: above) is read as a mod, as its zip would be (below, "A
  mod as a folder (for modders)"); nothing deeper is a mod of its own: `Mods\Old\MyMod.zip` is ignored.
- **In a multiplayer session, the server's archives win.** While you are on a server, its archives (the ones that hold
  its series, its track and its cars) are read before every other archive of yours, even the series' one, so that you
  drive exactly the server's track and cars when you have another mod of the same name (below, "A server's archive of
  the same name").

## A server's archive of the same name

Two mods can carry the same name (two repacks of a track called `C1`, a `C1.zip` that is not the server's). On a
server, Open-rFactor never decides by a name: each archive of the server is known by its name and its fingerprint (its
size and its list of files with their checksums), and your game uses the server's for the whole session.

- **Your archive is the server's** (the same name, the same fingerprint): it is read first for the session, nothing is
  downloaded.
- **You have no archive of that name**: the download box offers it, and it is kept as `Mods\<its name>`, as before.
- **You have another archive of that name**: the box offers the server's, and it is kept apart, in
  `Mods\Servers\<its fingerprint>\<its name>`. Your own `Mods\<its name>` is never replaced: offline and on other servers
  you keep driving yours. The next time you join that server, the copy is found again and nothing is downloaded.
- **Another archive of yours holds a track or a car of the same name** (`ZZ_C1.zip`, or the mod of the series you
  chose): the server's archive is downloaded all the same and read first during the session.
- **The server cannot send its archive whole** (it holds a program, for instance) **and you have another archive of that
  name** (a newer or an older version): only the files of the server's archive that differ from yours, or that you lack,
  are downloaded, kept apart in `Mods\Servers` (the box: "Differences in C1.zip"); your archive is never written. During
  the session your archive is read as the server's: its files the same as the server's are read, its other files of
  cars and tracks are hidden, the server's are read above it. The next time you join, the copies are found again and
  nothing is downloaded. A program or a file the game does not read is never sent (the log names it); a file of the
  game's that the server cannot send (a name or a size off the rules) stops the join ("con.tga of C1.zip cannot be sent
  by the server.").
- **The server cannot send its archive whole and you have none of that name**: the files of its track or its cars that
  you lack, or that differ from yours, are downloaded one by one, the ones that differ kept in `Mods\Servers` too.
- **You refuse the box**, or the download fails: you do not join, and the failure page says which archive the server
  needs.

`Mods\Servers` belongs to Open-rFactor: what is in it is read only while you are on the server it came from. Each copy
has a small note beside it (`copy.ini`: which archive, which server, when it was downloaded and last read), and the game
deletes the copies it no longer needs, at its start and back at the menus after an online session (never while you are
on a server):

- a copy whose very archive you now have in `Mods` under its name (you installed the server's version);
- a copy no session read for 30 days;
- when the copies take more than 10 GB, the ones read longest ago, until they are back under it.

`log.txt` says which copy went, how big it was and why. A copy deleted is downloaded again the next time you join its
server (the download box, as for any download). Only the copies with their note are ever deleted: a file you put in
`Mods\Servers` yourself is left. The launcher's Mods page shows how many copies there are and how much they take
(**Servers' copies**), and **Empty…** deletes them all at once, after a question (not while the game runs).

## The best archive: a zip with its MAS files stored

Open-rFactor reads the zips above, but not all as quickly:

- a **zip whose MAS files are stored** (not compressed again: a MAS is already the game's own archive, and it holds
  nearly all of a mod's bytes) is read where it is: its MAS files never go into the cache, only its small compressed
  files (a car's VEH, HDV and INI files, a track's GDB) do, the first time the game opens them. The PS Vita reads it
  too. The launcher's **Pack a mod from a folder** writes such zips;
- a zip whose MAS files are compressed has each of them unpacked into the cache the first time the game opens it.

A 7z was worse (read until 8 December 2026): the first file the game opened in a block brought the whole block into
the cache, and 7-Zip usually puts a whole mod in one block. rTrainer and Brianza packed by 7-Zip at its level 9: 1.2 s
of unpacking and 88 MB of cache at the first start, against 0.01 s and 2 MB for the same two as zips with their MAS
files stored; a large car mod took minutes on a laptop before its first frame. It is no longer read.

The launcher converts a 7z, or a zip whose MAS files are compressed, into a zip with its MAS files stored: by itself
when it starts (below, "The Mods folder repaired at the start"), or on the Mods page.

## The launcher's Mods page (PC)

`Open-rFactor.exe` has a **Mods** page:

- it lists the archives of `Mods`, their size, what each brings (cars, tracks, rFm files) and its conflicts, grouped by
  where they are when a category holds one (the top of `Mods`, `Mods\Series`, `Mods\Locations`: above, "The categories
  of the Mods folder"); a mod that stays at the top, or that is not read because another place has its name, says so
  under its name;
- a switch turns an archive off without moving it (saved in `rfpc.ini` as `DisabledMods=`);
- **Pack a mod from a folder** (in an Open-rFactor copy): choose an unpacked mod's folder, and the launcher writes
  `Mods\<name>.zip` with everything where the game expects it, then checks that the game sees the mod. The folder you
  chose is not changed;
- **Mods installed loose** (when mods lie unpacked in `GameData` or `rFm`): the card names each one with its files and
  its size, says that Open-rFactor does not read them, and how to play one: put it in `Mods` as the archive it came in,
  or as a folder that holds its `GameData` and `rFm` folders (offline only: below, "A mod as a folder (for modders)");
- **Servers' copies** (in an Open-rFactor copy): the archives servers sent that are kept apart in `Mods\Servers` (above,
  "A server's archive of the same name"), how many and how much, and **Empty…** to delete them after a question;
- **Showrooms**: the showroom shown in the menus of every series (below, "Showrooms");
- **Tidy a mod installed loose** (hidden for now, since 4 December 2026, until it works for every mod): the page lists
  the mods unpacked into `GameData` or `rFm` that Open-rFactor ignores,
  one row each (a car's or a track's folder with its rFm files, an rFm alone with its pictures, files added to a
  folder of the game), with **Tidy** (in an Open-rFactor copy): the mod is packed into `Mods\<name>.zip` and checked;
  then, if you agree, its loose files are deleted;
- **Convert to zip** (in an Open-rFactor copy): a 7z, a RAR, or a zip whose MAS files are compressed, has a
  **Convert…** button under its name (and the card **Convert all…** when there are several). First a question says what becomes what, the size now and about the
  size after; nothing is written before you answer it. Then the launcher writes the zip beside the archive (its MAS
  files stored, the rest compressed, the same paths, folders and dates), reads it back whole and checks every file
  against the archive's (its size and SHA-256); only then the zip takes its name and the archive is deleted.
  - The zip keeps the archive's place in alphabetical order, so that the same archive wins a conflict as before:
    `MyMod.7z` becomes `MyMod.zip`, or `MyMod.7z.zip` when `MyMod.zip` is taken or would come elsewhere among your
    archives (a `MyMod.patch.zip`, for one). A zip whose MAS files are compressed keeps its own name.
  - An archive you turned off stays off under its new name.
  - The launcher's own `~Open-rFactor rain tyres.zip` is never converted, and its rain tyres still apply to the
    converted archive's tyre files (they are the same files).
  - A **RAR** (since 8 December 2026) is unpacked by a program of your PC, none carried by Open-rFactor nor
    downloaded: Windows' own `tar` first (every RAR5, and a RAR4 not packed as one solid block), then 7-Zip or WinRAR
    when one is installed (they unpack the old solid RAR4 too). It is unpacked into a hidden folder beside it
    (`.<its name>.part`), which is then packed as **Repack** does and checked file by file; `MyMod.rar` becomes
    `MyMod.zip` (a RAR was never read, so it has no place in the order of the archives). It is left as it is, with the
    reason, when no unpacker can open it (a damaged RAR, a password), when it holds a link to a file elsewhere or
    nothing of the game, and when it is one part of a RAR in several parts (`MyMod.part1.rar`...): unpack those with
    your archiver. A RAR left as it is is tried again at each start, and its reason said again, until you take it out
    of `Mods`.
- **Unpack to edit** (in an Open-rFactor copy): a zip has this button under its name. The launcher unpacks it
  into `Mods\<its name without the extension>\`, reads every file back and checks it against the archive's (its size and
  SHA-256) and that the game finds the same content where it found the archive's; only then the folder takes its name
  and the archive is deleted. The folder is then read in the archive's place, offline (below). Not
  offered for Open-rFactor's own archives (`~Open-rFactor …`, and Car Tool's zips of wipers whatever their names: an
  archive whose files are made over another archive's, which a folder cannot hold), nor when `Mods` already holds a
  folder of that name.
- **Repack** (in an Open-rFactor copy): a folder of `Mods` has this button. The launcher writes `Mods\<name>.zip`, its
  MAS files stored and the rest compressed (the same paths, folders and dates), reads it back whole, checks every file
  against the folder's and that the game finds the same content; only then the zip takes its name and the folder is
  deleted. The zip plays online too.
- Both first ask a question that says what becomes what, the size and the free space on the disc (nothing starts
  without room for it), show their progress with a **Stop** button (stopped, nothing is left in `Mods`), and delete
  the old archive or folder only once the new one is checked.
- What an action replaces waits in `Mods\Set aside` until the new archive or folder is checked; the launcher then
  deletes that folder, after each action and at each start (the author's decision of 8 December 2026).

In your own rFactor installation the launcher writes nothing, its `Mods` folder included: there it only lists the
archives and turns them on and off (Convert is greyed), and says at its start which archives are not read (a 7z, a
RAR, a zip it cannot read). Convert your archives in an Open-rFactor copy, or with any archiver: a zip whose MAS files are stored
("Store", no compression for them) is the best archive.

### The Mods folder repaired at the start

When the launcher opens an Open-rFactor copy (and again when you switch to another copy), it reads the copy's `Mods`
folder on its own, as the Mods page does, and repairs it without a question (the author's decision of 8 December 2026):

- every **7z**, every **RAR**, and every **zip whose MAS files are compressed**, is converted as **Convert all…**
  does: written again as a zip with its MAS files stored, read back whole and checked file by file, then the old
  archive is deleted. The 7z and RAR showrooms of `Mods\Showrooms` too (below, "Showrooms"). The
  window says what it converts and shows the progress, with **Stop**; at the end it says what was done. It waits while
  the game runs, so that no archive the game has open is replaced;
- what it cannot repair is said in a window that leads to the Mods page: a zip holding files Open-rFactor cannot read
  (a compression it does not know, or a password: unpack it with your archiver, then **Pack a mod from a folder**), a
  RAR no unpacker of the PC could open (an old solid RAR4 while neither 7-Zip nor WinRAR is installed, a password), a
  RAR with nothing of the game in it (a showroom's: no `Vview.scn`), a RAR in several parts, an archive whose zip name
  is taken;
- the tracks installed loose become zips of `Mods\Locations`, and the mods of the top of `Mods` move into their
  categories (above, "The categories of the Mods folder"); a track left as it is is said in the same window, with its
  reason;
- `Mods\Set aside`, where earlier versions moved what Convert, Unpack, Repack and Tidy replaced, is deleted.

In your own rFactor installation nothing is written: the launcher only says which archives are not read.

## A mod as a folder (for modders)

A mod can also be a folder at the top of `Mods`, `Mods\<name>\` (or in a category, `Mods\Series\<name>\`), holding what
its zip would hold (`GameData\…`,
`rFm\…`, `UIData\…`, or a car's or a track's own folder, as above). Open-rFactor reads it exactly as it reads that zip,
so that a mod is made or changed without packing it after each change (the setting `~Mod Folders`, below).

- **Only at the top of `Mods`.** Its subfolders are its content: a folder or an archive inside it is never a mod of its
  own. `Set aside` (the launcher's, deleted once an action's result is checked), `Downloading` and `Servers` (the
  multiplayer's), `Showrooms` and `PitCrew` (below,
  "Showrooms", "Pit crews") are never mods, nor is a folder whose name starts with a dot; inside a mod, a folder whose name starts with a dot (`.git`, `.svn`) is left out. An empty folder,
  or one with nothing of the game in it, is not mounted. `log.txt` says why for each (`mods: <name>/: …`).
- **Its place among the archives.** A folder stands where the zip it would be packed into stands (`MyMod\` as
  `MyMod.zip`), with the same rules: its series' files read first while its series is chosen, the conflicts, the last
  name winning. The launcher's Mods page lists it with the mark *folder*, and its switch turns it off as an archive's.
- **A folder and an archive of the same name** (`Mods\MyMod\` beside `Mods\MyMod.zip`): the folder is
  read, since it is the one being edited, and the archive is not mounted. The log says so, the Mods page shows the
  archive greyed ("Not read: the folder MyMod of the same name is read in its place, offline"), and a car is never
  listed twice.
- **A change is seen at the next load.** The folder's files are opened where they are, each time the game opens them,
  and never copied into the cache: change a VEH, an HDV, an upgrade file, a MAS, then start a session (or the game) and
  the change is there. A file added or removed, a new car or a new name in the lists are seen at the next start of the
  game, when the lists are made.
- **Nothing is written in it.** Your setups, profiles and results go where they always went. A rain tyre (the tyres
  manager) or a car's wipers (Car Tool's Export) made for one of its cars goes into Open-rFactor's own archives,
  `Mods\~Open-rFactor rain tyres.zip` and a zip of wipers (`Mods\~Open-rFactor wipers.zip`, or the name you give it,
  below), and applies over the folder's file as over an archive's.
- **Offline only.** The multiplayer reads the archives of `Mods` only, so that every machine compares and sends the very
  same files: in the multiplayer's pages, on a server or a client, and on the dedicated server, the folders are left
  out (the lists are read again without them, and with them again once you leave the multiplayer). A folder is never
  listed, announced, sent, or compared with a server's mods. With the same mod as a folder and as a zip, you play the
  folder offline and the zip online. A series that only a folder holds cannot be hosted: the game opens another series
  meanwhile (your profile keeps yours) and says, as the launcher's *Dedicated server* page does, "This mod is a folder:
  Repack it on the Mods page to play online."
- **Speed.** At the start a folder costs its listing, not its size: a part of a large mod (two cars with their sounds
  and shared files, 1,660 files) is listed in 2 ms; a stand-in with every name of a 49 GB mod (100,296 files in 5,231
  folders) in 0.13 to 0.2 s, its mount 0.1 to 0.17 s longer than the same names as a zip's (measured on the project's
  test PC, the folder's names already in Windows' memory; the first start after the machine's start lists them from
  the disc). Its files are then read as a stored zip's are, with no cache.
- **The launcher** unpacks an archive into a folder (**Unpack to edit**) and packs a folder back into a zip with its MAS
  files stored (**Repack**): above, "The launcher's Mods page (PC)".
- **The PS Vita** reads a folder of `ux0:data/rfvita/Mods` the same way.
- **The setting** (PC and PS Vita): `~Mod Folders` (a `~Mod Folders=0` line in `rfpc.ini` or `rfvita_options.ini`):
  `1` (the default) the folders read, `0` none, the archives alone (the log says so).

## A cockpit picture lit with the headlights (for modders)

rFactor lights a car's head lamps by switching the image of their glow meshes (`HLGLO_DS`, `HLGLO_PS`): a texture of two
images, `<name>00` off and `<name>01` lit, the material's stage an animated texture of two images whose image the game
sets. The game shows no lamp from the cockpit. Open-rFactor gives the same rule to the cockpit's own pictures (the
setting `~Lit Cockpit Pictures`, on by default; PORTING.md, "Lit cockpit pictures with the headlights (port choice)"):

- **Make the picture as a head lamp's glow**: its two files `<name>00` (off) and `<name>01` (lit) in the car's MAS, and
  the base stage of the material's level drawn an animated texture of two images, in the order 0, 1, with the
  animation mode 0, none (the glows and the cabins' LEDs carry the modes 5 or 6: those stay as the game draws them).
- **On the instance `COCKPIT` or `WHEEL` of the GEN** (the mesh itself, not one in an instance inside them).
- **Not an instrument the cockpit drives**: not one of its LEDs (the `RPMLED` row, `LEDLF`, `LEDPSY`...), not a gauge's
  face or a readout's background (they are drawn into), not the mirror.
- **Without the setting** (and in rFactor itself) the picture shows its image 0, the off one: the car stays as it was.
- **A screen that keeps its own look when off**: as the game's glows, which are meshes of their own over the car, make
  the lit picture a copy of the screen just over it (a fifth of a millimetre is enough), its image 0 with nothing in it
  (alpha 0, the stage marked for the alpha test) and its image 1 the lit picture, its material's emissive 1 so that the
  scene's light does not dim it. The screen under it keeps its own picture and material, by day and by night.
- A readout drawn over such a picture (a gear, a speed, a lap time) can follow it: give the readout a background of
  nothing (alpha 0 everywhere: the game draws the font's glyphs into it opaque, and the drawn face keeps their alpha),
  its material a blending by its alpha (source SRCALPHA, destination INVSRCALPHA) and its picture alone (no reflection
  stage: the screen under it has one). Only the digits are drawn, in the font's own colours, over the screen, off or
  lit.
- `log.txt` names the pictures taken for each car: `lit cockpit pictures (~Lit Cockpit Pictures): …`.

## A full screen in the cockpit (for modders)

rFactor's cockpit has 32 RPM LEDs and readouts of the gear, the speed, the place and the laps. A screen with more (70
bars along the revs, shift lights, the fuel, the session's word), or a second screen that repeats the gear, the speed
or the lap time, can show it all in Open-rFactor (the setting
`~Full Cockpit Displays`, on by default; PORTING.md, "Full cockpit displays (port choice)"), with lines of the cockpit
info that rFactor does not read:

```
RPMBar=MYCAR_BAR            // lamps MYCAR_BAR01 ... MYCAR_BAR70 (two digits)
RPMBarCount=70
RPMBarRange=(1450, 6900)    // lamp k lights from 1450 + k (6900 - 1450) / 70 rpm
RPMLight=MYCAR_LIGHT        // the same for a second row
RPMLightCount=2
RPMLightRange=(6000, 6100)
RPMLimitLight=MYCAR_LIMIT   // lit as rFactor's last RPM LED
DisplayWords=MYCAR_W        // MYCAR_WFUEL, _WSPEED, _WLAPTIME, _WGEAR always, MYCAR_WPRACTICE, _WQUALIFY, _WWARMUP,
                            // _WRACE in their session
FuelFont=MYFONT.BMP         // the fuel readout: the four keys of rFactor's Gears readout, and its alignment
FuelBackground=MYCAR_FUEL
FuelScale=(1, 1)
FuelAlign=RIGHT             // LEFT, CENTER or RIGHT in the readout's picture
Speed2Font=MYFONT.BMP       // a second reading of the speed: the four keys of rFactor's Speed readout
Speed2Background=MYCAR_SPEED2
Speed2Scale=(1, 1)
```

- **Each lamp and word** is a material of its own with a texture of two images, `<name>00` and `<name>01`, the stage an
  animated texture of two images in the order 0, 1, with the animation mode 0: Open-rFactor shows image 1 when it is
  lit. While the cockpit names a row or the limit light, rFactor's 32 RPM LEDs stay off: give the screen's own lamps
  every step of the revs.
- **A car for both games**: make image 0 a picture of nothing (alpha 0, the stage marked for the alpha test with the
  reference 1) and lay each lamp's copy just over the lamp (a tenth of a millimetre), the lamp itself kept on rFactor's
  `RPMLED` row: rFactor then shows its 32 LEDs, Open-rFactor the whole row.
- **The fuel readout** shows the litres (or gallons with the imperial units) of the player's car while its electrics
  are on. Its background is a picture of nothing (the port draws the text into it); it needs no render-target flag,
  and should have none for rFactor, which would show a target it never draws in. Blend it by its alpha (SRCALPHA,
  INVSRCALPHA) to draw only the digits over the screen.
- **The second readings** `Gears2`, `Speed2` and `LapTime2` (each with `Font`, `Background`, `Scale`, `AlphaColor`)
  write what rFactor's `Gears` and `Speed` readouts write, and the time of the LCD's first line (the `CURRENT:` line of
  its first page, whatever page the LCD shows), at the readout's top left: for a car whose wheel and dashboard both
  show them, rFactor's readouts on one screen, these on the other. Their backgrounds are pictures of nothing, as the
  fuel's.
- **Without the setting** the lamps and words show their image 0 and the port's readouts are not drawn.
- `log.txt` sums them up in the cockpit's report: `full displays (~Full Cockpit Displays on): …`.

## Showrooms

In the menus your car stands in a showroom: rFactor shows each series' own (the `Vview.scn` of the series' vehicles
folder, with its meshes and textures), so each mod brings its own. Open-rFactor can show one showroom of your choice in
every series instead (since 4 December 2026). This is not rFactor's: by default nothing changes, each series shows its
own showroom. For developers: [PORTING.md](PORTING.md), "The showroom picked (port choice)".

- **The folder `Mods\Showrooms`.** The launcher makes it in each Open-rFactor copy when it starts, and Open-rFactor does
  when it starts in a copy (or in the PS Vita's folder). Put a showroom there as a zip or a folder, nothing to unpack.
  A 7z or a RAR is not read: in an Open-rFactor copy the launcher converts it to `Showrooms\<its name>.zip` by itself
  when it starts (above, "The Mods folder repaired at the start"), or with its **Convert…** button on the card; the
  name stays, so a showroom you ticked stays ticked. In your own rFactor installation nothing is written: make the
  folder yourself, and pack a 7z or a RAR again as a zip (or unpack it there).
- **A showroom pack** is a zip or a folder of `Mods\Showrooms` that holds a `Vview.scn` somewhere inside (at any
  depth, whatever its case). The folder of that `Vview.scn` (the shallowest one) is the showroom's folder: its files are
  read from there and below, nothing else of the pack. Its name is its file's without the extension
  (`Wind_Turbine_Showroom.zip`: `Wind_Turbine_Showroom`), or the folder's. A folder and an archive of the same name: the
  folder is read; of two archives of one name, the zip.
- **Never a mod.** What `Mods\Showrooms` holds is never mounted as a mod, offline, online or on a dedicated server: none
  of its cars, tracks or series is read, and the multiplayer never lists, offers or sends it. It is read only as the
  showroom you pick. `log.txt` has one line per pack at the start (`mods: Showrooms/<name>: a showroom: its Vview.scn
  in …`).
- **A showroom left at the top of `Mods`** (`Mods\Wind_Turbine_Showroom.zip`) is read as a mod, as before. When it holds a
  `Vview.scn` and no car, track or series (no VEH, GDB or rFm file), the launcher's Mods page says under it: "This mod
  seems to be a showroom: put it in Mods\Showrooms to choose it." Nothing is moved for you.
- **Choosing it.** The launcher's Mods page, card **Showrooms**: "The mod's showroom (default)", then each pack by its
  name with its picture when it brings one (the first PNG, JPEG or BMP beside its `Vview.scn`, by name); tick one. It is
  saved in the copy's `rfpc.ini` (`Showroom=<its name>`; no line: each series' own). One is ticked at a time, as a
  choice among options: "The mod's showroom (default)" is greyed while it is ticked: tick a pack to replace it, and
  tick "The mod's showroom (default)" again to come back to each series' own. **Open the folder** opens `Mods\Showrooms`. A pack ticked that
  is no longer there, or that is there but not read (a 7z or a RAR not yet converted): the menus show each series' own
  showroom until it can be read (the card says so right under "The mod's showroom (default)", and `log.txt` too).
- **What it changes.** The pack's `Vview.scn` is staged in place of the series' one, whatever the series: change series
  and the same showroom stays, your car in it.

How the pack's files are read. rFactor reads the showroom and the car in front of it through one list of folders and MAS
files, the showroom's first. With a pack picked, that list is:

1. the pack's folder (its `Vview.scn`'s `SearchPath=.`), its other `SearchPath` lines from there, and the MAS files its
   `MASFile` lines name, found in the pack;
2. then the series' own showroom as rFactor reads it (the series' vehicles folder, its `Vview.scn`'s `SearchPath` and
   `MASFile` lines), so that what the series' cars expect of their showroom is still there;
3. then the car's own folders and MAS files, as always;
4. last, a `MASFile` of the pack that the pack does not hold, taken from the series' folders (a pack made for one series
   may name that series' `shared.MAS`); found nowhere, it is left out, as rFactor leaves out a MAS it does not find, and
   `log.txt` says so once per series (`showroom: the pack's MASFile … found neither in the pack nor in the series'
   folder …: ignored`). It serves the car only with what the files above lack: a mesh, or a texture of which they
   hold neither the `.DDS` nor the file the car names (rFactor tries a texture's `.DDS` first, in the whole list: a
   `SPECULAR.DDS` of Shift Street's `shared.mas` would paint a car magenta whose own `SPECULAR.TGA` is in its MAS).

**The car in the menus sees the pack's files.** As in rFactor, the showroom and the car are one scene read through that
one list: a texture the car names that the pack also holds (an environment map, for one) is read from the pack, before
the series' and the car's own. That is the game's rule for any showroom, kept; it changes the car's look in the menus
only, never on a track.

## Pit crews

Open-rFactor can draw an animated crew at your pit stops (the port's own, not rFactor's: rFactor's crew stands still).
It comes with its own crew, and since 16 December 2026 you can install another one as you install a mod: drop it into
`Mods\PitCrew`. For developers: [PORTING.md](PORTING.md), "Pit crews from the Mods folder".

- **The folders.** `Mods\PitCrew\GT` for the closed cars (GT, touring and sports cars), `Mods\PitCrew\F1` for the
  open-wheelers, `Mods\PitCrew\NASCAR` for the stock cars. The launcher makes them in each Open-rFactor copy when it
  starts, and Open-rFactor does when it starts in a copy. In your own rFactor installation nothing is written: make
  them yourself.
- **A crew** is a zip or a folder in one of them that holds a `crew.ini` somewhere inside (the shallowest one's folder
  is the crew's), or a `crew.ini` and its models put straight into the kind folder. One crew a kind: the kind folder's
  own, else the first by name. A 7z or a RAR is not read: pack it again as a zip. `log.txt` has one line per crew found
  at the start (`mods: PitCrew/GT/<name>/: a pit crew, read in place: ...` for a folder,
  `mods: PitCrew/GT/<name>.zip: a pit crew: ...` for a zip).
- **What it changes.** The crew of `GT` takes the place of Open-rFactor's own crew on every car, since that one serves
  every car; a crew of `F1` or `NASCAR` serves the cars of its kind, the others keep the `GT` one. Remove it and the
  port's own crew comes back. **Your stops do not change**: how long a stop lasts does not depend on the crew installed
  (the crew's men fit their gestures into the stop), unless the crew itself asks for its own stops (`StopLength`,
  below): then your stops last as long as its gestures take, offline and online.
- **Never a mod.** What `Mods\PitCrew` holds is never read as a mod, never listed by the multiplayer nor sent to anyone.
- **Online, the server's crews.** Since 17 December 2026 a server takes only the players whose crews of `Mods\PitCrew`
  are its own, file for file (none on both sides is the same): another one is refused with "The server has another pit
  crew pack: update Open-rFactor.". The launcher brings the crews every player needs: at each opening, and at the end
  of each installation or update, it downloads into each Open-rFactor copy the crew a kind needs when the copy does not
  have it (its window says "Additional download" meanwhile). A file of yours with the same name is moved to the copy's
  `rfpc\backup\packs` first, never deleted; a crew of another name is never touched. For developers:
  [MULTIPLAYER.md](MULTIPLAYER.md), "The pit crews online".
- **Switched off.** The launcher's Graphics page, "Animated pit crew": unticked, no animated crew is drawn and rFactor's
  still crew stands at your stall; your stops last exactly as long. A server may show the animated crews to every
  driver all the same.
- **A crew that does not load** (a file missing, a model that cannot be read) is said in `log.txt`
  (`pitcrew: Mods/PitCrew/GT/<name>: not loaded ...`), and the port's own crew is drawn instead. Nothing else stops.

### Making a crew (for modders)

A crew is a crew set of the port's format: a `crew.ini` and binary glTF models (`.glb`), described in
[PORTING.md](PORTING.md), "Animated pit crew (a port feature)" ("A set's format", "Making a set"). A set made for the
port's pit crew folder works in `Mods\PitCrew` as it is. What is particular to a crew of the `Mods` folder:

- **Its kind.** `[Set] Kind=Closed|Open|Stock` says which cars it is for; without it, its folder says (`GT` closed,
  `F1` open, `NASCAR` stock).
- **The men it does not have.** A crew may hold only some of the men: wheel men and a lollipop man, for example, and
  no fuel man or windscreen man. `[Set] Complete=` says which men Open-rFactor's own crew of the same kind lends it:
  - `Complete=Missing`: every kind of man your crew has none of;
  - `Complete=Fuel,Screen` (names comma-separated, any case): those kinds of men, and your own men of those kinds are
    then left out. The names: `Wheels` (the wheel men, the gun men and the wheel carriers), `Lollipop`, `Fuel`,
    `Screen` (the windscreen man), `Jack` (the air jack's man), `Body` (the damage crews), `Corner` (the corner men);
  - both together: `Complete=Missing,Fuel` lends every kind you lack, and the port's fuel man in place of yours;
  - `Complete=None` or no key: your crew alone.
  The lent men are Open-rFactor's crew as it is (its clothes in the team's colours, its props, its fuel trolley), at
  their own places round the car and in the same stop as yours.
- **Where the lent men stand.** When one of your men works where a lent man stands (your wheel man kneeling where
  the windscreen man cleans the glass, for example), `[Set] LentPlace=<kind>,<along>,<out>` moves that kind of lent
  men: `<along>` metres along the car (towards its front; a negative value moves them back), `<out>` metres out from
  it on their side (negative: in). One line per kind, the kinds' names as in `Complete=`: `LentPlace=Screen,-0.40,0`
  has the windscreen man clean the glass from 40 cm further back. Their hands still reach for the real car (the
  windscreen man's cloth on its glass), as far as their arms go.
- **Places in a repair.** A stop that repairs the car (its body or its suspension: the pit menu's damage line, or the
  AI's stop) brings Open-rFactor's damage crews to its nose and its tail and the corner men to its front wheels, for
  minutes. When one of your men waits, or one of the new wheels your men lay down lies, where they work,
  `[Set] RepairPlace=<who>,<along>,<out>` moves it in those stops only; your other stops do not change. `<who>` is one
  of your men (the `Name` of his `[Role]`: his props move with him, his walks out and home too) or a new wheel as your
  `Carry=` lines name it (`nFL`, `nFR`, `nRL`, `nRR`: where it lies once put down; it slides there as it is let go, and
  the man who picks it up again takes it from there). `<along>` metres along the car (towards its front; negative:
  back), `<out>` metres out from it on its side (a wheel: its own side; a man: his `Anchor`'s side, the car's left for a
  man at its middle such as `Anchor=Front`; negative: in). One line each: `RepairPlace=board,0.90,0` has your lollipop
  man wait 90 cm further ahead while the car is repaired, `RepairPlace=nFR,0.35,0` lays the new front right wheel 35 cm
  further ahead. A man still reaches for the real car from there as far as his arms go: move those who wait, not those
  who work on the car; and the stall keeps him inside it as any man (never further towards the fast lane than your
  gestures have him). The hands do not follow a moved wheel: the man who picks it up again reaches where your gestures
  laid it, so a wheel moved more than about half a metre is seen to jump into his hands. A gun man or a carrier whose
  way out at the crew's call, or a new wheel he lays down on it, goes where those men kneel for minutes can wait in the
  garage in those stops: `RepairOutAtTurn=1` in his `[Role]` has him come out at his turn, to be at his first wheel as
  it goes up, as Open-rFactor's own wheel men do in every stop (`OutAtTurn=1`: every stop). When his turn comes after
  the car stands (the fuel first: `TyresAfterFuel`), his work's times do not change; a lift sooner than his way out
  takes from there holds the jacks up for him, and the stop is longer if its repair is shorter than that. His way out
  then passes the men at work around the car at that time (the fuel man at the filler, the damage crew at the tail, the
  corner men leaving the front wheels): give it to the man whose way meets fewest of them.
- **Its pace.** The stop's length comes from Open-rFactor's own crew, not from yours: your men's gestures are fitted
  into the windows the game gives each job (sped up when they are longer). `[Set] StopLength=Gestures` asks for the
  other rule: your men play their gestures at their own speed (`[Set] Pace=1`, or faster with a higher
  value) and the stop lasts as long as they and the lent men need (the car leaves when the last of them is done), the
  player's car and the AI's alike, as Open-rFactor's own crew does (with the port's choice
  `~Pit Crew Sets The Minimum Stop`, on by default). It changes the races: a slow crew makes slower stops.
  **Online too**, with one rule more: your stop is never shorter than Open-rFactor's own crew would make it.
  - Who decides: each player's machine serves its own car's stops (the server its own car's and the AI cars') with
    the crew it has, and tells the others when the car is jacked up, filled and released, as it always did. Nothing of
    the crew is sent and the multiplayer's messages are unchanged.
  - What the others see: their machines show your stop with the crew they have, its gestures fitted into your stop's
    times: at their own speed when they have the same crew as you (the same `Version`), sped up or waiting otherwise.
  - The floor: your machine works your stop out with your crew and with Open-rFactor's own crew, and keeps the longer.
    So a crew faster than Open-rFactor's own gains nothing, a slow crew lengthens only its own player's stops, and
    nobody can shorten another player's stop (only that player's machine makes it; the server passes it on).
  - Two players with different crews (or none) stop for different times: each his crew's. To race with the same stops,
    use the same crew and version: the server's players should all have it.
  `log.txt` says which rule a stop took: `pitcrew: crew 0: set <Name>: StopLength=Gestures read: ...` (`online: ...`;
  for another player's car, `a remote car: the stop its machine made, ...`), and the stop's line (`the crew's minimum
  stop (set <Name>, ...)`) names the crew its length came from (`GT: the online floor` when Open-rFactor's own was
  longer).
- **Its version.** `[Set] Version=` (any short text, `Version=10` for example) is written in `log.txt` at the load:
  `pitcrew: Mods/PitCrew/GT/<name>: set <Name>, version 10`, so that each player's log says which crew he raced
  with. Change it with each release of your crew.
- **Its name and credits.** `[Set] Name` is what the journal shows. Put a `CREDITS.txt` in it with the authors of its
  models and animations, and their licences.
- **Testing it.** Start a session, pit, and read `log.txt`: the lines that start with `pitcrew:` say which crew each
  car took, which men were lent, and each man's work in the stop.

## HUD widgets

Open-rFactor lets you move, resize and turn off every part of the driving HUD with the mouse (a panel at the screen's
right edge), and adds widgets written in Lua: a track map, a relative, the pedals, the tyres, a delta to your best lap.
Those five are in **`Mods\Widgets`** of your copy, where the installer puts them. More widgets install as mods do:
drop each into `Mods\Widgets`, as a folder or a zip holding a `widget.ini` somewhere inside (the shallowest one's
folder is the widget's; a 7z or a RAR is not read). For players and widget authors:
[MODDING_WIDGETS.md](MODDING_WIDGETS.md).

- **Updates.** An update of Open-rFactor puts the five's new version into `Mods\Widgets`, but never over a file of
  theirs you changed, and never over a widget of yours that has the name of one of theirs (`install.log` says what it
  left).

- **Turning one on.** Every widget is off until you turn it on in the panel (move the mouse while driving). Your choice
  and your layout are kept per profile.
- **When it is read.** At each track's load: add, change or remove a widget, then load the track again. Online, a
  change is read at the next start.
- **Never a mod.** What `Mods\Widgets` holds is never read as a mod, never listed by the multiplayer nor sent to
  anyone: a widget is yours alone, and a server never asks for one.
- **A widget that fails** stops alone: `log.txt` says why (`widget: <name>: stopped: ...`) and its row is red in the
  panel. The game and the other widgets go on.
- **Switched off.** The launcher's display page, "Movable HUD widgets": unticked, the game's HUD exactly, no panel and
  no widget.

## Rain tyres for a car in an archive (PC)

The launcher's tyres manager (page Tyres, in an Open-rFactor copy) lists the cars of your archives too, and says where
each tyre file is read from. A rain tyre for a car in an archive is never written into that archive: the launcher keeps
its own, `Mods\~Open-rFactor rain tyres.zip`, whose name comes after the others so that its tyre files are read in
place of theirs. Your `GameData` stays as it is.

- Each tyre file in it is made over one version of the car's file. If the mod's archive is updated and that file
  changes, the game reads the new file (without the rain tyre) and the manager shows it as "Changed": **Make it again**
  gives the new file its rain tyre.
- Turn the mod's archive off, or take it out of `Mods`, and its rain tyres no longer apply; the manager lists them under
  "Rain tyres that do not apply", to remove or to keep for when the mod comes back.
- **Remove** a rain tyre in the manager, or turn `~Open-rFactor rain tyres.zip` off on the Mods page (or delete it): the
  car's own files are read again, untouched.
- An archive whose name sorts after `~Open-rFactor rain tyres.zip` (one starting with `~~`, or with an accented letter)
  and holding the same tyre file wins over it: the manager says so.

## Wipers for a car in an archive (PC)

Car Tool's wipers (`docs/MODDING_WIPERS.md`) save a car's blades in Open-rFactor's own folder. For a car in an archive,
its last step's **Export into the mod** puts the mod's files the blades change into a zip of `Mods` that Open-rFactor
writes, never into the mod's archive (an Open-rFactor copy only):

- **You name the zip**: `~Open-rFactor wipers` at first, `.zip` added. Tick the cars to put into it (those whose
  wipers are saved and ready). An existing zip of Open-rFactor's of that name keeps its other cars. The name of a mod's
  archive, of the launcher's rain tyres or of a folder of `Mods` is refused, with the reason: a mod of someone else is
  never written.
- **Renamed by hand, it stays Open-rFactor's.** Car Tool knows its zips by their files (each carries the note
  "Open-rFactor wipers"), not by their names: each car's state says which zip it is in, and **Undo the export** takes
  it out of that zip whatever its name. A car is in one zip at a time: exporting it into another takes it out of the
  first, and a zip left empty is removed.
- **Each file is made over one version of the mod's file** (its size and CRC), whatever the zips' names and order: if
  the mod is updated and that file changes, the game reads the mod's new file and Car Tool says "the mod changed since
  its export": export it again.
- Turn the zip off on the Mods page, or take it out of `Mods`, and the car has the mod's own wipers again.

## On the PS Vita

The same rules: put the archives in `ux0:data/rfvita/Mods` (zips only), or in its categories `Mods/Series` and
`Mods/Locations` (above, "The categories of the Mods folder": the port makes them there), or a mod's folder (above, "A
mod as a folder"). There is no launcher there: to turn an archive off, move it into a subfolder of `Mods` other than
the categories, `Mods/Off` for one (a folder that holds only archives is no mod: nothing of the game in it). A mod
unpacked into the console's `GameData` or `rFm` is ignored, as on the PC,
and the launcher's PS Vita page never copies one there: put the mod's zip in the console's `Mods` folder yourself (the
page does not copy `Mods` yet). A showroom goes into `ux0:data/rfvita/Mods/Showrooms` (a zip or a folder); there is
no launcher to pick it: a `~Showroom=<its name>` line in your profile's `rfvita_options.ini` does.
HUD widgets go into `ux0:data/rfvita/Mods/Widgets` (a zip or a folder); the console keeps the layout of a PC's
profile (`widgets_data/layout`) and runs the widgets turned on in it, but has no panel (its front touch is one of your
controls).

## Troubleshooting

- *The mod does not appear*: look for its `mods:` lines in `log.txt`. "not in Mods: ignored" means it is installed
  loose: put its archive in `Mods` (or pack its folder with the launcher's Mods page). "no game content found" means the
  archive holds no `GameData`, `rFm`, `Vehicles` or `Locations` folder and no car or track: check what is inside it.
- *A mod says "Not read: Mods\… has the same name"*: two mods of one name lie in two places of `Mods` (its top,
  `Mods\Series`, `Mods\Locations`); only the first is read. Rename one, or take it out.
- *A track installed loose was not zipped* (an Open-rFactor copy): the window at the launcher's start said why: free
  its name in `Mods`, close the program that holds one of its files, and start the launcher again. What the start did
  (each track zipped and its loose files deleted, each mod moved into a category) is written, dated, in the copy's
  `rfpc\mods.log`.
- *A series lists no car, or fewer than you expected*: choose that series, quit, start the game again and look at the
  `rFm scan:` line of `log.txt`. "the references missed most: HeadPhysics not found (ES_Proto_Headphysics.ini) for 129
  VEH, ..." names the files its cars need and do not find: the mod is an update of another mod (a service pack), which
  must be installed too; rFactor itself lists none of those cars without them. EnduRacers' `EnduRacers_ES_SP3.zip`
  is such a service pack of their Endurance Series: alone it gives no car, in rFactor as in Open-rFactor; with
  EnduRacers' Flat6 Standalone mod beside it, 217 of its 224 cars (the 7 Oreca FLM still need the base mod).
- *A car looks wrong after adding a patch*: check the conflict lines (`mods: conflict: ...`): the archive of the
  series chosen wins over all; for the others, a loose file of the game wins, then the archive last in alphabetical
  order. The line `mods: the series' archive ...` says which archive is read first.
- *The setting* (PC): `~Mod Archives` (the launcher's Mods page, or a `~Mod Archives=...` line in `rfpc.ini`, read when
  the game starts): `1` the zips (the default), `0` none, the game's folders only, as rFactor. A 7z is never read
  (since 8 December 2026; a `2` of earlier versions reads the zips alone).
  The mods installed loose are always left out (since 8 December 2026): the `~Mods Folder Only=...` line of earlier
  versions is no longer read, and `log.txt` says so.

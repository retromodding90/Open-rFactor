/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* Files read ahead (port, not in the game; PORTING "Files read ahead on the load threads"): the members of the MAS
   archives and the loose files a load is about to ask for, read and inflated on threads of their own while the main
   thread goes on with its frames or its other files. The reader asks for a file as before (mas.h, fsutil.h): one read
   ahead is handed over (the same member of the same archive, inflated by the same code: the same bytes), one being
   read is waited for, one not begun yet is read by the asker itself, as without this. No thread (plat_read_ahead: the
   Vita's, or rfpc.ini's ReadAheadThreads 0): nothing changes. Only the main thread takes; the threads only read and
   allocate. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* The threads started (plat_read_ahead), once, from the main thread: 1 when there are some. */
int readahead_start(void);
/* Waits for the files being read, frees what was read and stops the threads. */
void readahead_stop(void);

/* A file put for the threads, at priority prio (lower first; READAHEAD_NOW: a load about to ask for it, read whatever
   the memory held), for the group that put it (readahead_group; 0 none). A member of an archive: archive its path
   (MasIndex.path), ident its identity (MasIndex.ident), member its name as the directory keeps it (MasEntry.name). A
   loose file: archive its path, ident 0, member 0. Put again more urgently, it takes that priority and that group. */
#define READAHEAD_NOW 0.0f
void readahead_put(const char *archive, uint64_t ident, const char *member, float prio, unsigned group);
/* The file's bytes when the threads read it (malloc'd, the caller's, with a NUL after them when the asker's own read
   would have one), waiting while it is being read; 0 when it was not put, not begun or not read (the caller reads it
   itself). The main thread only. */
uint8_t *readahead_take(const char *archive, uint64_t ident, const char *member, size_t *size);
/* A loose file as read_file reads it (fsutil.h): taken when read ahead, else read now; noted for a recording. */
int readahead_read_file(const char *path, uint8_t **out, size_t *size);

/* A new group's number (never 0). */
unsigned readahead_group(void);
/* A group's files not read yet (waiting or being read). */
int readahead_left(unsigned group);
/* A group's files let go: those waiting are not read, those read are freed (one being read is freed when it is). */
void readahead_cancel(unsigned group);

/* The files the main thread reads while a recording is on (spin_plans.c: a car model's load), each told to fn. */
typedef void (*ReadaheadNote)(void *ctx, const char *archive, uint64_t ident, const char *member);
void readahead_record(ReadaheadNote fn, void *ctx);
/* What mas.c and fsutil's readers call after reading a file themselves. */
void readahead_note(const char *archive, uint64_t ident, const char *member);

/* The log's line: the threads, the files read ahead and their fates, the memory held. */
void readahead_line(char *out, size_t cap);
/* The same once files were put since the last one and none is left to read: 1 when written. */
int readahead_take_line(char *out, size_t cap);

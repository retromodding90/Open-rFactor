/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* A joining car's reads prepared on a thread of its own (port, not in the game; PORTING "A car's arrival prepared on
   another thread"): what a model's ask (spin_async.c) and a car's addition to a session (ai_field.c veh_for: its
   definition and its AI's values and tables; its sounds, sound.h sound_ahead_read) read of the game's files, read on a
   thread at the background's priority
   whose physics, AI and garage state are its own (physics.h phys_work_private, ai.h ai_work_private, garage.h
   garage_tables_private), with the floating-point state of the main thread that put the job, and the car's files read
   ahead (carwarm.h). The main thread then takes the result: the same values, only read elsewhere. Without the thread
   (it could not start, or a build without thread-local variables: the Vita) nothing is put, and the main thread reads
   them itself, as before. */
#pragma once

#include "fsutil.h"

typedef struct CarPrep CarPrep;

/* 1 where jobs can be put (the thread started at the first call, from the main thread). */
int car_prep_able(void);
/* fn(arg) put to run on the thread, with the listings and files of keep entered (fsutil.h fs_keep_enter; 0 none; the
   job's from now on); free_arg frees arg when the job is given up while it runs. 0 when it is not put. */
CarPrep *car_prep_put(void (*fn)(void *arg), void *arg, void (*free_arg)(void *arg), FsKeep *keep);
/* 0 while it waits or runs; 1 once run; -1 given up by car_prep_quiet (fn not run, or run on a world that changed
   since: its result is not to be used). */
int car_prep_state(const CarPrep *p);
/* Once its state is no longer 0: its arg handed back to the caller (who frees it), its listings moved into into (0:
   freed), p freed. */
void *car_prep_take(CarPrep *p, FsKeep *into);
/* Given up by its caller: freed now, or by the thread once run (free_arg on its arg). */
void car_prep_drop(CarPrep *p);
/* Before the main thread changes what the jobs read (a session's start or end, the track, the models freed): the jobs
   waiting given up, the running one waited for, all of them -1. */
void car_prep_quiet(void);
/* The thread stopped (at the end). */
void car_prep_stop(void);

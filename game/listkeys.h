/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The two public keys of the signed file that says where the list server is (listfile.h; docs/MULTIPLAYER.md, "The
   signed file on the site"): the main one, which signs it, and the backup one, kept offline. This file alone changes
   when the keys do. PUBLIC KEYS ONLY: the secret ones never enter a repository.

   64 hexadecimal digits each. Empty: no file is accepted, the game has no Internet list and says so; no release is
   prepared without them. */
#pragma once

#define LISTFILE_KEY_MAIN "0ca0e350a14205e49d2c5b7619b7fdf07e336c4f098de8ee42ab9acbd306d03f"
#define LISTFILE_KEY_BACKUP "76bf43650655c616dd7087f755fec8ad49172294f80eadb9ad95b64577025bcc"

/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
/* The signed texts of the project's site, read and written the same way (listfile.h: where the list servers are; the
   launcher's own). Each is one small text of lines ended by LF alone, of plain characters (0x20 to 0x7e), in a fixed
   order, nothing else:

       <its title line>
       number 7
       date 2026-12-20
       <its own lines>
       key <the signer's public key, 64 hexadecimal digits in small letters>
       signature <128 hexadecimal digits in small letters>

   The signature (Ed25519) covers the words that say what it is for (each text its own: a signature made for one never
   stands for another), then every byte before its own line. The number only goes up: the date is for the person who
   reads it. A reading stops at the first thing wrong and says which line. */
#pragma once

#include <stddef.h>
#include <stdint.h>

#define SIGNEDTEXT_MAX 8192 /* a text's bytes at most */
#define SIGNEDTEXT_LINE 512 /* a line's characters at most (its LF out) */

/* The lines one after the other. */
typedef struct SignedLines {
    const char *text;
    size_t n, at;
    int number; /* the line last taken, from 1 */
    char line[SIGNEDTEXT_LINE];
    char *why;
    size_t cap;
} SignedLines;

/* The reading of text (n bytes), the reasons written in why. */
void signed_lines_start(SignedLines *l, const char *text, size_t n, char *why, size_t cap);
/* The line's number and what is wrong with it said in why: 0. */
int signed_wrong(SignedLines *l, const char *what);
/* The next line into l->line: 1, or 0 (not plain text, not ended, missing, too long). */
int signed_next(SignedLines *l);
/* What follows the word at the line's start and one space; 0 when the line is another one. */
const char *signed_line_is(const SignedLines *l, const char *word);
/* A whole number written without a useless zero, up to the character that ends it (0: the string's end): the text
   after it, 0 refused (larger than max too). */
const char *signed_whole_number(const char *s, unsigned long long max, char end, unsigned long long *out);
/* The title line, then "number N" (1 at least) and "date YYYY-MM-DD", the next line read after them: 1, else 0. */
int signed_head(SignedLines *l, const char *title, uint32_t *number, char date[11]);
/* The current line is "key ...", the next "signature ..." and the text's last: the key one of keys and the signature
   holding for use (its words with their ending zero) then the bytes up to the signature's line. 1, else 0 with why.
   The key read in key. */
int signed_tail(SignedLines *l, const char *use, const uint8_t (*keys)[32], int nkeys, uint8_t key[32]);

/* The writing (the author's tool), into out (cap bytes, SIGNEDTEXT_MAX at most used). */
typedef struct SignedOut {
    char *out;
    size_t cap, n;
    int full; /* something did not fit: the text is refused */
} SignedOut;

void signed_out_start(SignedOut *t, char *out, size_t cap);
void signed_put(SignedOut *t, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* Its "key" line (the public key) and its "signature" line for use: the text's length, 0 when it does not fit. */
size_t signed_seal(SignedOut *t, const char *use, const uint8_t public_key[32], const uint8_t secret_key[64]);

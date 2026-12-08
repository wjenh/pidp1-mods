/* Copyright (c) 1988, 1993
 * The Regents of the University of California.  All rights reserved.
 *
 * This code is derived from software contributed to Berkeley by
 * Timothy C. Stoehr.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 * 3. Neither the name of the University nor the names of its contributors
 *    may be used to endorse or promote products derived from this software
 *    without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE REGENTS AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE REGENTS OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 *
 * @(#)machdep.c 8.1 (Berkeley) 5/31/93
 * $FreeBSD: src/games/rogue/machdep.c,v 1.6.2.1 2001/12/17 12:43:23 phantom Exp $
 *
 * This source herein may be modified and/or distributed by anybody who
 * so desires, with the following restrictions:
 *    1.)  No portion of this notice shall be removed.
 *    2.)  Credit shall not be taken for the creation of this source.
 *    3.)  This code is not to be traded, sold, or used for personal
 *         gain or profit.
 */

#include <stdio.h>
#ifndef __PDP1__
#include <sys/file.h>
#include <sys/stat.h>
#endif

#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
#include "rogue.h"

#ifdef __PDP1__
// The save and score files are host files, through IOT 40, one host
// buffer.
#pragma device(ufs(1))
// make_maze recurses once a maze cell, at most about 110 deep in a cell
// of 7 by 27, pushing 10 words a call.
// Its 1,600 words are in bank 13, so the code and data banks keep their
// free words for the heap.
// The heap takes every free word, about 6,400.
// An object or monster is 31 words with its header, and a level's
// objects, monsters and the pack come to about 85.
#pragma stack(1600, 13)
#pragma heap(all)
#endif

// PDP-1 port: SIGQUIT and SIGHUP never come, so only SIGINT is heeded;
// each handler costs its reach's words, saved around its call.
void md_heed_signals(void) {
	signal(SIGINT, onintr);
#if !defined(WINDOWS) && !defined(__PDP1__)
	signal(SIGQUIT, byebye);
	signal(SIGHUP, error_save);
#endif
}

void md_ignore_signals(void) {
	signal(SIGINT, SIG_IGN);
#if !defined(WINDOWS) && !defined(__PDP1__)
	signal(SIGQUIT, SIG_IGN);
	signal(SIGHUP, SIG_IGN);
#endif
}

#ifdef __PDP1__
// PDP-1 port: no environment, so a default name, which the o menu
// changes and the save file keeps, and the files in the emulator's
// directory.
// Each name is the caller's to free.
static char *md_copy(const char *s) {
    char *p = malloc(strlen(s) + 1);
    if (p == NULL)
        clean_up("out of memory");
    strcpy(p, s);
    return p;
}

char * md_user(void) {
    return "Rogue";
}

// No home: a save file name's ~ stays as it is.
char * md_homedir(void) {
    return NULL;
}

char * md_scorefile(void) {
    return md_copy("rogue.scr");
}

char * md_savefile(void) {
    return md_copy("rogue.sav");
}

// One player, so no lock.
void md_lock(bool l) {
}

// A screen row's cells, as one mvinchnstr or mvaddchnstr gives or takes
// them, where a mvinch or addch a cell took the help's
// screen 1,920 calls each way.
static chtype md_row[DCOLS + 1];

// The n cells from (y, x) into buf as chars, their attributes dropped as
// rogue's mvinch drops them; no NUL after them.
void md_get_row(short y, short x, char *buf, short n) {
    mvinchnstr(y, x, md_row, n);
    for (short i = 0; i < n; i++) {
        buf[i] = (md_row[i] & A_CHARTEXT);
    }
}

// The n chars of buf stored plain from (y, x); the cursor stays.
void md_put_row(short y, short x, const char *buf, short n) {
    for (short i = 0; i < n; i++) {
        md_row[i] = (unsigned char)buf[i];
    }
    mvaddchnstr(y, x, md_row, n);
}
#else
char * md_user(void) {
#ifdef WINDOWS
	return getenv("USERNAME");
#else
	return getenv("USER");
#endif
}

char * md_homedir(void) {
#ifdef WINDOWS
	return getenv("USERPROFILE");
#else
	return getenv("HOME");
#endif
}

char * md_savedir(void) {
	char *base = getenv("XDG_DATA_HOME");
	if (!base || base[0] != '/') {
		char *home = md_homedir();
#ifdef WINDOWS
		if (!home)
			clean_up("md_scorefile: invalid $HOME\n");
		base = calloc(strlen(home) + 14, sizeof(char));
		snprintf(base, strlen(home) + 14, "%s/_rogue-clone", home);
#else
		if (!home || home[0] != '/')
			clean_up("md_scorefile: invalid $HOME\n");
		base = calloc(strlen(home) + 14, sizeof(char));
		snprintf(base, strlen(home) + 14, "%s/.local/share", home);
#endif
	}

	char *dir = calloc(strlen(base) + 13, sizeof(char));
	snprintf(dir, strlen(base) + 13, "%s/rogue-clone", base);
#ifdef WINDOWS
	mkdir(dir);
#else
	mkdir(dir, 0755);
#endif

	free(base);
	return dir;
}

char * md_scorefile(void) {
	char *dir = md_savedir();
	char *file = calloc(strlen(dir) + 13, sizeof(char));
	snprintf(file, strlen(dir) + 13, "%s/score", dir);

	free(dir);
	return file;
}

char * md_savefile(void) {
	char *dir = md_savedir();
	char *file = calloc(strlen(dir) + 12, sizeof(char));
	snprintf(file, strlen(dir) + 12, "%s/save", dir);

	free(dir);
	return file;
}

// When the parameter 'l' is non-zero a lock is requested. Otherwise the lock is
// released.
void md_lock(bool l) {
#if defined(WINDOWS) || defined(WASM)
	// Nothing or now.
#else
	static int fd;
	short tries;

	if (l) {
		char *f = md_scorefile();
		if ((fd = open(f, O_RDONLY)) < 1) {
			free(f);
			message("cannot lock score file", 0);
			return;
		}
		free(f);
		for (tries = 0; tries < 5; tries++)
			if (!flock(fd, LOCK_EX|LOCK_NB))
				return;
	} else {
		flock(fd, LOCK_NB);
		close(fd);
	}
#endif
}
#endif

int get_rand(int x, int y) {
	int t;
	if (x > y) {
		t = y;
		y = x;
		x = t;
	}

	long lr;
#ifdef WINDOWS
	lr = rand();
#else
	lr = random();
#endif
    // PDP-1 port: masked as it is made an int, so c1 sees r is never -0
    // (lr's flag covers every store to it).
	int r = (int)(lr & 0x3fffL);
	r = (r % ((y - x) + 1)) + x;
	return r;
}

bool rand_percent(int percentage) {
	return get_rand(1, 100) <= percentage;
}

bool coin_toss(void) {
#ifdef WINDOWS
	return ((rand() & 01) ? 1 : 0);
#else
	return ((random() & 01) ? 1 : 0);
#endif
}

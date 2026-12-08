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
 * @(#)save.c 8.1 (Berkeley) 5/31/93
 * $FreeBSD: src/games/rogue/save.c,v 1.6 1999/11/30 03:49:27 billf Exp $
 *
 * This source herein may be modified and/or distributed by anybody who
 * so desires, with the following restrictions:
 *    1.)  No portion of this notice shall be removed.
 *    2.)  Credit shall not be taken for the creation of this source.
 *    3.)  This code is not to be traded, sold, or used for personal
 *         gain or profit.
 */

#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <limits.h>
#include "rogue.h"

// PDP-1 port: every number is written and read alone, a word as two
// chars, where the original moved whole objects as chars.
// A signed word viewed as chars may come back -0, so every signed word
// read through a pointer anywhere in the game would cost an add [0]
// where it is tested; get_i and rw_l make what they read +0 once, here.
// To keep the code small, rw_s moves a run of shorts declared one after
// another in a struct (or its arrays), which c1 lays out one word each,
// in order, with nothing between.
// A new member inside a run must be added to the run's count, or the
// run split.
// The pointers in rogue and in each object are not written.
// read_pack links the objects again, and do_wear, do_wield and do_put_on
// set rogue's.
// A save file of the original's format is not read.

static void del_save_file(void);
static void r_read(FILE *, char *, int);
static void r_write(FILE *, const char *, int);
static void put_w(unsigned);
static unsigned get_w(void);
static int get_i(void);
static void put_ul(unsigned long);
static unsigned long get_ul(void);
static void rw_s(short *, short);
static void rw_u(unsigned short *);
static void rw_b(bool *, short);
static void rw_ul(unsigned long *);
static void rw_l(long *);
static void rw_game(FILE *, bool);
static void rw_object(object *);
static void read_pack(object *, FILE *, bool);
static void read_string(char *, FILE *, size_t);
static void rw_dungeon(FILE *, bool);
static void rw_id(struct id *, FILE *, int, bool);
static void rw_rooms(FILE *, bool);
static void write_pack(const object *, FILE *);
static void write_string(char *, FILE *);

static bool write_failed = 0;
static char save_name[80];

// PDP-1 port: the file rw_game moves, and which way, for the helpers.
static FILE *sv_fp;
static bool sv_rw;      // 1 writing, 0 reading

// PDP-1 port: the shorts and bools that stand alone, in the file's order.
static short *const sv_shorts[] = {
    &cur_level, &max_level, &party_room, &foods, &cur_room, &bear_trap,
    &halluc, &blind, &confused, &levitate, &haste_self, &m_moves
};
static bool *const sv_bools[] = {
    &detect_monster, &being_held, &see_invisible, &wizard, &score_only
};

char *save_file = NULL;
bool noautosave = false;

void save_game(void) {
	char fname[PATH_MAX];
	if (locked_down)
		strncpy(fname, save_file, PATH_MAX);
	else {
		if (!get_input_line("file name?", save_file, fname, 0)) {
			message("game not saved", 0);
			return;
		}
	}
	check_message();
	messagef(0, "savegame loaded from \"%s\"", fname);

	int ok = save_into_file(fname);
	if (ok) {
		save_name[0] = 0;  // Clear so it won't get removed on exit.
		clean_up("");
	}
}

bool save_into_file(const char *sfile) {
	if (sfile[0] == '~') {
		char *home = md_homedir();
		if (home != NULL) {
			size_t len = strlen(home) + strlen(sfile);
			char *name_buffer = calloc(len, sizeof(char));
			if (name_buffer == NULL) {
				message("out of memory for save file name", 0);
				sfile = error_file;
			} else {
				strcpy(name_buffer, home);
				strcat(name_buffer, sfile+1);
				sfile = name_buffer;
			}
			free(home);
		}
	}

    FILE *fp = fopen(sfile, "wb");  // PDP-1 port: b keeps every word
	if (fp == NULL) {
		messagef(0, "problem accessing the save file %s", sfile);
		return false;
	}
	md_ignore_signals();
	write_failed = false;

    rw_game(fp, 1);     // PDP-1 port: one list for the save and the restore
	fclose(fp);

	if (write_failed)
		unlink(sfile);
	return !write_failed;
}

static void del_save_file(void) {
	if (!save_name[0])
		return;
	unlink(save_name);
}

#ifdef __PDP1__
// PDP-1 port: a lost telnet caller, rgetchar's ERR, where Unix sends
// SIGHUP.
// The game is saved where the next start restores it, and kept at the
// exit, as save_game keeps it.
void hangup_save(void) {
    save_is_interactive = 0;
    if (save_into_file(save_file))
        save_name[0] = 0;
    clean_up("");
}
#endif

void restore(const char *fname) {
    FILE *fp = fopen(fname, "rb");  // PDP-1 port: b keeps every word
	if (fp == NULL)
		clean_up("cannot open file");

	nick_name = calloc(MAX_OPT_LEN, sizeof(char));
    rw_game(fp, 0);

	char buf[4];
#ifdef __PDP1__
    // PDP-1 port: a b host file holds whole words, two chars each, so a
    // save of an odd count of chars reads back one 0 char after it.
    size_t extra = fread(buf, sizeof(char), 2, fp);
    if ((extra > 1) || ((extra == 1) && (buf[0] != 0))) {
#else
	if (fread(buf, sizeof(char), 1, fp) > 0) {
#endif
		clear();
		clean_up("extra characters in file");
	}

	if (!wizard) {
		strcpy(save_name, fname);
		atexit(del_save_file);
	}
	msg_cleared = 0;
	ring_stats(0);
	fclose(fp);
}

// PDP-1 port: the game's state, written (rw 1) or read (rw 0), the
// numbers standing alone first.
// rogue.pack's own fields, only the list's head, are not written.
static void rw_game(FILE *fp, bool rw) {
    short i;

    sv_fp = fp;
    sv_rw = rw;
    rw_ul(&game_seed);
    for (i = 0; i < (short)(sizeof(sv_shorts) / sizeof(sv_shorts[0])); i++)
        rw_s(sv_shorts[i], 1);
    for (i = 0; i < (short)(sizeof(sv_bools) / sizeof(sv_bools[0])); i++)
        rw_b(sv_bools[i], 1);
    rw_b(is_wood, WANDS);
    rw_s(&traps[0].trap_type, (MAX_TRAPS * 3));
    if (rw) {
        write_string(hunger_str, fp);
        write_string(nick_name, fp);
        write_pack(&level_monsters, fp);
        write_pack(&level_objects, fp);
    } else {
        read_string(hunger_str, fp, sizeof(hunger_str));
        read_string(nick_name, fp, MAX_OPT_LEN + 1);
        read_pack(&level_monsters, fp, 0);
        read_pack(&level_objects, fp, 0);
    }
    rw_dungeon(fp, rw);
    if (!rw)
        rogue.armor = rogue.weapon = rogue.left_ring = rogue.right_ring = NULL;
    rw_s(&rogue.hp_current, 4);     // hp_current to str_max
    rw_l(&rogue.gold);
    rw_s(&rogue.exp, 1);
    rw_l(&rogue.exp_points);
    rw_s(&rogue.row, 4);            // row to moves_left
    if (rw)
        write_pack(&rogue.pack, fp);
    else
        read_pack(&rogue.pack, fp, 1);
    rw_id(id_potions, fp, POTIONS, rw);
    rw_id(id_scrolls, fp, SCROLS, rw);
    rw_id(id_wands, fp, WANDS, rw);
    rw_id(id_rings, fp, RINGS, rw);
    rw_rooms(fp, rw);
}

// PDP-1 port: an object's fields, its next_object aside.
static void rw_object(object *o) {
    rw_ul(&o->m_flags);
    if (sv_rw)
        r_write(sv_fp, o->damage, sizeof(o->damage));
    else
        r_read(sv_fp, o->damage, sizeof(o->damage));
    rw_s(&o->quantity, 7);          // quantity to identified
    rw_u(&o->which_kind);
    rw_s(&o->o_row, 10);            // o_row to hit_enchant
    rw_u(&o->what_is);
    rw_s(&o->picked_up, 1);
    rw_u(&o->in_use_flags);
}

// PDP-1 port: each object after a 1, the list's end a 0, where the
// original ended it with an object whose ichar was 0.
static void write_pack(const object *pack, FILE *fp) {
	while ((pack = pack->next_object) != NULL) {
        put_w(1);
        rw_object((object *)pack);
    }
    put_w(0);
}

static void read_pack(object *pack, FILE *fp, bool is_rogue) {
	for (;;) {
        if (get_w() == 0) {
			pack->next_object = NULL;
			break;
		}

		object *new_obj = alloc_object();
        rw_object(new_obj);
		if (is_rogue) {
			if (new_obj->in_use_flags & BEING_WORN)
				do_wear(new_obj);
			else if (new_obj->in_use_flags & BEING_WIELDED)
				do_wield(new_obj);
			else if (new_obj->in_use_flags & (ON_EITHER_HAND))
				do_put_on(new_obj, (new_obj->in_use_flags & ON_LEFT_HAND) ? 1 : 0);
		}
		pack->next_object = new_obj;
		pack = new_obj;
	}
}

static void rw_dungeon(FILE *fp, bool rw) {
	for (short i = 0; i < DROWS; i++) {
		char buf[DCOLS];
		if (rw) {
			r_write(fp, (char *) dungeon[i], (DCOLS * sizeof(dungeon[0][0])));
#ifdef __PDP1__
            md_get_row(i, 0, buf, DCOLS);   // PDP-1 port: a row a call
#else
			for (short j = 0; j < DCOLS; j++)
				buf[j] = (short)mvinch(i, j);
#endif
			r_write(fp, buf, DCOLS);
		} else {
			r_read(fp, (char *) dungeon[i], (DCOLS * sizeof(dungeon[0][0])));
			r_read(fp, buf, DCOLS);
#ifdef __PDP1__
            md_put_row(i, 0, buf, DCOLS);   // PDP-1 port: a row a call
#else
			for (short j = 0; j < DCOLS; j++)
				mvaddch(i, j, buf[j]);
#endif
		}
	}
}

static void rw_id(struct id id_table[], FILE *fp, int n, bool wr) {
	for (short i = 0; i < n; i++) {
        rw_s(&id_table[i].value, 1);
        rw_u(&id_table[i].id_status);
		if (wr) {
			write_string(id_table[i].title, fp);
		} else {
			read_string(id_table[i].title, fp, MAX_ID_TITLE_LEN);
		}
	}
}

static void write_string(char *s, FILE *fp) {
	short n = strlen(s) + 1;
    put_w(n);
	r_write(fp, s, n);
}

static void read_string(char *s, FILE *fp, size_t len) {
    short n = get_i();
	if (n < 0 || n > (short)len)
		clean_up("read_string: corrupt game file");
	r_read(fp, s, n);
	s[n - 1] = 0;  // ensure null termination
}

static void rw_rooms(FILE *fp, bool rw) {
	for (short i = 0; i < MAXROOMS; i++) {
        rw_s(&rooms[i].bottom_row, 24);     // the sides, then doors[4]
        rw_u(&rooms[i].is_room);
	}
}

static void r_read(FILE *fp, char *buf, int n) {
	if (fread(buf, sizeof(char), n, fp) != (unsigned)n)
		clean_up("read() failed, don't know why");
}

static void r_write(FILE *fp, const char *buf, int n) {
	if (!write_failed) {
		if (fwrite(buf, sizeof(char), n, fp) != (unsigned)n) {
			message("write() failed, don't know why", 0);
			sound_bell();
			write_failed = true;
		}
	}
}

// PDP-1 port: a word as two chars, the high half first, by r_write and
// r_read (fread and fwrite, which the game links already, where getc
// would bring a read window of its own); the file is opened b, which
// keeps each char's 9 bits.
static void put_w(unsigned w) {
    char b[2];

    b[0] = (w >> 9);
    b[1] = (w & 0777);
    r_write(sv_fp, b, 2);
}

static unsigned get_w(void) {
    char b[2];

    r_read(sv_fp, b, 2);
    return (((unsigned)b[0] << 9) | (unsigned)b[1]);
}

// PDP-1 port: a word read as an int, made +0 if it was -0 (the + 0, an
// add, which never leaves -0).
static int get_i(void) {
    return ((int)get_w() + 0);
}

// PDP-1 port: n shorts from p on, consecutive, each a word.
static void rw_s(short *p, short n) {
    for (; n > 0; n--, p++) {
        if (sv_rw)
            put_w((unsigned)*p);
        else
            *p = get_i();
    }
}

static void rw_u(unsigned short *p) {
    if (sv_rw)
        put_w(*p);
    else
        *p = get_w();
}

static void rw_b(bool *p, short n) {
    for (; n > 0; n--, p++) {
        if (sv_rw)
            put_w(*p);
        else
            *p = (get_w() != 0);
    }
}

// PDP-1 port: a long as two words, the high first.
static void put_ul(unsigned long v) {
    put_w((unsigned)(v >> 18));
    put_w((unsigned)v);
}

static unsigned long get_ul(void) {
    unsigned long hi = get_w();

    return ((hi << 18) | get_w());
}

static void rw_ul(unsigned long *p) {
    if (sv_rw)
        put_ul(*p);
    else
        *p = get_ul();
}

// PDP-1 port: a long, made +0 as get_i makes an int.
static void rw_l(long *p) {
    if (sv_rw)
        put_ul((unsigned long)*p);
    else
        *p = ((long)get_ul() + 0L);
}

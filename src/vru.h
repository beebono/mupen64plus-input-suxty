/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *   mupen64plus-input-suxty - vru.h       
 *   Mupen64Plus homepage: https://mupen64plus.org/                        *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 *   This program is distributed in the hope that it will be useful,       *
 *   but WITHOUT ANY WARRANTY; without even the implied warranty of        *
 *   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the         *
 *   GNU General Public License for more details.                          *
 * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * */

#ifndef SUXTY_VRU_H
#define SUXTY_VRU_H

#include <stdint.h>

typedef struct {
    const char *hex, *label;
    const char *choice;                          /* the first way to say it (tools/vru_groups_en.txt) */
    const char *cat;                             /* its category, or "" */
    int rank;                                    /* its line: the place of its row; 500 = on no line */
    int sub;                                     /* its place among a category's choices */
} vru_word_label;
typedef struct { const char *label, *phrase; } vru_phrase;     /* sorted by label; vru_phrases_en.c */
extern const vru_phrase g_vru_phrases_en[];
extern const int g_vru_phrases_en_count;
extern const vru_word_label g_vru_words_en[];   /* sorted by hex; vru_words_en.c */
extern const int g_vru_words_en_count;

int      vru_game(const char cart_id[2]);
void     vru_start(int on);                      /* also opens SUXTY_RECORD / SUXTY_PLAY */
void     vru_stop(void);
int      vru_active(void);
int      vru_voice_possible(void);                /* the Voice setting matters: a VRU game, a microphone, the model */
uint32_t vru_play(int control, uint32_t keys);   /* SUXTY_PLAY: player 1's pad from a recording */
uint32_t vru_keys(int control, uint32_t keys);   /* every GetKeys result passes here */
int      vru_toast_visible(void);
void     vru_draw(int w, int h);                 /* between ugl_begin_overlay() and ugl_end() */

#endif

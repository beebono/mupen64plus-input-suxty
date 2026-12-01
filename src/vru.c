/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *   mupen64plus-input-suxty - vru.c                                     *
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

/* The Voice Recognition Unit on port 4 for the games that use it. The core runs the device and hands us the game's
 * word list; we answer what was "heard". The game turns the microphone on while player 1 holds Z: then a list of the
 * words it accepts opens, the D-pad picks one and releasing Z says it. The game sees only Z meanwhile. The ways to say
 * one choice share a row, and choices may sit in a category row (English: tools/vru_groups_en.txt; Japanese: spellings
 * that normalise alike): Right opens a category's choices or a choice's other ways in a box beside it, Left closes it.
 * With a microphone (voice.c) and the Voice setting on Mic or Both, the talk is also recognised: Mic answers what was
 * heard, Both moves the list to it as it is heard (until the D-pad is used), so release answers it.
 * SUXTY_RECORD=<file> also lands here: every change of player 1's pad as "poll:keys:0" (hex BUTTONS, before the list
 * hides anything), of the VRU's Z as "poll:keys:3", and each VRU call as a '#' line. SUXTY_PLAY=<file> feeds such a
 * recording back as player 1's pad, poll by poll (the poll = player 1's GetKeys count). */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <SDL.h>

#include "font.h"
#include "gl.h"
#include "m64p_plugin.h"
#include "m64p_types.h"
#include "main.h"
#include "cfg.h"
#include "toast.h"
#include "ui.h"
#include "voice.h"
#include "vru.h"

#define VRU_MAX_WORDS 256
#define VRU_MAX_LEN   40
#define LABEL_LEN     48
#define ROWS          6

#define K_DRIGHT 0x0001u
#define K_DLEFT  0x0002u
#define K_DDOWN  0x0004u
#define K_DUP    0x0008u
#define K_Z      0x0020u

static int      l_on;
static int      l_nwords;
static uint16_t l_words[VRU_MAX_WORDS][VRU_MAX_LEN];
static uint8_t  l_wlen[VRU_MAX_WORDS];
static int      l_mic;

/* entries: one per label, 0 is "Nothing"; identical labels share the entry of their first word. choices: the entries
 * said the same way, under a head entry. The list is a stack of levels; an item is an entry (< ITEM_CHOICE), a choice
 * (ITEM_CHOICE + c) or a category, given by one of its choices (ITEM_CAT + c). */
#define ITEM_CHOICE 1000
#define ITEM_CAT    2000
#define LEVELS      3

static char     l_label[VRU_MAX_WORDS + 1][LABEL_LEN];
static char     l_choice[VRU_MAX_WORDS + 1][LABEL_LEN];
static char     l_cat[VRU_MAX_WORDS + 1][LABEL_LEN];
static int      l_first[VRU_MAX_WORDS + 1];
static int      l_rank[VRU_MAX_WORDS + 1], l_sub[VRU_MAX_WORDS + 1];
static int      l_nentries;

static int      l_ch_head[VRU_MAX_WORDS + 1], l_ch_n[VRU_MAX_WORDS + 1], l_nch;
static int      l_ech[VRU_MAX_WORDS + 1];        /* entry -> its choice */

typedef struct { int item[VRU_MAX_WORDS + 1]; int n, sel, top; } level;
static level    l_lv[LEVELS];
static int      l_depth;                        /* the open level: 0 = the list */

static int      l_open;

typedef enum { VOICE_PAD, VOICE_MIC, VOICE_BOTH } voice_mode;
static voice_mode l_vmode;                      /* this utterance's */
static int      l_listening;                    /* the recogniser runs for this utterance */
static int      l_user_moved, l_last_partial;
static uint32_t l_tail_until;                   /* Z still "held" for the game: the last words reach the microphone late */
#define TAIL_MS 300
static int      l_lang;

static uint32_t l_nav_prev, l_nav_next_ms;
static int      l_released;                     /* polls since Z went up with the list open */
static uint32_t l_p1z;

static FILE    *l_rec;
static unsigned l_poll;
static uint32_t l_last[4];

static struct { unsigned poll; uint32_t keys; } *l_play;
static int      l_nplay, l_play_pos;
static uint32_t l_play_keys;

static void rec(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void rec(const char *fmt, ...)
{
    va_list ap;
    if (l_rec == NULL)
        return;
    fprintf(l_rec, "# %u ", l_poll);
    va_start(ap, fmt);
    vfprintf(l_rec, fmt, ap);
    va_end(ap);
    fputc('\n', l_rec);
    fflush(l_rec);
}

static void record(int control, uint32_t keys)
{
    if (l_rec == NULL || control < 0 || control >= 4 || keys == l_last[control])
        return;
    l_last[control] = keys;
    fprintf(l_rec, "%u:%08x:%d\n", l_poll, (unsigned) keys, control);
    fflush(l_rec);
}

int vru_game(const char cart_id[2])
{
    return memcmp(cart_id, "PG", 2) == 0          /* Hey You, Pikachu! / Pikachuu Genki de Chuu */
        || memcmp(cart_id, "D6", 2) == 0;         /* Densha de Go! 64 */
}

static void list_reset(void)
{
    l_nwords = 0;
    snprintf(l_label[0], LABEL_LEN, "Nothing");
    l_choice[0][0] = 0;
    l_cat[0][0] = 0;
    l_first[0] = -1;
    l_rank[0] = -1;
    l_sub[0] = 0;
    l_nentries = 1;
    l_open = 0;
}

static voice_mode voice_setting(void)
{
    const char *v = cfg_get_scoped("input", "voice", "both");
    return strcasecmp(v, "pad") == 0 ? VOICE_PAD : strcasecmp(v, "mic") == 0 ? VOICE_MIC : VOICE_BOTH;
}

void vru_start(int on)
{
    const char *path = SDL_getenv("SUXTY_RECORD");
    l_on = on;
    l_lang = 0;
    if (on && voice_setting() != VOICE_PAD)
        voice_open();                                  /* the model loads in the background meanwhile */
    l_mic = 0;
    l_poll = 0;
    l_p1z = 0;
    memset(l_last, 0, sizeof(l_last));
    list_reset();
    if (path != NULL && l_rec == NULL)
    {
        l_rec = fopen(path, "w");
        if (l_rec == NULL)
            DebugMessage(M64MSG_WARNING, "SUXTY_RECORD: cannot write '%s'", path);
        else
            DebugMessage(M64MSG_INFO, "recording the inputs to '%s'", path);
    }
    path = SDL_getenv("SUXTY_PLAY");
    free(l_play);
    l_play = NULL;
    l_nplay = l_play_pos = 0;
    l_play_keys = 0;
    if (path != NULL)
    {
        FILE *f = fopen(path, "r");
        char line[128];
        int cap = 0;
        unsigned poll, keys;
        int port;
        while (f != NULL && fgets(line, sizeof(line), f) != NULL)
        {
            if (sscanf(line, "%u:%x:%d", &poll, &keys, &port) != 3 || port != 0)
                continue;
            if (l_nplay == cap)
            {
                void *n = realloc(l_play, (size_t) (cap = cap ? cap * 2 : 256) * sizeof(*l_play));
                if (n == NULL)
                    break;
                l_play = n;
            }
            l_play[l_nplay].poll = poll;
            l_play[l_nplay++].keys = keys;
        }
        if (f != NULL)
            fclose(f);
        DebugMessage(f != NULL ? M64MSG_INFO : M64MSG_WARNING, "SUXTY_PLAY: %d key changes from '%s'", l_nplay, path);
    }
    if (on)
        DebugMessage(M64MSG_INFO, "VRU on port 4");
}

uint32_t vru_play(int control, uint32_t keys)
{
    if (l_play == NULL || control != 0)
        return keys;
    while (l_play_pos < l_nplay && l_play[l_play_pos].poll <= l_poll + 1)
        l_play_keys = l_play[l_play_pos++].keys;
    return l_play_keys;
}

void vru_stop(void)
{
    voice_close();
    l_listening = 0;
    if (l_rec != NULL)
        fclose(l_rec);
    l_rec = NULL;
    l_open = 0;
}

int vru_active(void)
{
    return l_on;
}

int vru_voice_possible(void)
{
    return l_on && l_lang == 0 && (voice_available() || voice_open() == 0);
}

/* ---- labels ---- */

static void word_hex(int i, char *out, size_t size)
{
    size_t n = 0;
    int k;
    out[0] = 0;
    for (k = 0; k < l_wlen[i] && n + 5 < size; k++)
        n += (size_t) snprintf(out + n, size - n, "%04X", l_words[i][k]);
}

static int cmp_hex(const void *key, const void *elem)
{
    return strcmp((const char *) key, ((const vru_word_label *) elem)->hex);
}

/* Shift-JIS kana in gojuon order (hiragana 0x829F.., katakana 0x8340.. with 0x837F skipped); "*" = small kana */
static const char *const KANA[] = {
    "*a", "a", "*i", "i", "*u", "u", "*e", "e", "*o", "o", "ka", "ga", "ki", "gi", "ku", "gu", "ke", "ge", "ko", "go",
    "sa", "za", "shi", "ji", "su", "zu", "se", "ze", "so", "zo", "ta", "da", "chi", "ji", "*tsu", "tsu", "zu", "te",
    "de", "to", "do", "na", "ni", "nu", "ne", "no", "ha", "ba", "pa", "hi", "bi", "pi", "fu", "bu", "pu", "he", "be",
    "pe", "ho", "bo", "po", "ma", "mi", "mu", "me", "mo", "*ya", "ya", "*yu", "yu", "*yo", "yo", "ra", "ri", "ru", "re",
    "ro", "*wa", "wa", "i", "e", "o", "n", "vu"
};

static void romaji(int i, char *out, size_t size)
{
    size_t n = 0;
    int k, dbl = 0;
    out[0] = 0;
    for (k = 0; k < l_wlen[i] && l_words[i][k] != 0 && n + 8 < size; k++)
    {
        unsigned c = l_words[i][k], idx;
        const char *r;
        if (c == 0x815B)                                  /* long vowel mark: repeat the vowel */
        {
            if (n > 0)
            {
                out[n] = out[n - 1];
                out[++n] = 0;
            }
            continue;
        }
        if (c >= 0x829F && c <= 0x82F1)
            idx = c - 0x829F;
        else if (c >= 0x8340 && c <= 0x8394)
            idx = c - 0x8340 - (c > 0x837F ? 1 : 0);
        else
            continue;
        if (idx >= sizeof(KANA) / sizeof(KANA[0]))
            continue;
        r = KANA[idx];
        if (strcmp(r, "*tsu") == 0)                       /* small tsu: double the next consonant */
        {
            dbl = 1;
            continue;
        }
        if (r[0] == '*')
        {
            r++;
            if (r[0] == 'y' && n >= 2 && out[n - 1] == 'i')   /* ki + small ya = kya; shi + ya = sha */
            {
                n--;
                if (n >= 2 && (strncmp(out + n - 2, "sh", 2) == 0 || strncmp(out + n - 2, "ch", 2) == 0))
                    r++;
                else if (n >= 1 && out[n - 1] == 'j')
                    r++;
            }
        }
        if (dbl && r[0] != 0)
            out[n++] = r[0] == 'c' ? 't' : r[0];
        dbl = 0;
        n += (size_t) snprintf(out + n, size - n, "%s", r);
    }
    if (out[0] >= 'a' && out[0] <= 'z')
        out[0] = (char) (out[0] - 'a' + 'A');
}

/* the group of a Japanese word: its romaji without long vowels and doubled consonants (pikatchuu, pikachu -> pikachu) */
static void kana_group(const char *lab, char *out, size_t size)
{
    size_t n = 0;
    const char *p;
    for (p = lab; *p != 0 && n + 1 < size; p++)
    {
        char c = (char) (*p >= 'A' && *p <= 'Z' ? *p - 'A' + 'a' : *p);
        int vowel = c == 'a' || c == 'i' || c == 'u' || c == 'e' || c == 'o';
        if (n > 0 && c == out[n - 1])
            continue;                                      /* uu, oo, kk, tt, nn */
        if (n > 0 && c == 'u' && out[n - 1] == 'o')
            continue;                                      /* ou */
        if (!vowel && c == 't' && p[1] == 'c' && p[2] == 'h')
            continue;                                      /* tch */
        out[n++] = c;
    }
    out[n] = 0;
}

static int add_entry(int word, int lang)
{
    char lab[LABEL_LEN], key[LABEL_LEN], cat[LABEL_LEN], hex[VRU_MAX_LEN * 4 + 1];
    int e, rank = 500, sub = 0;
    key[0] = cat[0] = 0;
    if (lang == 1)
    {
        romaji(word, lab, sizeof(lab));
        kana_group(lab, key, sizeof(key));
    }
    else
    {
        const vru_word_label *hit;
        word_hex(word, hex, sizeof(hex));
        hit = (const vru_word_label *) bsearch(hex, g_vru_words_en, (size_t) g_vru_words_en_count, sizeof(g_vru_words_en[0]), cmp_hex);
        lab[0] = 0;
        if (hit != NULL)
        {
            snprintf(lab, sizeof(lab), "%s", hit->label);
            snprintf(key, sizeof(key), "%s", hit->choice);
            snprintf(cat, sizeof(cat), "%s", hit->cat);
            rank = hit->rank;
            sub = hit->sub;
        }
    }
    if (lab[0] == 0)
        snprintf(lab, sizeof(lab), "Word %d", word + 1);
    if (key[0] == 0)
        snprintf(key, sizeof(key), "%s", lab);
    for (e = 1; e < l_nentries; e++)
        if (strcmp(l_label[e], lab) == 0)
            return e;
    snprintf(l_label[l_nentries], LABEL_LEN, "%s", lab);
    snprintf(l_choice[l_nentries], LABEL_LEN, "%s", key);
    snprintf(l_cat[l_nentries], LABEL_LEN, "%s", cat);
    l_first[l_nentries] = word;
    l_rank[l_nentries] = rank;
    l_sub[l_nentries] = sub;
    return l_nentries++;
}

/* ---- the list ---- */

#define NAV_UNSET 0xFFFFFFFFu

/* the choices: entries with one key; the head is the entry named like the key if the game listens for it */
static void build_choices(void)
{
    int e, c;
    l_nch = 0;
    for (e = 1; e < l_nentries; e++)
    {
        for (c = 0; c < l_nch && strcmp(l_choice[l_ch_head[c]], l_choice[e]) != 0; c++)
            ;
        if (c == l_nch)
        {
            l_ch_head[l_nch] = e;
            l_ch_n[l_nch++] = 0;
        }
        else if (strcmp(l_label[e], l_choice[e]) == 0 && strcmp(l_label[l_ch_head[c]], l_choice[e]) != 0)
            l_ch_head[c] = e;
        l_ech[e] = c;
        l_ch_n[c]++;
    }
}

static int item_entry(int it)
{
    return it >= ITEM_CAT ? l_ch_head[it - ITEM_CAT] : it >= ITEM_CHOICE ? l_ch_head[it - ITEM_CHOICE] : it;
}

static const char *item_label(int it)
{
    return it >= ITEM_CAT ? l_cat[item_entry(it)] : l_label[item_entry(it)];
}

static int item_more(int it)
{
    return it >= ITEM_CAT || (it >= ITEM_CHOICE && l_ch_n[it - ITEM_CHOICE] > 1);
}

/* by rank (or a category's sub), the game's order within one; insertion sort, the lists are short */
static void sort_items(level *lv, int from, int by_sub)
{
    int i, k;
    for (i = from + 1; i < lv->n; i++)
    {
        int v = lv->item[i], kv = by_sub ? l_sub[item_entry(v)] : l_rank[item_entry(v)];
        for (k = i; k > from; k--)
        {
            int u = lv->item[k - 1], ku = by_sub ? l_sub[item_entry(u)] : l_rank[item_entry(u)];
            if (ku <= kv)
                break;
            lv->item[k] = u;
        }
        lv->item[k] = v;
    }
}

static void build_top(void)
{
    level *lv = &l_lv[0];
    int c, k;
    lv->n = 0;
    lv->sel = lv->top = 0;
    lv->item[lv->n++] = 0;
    for (c = 0; c < l_nch; c++)
    {
        const char *cat = l_cat[l_ch_head[c]];
        if (cat[0] == 0)
            lv->item[lv->n++] = ITEM_CHOICE + c;
        else
        {
            for (k = 0; k < c && strcmp(l_cat[l_ch_head[k]], cat) != 0; k++)
                ;
            if (k == c)                                    /* the category's row, at its first choice */
                lv->item[lv->n++] = ITEM_CAT + c;
        }
    }
    sort_items(lv, 1, 0);
}

static void push_level(void)
{
    level *up = &l_lv[l_depth], *lv;
    int it = up->item[up->sel], c, e;
    if (l_depth + 1 >= LEVELS || !item_more(it))
        return;
    lv = &l_lv[++l_depth];
    lv->n = lv->sel = lv->top = 0;
    if (it >= ITEM_CAT)
    {
        const char *cat = l_cat[item_entry(it)];
        for (c = 0; c < l_nch; c++)
            if (strcmp(l_cat[l_ch_head[c]], cat) == 0)
                lv->item[lv->n++] = ITEM_CHOICE + c;
        sort_items(lv, 0, 1);
    }
    else
        for (e = 1; e < l_nentries; e++)
            if (l_ech[e] == it - ITEM_CHOICE && e != l_ch_head[it - ITEM_CHOICE])
                lv->item[lv->n++] = e;
}

static int find_item(const level *lv, int it)
{
    int r;
    for (r = 0; r < lv->n; r++)
        if (lv->item[r] == it)
            return r;
    return -1;
}

static void select_row(level *lv, int r)
{
    lv->sel = r;
    if (lv->sel < lv->top)
        lv->top = lv->sel;
    if (lv->sel >= lv->top + ROWS)
        lv->top = lv->sel - ROWS + 1;
}

/* opens the list down to entry e: its category, its choice, the way it is said */
static void select_entry(int e)
{
    int c = l_ech[e], head = l_ch_head[c], r, k;
    l_depth = 0;
    if (l_cat[head][0] != 0)
    {
        for (k = 0; k < l_nch && strcmp(l_cat[l_ch_head[k]], l_cat[head]) != 0; k++)
            ;
        for (r = 0; r < l_lv[0].n && !(l_lv[0].item[r] >= ITEM_CAT && strcmp(l_cat[item_entry(l_lv[0].item[r])], l_cat[head]) == 0); r++)
            ;
        if (r == l_lv[0].n)
            return;
        select_row(&l_lv[0], r);
        push_level();
        if ((r = find_item(&l_lv[l_depth], ITEM_CHOICE + c)) < 0)
            return;
        select_row(&l_lv[l_depth], r);
    }
    else if ((r = find_item(&l_lv[0], ITEM_CHOICE + c)) >= 0)
        select_row(&l_lv[0], r);
    else
        return;
    if (e != head)
    {
        push_level();
        if ((r = find_item(&l_lv[l_depth], e)) >= 0)
            select_row(&l_lv[l_depth], r);
    }
}

static int cmp_phrase(const void *key, const void *elem)
{
    return strcmp((const char *) key, ((const vru_phrase *) elem)->label);
}

/* the recogniser listens for the phrases of the loaded words (English only: the model is) */
static void start_listening(void)
{
    static const char *phr[VRU_MAX_WORDS + 1];
    static int ids[VRU_MAX_WORDS + 1];
    int e, n = 0;
    l_vmode = voice_setting();
    l_listening = 0;
    l_user_moved = 0;
    l_last_partial = -1;
    if (l_vmode == VOICE_PAD || l_lang != 0)
        return;
    voice_open();
    if (!voice_available())
        return;
    for (e = 1; e < l_nentries; e++)
    {
        const vru_phrase *p = (const vru_phrase *) bsearch(l_label[e], g_vru_phrases_en, (size_t) g_vru_phrases_en_count,
                                                           sizeof(g_vru_phrases_en[0]), cmp_phrase);
        if (p != NULL)
        {
            phr[n] = p->phrase;
            ids[n++] = e;
        }
    }
    voice_begin(phr, ids, n);
    l_listening = 1;
}

static void open_list(void)
{
    l_open = 1;
    l_depth = 0;
    l_released = 0;
    l_nav_prev = NAV_UNSET;
    build_choices();
    build_top();
    start_listening();
    if (l_rec != NULL)
    {
        int r;
        rec("list open (%d entries, %d rows)", l_nentries, l_lv[0].n);
        for (r = 0; r < l_lv[0].n; r++)
            fprintf(l_rec, "#   %s%s\n", item_label(l_lv[0].item[r]), item_more(l_lv[0].item[r]) ? " >" : "");
    }
}

static void step(level *lv, int d)
{
    lv->sel += d;
    if (lv->sel < 0)
        lv->sel = 0;
    if (lv->sel >= lv->n)
        lv->sel = lv->n - 1;
    if (lv->sel < lv->top)
        lv->top = lv->sel;
    if (lv->sel >= lv->top + ROWS)
        lv->top = lv->sel - ROWS + 1;
}

/* a direction moves once, then repeats after 350 ms; one held when the list opens does nothing until released */
static void navigate(uint32_t keys)
{
    int sy = (int8_t) (keys >> 24), sx = (int8_t) (keys >> 16);
    uint32_t dir = keys & (K_DUP | K_DDOWN | K_DLEFT | K_DRIGHT);
    uint32_t now = SDL_GetTicks();
    if (sy > 40)
        dir |= K_DUP;
    else if (sy < -40)
        dir |= K_DDOWN;
    else if (sx > 40)
        dir |= K_DRIGHT;
    else if (sx < -40)
        dir |= K_DLEFT;
    if (l_nav_prev == NAV_UNSET)
    {
        l_nav_prev = dir;
        return;
    }
    if (dir != l_nav_prev)
    {
        l_nav_prev = dir;
        if (dir == 0)
            return;
        l_nav_next_ms = now + 350;
    }
    else if (dir == 0 || (int32_t) (now - l_nav_next_ms) < 0)
        return;
    else
        l_nav_next_ms = now + 90;
    if (l_listening && l_vmode == VOICE_MIC)
        return;
    l_user_moved = 1;
    if (dir & (K_DUP | K_DDOWN))
        step(&l_lv[l_depth], (dir & K_DUP) ? -1 : 1);
    else if (dir & K_DRIGHT)
        push_level();
    else if ((dir & K_DLEFT) && l_depth > 0)
        l_depth--;
}

/* the word the highlighted item says, or -1 */
static int chosen_word(int *entry)
{
    int it = l_lv[l_depth].item[l_lv[l_depth].sel], e;
    *entry = 0;
    if (!l_open || it >= ITEM_CAT)
        return -1;
    e = item_entry(it);
    *entry = e;
    return e > 0 ? l_first[e] : -1;
}

uint32_t vru_keys(int control, uint32_t keys)
{
    if (control == 0)
    {
        l_poll++;
        l_p1z = keys & K_Z;
        record(0, keys);
        if (l_open && l_listening && !l_p1z)               /* keep talking TAIL_MS longer for the game and the recogniser */
        {
            uint32_t now = SDL_GetTicks();
            if (l_tail_until == 0)
                l_tail_until = now + TAIL_MS;
            if ((int32_t) (l_tail_until - now) > 0)
            {
                l_p1z = K_Z;
                keys |= K_Z;
            }
        }
        else
            l_tail_until = 0;
        if (l_on && !l_open && l_mic && l_p1z && l_nentries > 1)
            open_list();
        if (l_open)
        {
            navigate(keys);
            if (l_listening && l_vmode == VOICE_BOTH && !l_user_moved)
            {
                int p = voice_partial();
                if (p > 0 && p != l_last_partial)
                {
                    l_last_partial = p;
                    select_entry(p);
                }
            }
            if (!l_p1z && ++l_released > 30)             /* Z is up and the game never asked */
            {
                l_open = 0;
                if (l_listening)
                    voice_cancel();
                l_listening = 0;
                rec("list closed unanswered");
            }
            keys &= K_Z;
        }
    }
    if (l_on && control == 3)
        keys = l_p1z;
    if (control != 0)
        record(control, keys);
    return keys;
}

int vru_toast_visible(void)
{
    return l_open;
}

typedef struct { int x, y, w, h, scale, pad, border, lh; } box_geo;

static void draw_box(const box_geo *g, const char *title, const level *lv, int active, const char *hint)
{
    const uint32_t accent = UGL_RGBA(150, 190, 255, 255);
    int rows = lv->n < ROWS ? lv->n : ROWS, i, step_y = g->lh + g->pad, line = 0;
    ugl_rect(g->x - g->border, g->y - g->border, g->w + 2 * g->border, g->h + 2 * g->border, UGL_RGBA(70, 130, 230, 255));
    ugl_rect(g->x, g->y, g->w, g->h, UGL_RGBA(10, 14, 22, 230));
    if (title != NULL)
    {
        ugl_text(g->x + 2 * g->pad, g->y + g->pad, g->scale, accent, title);
        line = 1;
    }
    for (i = 0; i < rows; i++)
    {
        int r = lv->top + i, it = lv->item[r], ry = g->y + g->pad + (i + line) * step_y;
        const char *lab = item_label(it);
        if (r == lv->sel)
            ugl_rect(g->x + g->pad, ry - g->pad / 2, g->w - 2 * g->pad, g->lh + g->pad,
                     active ? UGL_RGBA(70, 130, 230, 200) : UGL_RGBA(70, 130, 230, 90));
        ugl_text(g->x + 2 * g->pad, ry, g->scale, it == 0 ? UGL_RGBA(170, 178, 192, 255) : it >= ITEM_CAT ? accent
                                                                                       : UGL_RGBA(240, 244, 255, 255), lab);
        if (item_more(it))
            ugl_text(g->x + 2 * g->pad + ugl_text_width(g->scale, lab) + g->pad, ry, g->scale, accent, "\x04");
    }
    if (lv->top > 0)
        ugl_text(g->x + g->w - 2 * g->pad - ugl_text_width(g->scale, "\x02"), g->y + g->pad + line * step_y, g->scale, accent, "\x02");
    if (lv->top + rows < lv->n)
        ugl_text(g->x + g->w - 2 * g->pad - ugl_text_width(g->scale, "\x01"), g->y + g->pad + (rows - 1 + line) * step_y, g->scale, accent, "\x01");
    if (hint != NULL)
        ugl_text(g->x + 2 * g->pad, g->y + g->pad + (rows + line) * step_y, g->scale, UGL_RGBA(150, 160, 180, 255), hint);
}

static int level_width(const box_geo *g, const level *lv)
{
    int i, tw = 0;
    for (i = 0; i < lv->n; i++)
    {
        int lw = ugl_text_width(g->scale, item_label(lv->item[i]))
               + (item_more(lv->item[i]) ? g->pad + ugl_text_width(g->scale, "\x04") : 0);
        if (lw > tw)
            tw = lw;
    }
    return tw + 4 * g->pad + ugl_text_width(g->scale, "\x02");
}

void vru_draw(int w, int h)
{
    ui_metrics m;
    box_geo g;
    int d, rows;
    const char *hint = "\x02\x01 Choose   Release Z: Say";

    if (!l_open)
        return;
    ui_metrics_for(&m, w, h);
    g.scale = m.body > 1 ? m.body : 1;
    if (m.body == 1 && m.item == 2)
        g.scale = 2;
    g.pad = 3 * m.body;
    g.border = m.body;
    g.lh = FONT_GLYPH_H * g.scale;
    if (l_listening && l_vmode == VOICE_MIC)            /* no list: just that it listens */
    {
        const char *t = "Listening...";
        g.w = ugl_text_width(g.scale, t) + 4 * g.pad;
        g.h = g.lh + 2 * g.pad;
        g.x = w / 16;
        g.y = h - h / 6 - g.h;
        ugl_rect(g.x - g.border, g.y - g.border, g.w + 2 * g.border, g.h + 2 * g.border, UGL_RGBA(70, 130, 230, 255));
        ugl_rect(g.x, g.y, g.w, g.h, UGL_RGBA(10, 14, 22, 230));
        ugl_text(g.x + 2 * g.pad, g.y + g.pad, g.scale, UGL_RGBA(150, 190, 255, 255), t);
        return;
    }
    rows = l_lv[0].n < ROWS ? l_lv[0].n : ROWS;
    g.w = level_width(&g, &l_lv[0]);
    if (ugl_text_width(g.scale, hint) + 4 * g.pad > g.w)
        g.w = ugl_text_width(g.scale, hint) + 4 * g.pad;
    g.h = (rows + 2) * (g.lh + g.pad) + g.pad;
    g.x = w / 16;
    g.y = (h - g.h) / 2;
    draw_box(&g, "Say", &l_lv[0], l_depth == 0, hint);
    for (d = 1; d <= l_depth; d++)
    {
        const level *up = &l_lv[d - 1], *lv = &l_lv[d];
        box_geo p = g;
        int prow = lv->n < ROWS ? lv->n : ROWS, up_line = d == 1 ? 1 : 0;
        p.w = level_width(&g, lv);
        p.h = prow * (g.lh + g.pad) + g.pad;
        p.x = g.x + g.w + 2 * g.border + g.pad;
        p.y = g.y + g.pad + (up->sel - up->top + up_line) * (g.lh + g.pad) - g.pad;   /* level with its row */
        if (p.y + p.h > h - g.border)
            p.y = h - g.border - p.h;
        if (p.y < g.border)
            p.y = g.border;
        if (p.x + p.w > w - g.border)
            p.x = w - g.border - p.w;
        draw_box(&p, NULL, lv, d == l_depth, NULL);
        g = p;
    }
}

/* ---- the input plugin's VRU interface (emulation thread) ---- */

EXPORT void CALL SendVRUWord(uint16_t length, uint16_t *word, uint8_t lang)
{
    char hex[VRU_MAX_LEN * 4 + 1];
    if (l_nwords >= VRU_MAX_WORDS || word == NULL)
        return;
    if (length > VRU_MAX_LEN)
        length = VRU_MAX_LEN;
    memcpy(l_words[l_nwords], word, length * sizeof(uint16_t));
    l_wlen[l_nwords] = (uint8_t) length;
    word_hex(l_nwords, hex, sizeof(hex));
    l_lang = lang;
    rec("word %d lang %u %s = %s", l_nwords, lang, hex, l_label[add_entry(l_nwords, lang)]);
    l_nwords++;
}

EXPORT void CALL SetMicState(int state)
{
    l_mic = state;
    rec("mic %d", state);
    if (!state && l_open && !l_p1z)
        l_open = 0;
}

EXPORT void CALL ReadVRUResults(uint16_t *error_flags, uint16_t *num_results, uint16_t *mic_level, uint16_t *voice_level,
                                uint16_t *voice_length, uint16_t *matches)
{
    int i, e, word;
    if (l_open && l_listening)
    {
        int heard = voice_end();
        rec("voice heard %d %s%s", heard, heard > 0 ? l_label[heard] : "(nothing clear)", l_user_moved ? " (list moved by hand)" : "");
        if (l_vmode == VOICE_MIC)
        {
            l_depth = 0;
            l_lv[0].sel = 0;
            if (heard > 0)
                select_entry(heard);
            toast_show(heard > 0 ? TOAST_INFO : TOAST_ERROR, heard > 0 ? "\"%s\"" : "%s", heard > 0 ? l_label[heard] : "Not understood");
        }
        else if (heard > 0 && !l_user_moved)
            select_entry(heard);
    }
    l_listening = 0;
    word = chosen_word(&e);
    *error_flags = 0;
    *num_results = word >= 0 ? 1 : 0;
    *mic_level = 0x0BB8;
    *voice_level = 0x0BB8;
    *voice_length = 0x8004;
    for (i = 0; i < 10; i++)
        matches[i] = (i & 1) ? 0 : 0x7FFF;      /* (word, distance) x 5; 0x7FFF = none */
    if (word >= 0)
        matches[0] = (uint16_t) word;
    rec("read -> %d %s", word, word >= 0 ? l_label[e] : "(nothing)");
    l_open = 0;
}

EXPORT void CALL ClearVRUWords(uint8_t length)
{
    rec("clear %u (had %d)", length, l_nwords);
    list_reset();
}

EXPORT void CALL SetVRUWordMask(uint8_t length, uint8_t *mask)
{
    (void) mask;
    rec("mask %u", length);
}

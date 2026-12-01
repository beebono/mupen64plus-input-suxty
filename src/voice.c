/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *   mupen64plus-input-suxty - voice.c                                     *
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

/* The VRU's microphone. While the game listens, SDL captures 16 kHz mono (DC removed: some handheld microphones sit
 * far off zero) into a ring; a decoder thread feeds it to PocketSphinx as it arrives, with a grammar of the phrases
 * the game has loaded, so the answer is ready a few milliseconds after the talk button comes up. An answer counts only
 * when the decoder ends on a whole phrase that clearly beats the next different one (N-best margin); otherwise
 * nothing was heard, much as the real unit missed now and then.
 * Streaming normalises the audio with a running cepstral mean, which starts far off for an unknown microphone: it is
 * kept in voice-cmn.txt (suxty's config directory) between sessions; until there is one (the first few utterances on a
 * device), an utterance the stream gets nothing whole from is decoded again in one piece (a few hundred ms on an A55).
 * SUXTY_VOICE_DIR overrides where the model is (voice/ in the core's data directory, or next to the executable).
 * SUXTY_VOICE_FEED=<dir> replaces the microphone with <dir>/<n>.raw for the n-th utterance (16 kHz mono s16), for
 * headless tests. */

#include "voice.h"

#ifndef SUXTY_VOICE

int  voice_open(void) { return -1; }
void voice_close(void) {}
int  voice_available(void) { return 0; }
void voice_begin(const char *const *phrases, const int *ids, int n) { (void) phrases; (void) ids; (void) n; }
int  voice_partial(void) { return -1; }
int  voice_end(void) { return -1; }
void voice_cancel(void) {}

#else

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <SDL.h>

#include "psx-rename.h"
#include <pocketsphinx.h>

#include "cfg.h"
#include "core_interface.h"
#include "m64p_types.h"
#include "main.h"

#define RATE        16000
#define RING        (RATE * 12)                 /* 12 s: an utterance never gets near it */
#define MAX_PHRASES 512
#define MARGIN      1.0                         /* N-best score margin per frame (tuned on recorded game words) */

typedef enum { CMD_NONE, CMD_BEGIN, CMD_END, CMD_CANCEL, CMD_QUIT } voice_cmd;

static SDL_mutex        *l_lock;
static SDL_cond         *l_cond;
static SDL_Thread       *l_thread;
static SDL_AudioDeviceID l_dev;
static int               l_ready;               /* the decoder loaded */
static int               l_failed;

static int16_t  l_ring[RING];
static unsigned l_wr, l_rd;                     /* under l_lock */
static voice_cmd l_cmd;
static int      l_done, l_result;
static SDL_atomic_t l_partial;

static char     *l_phr[MAX_PHRASES];
static int       l_ids[MAX_PHRASES], l_nphr;   /* the grammar's phrases; handed over with CMD_BEGIN */
static char      l_dir[PATH_MAX];
static char      l_feed[PATH_MAX];
static int       l_feed_n;
static float     l_dc_x, l_dc_y;
static char      l_cmn_path[PATH_MAX + 32];
static int       l_settled;                     /* utterances with a known mean: a saved one counts as settled */

static void ring_push(const int16_t *s, unsigned n)
{
    unsigned i;
    for (i = 0; i < n && l_wr - l_rd < RING; i++)
        l_ring[l_wr++ % RING] = s[i];
}

static void SDLCALL capture(void *ud, Uint8 *stream, int len)
{
    int16_t buf[2048];
    const int16_t *in = (const int16_t *) stream;
    int n = len / 2, i, k;
    (void) ud;
    for (i = 0; i < n; i += k)
    {
        for (k = 0; k < (int) (sizeof(buf) / sizeof(buf[0])) && i + k < n; k++)
        {
            float x = in[i + k], y = x - l_dc_x + 0.995f * l_dc_y;     /* one-pole high-pass: the DC offset goes */
            l_dc_x = x;
            l_dc_y = y;
            buf[k] = (int16_t) (y > 32767.f ? 32767 : y < -32768.f ? -32768 : y);
        }
        SDL_LockMutex(l_lock);
        ring_push(buf, (unsigned) k);
        SDL_CondSignal(l_cond);
        SDL_UnlockMutex(l_lock);
    }
}

static int phrase_id(const char *hyp)
{
    int i;
    for (i = 0; hyp != NULL && i < l_nphr; i++)
        if (strcmp(l_phr[i], hyp) == 0)
            return l_ids[i];
    return -1;
}

static int set_grammar(ps_decoder_t *ps)
{
    size_t size = 64, n;
    char *jsgf;
    int i;
    for (i = 0; i < l_nphr; i++)
        size += strlen(l_phr[i]) + 3;
    jsgf = (char *) malloc(size);
    if (jsgf == NULL)
        return -1;
    n = (size_t) snprintf(jsgf, size, "#JSGF V1.0;\ngrammar g;\npublic <w> = ");
    for (i = 0; i < l_nphr; i++)
        n += (size_t) snprintf(jsgf + n, size - n, "%s%s", i ? " | " : "", l_phr[i]);
    snprintf(jsgf + n, size - n, ";\n");
    i = ps_add_jsgf_string(ps, "game", jsgf) < 0 || ps_activate_search(ps, "game") < 0 ? -1 : 0;
    free(jsgf);
    return i;
}

static void cmn_load(ps_decoder_t *ps)
{
    char line[512];
    FILE *f = l_cmn_path[0] ? fopen(l_cmn_path, "r") : NULL;
    if (f == NULL)
        return;
    if (fgets(line, sizeof(line), f) != NULL)
    {
        line[strcspn(line, "\r\n")] = 0;
        if (ps_set_cmn(ps, line) == 0)
        {
            l_settled = 3;
            DebugMessage(M64MSG_VERBOSE, "voice: cepstral mean from %s", l_cmn_path);
        }
    }
    fclose(f);
}

static void cmn_save(ps_decoder_t *ps)
{
    const char *cmn = ps_get_cmn(ps, 0);
    FILE *f = l_cmn_path[0] && cmn != NULL ? fopen(l_cmn_path, "w") : NULL;
    if (f == NULL)
        return;
    fprintf(f, "%s\n", cmn);
    fclose(f);
}

/* the heard phrase, or -1 unless the decoder ended on a whole phrase well ahead of the next different one */
static int final_answer(ps_decoder_t *ps)
{
    int32 score, s1 = 0, s2 = 0;
    int frames = ps_get_n_frames(ps), k = 0, id, second = 0;
    const char *hyp = ps_get_hyp(ps, &score);
    char first[256] = "";
    ps_nbest_t *nb;
    id = phrase_id(hyp);
    DebugMessage(M64MSG_VERBOSE, "voice: hypothesis \"%s\" over %d frames (%d phrases)", hyp ? hyp : "", frames, l_nphr);
    if (id < 0)
        return -1;
    for (nb = ps_nbest(ps); nb != NULL && k < 30; nb = ps_nbest_next(nb), k++)
    {
        int32 s;
        const char *h = ps_nbest_hyp(nb, &s);
        if (h == NULL)
            continue;
        if (first[0] == 0)
        {
            snprintf(first, sizeof(first), "%s", h);
            s1 = s;
        }
        else if (strcmp(h, first) != 0)
        {
            s2 = s;
            second = 1;
            break;
        }
    }
    if (nb != NULL)
        ps_nbest_free(nb);
    if (second && frames > 0 && (double) (s1 - s2) / frames < MARGIN)
    {
        DebugMessage(M64MSG_VERBOSE, "voice: \"%s\" too close to the next phrase (%.2f per frame)", hyp, (double) (s1 - s2) / frames);
        return -1;
    }
    return id;
}

static int SDLCALL decoder(void *ud)
{
    ps_config_t *cfg = ps_config_init(NULL);
    ps_decoder_t *ps = NULL;
    char hmm[PATH_MAX + 16], dict[PATH_MAX + 16];
    int in_utt = 0;
    unsigned since_partial = 0;
    (void) ud;

    snprintf(hmm, sizeof(hmm), "%s/en-us", l_dir);
    snprintf(dict, sizeof(dict), "%s/game-en.dict", l_dir);
    if (cfg != NULL)
    {
        ps_default_search_args(cfg);
        ps_config_set_str(cfg, "hmm", hmm);
        ps_config_set_str(cfg, "dict", dict);
        ps_config_set_str(cfg, "logfn", "/dev/null");
        ps_config_set_bool(cfg, "bestpath", TRUE);
        ps = ps_init(cfg);
    }
    SDL_LockMutex(l_lock);
    l_ready = ps != NULL;
    l_failed = ps == NULL;
    SDL_CondBroadcast(l_cond);
    if (ps == NULL)
    {
        SDL_UnlockMutex(l_lock);
        DebugMessage(M64MSG_WARNING, "voice: PocketSphinx could not load '%s' / '%s'", hmm, dict);
        if (cfg != NULL)
            ps_config_free(cfg);
        return 0;
    }
    cmn_load(ps);
    DebugMessage(M64MSG_INFO, "voice: recogniser ready (%s)", l_dir);
    for (;;)
    {
        int16_t chunk[4096];
        unsigned n = 0;
        voice_cmd cmd;
        while (l_cmd == CMD_NONE && !(in_utt && l_wr != l_rd))
            SDL_CondWait(l_cond, l_lock);
        cmd = l_cmd;
        if (in_utt || cmd == CMD_END)
            while (n < sizeof(chunk) / sizeof(chunk[0]) && l_rd != l_wr)
                chunk[n++] = l_ring[l_rd++ % RING];
        if (cmd == CMD_BEGIN)
            l_cmd = CMD_NONE;
        SDL_UnlockMutex(l_lock);

        if (cmd == CMD_QUIT)
            break;
        if (cmd == CMD_BEGIN)
        {
            if (in_utt)
                ps_end_utt(ps);
            in_utt = set_grammar(ps) == 0 && ps_start_utt(ps) == 0;
            since_partial = 0;
            SDL_AtomicSet(&l_partial, -1);
        }
        if (in_utt && n > 0)
        {
            ps_process_raw(ps, chunk, n, FALSE, FALSE);
            since_partial += n;
            if (since_partial >= RATE / 8)              /* a partial guess every 125 ms of speech */
            {
                int32 sc;
                int id = phrase_id(ps_get_hyp(ps, &sc));
                since_partial = 0;
                if (id >= 0)
                    SDL_AtomicSet(&l_partial, id);
            }
        }
        SDL_LockMutex(l_lock);
        if ((cmd == CMD_END || cmd == CMD_CANCEL) && l_rd == l_wr)
        {
            int r = -1;
            SDL_UnlockMutex(l_lock);
            if (in_utt)
            {
                int32 sc;
                ps_end_utt(ps);
                r = cmd == CMD_END ? final_answer(ps) : -1;
                if (cmd == CMD_END && l_settled < 3 && phrase_id(ps_get_hyp(ps, &sc)) < 0 && l_wr > 0 && l_wr <= RING)
                {
                    /* nothing whole from the stream: the whole utterance once more, normalised on itself. l_ring
                     * holds it from the start (voice_begin empties it; it never wraps in one utterance) */
                    int pass;
                    for (pass = 0; pass < 2; pass++)         /* the first pass sets the mean to this utterance's */
                    {
                        const char *cmn;
                        ps_start_utt(ps);
                        ps_process_raw(ps, l_ring, l_wr, pass == 0, TRUE);
                        cmn = ps_get_cmn(ps, 1);
                        if (pass == 0 && cmn != NULL)
                        {
                            char keep[512];
                            snprintf(keep, sizeof(keep), "%s", cmn);
                            ps_end_utt(ps);
                            ps_set_cmn(ps, keep);
                            continue;
                        }
                        ps_end_utt(ps);
                    }
                    r = final_answer(ps);
                    DebugMessage(M64MSG_VERBOSE, "voice: decoded again in one piece -> %d", r);
                }
                cmn_save(ps);
                if (cmd == CMD_END && l_settled < 3)
                    l_settled++;
            }
            in_utt = 0;
            SDL_LockMutex(l_lock);
            l_result = r;
            l_done = 1;
            l_cmd = CMD_NONE;
            SDL_CondBroadcast(l_cond);
        }
    }
    SDL_UnlockMutex(l_lock);
    if (in_utt)
        ps_end_utt(ps);
    ps_free(ps);
    ps_config_free(cfg);
    return 0;
}

static int find_dir(void)
{
    const char *env = SDL_getenv("SUXTY_VOICE_DIR"), *shared;
    char exe[PATH_MAX - 16], probe[PATH_MAX + 32];
    ssize_t n;
    if (env != NULL)
    {
        snprintf(l_dir, sizeof(l_dir), "%s", env);
        return 0;
    }
    shared = ConfigGetSharedDataFilepath != NULL ? ConfigGetSharedDataFilepath("voice/game-en.dict") : NULL;
    if (shared != NULL && access(shared, R_OK) == 0)
    {
        snprintf(l_dir, sizeof(l_dir), "%s", shared);
        *strrchr(l_dir, '/') = 0;
        return 0;
    }
    n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0)
    {
        exe[n] = 0;
        *strrchr(exe, '/') = 0;
        snprintf(probe, sizeof(probe), "%s/voice/game-en.dict", exe);
        if (access(probe, R_OK) == 0)
        {
            snprintf(l_dir, sizeof(l_dir), "%s/voice", exe);
            return 0;
        }
    }
    return -1;
}

int voice_open(void)
{
    const char *feed = SDL_getenv("SUXTY_VOICE_FEED");
    if (l_thread != NULL)
        return voice_available() ? 0 : -1;
    if (find_dir() != 0)
    {
        DebugMessage(M64MSG_VERBOSE, "voice: no voice/ data found: the VRU list only");
        return -1;
    }
    l_feed[0] = 0;
    l_feed_n = 0;
    l_cmn_path[0] = 0;
    if (g_cfg.suxty_dir[0] != 0)
        snprintf(l_cmn_path, sizeof(l_cmn_path), "%s/voice-cmn.txt", g_cfg.suxty_dir);
    if (feed != NULL)
        snprintf(l_feed, sizeof(l_feed), "%s", feed);
    else
    {
        SDL_AudioSpec want, have;
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0)
            return -1;
        memset(&want, 0, sizeof(want));
        want.freq = RATE;
        want.format = AUDIO_S16SYS;
        want.channels = 1;
        want.samples = 1024;
        want.callback = capture;
        l_dev = SDL_OpenAudioDevice(NULL, 1, &want, &have, 0);
        if (l_dev == 0)
        {
            DebugMessage(M64MSG_INFO, "voice: no microphone (%s): the VRU list only", SDL_GetError());
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
            return -1;
        }
    }
    l_lock = SDL_CreateMutex();
    l_cond = SDL_CreateCond();
    l_cmd = CMD_NONE;
    l_ready = l_failed = 0;
    SDL_AtomicSet(&l_partial, -1);
    l_thread = SDL_CreateThread(decoder, "suxty-voice", NULL);       /* loads the model meanwhile (~0.5 s) */
    return l_thread != NULL ? 0 : -1;
}

void voice_close(void)
{
    int i;
    if (l_thread == NULL)
        return;
    if (l_dev != 0)
    {
        SDL_CloseAudioDevice(l_dev);
        l_dev = 0;
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    SDL_LockMutex(l_lock);
    l_cmd = CMD_QUIT;
    SDL_CondBroadcast(l_cond);
    SDL_UnlockMutex(l_lock);
    SDL_WaitThread(l_thread, NULL);
    l_thread = NULL;
    SDL_DestroyCond(l_cond);
    SDL_DestroyMutex(l_lock);
    for (i = 0; i < l_nphr; i++)
        free(l_phr[i]);
    l_nphr = 0;
}

int voice_available(void)
{
    return l_thread != NULL && !l_failed;
}

void voice_begin(const char *const *phrases, const int *ids, int n)
{
    int i;
    if (!voice_available())
        return;
    SDL_LockMutex(l_lock);
    while (!l_ready && !l_failed)                      /* the model is still loading: at most once */
        SDL_CondWait(l_cond, l_lock);
    for (i = 0; i < l_nphr; i++)
        free(l_phr[i]);
    l_nphr = 0;
    for (i = 0; i < n && l_nphr < MAX_PHRASES; i++)
        if (phrases[i] != NULL && (l_phr[l_nphr] = strdup(phrases[i])) != NULL)
            l_ids[l_nphr++] = ids[i];
    l_rd = l_wr = 0;
    l_done = 0;
    l_cmd = CMD_BEGIN;
    SDL_AtomicSet(&l_partial, -1);
    if (l_feed[0] != 0)                                 /* tests: the n-th utterance comes from a file */
    {
        char path[PATH_MAX + 32];
        FILE *f;
        snprintf(path, sizeof(path), "%s/%d.raw", l_feed, ++l_feed_n);
        if ((f = fopen(path, "rb")) != NULL)
        {
            int16_t buf[4096];
            size_t k;
            while ((k = fread(buf, 2, sizeof(buf) / 2, f)) > 0)
                ring_push(buf, (unsigned) k);
            fclose(f);
        }
        DebugMessage(M64MSG_VERBOSE, "voice: utterance %d from %s (%u samples)", l_feed_n, path, l_wr);
    }
    SDL_CondBroadcast(l_cond);
    SDL_UnlockMutex(l_lock);
    if (l_dev != 0)
        SDL_PauseAudioDevice(l_dev, 0);
}

int voice_partial(void)
{
    return voice_available() ? SDL_AtomicGet(&l_partial) : -1;
}

static int finish(voice_cmd cmd)
{
    int r = -1;
    uint32_t t0 = SDL_GetTicks();
    if (!voice_available())
        return -1;
    if (l_dev != 0)
        SDL_PauseAudioDevice(l_dev, 1);
    SDL_LockMutex(l_lock);
    l_cmd = cmd;
    SDL_CondBroadcast(l_cond);
    while (!l_done && SDL_GetTicks() - t0 < 1000)       /* a hitch of a few ms; never a hang */
        SDL_CondWaitTimeout(l_cond, l_lock, 50);
    if (l_done)
        r = l_result;
    l_done = 0;
    SDL_UnlockMutex(l_lock);
    if (cmd == CMD_END)
        DebugMessage(M64MSG_VERBOSE, "voice: answer %d after %u ms", r, (unsigned) (SDL_GetTicks() - t0));
    return r;
}

int voice_end(void)
{
    return finish(CMD_END);
}

void voice_cancel(void)
{
    finish(CMD_CANCEL);
}

#endif

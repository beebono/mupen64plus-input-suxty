/* * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * * *
 *   mupen64plus-input-suxty - voice.h                                     *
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

/* The VRU's microphone: SDL capture, recognised by PocketSphinx against the phrases the game listens for. Emulation
 * thread API; the capture callback and the decoder run on their own threads. */

#ifndef SUXTY_VOICE_H
#define SUXTY_VOICE_H

int  voice_open(void);                                          /* at the game's start; 0 = the microphone mode works */
void voice_close(void);
int  voice_available(void);

/* an utterance: the phrases the game accepts (ids are the caller's), recognised while the microphone is on */
void voice_begin(const char *const *phrases, const int *ids, int n);
int  voice_partial(void);                                       /* the best phrase so far, or -1 */
int  voice_end(void);                                           /* the phrase heard, or -1: nothing clear */
void voice_cancel(void);

#endif

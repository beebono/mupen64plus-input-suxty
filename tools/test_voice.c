/* test_voice: runs src/voice.c over recorded utterances, in order, as the VRU list would (begin, stream, end).
 *   test_voice <voice dir> <config dir> <phrase list> <clip.raw>...   (16 kHz mono s16; one phrase per line)
 * Prints the phrase heard for each clip, or "-". GPLv2+, like the rest of the project.
 * Build: see the test_voice rule in projects/unix/Makefile (needs VOICE=1 objects). */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <SDL.h>
#include "cfg.h"
#include "core_interface.h"
#include "voice.h"

suxty_cfg_t g_cfg;
ptr_ConfigGetSharedDataFilepath ConfigGetSharedDataFilepath = NULL;
void DebugMessage(int level, const char *message, ...)
{
    va_list ap;
    if (level > 3 && getenv("VERBOSE") == NULL)
        return;
    va_start(ap, message);
    vfprintf(stderr, message, ap);
    va_end(ap);
    fputc('\n', stderr);
}

int main(int argc, char **argv)
{
    static char *phr[512];
    static int ids[512];
    char line[256], feed[64];
    int n = 0, i;
    FILE *f;
    if (argc < 5)
        return 2;
    setenv("SUXTY_VOICE_DIR", argv[1], 1);
    snprintf(g_cfg.suxty_dir, sizeof(g_cfg.suxty_dir), "%s", argv[2]);
    snprintf(feed, sizeof(feed), "/tmp/test_voice.%d", (int) getpid());   /* clip n is linked as feed/n.raw */
    setenv("SUXTY_VOICE_FEED", feed, 1);
    if ((f = fopen(argv[3], "r")) == NULL)
        return 2;
    while (n < 512 && fgets(line, sizeof(line), f))
    {
        line[strcspn(line, "\n")] = 0;
        if (*line)
        {
            phr[n] = strdup(line);
            ids[n] = n;
            n++;
        }
    }
    fclose(f);
    SDL_Init(0);
    snprintf(line, sizeof(line), "mkdir -p %s", feed);
    if (system(line) != 0 || voice_open() != 0)
        return 1;
    for (i = 4; i < argc; i++)
    {
        char dst[128];
        int r;
        snprintf(dst, sizeof(dst), "%s/%d.raw", feed, i - 3);
        if (symlink(argv[i], dst) != 0)
            return 1;
        voice_begin((const char *const *) phr, ids, n);
        SDL_Delay(50);
        r = voice_end();
        printf("%s\t%s\n", argv[i], r >= 0 ? phr[r] : "-");
        unlink(dst);
    }
    voice_close();
    rmdir(feed);
    return 0;
}

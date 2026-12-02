#include "libav_transcode.h"
#include "id3_rewrite.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
// driver <audio|retag|edit> <input> <disc> [file size limit in bytes]
// A limit makes every write past it fail (EFBIG), as a full disk would.
int main(int argc, char **argv) {
    if (argc != 4 && argc != 5) return 2;
    if (argc == 5) {
        struct rlimit limit;
        if (getrlimit(RLIMIT_FSIZE, &limit) != 0) return 2;
        limit.rlim_cur = (rlim_t)strtoull(argv[4], NULL, 10);
        signal(SIGXFSZ, SIG_IGN);
        if (setrlimit(RLIMIT_FSIZE, &limit) != 0) return 2;
    }
    if (strcmp(argv[1], "edit") == 0) {
        ZuunedId3Edits edits = {.title = "Edited title", .artist = "Edited artist"};
        if (zuuned_edit_mp3_tags(argv[2], &edits) != 0) return 1;
        puts(argv[2]); return 0;
    }
    char *out = strcmp(argv[1], "audio") == 0
        ? zuuned_transcode_audio_with_disc(argv[2], "Album Owner", atoi(argv[3]), NULL, NULL)
        : zuuned_retag_mp3_with_disc(argv[2], "Album Owner", atoi(argv[3]));
    if (!out) return 1;
    puts(out); free(out); return 0;
}

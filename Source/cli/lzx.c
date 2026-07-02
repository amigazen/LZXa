/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * lzx.c - LZX 1.21-compatible command-line archiver front end.
 */

#include <stdio.h>
#include <stdlib.h>

#include "lzx_internal.h"

#ifdef __AMIGADATE__
const char version_tag[] = "\0$VER: lzxa 1.21 (02.07.26)";
const char stack_cookie[] = "$STACK: 8192";
#endif /* __AMIGADATE__ */

int main(int argc, char **argv)
{
    lzx_args args;
    char *unknown;
    int rc;

    rc = lzx_parse_args(argc, argv, &args, &unknown);
    if (rc < 0) {
        if (unknown) {
            fprintf(stderr, "\nUnknown option: %s\n", unknown);
            free(unknown);
        }
        lzx_usage(argv[0]);
        return 1;
    }
    if (rc == 0) {
        lzx_usage(argv[0]);
        return 1;
    }

    alzx_set_crc_debug(g_opts.crc_debug);

    rc = lzx_run_command(&args);
    lzx_args_free(&args);
    return rc;
}

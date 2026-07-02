/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * lzx_parse.c - LZX 1.21 command-line option and argument parsing.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lzx_internal.h"

lzx_opts g_opts;

static const char *lzx_cmd_name(lzx_cmd cmd)
{
    switch (cmd) {
    case LZX_CMD_ADD: return "a";
    case LZX_CMD_FAST_ADD: return "af";
    case LZX_CMD_CONCAT: return "c";
    case LZX_CMD_DELETE: return "d";
    case LZX_CMD_EXTRACT: return "e";
    case LZX_CMD_FRESHEN: return "f";
    case LZX_CMD_LIST: return "l";
    case LZX_CMD_PRINT: return "p";
    case LZX_CMD_REPLACE: return "r";
    case LZX_CMD_TEST: return "t";
    case LZX_CMD_UPDATE: return "u";
    case LZX_CMD_VIEW: return "v";
    case LZX_CMD_VIEW1: return "v1";
    case LZX_CMD_EXTRACT_PATH: return "x";
    default: return "";
    }
}

void lzx_opts_init(lzx_opts *o)
{
    memset(o, 0, sizeof(*o));
    o->level = ALZX_LEVEL_NORMAL;
    o->suffix_lzx = 1;
    o->preserve_paths = -1;
}

void lzx_usage(const char *prog)
{
    fputs("\n", stderr);
    fputs("LZXa 1.21 Archive/Extract utility - 68000 Version.\n", stderr);
    fputs("Copyright (c) 2026 amigazen project.  All rights reserved.\n", stderr);
    fputs("\n", stderr);
    fprintf(stderr, "Usage: %s [-<options>] <command> <archive> [<file>...] [<destdir>]\n", prog);
    fputs("\n", stderr);
    fputs("<command>:\n", stderr);
    fputs("  a  Add file(s) to archive               p    Print file(s) to stdout\n", stderr);
    fputs("  af Add file(s) to archive, faster       r    Replace file(s) in archive\n", stderr);
    fputs("  c  Concatenate archive(s)               t    Test file(s) in archive\n", stderr);
    fputs("  d  Delete file(s) from archive          u    Update file(s) in archive\n", stderr);
    fputs("  e  Extract file(s)                      v[n] List file(s) [verbose]\n", stderr);
    fputs("  f  Freshen file(s) in archive           x    Extract file(s) with full path\n", stderr);
    fputs("  l  List file(s) [terse]\n", stderr);
    fputs("\n", stderr);
    fputs("<options>:\n", stderr);
    fputs(" -a (ax) Preserve file attributes        -q (ax) Configure console output\n", stderr);
    fputs(" -bi(ax) Set input buffer size (Kb)      -r (a ) Recurse into subdirectories\n", stderr);
    fputs(" -bo(ax) Set output buffer size (Kb)     -R (ax) Collect archives recursively\n", stderr);
    fputs(" -c (ax) Confirm files/archives          -s (a ) Add only files with no A bit\n", stderr);
    fputs(" -C ( x) Clear arc (A) bit on extract    -S (a ) Set A bit on added files\n", stderr);
    fputs(" -e (a ) Archive empty directories       -u (ax) Make file names upper case\n", stderr);
    fputs(" -E ( x) Touch extracted files           -U (ax) Set update rate (Kb)\n", stderr);
    fputs(" -f (ax) Ignore filenotes                -w (a ) Set work directory\n", stderr);
    fputs(" -F (ax) Fast progress display           -x (a ) Preserve path names\n", stderr);
    fputs(" -k ( x) Keep partial extractions        -X (ax) Control .LZX suffixing\n", stderr);
    fputs(" -l (ax) Make file names lower case      -y (a ) Store files with ratio >= x%\n", stderr);
    fputs(" -m (ax) Disable interactivity           -Y (a ) Compress archives\n", stderr);
    fputs(" -M (a ) Set merge group size limits     -0 (a ) Store files\n", stderr);
    fputs(" -o (ax) On or after date (yyyy/mm/dd)   -1 (a ) Fast compression\n", stderr);
    fputs(" -O (ax) On or before date (yyyy/mm/dd)  -2 (a ) Default compression\n", stderr);
    fputs(" -p (ax) Pause after loading             -3 (a ) Maximum compression\n", stderr);
    fputs(" -P (ax) Set task priority               -9 (a ) Maximum compression\n", stderr);
    fputs(" -Qf(a ) Faster compression (more RAM)   -- (ax) Stop further option parsing\n", stderr);
}

static int lzx_is_digit(int c)
{
    return c >= '0' && c <= '9';
}

static lzx_cmd lzx_parse_command(const char *s)
{
    if (!s || !s[0]) {
        return LZX_CMD_NONE;
    }
    if (strcmp(s, "af") == 0) {
        return LZX_CMD_FAST_ADD;
    }
    if (strcmp(s, "v1") == 0) {
        return LZX_CMD_VIEW1;
    }
    if (s[1] == '\0') {
        switch (s[0]) {
        case 'a': return LZX_CMD_ADD;
        case 'c': return LZX_CMD_CONCAT;
        case 'd': return LZX_CMD_DELETE;
        case 'e': return LZX_CMD_EXTRACT;
        case 'f': return LZX_CMD_FRESHEN;
        case 'l': return LZX_CMD_LIST;
        case 'p': return LZX_CMD_PRINT;
        case 'r': return LZX_CMD_REPLACE;
        case 't': return LZX_CMD_TEST;
        case 'u': return LZX_CMD_UPDATE;
        case 'v': return LZX_CMD_VIEW;
        case 'x': return LZX_CMD_EXTRACT_PATH;
        default: break;
        }
    }
    return LZX_CMD_NONE;
}

static int lzx_consume_digits(const char *s, int *pos)
{
    int n;

    n = 0;
    while (s[*pos] && lzx_is_digit(s[*pos])) {
        n = n * 10 + (s[*pos] - '0');
        (*pos)++;
    }
    return n;
}

static int lzx_parse_one_option(const char *arg, lzx_opts *o, char **unknown)
{
    int i;
    int val;

    if (!arg || arg[0] != '-' || arg[1] == '\0') {
        return 0;
    }
    if (arg[1] == '-' && arg[2] == '\0') {
        return 2;
    }

    i = 1;
    while (arg[i]) {
        switch (arg[i]) {
        case '0':
            o->store_only = 1;
            i++;
            break;
        case '1':
            o->level = ALZX_LEVEL_QUICK;
            i++;
            break;
        case '2':
            o->level = ALZX_LEVEL_NORMAL;
            i++;
            break;
        case '3':
        case '9':
            o->level = ALZX_LEVEL_MAX;
            i++;
            break;
        case 'a':
            o->noop_preserve_attrs = 1;
            if (lzx_is_digit(arg[i + 1])) {
                i++;
                lzx_consume_digits(arg, &i);
            } else {
                i++;
            }
            break;
        case 'b':
            if (arg[i + 1] == 'i' || arg[i + 1] == 'o') {
                o->noop_buffers = 1;
                i += 2;
                lzx_consume_digits(arg, &i);
            } else {
                goto bad;
            }
            break;
        case 'c':
            o->noop_confirm = 1;
            i++;
            break;
        case 'C':
            o->noop_clear_arc = 1;
            if (lzx_is_digit(arg[i + 1])) {
                i++;
                lzx_consume_digits(arg, &i);
            } else {
                i++;
            }
            break;
        case 'D':
            o->crc_debug = 1;
            i++;
            break;
        case 'e':
            o->noop_archive_empty_dirs = 1;
            i++;
            break;
        case 'E':
            o->noop_touch_extract = 1;
            i++;
            break;
        case 'f':
            o->noop_ignore_filenotes = 1;
            i++;
            break;
        case 'F':
            o->noop_fast_progress = 1;
            i++;
            break;
        case 'k':
            o->noop_keep_partial = 1;
            i++;
            break;
        case 'l':
            o->lower_names = 1;
            i++;
            break;
        case 'm':
            o->noop_disable_interactive = 1;
            i++;
            break;
        case 'M':
            o->noop_merge_limits = 1;
            if (lzx_is_digit(arg[i + 1])) {
                i++;
                lzx_consume_digits(arg, &i);
            } else {
                i++;
            }
            break;
        case 'o':
        case 'O':
            i++;
            while (arg[i] && arg[i] != '-') {
                i++;
            }
            break;
        case 'p':
            o->noop_pause = 1;
            i++;
            break;
        case 'P':
            o->noop_priority = 1;
            if (lzx_is_digit(arg[i + 1])) {
                i++;
                lzx_consume_digits(arg, &i);
            } else {
                i++;
            }
            break;
        case 'q':
            o->quiet = 1;
            if (lzx_is_digit(arg[i + 1])) {
                i++;
                lzx_consume_digits(arg, &i);
            } else {
                i++;
            }
            break;
        case 'Q':
            if (arg[i + 1] == 'f') {
                o->noop_qf = 1;
                o->level = ALZX_LEVEL_QUICK;
                i += 2;
            } else {
                goto bad;
            }
            break;
        case 'r':
            o->noop_recurse = 1;
            i++;
            break;
        case 'R':
            o->noop_collect_archives = 1;
            i++;
            break;
        case 's':
            i++;
            break;
        case 'S':
            o->set_archive_bit = 1;
            i++;
            break;
        case 'u':
            o->upper_names = 1;
            i++;
            break;
        case 'U':
            o->noop_update_rate = 1;
            if (lzx_is_digit(arg[i + 1])) {
                i++;
                lzx_consume_digits(arg, &i);
            } else {
                i++;
            }
            break;
        case 'w':
            o->noop_workdir = 1;
            i++;
            while (arg[i] && arg[i] != '-') {
                i++;
            }
            break;
        case 'x':
            if (lzx_is_digit(arg[i + 1])) {
                val = arg[i + 1] - '0';
                o->preserve_paths = val ? 1 : 0;
                i += 2;
            } else {
                o->preserve_paths = 1;
                i++;
            }
            break;
        case 'X':
            if (lzx_is_digit(arg[i + 1])) {
                val = arg[i + 1] - '0';
                o->suffix_lzx = val ? 1 : 0;
                i += 2;
            } else {
                o->suffix_lzx = 1;
                i++;
            }
            break;
        case 'y':
            o->noop_ratio_store = 1;
            if (lzx_is_digit(arg[i + 1])) {
                i++;
                lzx_consume_digits(arg, &i);
            } else {
                i++;
            }
            break;
        case 'Y':
            o->noop_compress_archives = 1;
            if (lzx_is_digit(arg[i + 1])) {
                i++;
                lzx_consume_digits(arg, &i);
            } else {
                i++;
            }
            break;
        default:
            goto bad;
        }
    }
    return 1;

bad:
    if (unknown) {
        *unknown = lzx_strdup(arg);
    }
    return -1;
}

static int lzx_is_option_token(const char *s)
{
    return s && s[0] == '-' && s[1] != '\0';
}

int lzx_parse_args(int argc, char **argv, lzx_args *out, char **unknown_opt)
{
    char **pos;
    int pos_count;
    int pos_cap;
    int i;
    int stop_options;
    int rc;
    char *unk;
    lzx_cmd cmd;

    memset(out, 0, sizeof(*out));
    if (unknown_opt) {
        *unknown_opt = NULL;
    }
    lzx_opts_init(&g_opts);
    stop_options = 0;

    pos_cap = argc;
    pos = (char **)malloc((size_t)pos_cap * sizeof(char *));
    if (!pos) {
        return -1;
    }
    pos_count = 0;

    for (i = 1; i < argc; i++) {
        if (!stop_options && strcmp(argv[i], "--") == 0) {
            stop_options = 1;
            continue;
        }
        if (!stop_options && lzx_is_option_token(argv[i])) {
            rc = lzx_parse_one_option(argv[i], &g_opts, &unk);
            if (rc == 2) {
                stop_options = 1;
                continue;
            }
            if (rc < 0) {
                if (unknown_opt) {
                    *unknown_opt = unk;
                } else {
                    free(unk);
                }
                free(pos);
                return -1;
            }
            continue;
        }
        pos[pos_count++] = argv[i];
    }

    if (pos_count < 2) {
        free(pos);
        return 0;
    }

    cmd = lzx_parse_command(pos[0]);
    if (cmd == LZX_CMD_NONE) {
        free(pos);
        return 0;
    }

    out->cmd = cmd;
    out->archive = lzx_resolve_archive_path(pos[1]);
    if (!out->archive) {
        free(pos);
        return -1;
    }

    if (pos_count > 2) {
        if (cmd == LZX_CMD_EXTRACT || cmd == LZX_CMD_EXTRACT_PATH) {
            if (pos_count == 3) {
                out->destdir = lzx_strdup(pos[2]);
                out->file_count = 0;
            } else {
                out->destdir = lzx_strdup(pos[pos_count - 1]);
                out->file_count = pos_count - 3;
                if (out->file_count > 0) {
                    out->files = (char **)malloc((size_t)out->file_count * sizeof(char *));
                    if (!out->files) {
                        lzx_args_free(out);
                        free(pos);
                        return -1;
                    }
                    for (i = 0; i < out->file_count; i++) {
                        out->files[i] = lzx_strdup(pos[i + 2]);
                    }
                }
            }
        } else {
            out->file_count = pos_count - 2;
            out->files = (char **)malloc((size_t)out->file_count * sizeof(char *));
            if (!out->files) {
                lzx_args_free(out);
                free(pos);
                return -1;
            }
            for (i = 0; i < out->file_count; i++) {
                out->files[i] = lzx_strdup(pos[i + 2]);
            }
        }
    }

    if (!out->destdir &&
        (cmd == LZX_CMD_EXTRACT || cmd == LZX_CMD_EXTRACT_PATH)) {
        out->destdir = lzx_strdup(".");
    }

    if (g_opts.noop_recurse && g_opts.preserve_paths < 0) {
        g_opts.preserve_paths = 1;
    }

    free(pos);
    (void)lzx_cmd_name;
    return 1;
}

void lzx_args_free(lzx_args *a)
{
    int i;

    if (!a) {
        return;
    }
    free(a->archive);
    free(a->destdir);
    if (a->files) {
        for (i = 0; i < a->file_count; i++) {
            free(a->files[i]);
        }
        free(a->files);
    }
    memset(a, 0, sizeof(*a));
}

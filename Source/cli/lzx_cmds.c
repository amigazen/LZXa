/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * lzx_cmds.c - LZX 1.21 command implementations.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "lzx_internal.h"

static const char *lzx_month_name(int m)
{
    static const char *names[] = {
        "???", "Jan", "Feb", "Mar", "Apr", "May", "Jun",
        "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
    };
    if (m < 1 || m > 12) {
        return "???";
    }
    return names[m];
}

static void lzx_print_date(const alzx_datetime *dt)
{
    fprintf(stdout, "%02d-%s-%04d %02d:%02d:%02d",
            (int)dt->day, lzx_month_name((int)dt->month), (int)dt->year,
            (int)dt->hour, (int)dt->minute, (int)dt->second);
}

/* 68000 vbcc emits __ldivu/__lmodu for 32-bit unsigned / and %. */
static unsigned long lzx_udiv_ul(unsigned long n, unsigned long d)
{
    unsigned long q;
    unsigned long r;
    int i;

    if (d == 0) {
        return 0;
    }
    q = 0;
    r = 0;
    for (i = 31; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1UL);
        if (r >= d) {
            r -= d;
            q |= (1UL << i);
        }
    }
    return q;
}

static void lzx_split10(unsigned long v, unsigned long *tens, unsigned long *ones)
{
    unsigned long t;

    t = 0;
    while (v >= 10UL) {
        v -= 10UL;
        t++;
    }
    *tens = t;
    *ones = v;
}

static unsigned long lzx_ratio_pct10(size_t packed, size_t orig)
{
    unsigned long p;
    unsigned long o;
    unsigned long q;
    unsigned long r;
    unsigned long pct;

    if (orig == 0) {
        return 0;
    }
    p = (unsigned long)packed;
    o = (unsigned long)orig;
    q = lzx_udiv_ul(p, o);
    r = p - q * o;
    pct = q * 1000UL + lzx_udiv_ul(r * 1000UL + (o >> 1), o);
    if (pct > 9999UL) {
        pct = 9999UL;
    }
    return pct;
}

static void lzx_print_ratio(size_t packed, size_t orig)
{
    unsigned long pct10;
    unsigned long tens;
    unsigned long ones;

    if (orig == 0) {
        fputs("  0.0%", stdout);
        return;
    }
    pct10 = lzx_ratio_pct10(packed, orig);
    lzx_split10(pct10, &tens, &ones);
    fprintf(stdout, "%3lu.%lu%%", tens, ones);
}

static int lzx_extract_paths(const lzx_args *args)
{
    return (args->cmd == LZX_CMD_EXTRACT_PATH) ? 1 : 0;
}

static int lzx_should_preserve_paths(const lzx_args *args)
{
    if (g_opts.preserve_paths >= 0) {
        return g_opts.preserve_paths;
    }
    return lzx_extract_paths(args);
}

static char *lzx_arc_name_for_disk(const char *disk_path, int preserve)
{
    char *name;

    if (preserve) {
        name = lzx_strdup(disk_path);
        if (name) {
            lzx_normalize_slashes(name);
        }
        return name;
    }
    return lzx_basename(disk_path);
}

static int lzx_entry_selected(const alzx_entry *entry, const lzx_args *args)
{
    return lzx_name_matches_any(entry->filename, args->files, args->file_count);
}

static int lzx_cmd_add_like(const lzx_args *args, int check_dup)
{
    alzx_writer *w;
    alzx_status err;
    alzx_status st;
    int i;
    char *arc_name;
    int preserve;
    int *skip;

    if (args->file_count <= 0) {
        fprintf(stderr, "lzx: no files specified\n");
        return 1;
    }
    preserve = g_opts.preserve_paths > 0;
    skip = (int *)calloc((size_t)args->file_count, sizeof(int));
    if (!skip) {
        fprintf(stderr, "lzx: out of memory\n");
        return 1;
    }
    for (i = 0; i < args->file_count; i++) {
        arc_name = lzx_arc_name_for_disk(args->files[i], preserve);
        if (!arc_name) {
            free(skip);
            fprintf(stderr, "lzx: out of memory\n");
            return 1;
        }
        if (check_dup && lzx_archive_has_name(args->archive, arc_name)) {
            if (!g_opts.quiet) {
                fprintf(stderr, "lzx: already in archive: %s\n", arc_name);
            }
            skip[i] = 1;
        }
        free(arc_name);
    }
    w = alzx_writer_open_append(args->archive, &err);
    if (!w) {
        free(skip);
        fprintf(stderr, "lzx: %s\n", alzx_status_string(err));
        return 1;
    }
    for (i = 0; i < args->file_count; i++) {
        if (skip[i]) {
            continue;
        }
        arc_name = lzx_arc_name_for_disk(args->files[i], preserve);
        if (!arc_name) {
            fprintf(stderr, "lzx: out of memory\n");
            alzx_writer_close(&w);
            free(skip);
            return 1;
        }
        st = lzx_writer_add_file(w, args->files[i], arc_name, &g_opts);
        free(arc_name);
        if (st != ALZX_OK) {
            fprintf(stderr, "lzx: %s (%s)\n", alzx_status_string(st), args->files[i]);
            alzx_writer_close(&w);
            free(skip);
            return 1;
        }
        if (!g_opts.quiet) {
            fprintf(stderr, "  + %s\n", args->files[i]);
        }
    }
    free(skip);
    st = alzx_writer_close(&w);
    if (st != ALZX_OK) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
        return 1;
    }
    return 0;
}

typedef struct lzx_delete_ctx {
    const lzx_args *args;
} lzx_delete_ctx;

static int lzx_keep_not_deleted(const alzx_entry *entry, void *user)
{
    lzx_delete_ctx *ctx;

    ctx = (lzx_delete_ctx *)user;
    if (!lzx_entry_selected(entry, ctx->args)) {
        return 1;
    }
    if (!g_opts.quiet) {
        fprintf(stderr, "  - %s\n", entry->filename);
    }
    return 0;
}

static int lzx_cmd_delete(const lzx_args *args)
{
    lzx_delete_ctx ctx;
    alzx_status st;

    if (args->file_count <= 0) {
        fprintf(stderr, "lzx: no files specified\n");
        return 1;
    }
    ctx.args = args;
    st = lzx_rewrite_archive(args->archive, lzx_keep_not_deleted, &ctx);
    if (st != ALZX_OK) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
        return 1;
    }
    return 0;
}

typedef struct lzx_replace_ctx {
    const lzx_args *args;
    int freshen_only;
} lzx_replace_ctx;

static int lzx_name_in_list(const char *name, char **files, int count)
{
    char *base;
    int i;

    for (i = 0; i < count; i++) {
        if (lzx_match_pattern(files[i], name)) {
            return 1;
        }
        base = lzx_basename(files[i]);
        if (base && strcmp(base, name) == 0) {
            free(base);
            return 1;
        }
        free(base);
    }
    return 0;
}

static int lzx_disk_newer_than_entry(const char *disk_path, const alzx_entry *entry)
{
    struct stat st;
    alzx_datetime dt;

    if (stat(disk_path, &st) != 0) {
        return 1;
    }
    alzx_datetime_from_time_t(&dt, st.st_mtime);
    return alzx_datetime_compare(&dt, &entry->datetime) > 0;
}

static char *lzx_disk_path_for_entry(const alzx_entry *entry, const lzx_args *args, int preserve)
{
    int i;
    char *arc_name;
    char *base;

    for (i = 0; i < args->file_count; i++) {
        arc_name = lzx_arc_name_for_disk(args->files[i], preserve);
        if (!arc_name) {
            return NULL;
        }
        if (strcmp(arc_name, entry->filename) == 0) {
            free(arc_name);
            return lzx_strdup(args->files[i]);
        }
        if (lzx_match_pattern(args->files[i], entry->filename)) {
            free(arc_name);
            return lzx_strdup(args->files[i]);
        }
        base = lzx_basename(args->files[i]);
        if (base && strcmp(base, entry->filename) == 0) {
            free(base);
            free(arc_name);
            return lzx_strdup(args->files[i]);
        }
        free(base);
        free(arc_name);
    }
    return NULL;
}

static int lzx_keep_for_replace(const alzx_entry *entry, void *user)
{
    lzx_replace_ctx *ctx;
    char *disk;
    int preserve;
    int drop;

    ctx = (lzx_replace_ctx *)user;
    if (!lzx_name_in_list(entry->filename, ctx->args->files, ctx->args->file_count)) {
        return 1;
    }
    if (!ctx->freshen_only) {
        return 0;
    }
    preserve = g_opts.preserve_paths > 0;
    disk = lzx_disk_path_for_entry(entry, ctx->args, preserve);
    if (!disk) {
        return 1;
    }
    drop = lzx_disk_newer_than_entry(disk, entry);
    free(disk);
    return drop ? 0 : 1;
}

static int lzx_cmd_replace_like(const lzx_args *args, int freshen_only)
{
    lzx_replace_ctx ctx;
    alzx_status st;
    alzx_writer *w;
    alzx_status err;
    int i;
    char *arc_name;
    int preserve;
    int *was_in;

    if (args->file_count <= 0) {
        fprintf(stderr, "lzx: no files specified\n");
        return 1;
    }
    preserve = g_opts.preserve_paths > 0;
    was_in = NULL;
    if (freshen_only) {
        was_in = (int *)calloc((size_t)args->file_count, sizeof(int));
        if (!was_in) {
            fprintf(stderr, "lzx: out of memory\n");
            return 1;
        }
        for (i = 0; i < args->file_count; i++) {
            arc_name = lzx_arc_name_for_disk(args->files[i], preserve);
            if (arc_name) {
                was_in[i] = lzx_archive_has_name(args->archive, arc_name);
                free(arc_name);
            }
        }
    }

    ctx.args = args;
    ctx.freshen_only = freshen_only;
    st = lzx_rewrite_archive(args->archive, lzx_keep_for_replace, &ctx);
    if (st != ALZX_OK) {
        free(was_in);
        fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
        return 1;
    }

    w = alzx_writer_open_append(args->archive, &err);
    if (!w) {
        free(was_in);
        fprintf(stderr, "lzx: %s\n", alzx_status_string(err));
        return 1;
    }

    for (i = 0; i < args->file_count; i++) {
        arc_name = lzx_arc_name_for_disk(args->files[i], preserve);
        if (!arc_name) {
            alzx_writer_close(&w);
            free(was_in);
            return 1;
        }
        if (freshen_only && (!was_in || !was_in[i])) {
            free(arc_name);
            continue;
        }
        st = lzx_writer_add_file(w, args->files[i], arc_name, &g_opts);
        free(arc_name);
        if (st != ALZX_OK) {
            fprintf(stderr, "lzx: %s (%s)\n", alzx_status_string(st), args->files[i]);
            alzx_writer_close(&w);
            free(was_in);
            return 1;
        }
        if (!g_opts.quiet) {
            fprintf(stderr, "  ~ %s\n", args->files[i]);
        }
    }
    st = alzx_writer_close(&w);
    free(was_in);
    if (st != ALZX_OK) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
        return 1;
    }
    return 0;
}

static int lzx_cmd_update(const lzx_args *args)
{
    lzx_replace_ctx ctx;
    alzx_status st;
    alzx_writer *w;
    alzx_status err;
    int i;
    char *arc_name;
    int preserve;

    if (args->file_count <= 0) {
        fprintf(stderr, "lzx: no files specified\n");
        return 1;
    }
    ctx.args = args;
    ctx.freshen_only = 1;
    st = lzx_rewrite_archive(args->archive, lzx_keep_for_replace, &ctx);
    if (st != ALZX_OK) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
        return 1;
    }

    preserve = g_opts.preserve_paths > 0;
    w = alzx_writer_open_append(args->archive, &err);
    if (!w) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(err));
        return 1;
    }
    for (i = 0; i < args->file_count; i++) {
        arc_name = lzx_arc_name_for_disk(args->files[i], preserve);
        if (!arc_name) {
            alzx_writer_close(&w);
            return 1;
        }
        if (!lzx_archive_has_name(args->archive, arc_name)) {
            st = lzx_writer_add_file(w, args->files[i], arc_name, &g_opts);
            if (st != ALZX_OK) {
                free(arc_name);
                alzx_writer_close(&w);
                fprintf(stderr, "lzx: %s (%s)\n", alzx_status_string(st), args->files[i]);
                return 1;
            }
            if (!g_opts.quiet) {
                fprintf(stderr, "  + %s\n", args->files[i]);
            }
        }
        free(arc_name);
    }
    st = alzx_writer_close(&w);
    if (st != ALZX_OK) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
        return 1;
    }
    return 0;
}

static int lzx_cmd_concat(const lzx_args *args)
{
    alzx_writer *w;
    alzx_reader *r;
    alzx_status err;
    alzx_status st;
    alzx_entry entry;
    int i;

    if (args->file_count <= 0) {
        fprintf(stderr, "lzx: no archives to concatenate\n");
        return 1;
    }
    w = alzx_writer_open_append(args->archive, &err);
    if (!w) {
        w = alzx_writer_open(args->archive, &err);
    }
    if (!w) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(err));
        return 1;
    }

    for (i = 0; i < args->file_count; i++) {
        r = alzx_reader_open(args->files[i], &err);
        if (!r) {
            fprintf(stderr, "lzx: %s (%s)\n", alzx_status_string(err), args->files[i]);
            alzx_writer_close(&w);
            return 1;
        }
        for (;;) {
            memset(&entry, 0, sizeof(entry));
            st = alzx_reader_next(r, &entry);
            if (st != ALZX_OK) {
                alzx_reader_close(&r);
                alzx_writer_close(&w);
                fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
                return 1;
            }
            if (!entry.filename) {
                break;
            }
            st = alzx_writer_add(w, entry.filename, entry.comment ? entry.comment : "",
                                 entry.attrs, &entry.datetime, g_opts.level,
                                 entry.pack_mode == 0, entry.data, entry.data_len);
            if (st != ALZX_OK) {
                alzx_entry_clear(&entry);
                alzx_reader_close(&r);
                alzx_writer_close(&w);
                fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
                return 1;
            }
            if (!g_opts.quiet) {
                fprintf(stderr, "  + %s\n", entry.filename);
            }
            alzx_entry_clear(&entry);
        }
        alzx_reader_close(&r);
    }
    st = alzx_writer_close(&w);
    if (st != ALZX_OK) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
        return 1;
    }
    return 0;
}

static int lzx_cmd_extract(const lzx_args *args)
{
    alzx_reader *r;
    alzx_status err;
    alzx_status st;
    alzx_entry entry;
    char *path;
    char *outname;
    const char *destdir;
    int preserve;
    unsigned long count;
    unsigned long bad;

    path = (char *)malloc(4096);
    if (!path) {
        fprintf(stderr, "lzx: out of memory\n");
        return 1;
    }
    destdir = args->destdir ? args->destdir : ".";
    lzx_mkpath(destdir);
    preserve = lzx_should_preserve_paths(args);
    r = alzx_reader_open(args->archive, &err);
    if (!r) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(err));
        free(path);
        return 1;
    }
    alzx_reader_set_progress(r, lzx_progress_begin, lzx_progress_update,
                             lzx_progress_end, NULL);
    lzx_extract_banner(args->archive);
    count = 0;
    bad = 0;
    for (;;) {
        memset(&entry, 0, sizeof(entry));
        st = alzx_reader_next(r, &entry);
        if (st != ALZX_OK) {
            fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
            alzx_reader_close(&r);
            free(path);
            return 1;
        }
        if (!entry.filename) {
            break;
        }
        if (!lzx_entry_selected(&entry, args)) {
            alzx_entry_clear(&entry);
            continue;
        }
        if (preserve) {
            outname = entry.filename;
            if (!lzx_path_join(path, 4096, destdir, outname)) {
                alzx_entry_clear(&entry);
                fprintf(stderr, "lzx: path too long\n");
                alzx_reader_close(&r);
                free(path);
                return 1;
            }
            lzx_mkpath(path);
        } else {
            outname = lzx_basename(entry.filename);
            if (!outname || !lzx_path_join(path, 4096, destdir, outname)) {
                free(outname);
                alzx_entry_clear(&entry);
                fprintf(stderr, "lzx: path too long\n");
                alzx_reader_close(&r);
                free(path);
                return 1;
            }
            free(outname);
            lzx_mkpath(path);
        }
        if (!lzx_write_file(path, entry.data, entry.data_len)) {
            alzx_entry_clear(&entry);
            fprintf(stderr, "lzx: cannot write %s\n", path);
            alzx_reader_close(&r);
            free(path);
            return 1;
        }
        if (!entry.data_crc_ok) {
            bad++;
        }
        count++;
        alzx_entry_clear(&entry);
    }
    lzx_extract_summary(count, bad);
    alzx_reader_close(&r);
    free(path);
    return bad > 0 ? 1 : 0;
}

static int lzx_cmd_print(const lzx_args *args)
{
    alzx_reader *r;
    alzx_status err;
    alzx_status st;
    alzx_entry entry;

    r = alzx_reader_open(args->archive, &err);
    if (!r) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(err));
        return 1;
    }
    for (;;) {
        memset(&entry, 0, sizeof(entry));
        st = alzx_reader_next(r, &entry);
        if (st != ALZX_OK) {
            fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
            alzx_reader_close(&r);
            return 1;
        }
        if (!entry.filename) {
            break;
        }
        if (!lzx_entry_selected(&entry, args)) {
            alzx_entry_clear(&entry);
            continue;
        }
        fprintf(stdout, "=== %s (%lu bytes) ===\n",
                entry.filename, (unsigned long)entry.data_len);
        if (entry.data_len > 0) {
            fwrite(entry.data, 1, entry.data_len, stdout);
            if (entry.data[entry.data_len - 1] != '\n') {
                fputc('\n', stdout);
            }
        }
        alzx_entry_clear(&entry);
    }
    alzx_reader_close(&r);
    return 0;
}

static int lzx_cmd_test(const lzx_args *args)
{
    alzx_reader *r;
    alzx_status err;
    alzx_status st;
    alzx_entry entry;
    unsigned long count;
    unsigned long bad;

    r = alzx_reader_open(args->archive, &err);
    if (!r) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(err));
        return 1;
    }
    alzx_reader_set_progress(r, lzx_progress_begin, lzx_progress_update,
                             lzx_test_progress_end, NULL);
    if (!g_opts.quiet) {
        fprintf(stdout, "\033[0 pTesting files in archive '%s':\n\n",
                lzx_archive_name_for_display(args->archive));
        fflush(stdout);
    }
    count = 0;
    bad = 0;
    for (;;) {
        memset(&entry, 0, sizeof(entry));
        st = alzx_reader_next(r, &entry);
        if (st != ALZX_OK) {
            fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
            alzx_reader_close(&r);
            return 1;
        }
        if (!entry.filename) {
            break;
        }
        if (!lzx_entry_selected(&entry, args)) {
            alzx_entry_clear(&entry);
            continue;
        }
        if (!entry.data_crc_ok) {
            bad++;
        }
        count++;
        alzx_entry_clear(&entry);
    }
    if (!g_opts.quiet) {
        fprintf(stdout, "\n  ** %lu file(s) tested", count);
        if (bad > 0) {
            fprintf(stdout, ", [ %lu file(s) BAD ]\n\n\033 pOperation failed\n", bad);
        } else {
            fputs(", all files OK\n\n\033 pOperation successful\n", stdout);
        }
        fflush(stdout);
    }
    alzx_reader_close(&r);
    return bad > 0 ? 1 : 0;
}

static void lzx_list_header(const lzx_args *args)
{
    fprintf(stdout, "Viewing archive '%s':\n\n", lzx_archive_name_for_display(args->archive));
    fprintf(stdout, "Original  Packed  Ratio   Date      Time   Name\n");
    fprintf(stdout, "-------- -------- ----- --------- -------- -----------\n");
}

static void lzx_list_entry(const alzx_entry *entry, int verbose)
{
    fprintf(stdout, "%8lu %8lu ",
            (unsigned long)entry->data_len,
            (unsigned long)entry->packed_len);
    lzx_print_ratio(entry->packed_len, entry->data_len);
    fputc(' ', stdout);
    lzx_print_date(&entry->datetime);
    fprintf(stdout, " %s", entry->filename);
    if (verbose) {
        fprintf(stdout, "  crc=%08lx attrs=%02x mode=%u",
                (unsigned long)entry->data_crc,
                (unsigned int)entry->attrs,
                (unsigned int)entry->pack_mode);
    }
    fprintf(stdout, "\n");
}

static int lzx_cmd_list(const lzx_args *args, int verbose, int verbose1)
{
    alzx_reader *r;
    alzx_status err;
    alzx_status st;
    alzx_entry entry;
    size_t total_orig;
    size_t total_packed;
    unsigned long count;

    (void)verbose1;
    r = alzx_reader_open(args->archive, &err);
    if (!r) {
        fprintf(stderr, "lzx: %s\n", alzx_status_string(err));
        return 1;
    }
    lzx_list_header(args);
    total_orig = 0;
    total_packed = 0;
    count = 0;
    for (;;) {
        memset(&entry, 0, sizeof(entry));
        st = alzx_reader_next(r, &entry);
        if (st != ALZX_OK) {
            fprintf(stderr, "lzx: %s\n", alzx_status_string(st));
            alzx_reader_close(&r);
            return 1;
        }
        if (!entry.filename) {
            break;
        }
        if (!lzx_entry_selected(&entry, args)) {
            alzx_entry_clear(&entry);
            continue;
        }
        lzx_list_entry(&entry, verbose || verbose1);
        total_orig += entry.data_len;
        total_packed += entry.packed_len;
        count++;
        alzx_entry_clear(&entry);
    }
    fprintf(stdout, "-------- -------- ----- --------- -------- -----------\n");
    fprintf(stdout, "%8lu %8lu ",
            (unsigned long)total_orig,
            (unsigned long)total_packed);
    lzx_print_ratio(total_packed, total_orig);
    fprintf(stdout, " %lu file(s)\n", count);
    fprintf(stdout, "\n1 archive(s) viewed\n");
    alzx_reader_close(&r);
    return 0;
}

int lzx_run_command(const lzx_args *args)
{
    switch (args->cmd) {
    case LZX_CMD_ADD:
        return lzx_cmd_add_like(args, 1);
    case LZX_CMD_FAST_ADD:
        g_opts.fast_add = 1;
        return lzx_cmd_add_like(args, 0);
    case LZX_CMD_CONCAT:
        return lzx_cmd_concat(args);
    case LZX_CMD_DELETE:
        return lzx_cmd_delete(args);
    case LZX_CMD_EXTRACT:
    case LZX_CMD_EXTRACT_PATH:
        return lzx_cmd_extract(args);
    case LZX_CMD_FRESHEN:
        return lzx_cmd_replace_like(args, 1);
    case LZX_CMD_REPLACE:
        return lzx_cmd_replace_like(args, 0);
    case LZX_CMD_UPDATE:
        return lzx_cmd_update(args);
    case LZX_CMD_PRINT:
        return lzx_cmd_print(args);
    case LZX_CMD_TEST:
        return lzx_cmd_test(args);
    case LZX_CMD_LIST:
        return lzx_cmd_list(args, 0, 0);
    case LZX_CMD_VIEW:
        return lzx_cmd_list(args, 1, 0);
    case LZX_CMD_VIEW1:
        return lzx_cmd_list(args, 1, 1);
    default:
        return 1;
    }
}

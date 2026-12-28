/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * lzx_util.c - Path, pattern, and archive helper routines for the CLI.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define LZX_MKDIR(p) _mkdir(p)
#else
#include <unistd.h>
#define LZX_MKDIR(p) mkdir((p), 0755)
#endif

#include "lzx_internal.h"

int lzx_tolower_c(int c)
{
    return tolower(c);
}

int lzx_toupper_c(int c)
{
    return toupper(c);
}

void lzx_normalize_slashes(char *s)
{
    char *p;

    if (!s) {
        return;
    }
    for (p = s; *p; p++) {
        if (*p == '\\') {
            *p = '/';
        }
    }
}

char *lzx_strdup(const char *s)
{
    size_t n;
    char *d;

    if (!s) {
        return NULL;
    }
    n = strlen(s);
    d = (char *)malloc(n + 1);
    if (!d) {
        return NULL;
    }
    memcpy(d, s, n + 1);
    return d;
}

char *lzx_basename(const char *path)
{
    const char *p;
    const char *best;

    best = path;
    if (!path) {
        return lzx_strdup("");
    }
    for (p = path; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':') {
            best = p + 1;
        }
    }
    return lzx_strdup(best);
}

int lzx_has_suffix_ci(const char *s, const char *suf)
{
    size_t sl;
    size_t tl;

    if (!s || !suf) {
        return 0;
    }
    sl = strlen(s);
    tl = strlen(suf);
    if (tl > sl) {
        return 0;
    }
    sl -= tl;
    while (suf[0]) {
        if (lzx_tolower_c(s[sl]) != lzx_tolower_c(suf[0])) {
            return 0;
        }
        sl++;
        suf++;
    }
    return 1;
}

char *lzx_resolve_archive_path(const char *name)
{
    char *out;

    out = lzx_strdup(name);
    if (!out) {
        return NULL;
    }
    if (g_opts.suffix_lzx && !lzx_has_suffix_ci(out, ".lzx")) {
        size_t n;
        char *grown;

        n = strlen(out);
        grown = (char *)realloc(out, n + 5);
        if (!grown) {
            free(out);
            return NULL;
        }
        out = grown;
        memcpy(out + n, ".lzx", 5);
    }
    return out;
}

int lzx_path_join(char *out, size_t outsz, const char *dir, const char *name)
{
    size_t dlen;
    size_t nlen;
    size_t need;
    int add_sep;

    if (!out || !name) {
        return 0;
    }
    nlen = strlen(name);
    /* Amiga has no "./" current-dir prefix; empty or "." means filename only. */
    if (!dir || dir[0] == '\0' || (dir[0] == '.' && dir[1] == '\0')) {
        if (nlen + 1 > outsz) {
            return 0;
        }
        memcpy(out, name, nlen + 1);
        lzx_normalize_slashes(out);
        return 1;
    }

    dlen = strlen(dir);
    add_sep = 0;
    if (dlen > 0) {
        /* Amiga volume/device roots end with ':' (e.g. RAM:file, not RAM:/file). */
        if (dir[dlen - 1] != '/' && dir[dlen - 1] != '\\' && dir[dlen - 1] != ':') {
            add_sep = 1;
        }
    }
    need = dlen + nlen + 1;
    if (add_sep) {
        need++;
    }
    if (need > outsz) {
        return 0;
    }
    memcpy(out, dir, dlen);
    if (add_sep) {
        out[dlen] = '/';
        dlen++;
    }
    memcpy(out + dlen, name, nlen);
    out[dlen + nlen] = '\0';
    lzx_normalize_slashes(out);
    return 1;
}

int lzx_mkpath(const char *path)
{
    char *buf;
    char *p;
    char *slash;
    size_t n;

    if (!path || !path[0]) {
        return 0;
    }
    n = strlen(path);
    buf = (char *)malloc(n + 1);
    if (!buf) {
        return 0;
    }
    memcpy(buf, path, n + 1);
    lzx_normalize_slashes(buf);
    slash = strrchr(buf, '/');
    if (!slash) {
        free(buf);
        return 1;
    }
    *slash = '\0';
    if (buf[0] == '\0') {
        free(buf);
        return 1;
    }
    for (p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (LZX_MKDIR(buf) != 0) {
                /* may already exist */
            }
            *p = '/';
        }
    }
    if (LZX_MKDIR(buf) != 0) {
        /* may already exist */
    }
    free(buf);
    return 1;
}

int lzx_is_directory(const char *path)
{
#ifdef _WIN32
    struct _stat st;
    if (_stat(path, &st) != 0) {
        return 0;
    }
    return (st.st_mode & _S_IFDIR) != 0;
#else
    struct stat st;
    if (stat(path, &st) != 0) {
        return 0;
    }
    return S_ISDIR(st.st_mode);
#endif
}

static int lzx_match_here(const char *pat, const char *name)
{
    if (!pat[0]) {
        return !name[0];
    }
    if (pat[0] == '*') {
        if (pat[1] == '\0') {
            return 1;
        }
        while (*name) {
            if (lzx_match_here(pat + 1, name)) {
                return 1;
            }
            name++;
        }
        return lzx_match_here(pat + 1, name);
    }
    if (!name[0]) {
        return 0;
    }
    if (pat[0] == '?' || pat[0] == '#') {
        return lzx_match_here(pat + 1, name + 1);
    }
    if (lzx_tolower_c(pat[0]) == lzx_tolower_c(name[0])) {
        return lzx_match_here(pat + 1, name + 1);
    }
    return 0;
}

int lzx_match_pattern(const char *pattern, const char *name)
{
    if (!pattern || !name) {
        return 0;
    }
    return lzx_match_here(pattern, name);
}

int lzx_name_matches_any(const char *name, char **patterns, int count)
{
    int i;

    if (count <= 0) {
        return 1;
    }
    for (i = 0; i < count; i++) {
        if (lzx_match_pattern(patterns[i], name)) {
            return 1;
        }
    }
    return 0;
}

void lzx_apply_name_case(char *name, const lzx_opts *o)
{
    char *p;

    if (!name || !o) {
        return;
    }
    if (o->lower_names) {
        for (p = name; *p; p++) {
            *p = (char)lzx_tolower_c(*p);
        }
    } else if (o->upper_names) {
        for (p = name; *p; p++) {
            *p = (char)lzx_toupper_c(*p);
        }
    }
}

const char *lzx_archive_name_for_display(const char *path)
{
    return path ? path : "";
}

int lzx_read_file(const char *path, unsigned char **data, size_t *len, alzx_datetime *dt)
{
    FILE *fp;
    long sz;
    size_t n;
    struct stat st;

    if (!path || !data || !len) {
        return 0;
    }
    fp = fopen(path, "rb");
    if (!fp) {
        return 0;
    }
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return 0;
    }
    sz = ftell(fp);
    if (sz < 0) {
        fclose(fp);
        return 0;
    }
    if (fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return 0;
    }
    *data = (unsigned char *)malloc((size_t)sz + 1);
    if (!*data) {
        fclose(fp);
        return 0;
    }
    n = fread(*data, 1, (size_t)sz, fp);
    fclose(fp);
    if ((long)n != sz) {
        free(*data);
        *data = NULL;
        return 0;
    }
    *len = n;
    if (dt && stat(path, &st) == 0) {
        alzx_datetime_from_time_t(dt, st.st_mtime);
    }
    return 1;
}

int lzx_write_file(const char *path, const unsigned char *data, size_t len)
{
    FILE *fp;
    size_t n;

    fp = fopen(path, "wb");
    if (!fp) {
        return 0;
    }
    if (len > 0) {
        if (!data) {
            fclose(fp);
            return 0;
        }
        n = fwrite(data, 1, len, fp);
    } else {
        n = 0;
    }
    fclose(fp);
    return n == len;
}

int lzx_archive_has_name(const char *archive, const char *name)
{
    alzx_reader *r;
    alzx_status err;
    alzx_status st;
    alzx_entry entry;
    int found;

    r = alzx_reader_open(archive, &err);
    if (!r) {
        return 0;
    }
    found = 0;
    for (;;) {
        memset(&entry, 0, sizeof(entry));
        st = alzx_reader_next(r, &entry);
        if (st != ALZX_OK) {
            alzx_reader_close(&r);
            return 0;
        }
        if (!entry.filename) {
            break;
        }
        if (strcmp(entry.filename, name) == 0) {
            found = 1;
            alzx_entry_clear(&entry);
            break;
        }
        alzx_entry_clear(&entry);
    }
    alzx_reader_close(&r);
    return found;
}

alzx_status lzx_rewrite_archive(
    const char *archive,
    int (*keep)(const alzx_entry *entry, void *ctx),
    void *ctx
)
{
    char *temp;
    alzx_reader *r;
    alzx_writer *w;
    alzx_status err;
    alzx_status st;
    alzx_entry entry;
    size_t n;

    temp = (char *)malloc(strlen(archive) + 8);
    if (!temp) {
        return ALZX_ERR_NO_MEMORY;
    }
    n = strlen(archive);
    memcpy(temp, archive, n);
    memcpy(temp + n, ".$$$", 5);

    r = alzx_reader_open(archive, &err);
    if (!r) {
        free(temp);
        return err;
    }
    w = alzx_writer_open(temp, &err);
    if (!w) {
        alzx_reader_close(&r);
        free(temp);
        return err;
    }

    for (;;) {
        memset(&entry, 0, sizeof(entry));
        st = alzx_reader_next(r, &entry);
        if (st != ALZX_OK) {
            alzx_writer_close(&w);
            alzx_reader_close(&r);
            remove(temp);
            free(temp);
            return st;
        }
        if (!entry.filename) {
            break;
        }
        if (keep(&entry, ctx)) {
            st = alzx_writer_add(w, entry.filename, entry.comment ? entry.comment : "",
                                 entry.attrs, &entry.datetime, g_opts.level,
                                 entry.pack_mode == 0, entry.data, entry.data_len);
            if (st != ALZX_OK) {
                alzx_entry_clear(&entry);
                alzx_writer_close(&w);
                alzx_reader_close(&r);
                remove(temp);
                free(temp);
                return st;
            }
        }
        alzx_entry_clear(&entry);
    }

    st = alzx_writer_close(&w);
    alzx_reader_close(&r);
    if (st != ALZX_OK) {
        remove(temp);
        free(temp);
        return st;
    }
    remove(archive);
    if (rename(temp, archive) != 0) {
        remove(temp);
        free(temp);
        return ALZX_ERR_IO;
    }
    free(temp);
    return ALZX_OK;
}

alzx_status lzx_writer_add_file(
    alzx_writer *w,
    const char *disk_path,
    const char *arc_name,
    const lzx_opts *o
)
{
    unsigned char *data;
    size_t len;
    alzx_datetime dt;
    char *name;
    alzx_attrs attrs;
    alzx_status st;

    if (!lzx_read_file(disk_path, &data, &len, &dt)) {
        return ALZX_ERR_IO;
    }
    name = lzx_strdup(arc_name);
    if (!name) {
        free(data);
        return ALZX_ERR_NO_MEMORY;
    }
    lzx_apply_name_case(name, o);
    attrs = ALZX_ATTR_DEFAULT;
    if (o && o->set_archive_bit) {
        attrs = (alzx_attrs)(attrs | 0x20);
    }
    st = alzx_writer_add(w, name, "", attrs, &dt, o->level, o->store_only, data, len);
    free(name);
    free(data);
    return st;
}

void lzx_extract_banner(const char *archive)
{
    if (g_opts.quiet) {
        return;
    }
    fprintf(stdout, "\033[0 pExtracting files from archive '%s':\n\n",
            lzx_archive_name_for_display(archive));
    fflush(stdout);
}

/* Set when lzx_progress_update() runs for the current file line. */
static int lzx_progress_updates;

static void lzx_progress_finish_line(
    const char *name,
    int crc_ok,
    unsigned long wanted_crc,
    unsigned long computed_crc,
    size_t size,
    const char *ok_label
)
{
    if (lzx_progress_updates) {
        if (crc_ok) {
            fprintf(stdout, ") %s: %s\n", ok_label, name);
        } else {
            fprintf(stdout, ") ** BAD CRC (wanted %08lX got %08lX): %s\n",
                    wanted_crc, computed_crc, name);
        }
    } else {
        if (crc_ok) {
            fprintf(stdout, "\r  (%8lu) %s: %s\n",
                    (unsigned long)size, ok_label, name);
        } else {
            fprintf(stdout, "\r  (%8lu) ** BAD CRC (wanted %08lX got %08lX): %s\n",
                    (unsigned long)size, wanted_crc, computed_crc, name);
        }
    }
    fflush(stdout);
}

void lzx_progress_begin(void *ctx, const char *name, size_t size)
{
    (void)ctx;
    if (g_opts.quiet) {
        return;
    }
    lzx_progress_updates = 0;
  /* No newline: completion overwrites this line via carriage return. */
    fprintf(stdout, "  (       0 / %8lu) %s", (unsigned long)size, name);
    fflush(stdout);
}

void lzx_progress_update(void *ctx, size_t done, size_t total)
{
    (void)ctx;
    (void)total;
    if (g_opts.quiet) {
        return;
    }
    lzx_progress_updates = 1;
    fprintf(stdout, "\r  (%8lu", (unsigned long)done);
    fflush(stdout);
}

void lzx_progress_end(void *ctx, const char *name, int crc_ok,
    unsigned long wanted_crc, unsigned long computed_crc, size_t size)
{
    (void)ctx;
    if (g_opts.quiet) {
        return;
    }
    lzx_progress_finish_line(name, crc_ok, wanted_crc, computed_crc, size,
                             "Extracted OK");
}

void lzx_test_progress_end(void *ctx, const char *name, int crc_ok,
    unsigned long wanted_crc, unsigned long computed_crc, size_t size)
{
    (void)ctx;
    if (g_opts.quiet) {
        return;
    }
    lzx_progress_finish_line(name, crc_ok, wanted_crc, computed_crc, size,
                             "Verified OK");
}

void lzx_extract_summary(unsigned long count, unsigned long bad)
{
    if (g_opts.quiet) {
        return;
    }
    fprintf(stdout, "\n  ** %lu file(s) extracted", count);
    if (bad > 0) {
        fprintf(stdout, ", [ %lu file(s) BAD ]", bad);
    } else {
        fputs(", all files OK", stdout);
    }
    fputs("\n\n\033 pOperation ", stdout);
    if (bad > 0) {
        fputs("failed\n", stdout);
    } else {
        fputs("successful\n", stdout);
    }
    fflush(stdout);
}

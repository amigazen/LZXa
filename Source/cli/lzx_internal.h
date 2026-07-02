/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * lzx_internal.h - Shared declarations for the LZX 1.21-compatible CLI.
 */

#ifndef LZX_INTERNAL_H
#define LZX_INTERNAL_H

#include "alzx.h"

typedef enum lzx_cmd {
    LZX_CMD_NONE = 0,
    LZX_CMD_ADD,
    LZX_CMD_FAST_ADD,
    LZX_CMD_CONCAT,
    LZX_CMD_DELETE,
    LZX_CMD_EXTRACT,
    LZX_CMD_FRESHEN,
    LZX_CMD_LIST,
    LZX_CMD_PRINT,
    LZX_CMD_REPLACE,
    LZX_CMD_TEST,
    LZX_CMD_UPDATE,
    LZX_CMD_VIEW,
    LZX_CMD_VIEW1,
    LZX_CMD_EXTRACT_PATH
} lzx_cmd;

typedef struct lzx_opts {
    alzx_level level;
    int store_only;
    int suffix_lzx;
    int preserve_paths;
    int verbose_level;
    int quiet;
    int crc_debug;
    int lower_names;
    int upper_names;
    int set_archive_bit;
    int fast_add;
    /* Accepted no-ops for front-end driver compatibility. */
    int noop_confirm;
    int noop_recurse;
    int noop_collect_archives;
    int noop_archive_empty_dirs;
    int noop_touch_extract;
    int noop_clear_arc;
    int noop_keep_partial;
    int noop_ignore_filenotes;
    int noop_fast_progress;
    int noop_disable_interactive;
    int noop_compress_archives;
    int noop_merge_limits;
    int noop_pause;
    int noop_priority;
    int noop_buffers;
    int noop_update_rate;
    int noop_ratio_store;
    int noop_workdir;
    int noop_preserve_attrs;
    int noop_qf;
} lzx_opts;

typedef struct lzx_args {
    lzx_cmd cmd;
    char *archive;
    char **files;
    int file_count;
    char *destdir;
} lzx_args;

extern lzx_opts g_opts;

void lzx_opts_init(lzx_opts *o);
void lzx_usage(const char *prog);
int lzx_parse_args(int argc, char **argv, lzx_args *out, char **unknown_opt);
void lzx_args_free(lzx_args *a);

int lzx_tolower_c(int c);
int lzx_toupper_c(int c);
void lzx_normalize_slashes(char *s);
char *lzx_basename(const char *path);
char *lzx_strdup(const char *s);
int lzx_has_suffix_ci(const char *s, const char *suf);
char *lzx_resolve_archive_path(const char *name);
int lzx_path_join(char *out, size_t outsz, const char *dir, const char *name);
int lzx_mkpath(const char *path);
int lzx_is_directory(const char *path);
int lzx_match_pattern(const char *pattern, const char *name);
int lzx_name_matches_any(const char *name, char **patterns, int count);
void lzx_apply_name_case(char *name, const lzx_opts *o);
const char *lzx_archive_name_for_display(const char *path);

int lzx_read_file(const char *path, unsigned char **data, size_t *len, alzx_datetime *dt);
int lzx_write_file(const char *path, const unsigned char *data, size_t len);

int lzx_archive_has_name(const char *archive, const char *name);
alzx_status lzx_rewrite_archive(
    const char *archive,
    int (*keep)(const alzx_entry *entry, void *ctx),
    void *ctx
);
alzx_status lzx_writer_add_file(
    alzx_writer *w,
    const char *disk_path,
    const char *arc_name,
    const lzx_opts *o
);

int lzx_run_command(const lzx_args *args);

void lzx_progress_begin(void *ctx, const char *name, size_t size);
void lzx_progress_update(void *ctx, size_t done, size_t total);
void lzx_progress_end(void *ctx, const char *name, int crc_ok,
    unsigned long wanted_crc, unsigned long computed_crc, size_t size);
void lzx_test_progress_end(void *ctx, const char *name, int crc_ok,
    unsigned long wanted_crc, unsigned long computed_crc, size_t size);
void lzx_extract_banner(const char *archive);
void lzx_extract_summary(unsigned long count, unsigned long bad);

#endif /* LZX_INTERNAL_H */

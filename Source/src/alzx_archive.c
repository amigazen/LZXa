/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_archive.c - LZX archive container read/write.
 */

#include "alzx_internal.h"

struct alzx_writer {
    FILE *fp;
};

struct alzx_reader {
    FILE *fp;
    alzx_entry *queue;
    size_t queue_len;
    size_t queue_cap;
    size_t queue_read;
    alzx_file_begin_fn on_begin;
    alzx_progress_fn on_progress;
    alzx_file_end_fn on_end;
    void *progress_ctx;
};

static void alzx_make_info_header(unsigned char hdr[ALZX_INFO_HEADER_LEN])
{
    unsigned char sum;
    size_t i;

    memset(hdr, 0, ALZX_INFO_HEADER_LEN);
    hdr[0] = 'L';
    hdr[1] = 'Z';
    hdr[2] = 'X';
    hdr[6] = 0x0a;
    hdr[7] = 0x04;
    sum = 0;
    for (i = 0; i < ALZX_INFO_HEADER_LEN; i++) {
        sum = (unsigned char)(sum + hdr[i]);
    }
    hdr[4] = sum;
}

static alzx_u32 alzx_read_le32(const unsigned char *p)
{
    return (alzx_u32)(
        ((unsigned int)p[0])
      | ((unsigned int)p[1] << 8)
      | ((unsigned int)p[2] << 16)
      | ((unsigned int)p[3] << 24)
    );
}

static void alzx_write_le32(unsigned char *p, alzx_u32 v)
{
    p[0] = (unsigned char)(v & 0xffu);
    p[1] = (unsigned char)((v >> 8) & 0xffu);
    p[2] = (unsigned char)((v >> 16) & 0xffu);
    p[3] = (unsigned char)((v >> 24) & 0xffu);
}

typedef struct alzx_entry_meta {
    alzx_attrs attrs;
    alzx_u32 original_size;
    alzx_u32 compressed_size;
    alzx_u8 pack_mode;
    alzx_u8 merged_flag;
    alzx_datetime datetime;
    alzx_u32 data_crc;
    alzx_u8 *filename;
    size_t filename_len;
    alzx_u8 *comment;
    size_t comment_len;
} alzx_entry_meta;

static void alzx_crc_dbg_hex(const char *label, const unsigned char *p, size_t n)
{
    size_t i;

    fprintf(stderr, "lzx-crc: %s", label);
    for (i = 0; i < n; i++) {
        fprintf(stderr, "%s%02x", i ? " " : "", (unsigned int)p[i]);
    }
    fputc('\n', stderr);
    fflush(stderr);
}

static void alzx_crc_dbg_header_fail(
    const unsigned char *fixed,
    const alzx_entry_meta *meta,
    alzx_u32 stored,
    alzx_u32 computed,
    alzx_u32 after_hdr,
    alzx_u32 after_fname
)
{
    fprintf(stderr, "lzx-crc: HEADER mismatch stored=%08x computed=%08x\n",
            (unsigned int)stored, (unsigned int)computed);
    fprintf(stderr, "lzx-crc:   orig=%u packed=%u pack_mode=%u merged=%u\n",
            (unsigned int)meta->original_size,
            (unsigned int)meta->compressed_size,
            (unsigned int)meta->pack_mode,
            (unsigned int)meta->merged_flag);
    fprintf(stderr, "lzx-crc:   fname_len=%u cmt_len=%u data_crc(stored)=%08x\n",
            (unsigned int)meta->filename_len,
            (unsigned int)meta->comment_len,
            (unsigned int)meta->data_crc);
    if (meta->filename_len > 0 && meta->filename) {
        fprintf(stderr, "lzx-crc:   filename=\"%s\"\n", (char *)meta->filename);
    }
    fprintf(stderr, "lzx-crc:   after fixed header=%08x after filename=%08x\n",
            (unsigned int)after_hdr, (unsigned int)after_fname);
    alzx_crc_dbg_hex("  on-disk fixed header:", fixed, ALZX_ENTRY_HEADER_LEN);
    if (!alzx_crc32_probe_ok()) {
        fprintf(stderr, "lzx-crc:   WARNING: CRC lookup table or algorithm failed self-test\n");
    }
    fflush(stderr);
}

static void alzx_crc_dbg_data_fail(
    const alzx_entry_meta *meta,
    alzx_u32 stored,
    alzx_u32 computed,
    size_t data_len
)
{
    fprintf(stderr, "lzx-crc: DATA mismatch stored=%08x computed=%08x\n",
            (unsigned int)stored, (unsigned int)computed);
    fprintf(stderr, "lzx-crc:   filename=\"%s\" decoded_len=%lu orig=%u packed=%u pack_mode=%u\n",
            meta->filename ? (char *)meta->filename : "",
            (unsigned long)data_len,
            (unsigned int)meta->original_size,
            (unsigned int)meta->compressed_size,
            (unsigned int)meta->pack_mode);
    if (!alzx_crc32_probe_ok()) {
        fprintf(stderr, "lzx-crc:   WARNING: CRC lookup table or algorithm failed self-test\n");
    }
    fflush(stderr);
}

static void alzx_entry_meta_clear(alzx_entry_meta *m)
{
    free(m->filename);
    free(m->comment);
    memset(m, 0, sizeof(*m));
}

static alzx_status alzx_reader_queue_push(alzx_reader *r, alzx_entry *entry)
{
    alzx_entry *nq;
    size_t new_cap;

    if (!r || !entry) {
        return ALZX_ERR_INVALID_ARG;
    }
    if (r->queue_len >= r->queue_cap) {
        new_cap = r->queue_cap ? r->queue_cap * 2u : 8u;
        nq = (alzx_entry *)realloc(r->queue, new_cap * sizeof(alzx_entry));
        if (!nq) {
            return ALZX_ERR_NO_MEMORY;
        }
        r->queue = nq;
        r->queue_cap = new_cap;
    }
    r->queue[r->queue_len] = *entry;
    memset(entry, 0, sizeof(*entry));
    r->queue_len++;
    return ALZX_OK;
}

static alzx_status alzx_meta_fill_entry(
    const alzx_entry_meta *meta,
    alzx_u8 *data,
    size_t data_len,
    size_t packed_len,
    alzx_entry *entry
)
{
    alzx_u32 computed;
    alzx_status st;

    memset(entry, 0, sizeof(*entry));
    st = alzx_utf8_from_latin1(meta->filename, meta->filename_len, &entry->filename);
    if (st == ALZX_OK) {
        st = alzx_utf8_from_latin1(meta->comment, meta->comment_len, &entry->comment);
    }
    if (st != ALZX_OK) {
        alzx_entry_clear(entry);
        return st;
    }
    entry->attrs = meta->attrs;
    entry->datetime = meta->datetime;
    entry->data = data;
    entry->data_len = data_len;
    entry->packed_len = packed_len;
    entry->pack_mode = meta->pack_mode;
    entry->data_crc = meta->data_crc;
    if (meta->original_size == 0) {
        entry->data_crc_ok = 1;
        entry->data_crc_computed = 0;
    } else {
        computed = alzx_crc32(data, data_len);
        entry->data_crc_computed = computed;
        if (computed == meta->data_crc) {
            entry->data_crc_ok = 1;
        } else {
            entry->data_crc_ok = 0;
            if (alzx_crc_debug) {
                alzx_crc_dbg_data_fail(meta, meta->data_crc, computed, data_len);
            }
        }
    }
    return ALZX_OK;
}

static alzx_status alzx_reader_read_meta(alzx_reader *r, alzx_entry_meta *meta, int *at_eof)
{
    unsigned char fixed[ALZX_ENTRY_HEADER_LEN];
    unsigned char hdr_for_crc[ALZX_ENTRY_HEADER_LEN];
    alzx_u32 header_crc;
    alzx_u32 computed;
    alzx_u32 crc_sum;
    alzx_u32 after_hdr;
    alzx_u32 after_fname;
    size_t read_count;

    *at_eof = 0;
    /* meta may be uninitialized on first use; do not free() here. */
    memset(meta, 0, sizeof(*meta));
    read_count = fread(fixed, 1, ALZX_ENTRY_HEADER_LEN, r->fp);
    if (read_count == 0) {
        *at_eof = 1;
        return ALZX_OK;
    }
    if (read_count < ALZX_ENTRY_HEADER_LEN) {
        return ALZX_ERR_TRUNCATED;
    }

    meta->attrs = fixed[0];
    meta->original_size = alzx_read_le32(fixed + 2);
    meta->compressed_size = alzx_read_le32(fixed + 6);
    meta->pack_mode = fixed[11];
    meta->merged_flag = fixed[12];
    meta->comment_len = fixed[14];
    alzx_datetime_unpack(fixed + 18, &meta->datetime);
    meta->data_crc = alzx_read_le32(fixed + 22);
    header_crc = alzx_read_le32(fixed + 26);
    meta->filename_len = fixed[30];

    if (meta->filename_len > 255 || meta->comment_len > 255) {
        return ALZX_ERR_INVALID_ARCHIVE;
    }

    meta->filename = (alzx_u8 *)malloc(meta->filename_len + 1);
    if (!meta->filename) {
        return ALZX_ERR_NO_MEMORY;
    }
    if (meta->filename_len > 0 &&
        fread(meta->filename, 1, meta->filename_len, r->fp) != meta->filename_len) {
        return ALZX_ERR_TRUNCATED;
    }
    meta->filename[meta->filename_len] = 0;

    meta->comment = (alzx_u8 *)malloc(meta->comment_len + 1);
    if (!meta->comment) {
        return ALZX_ERR_NO_MEMORY;
    }
    if (meta->comment_len > 0 &&
        fread(meta->comment, 1, meta->comment_len, r->fp) != meta->comment_len) {
        return ALZX_ERR_TRUNCATED;
    }
    meta->comment[meta->comment_len] = 0;

    memcpy(hdr_for_crc, fixed, ALZX_ENTRY_HEADER_LEN);
    hdr_for_crc[26] = hdr_for_crc[27] = hdr_for_crc[28] = hdr_for_crc[29] = 0;
    crc_sum = 0u;
    alzx_crc32_accum(&crc_sum, hdr_for_crc, ALZX_ENTRY_HEADER_LEN);
    after_hdr = crc_sum;
    alzx_crc32_accum(&crc_sum, meta->filename, meta->filename_len);
    after_fname = crc_sum;
    alzx_crc32_accum(&crc_sum, meta->comment, meta->comment_len);
    computed = crc_sum;
    if (alzx_crc_debug && computed != header_crc) {
        fprintf(stderr, "lzx-crc: read header verify stored=%08x computed=%08x\n",
                (unsigned int)header_crc, (unsigned int)computed);
        fflush(stderr);
    }
    if (computed != header_crc) {
        if (alzx_crc_debug) {
            alzx_crc_dbg_header_fail(fixed, meta, header_crc, computed, after_hdr, after_fname);
        }
        return ALZX_ERR_CRC_MISMATCH;
    }
    return ALZX_OK;
}

static alzx_status alzx_reader_decode_single(alzx_reader *r, const alzx_entry_meta *meta, alzx_entry *entry)
{
    alzx_u8 *payload;
    alzx_u8 *data;
    size_t data_len;
    alzx_status st;

    memset(entry, 0, sizeof(*entry));
    if (meta->compressed_size > 0) {
        payload = (alzx_u8 *)malloc(meta->compressed_size);
        if (!payload) {
            return ALZX_ERR_NO_MEMORY;
        }
        if (fread(payload, 1, meta->compressed_size, r->fp) != meta->compressed_size) {
            free(payload);
            return ALZX_ERR_TRUNCATED;
        }
    } else {
        payload = NULL;
    }

    if (meta->original_size == 0) {
        free(payload);
        payload = NULL;
        data = NULL;
        data_len = 0;
        if (r->on_begin) {
            r->on_begin(r->progress_ctx, (const char *)meta->filename, 0);
        }
    } else if (meta->pack_mode == 0) {
        if (meta->compressed_size != meta->original_size) {
            free(payload);
            return ALZX_ERR_INVALID_ARCHIVE;
        }
        data = payload;
        payload = NULL;
        data_len = meta->original_size;
        if (r->on_begin) {
            r->on_begin(r->progress_ctx, (const char *)meta->filename, data_len);
        }
    } else if (meta->pack_mode == 2) {
        if (r->on_begin) {
            r->on_begin(r->progress_ctx, (const char *)meta->filename,
                        (size_t)meta->original_size);
        }
        st = alzx_decoder_decode(payload, meta->compressed_size, meta->original_size,
                               &data, &data_len, r->on_progress, r->progress_ctx);
        free(payload);
        if (st != ALZX_OK) {
            return st;
        }
    } else {
        free(payload);
        return ALZX_ERR_INVALID_ARCHIVE;
    }

    st = alzx_meta_fill_entry(meta, data, data_len, meta->compressed_size, entry);
    if (st != ALZX_OK) {
        return st;
    }
    if (r->on_end) {
        r->on_end(r->progress_ctx, entry->filename,
                  entry->data_crc_ok,
                  entry->data_crc,
                  entry->data_crc_computed,
                  entry->data_len);
    }
    return ALZX_OK;
}

static alzx_status alzx_reader_decode_merged_group(
    alzx_reader *r,
    alzx_entry_meta *first,
    alzx_entry *entry
)
{
    alzx_entry_meta *group;
    size_t group_len;
    size_t group_cap;
    size_t i;
    size_t total_uncompressed;
    size_t tail_compressed;
    alzx_u8 *payload;
    alzx_u8 *decoded;
    size_t decoded_len;
    size_t cursor;
    alzx_status st;

    group_cap = 8;
    group_len = 0;
    group = (alzx_entry_meta *)malloc(group_cap * sizeof(alzx_entry_meta));
    if (!group) {
        return ALZX_ERR_NO_MEMORY;
    }
    group[0] = *first;
    memset(first, 0, sizeof(*first));
    group_len = 1;

    while (group[group_len - 1].compressed_size == 0) {
        alzx_entry_meta next;
        int at_eof;

        memset(&next, 0, sizeof(next));
        st = alzx_reader_read_meta(r, &next, &at_eof);
        if (st != ALZX_OK) {
            for (i = 0; i < group_len; i++) {
                alzx_entry_meta_clear(&group[i]);
            }
            free(group);
            alzx_entry_meta_clear(&next);
            return st;
        }
        if (at_eof) {
            for (i = 0; i < group_len; i++) {
                alzx_entry_meta_clear(&group[i]);
            }
            free(group);
            return ALZX_ERR_TRUNCATED;
        }
        if (next.merged_flag == 0) {
            alzx_entry_meta_clear(&next);
            for (i = 0; i < group_len; i++) {
                alzx_entry_meta_clear(&group[i]);
            }
            free(group);
            return ALZX_ERR_INVALID_ARCHIVE;
        }
        if (group_len >= group_cap) {
            alzx_entry_meta *grown;
            group_cap *= 2u;
            grown = (alzx_entry_meta *)realloc(group, group_cap * sizeof(alzx_entry_meta));
            if (!grown) {
                alzx_entry_meta_clear(&next);
                for (i = 0; i < group_len; i++) {
                    alzx_entry_meta_clear(&group[i]);
                }
                free(group);
                return ALZX_ERR_NO_MEMORY;
            }
            group = grown;
        }
        group[group_len] = next;
        memset(&next, 0, sizeof(next));
        group_len++;
    }

    total_uncompressed = 0;
    for (i = 0; i < group_len; i++) {
        total_uncompressed += (size_t)group[i].original_size;
    }

    tail_compressed = (size_t)group[group_len - 1].compressed_size;
    payload = (alzx_u8 *)malloc(tail_compressed);
    if (!payload) {
        for (i = 0; i < group_len; i++) {
            alzx_entry_meta_clear(&group[i]);
        }
        free(group);
        return ALZX_ERR_NO_MEMORY;
    }
    if (tail_compressed > 0 &&
        fread(payload, 1, tail_compressed, r->fp) != tail_compressed) {
        free(payload);
        for (i = 0; i < group_len; i++) {
            alzx_entry_meta_clear(&group[i]);
        }
        free(group);
        return ALZX_ERR_TRUNCATED;
    }

    st = alzx_decoder_decode(payload, tail_compressed, total_uncompressed,
                             &decoded, &decoded_len, NULL, NULL);
    free(payload);
    if (st != ALZX_OK) {
        for (i = 0; i < group_len; i++) {
            alzx_entry_meta_clear(&group[i]);
        }
        free(group);
        return st;
    }

    cursor = 0;
    for (i = 0; i < group_len; i++) {
        alzx_entry ent;
        size_t slice_len;
        alzx_u8 *slice;

        memset(&ent, 0, sizeof(ent));
        slice_len = (size_t)group[i].original_size;
        if (cursor + slice_len > decoded_len) {
            size_t j;
            free(decoded);
            for (j = 0; j < group_len; j++) {
                alzx_entry_meta_clear(&group[j]);
            }
            free(group);
            return ALZX_ERR_INVALID_ARCHIVE;
        }
        if (slice_len > 0) {
            slice = (alzx_u8 *)malloc(slice_len);
            if (!slice) {
                free(decoded);
                for (i = 0; i < group_len; i++) {
                    alzx_entry_meta_clear(&group[i]);
                }
                free(group);
                return ALZX_ERR_NO_MEMORY;
            }
            memcpy(slice, decoded + cursor, slice_len);
        } else {
            slice = NULL;
        }
        st = alzx_meta_fill_entry(&group[i], slice, slice_len, 0, &ent);
        alzx_entry_meta_clear(&group[i]);
        if (st != ALZX_OK) {
            size_t j;
            free(decoded);
            for (j = i + 1; j < group_len; j++) {
                alzx_entry_meta_clear(&group[j]);
            }
            free(group);
            return st;
        }
        if (r->on_begin) {
            r->on_begin(r->progress_ctx, ent.filename, ent.data_len);
        }
        if (r->on_end) {
            r->on_end(r->progress_ctx, ent.filename,
                      ent.data_crc_ok,
                      ent.data_crc,
                      ent.data_crc_computed,
                      ent.data_len);
        }
        st = alzx_reader_queue_push(r, &ent);
        if (st != ALZX_OK) {
            alzx_entry_clear(&ent);
            free(decoded);
            free(group);
            return st;
        }
        cursor += slice_len;
    }
    free(decoded);
    free(group);

    if (!entry) {
        return ALZX_ERR_INVALID_ARG;
    }
    memset(entry, 0, sizeof(*entry));
    if (r->queue_read < r->queue_len) {
        *entry = r->queue[r->queue_read];
        memset(&r->queue[r->queue_read], 0, sizeof(alzx_entry));
        r->queue_read++;
    }
    return ALZX_OK;
}

alzx_writer *alzx_writer_open(const char *path, alzx_status *err)
{
    alzx_writer *w;
    unsigned char hdr[ALZX_INFO_HEADER_LEN];

    if (err) {
        *err = ALZX_OK;
    }
    if (!path) {
        if (err) {
            *err = ALZX_ERR_INVALID_ARG;
        }
        return NULL;
    }
    w = (alzx_writer *)calloc(1, sizeof(alzx_writer));
    if (!w) {
        if (err) {
            *err = ALZX_ERR_NO_MEMORY;
        }
        return NULL;
    }
    w->fp = fopen(path, "wb");
    if (!w->fp) {
        free(w);
        if (err) {
            *err = ALZX_ERR_IO;
        }
        return NULL;
    }
    alzx_make_info_header(hdr);
    if (fwrite(hdr, 1, ALZX_INFO_HEADER_LEN, w->fp) != ALZX_INFO_HEADER_LEN) {
        fclose(w->fp);
        free(w);
        if (err) {
            *err = ALZX_ERR_IO;
        }
        return NULL;
    }
    return w;
}

alzx_writer *alzx_writer_open_append(const char *path, alzx_status *err)
{
    alzx_writer *w;
    FILE *probe;
    unsigned char hdr[ALZX_INFO_HEADER_LEN];

    if (err) {
        *err = ALZX_OK;
    }
    if (!path) {
        if (err) {
            *err = ALZX_ERR_INVALID_ARG;
        }
        return NULL;
    }
    probe = fopen(path, "rb");
    if (!probe) {
        return alzx_writer_open(path, err);
    }
    if (fread(hdr, 1, ALZX_INFO_HEADER_LEN, probe) != ALZX_INFO_HEADER_LEN ||
        hdr[0] != 'L' || hdr[1] != 'Z' || hdr[2] != 'X') {
        fclose(probe);
        if (err) {
            *err = ALZX_ERR_INVALID_ARCHIVE;
        }
        return NULL;
    }
    fclose(probe);

    w = (alzx_writer *)calloc(1, sizeof(alzx_writer));
    if (!w) {
        if (err) {
            *err = ALZX_ERR_NO_MEMORY;
        }
        return NULL;
    }
    w->fp = fopen(path, "r+b");
    if (!w->fp) {
        free(w);
        if (err) {
            *err = ALZX_ERR_IO;
        }
        return NULL;
    }
    if (fseek(w->fp, 0, SEEK_END) != 0) {
        fclose(w->fp);
        free(w);
        if (err) {
            *err = ALZX_ERR_IO;
        }
        return NULL;
    }
    return w;
}

alzx_status alzx_writer_add(
    alzx_writer *w,
    const char *filename,
    const char *comment,
    alzx_attrs attrs,
    const alzx_datetime *datetime,
    alzx_level level,
    int store_only,
    const unsigned char *data,
    size_t data_len
)
{
    alzx_u8 *fname;
    alzx_u8 *cmt;
    size_t fname_len;
    size_t cmt_len;
    unsigned char *header;
    size_t total_header;
    long header_pos;
    long end_pos;
    alzx_buf payload;
    alzx_u32 original_size;
    alzx_u32 compressed_size;
    alzx_u32 data_crc;
    alzx_u32 header_crc;
    alzx_u32 crc_sum;
    alzx_datetime dt;
    unsigned char date_bytes[4];
    alzx_status st;

    if (!w || !filename || (!data && data_len > 0)) {
        return ALZX_ERR_INVALID_ARG;
    }
    if (!comment) {
        comment = "";
    }
    st = alzx_latin1_from_utf8(filename, &fname, &fname_len);
    if (st != ALZX_OK) {
        return st;
    }
    st = alzx_latin1_from_utf8(comment, &cmt, &cmt_len);
    if (st != ALZX_OK) {
        free(fname);
        return st;
    }
    if (fname_len > 255 || cmt_len > 255) {
        free(fname);
        free(cmt);
        return (fname_len > 255) ? ALZX_ERR_FILENAME_TOO_LONG : ALZX_ERR_COMMENT_TOO_LONG;
    }

    total_header = ALZX_ENTRY_HEADER_LEN + fname_len + cmt_len;
    header_pos = ftell(w->fp);
    header = (unsigned char *)calloc(1, total_header);
    if (!header) {
        free(fname);
        free(cmt);
        return ALZX_ERR_NO_MEMORY;
    }
    if (fwrite(header, 1, total_header, w->fp) != total_header) {
        free(header);
        free(fname);
        free(cmt);
        return ALZX_ERR_IO;
    }

    alzx_buf_init(&payload);
    if (store_only) {
        st = alzx_buf_reserve(&payload, data_len);
        if (st == ALZX_OK && data_len > 0) {
            memcpy(payload.data, data, data_len);
            payload.len = data_len;
        }
    } else {
        st = alzx_encode_stream(data, data_len, level, &payload);
    }
    if (st != ALZX_OK) {
        alzx_buf_free(&payload);
        free(header);
        free(fname);
        free(cmt);
        return st;
    }
    if (payload.len > 0 && fwrite(payload.data, 1, payload.len, w->fp) != payload.len) {
        alzx_buf_free(&payload);
        free(header);
        free(fname);
        free(cmt);
        return ALZX_ERR_IO;
    }
    alzx_buf_free(&payload);
    end_pos = ftell(w->fp);

    original_size = (alzx_u32)data_len;
    compressed_size = (alzx_u32)(end_pos - header_pos - (long)total_header);
    data_crc = alzx_crc32(data, data_len);
    if (datetime) {
        dt = *datetime;
    } else {
        dt.year = 1978;
        dt.month = 1;
        dt.day = 1;
        dt.hour = 0;
        dt.minute = 0;
        dt.second = 0;
    }
    st = alzx_datetime_pack(&dt, date_bytes);
    if (st != ALZX_OK) {
        free(header);
        free(fname);
        free(cmt);
        return st;
    }

    memset(header, 0, total_header);
    header[0] = attrs;
    alzx_write_le32(header + 2, original_size);
    alzx_write_le32(header + 6, compressed_size);
    header[10] = 0x0a;
    header[11] = store_only ? 0 : 2;
    header[12] = 0;
    header[14] = (unsigned char)cmt_len;
    header[15] = 0x0a;
    memcpy(header + 18, date_bytes, 4);
    alzx_write_le32(header + 22, data_crc);
    header[30] = (unsigned char)fname_len;
    memcpy(header + ALZX_ENTRY_HEADER_LEN, fname, fname_len);
    memcpy(header + ALZX_ENTRY_HEADER_LEN + fname_len, cmt, cmt_len);

    crc_sum = 0u;
    alzx_crc32_accum(&crc_sum, header, ALZX_ENTRY_HEADER_LEN);
    alzx_crc32_accum(&crc_sum, header + ALZX_ENTRY_HEADER_LEN, fname_len);
    alzx_crc32_accum(&crc_sum, header + ALZX_ENTRY_HEADER_LEN + fname_len, cmt_len);
    header_crc = crc_sum;
    alzx_write_le32(header + 26, header_crc);

    if (alzx_crc_debug) {
        fprintf(stderr, "lzx-crc: write \"%s\" data_crc=%08x header_crc=%08x orig=%u packed=%u store=%d\n",
                (char *)fname,
                (unsigned int)data_crc,
                (unsigned int)header_crc,
                (unsigned int)original_size,
                (unsigned int)compressed_size,
                store_only ? 1 : 0);
        alzx_crc_dbg_hex("  patched fixed header:", header, ALZX_ENTRY_HEADER_LEN);
    }

    if (fseek(w->fp, header_pos, SEEK_SET) != 0 ||
        fwrite(header, 1, total_header, w->fp) != total_header ||
        fflush(w->fp) != 0 ||
        fseek(w->fp, end_pos, SEEK_SET) != 0) {
        free(header);
        free(fname);
        free(cmt);
        return ALZX_ERR_IO;
    }

    free(header);
    free(fname);
    free(cmt);
    return ALZX_OK;
}

alzx_status alzx_writer_close(alzx_writer **w)
{
    if (!w || !*w) {
        return ALZX_ERR_INVALID_ARG;
    }
    if ((*w)->fp) {
        fclose((*w)->fp);
    }
    free(*w);
    *w = NULL;
    return ALZX_OK;
}

alzx_reader *alzx_reader_open(const char *path, alzx_status *err)
{
    alzx_reader *r;
    unsigned char hdr[ALZX_INFO_HEADER_LEN];

    if (err) {
        *err = ALZX_OK;
    }
    r = (alzx_reader *)calloc(1, sizeof(alzx_reader));
    if (!r) {
        if (err) {
            *err = ALZX_ERR_NO_MEMORY;
        }
        return NULL;
    }
    r->fp = fopen(path, "rb");
    if (!r->fp) {
        free(r);
        if (err) {
            *err = ALZX_ERR_IO;
        }
        return NULL;
    }
    if (fread(hdr, 1, ALZX_INFO_HEADER_LEN, r->fp) != ALZX_INFO_HEADER_LEN ||
        hdr[0] != 'L' || hdr[1] != 'Z' || hdr[2] != 'X') {
        fclose(r->fp);
        free(r);
        if (err) {
            *err = ALZX_ERR_INVALID_ARCHIVE;
        }
        return NULL;
    }
    return r;
}

alzx_status alzx_reader_next(alzx_reader *r, alzx_entry *entry)
{
    alzx_entry_meta meta;
    int at_eof;
    alzx_status st;

    if (!r || !entry) {
        return ALZX_ERR_INVALID_ARG;
    }
    memset(entry, 0, sizeof(*entry));

    if (r->queue && r->queue_read < r->queue_len) {
        *entry = r->queue[r->queue_read];
        memset(&r->queue[r->queue_read], 0, sizeof(alzx_entry));
        r->queue_read++;
        return ALZX_OK;
    }

    st = alzx_reader_read_meta(r, &meta, &at_eof);
    if (st != ALZX_OK) {
        alzx_entry_meta_clear(&meta);
        return st;
    }
    if (at_eof) {
        return ALZX_OK;
    }

    if (meta.merged_flag == 0) {
        st = alzx_reader_decode_single(r, &meta, entry);
        alzx_entry_meta_clear(&meta);
        return st;
    }

    st = alzx_reader_decode_merged_group(r, &meta, entry);
    alzx_entry_meta_clear(&meta);
    return st;
}

void alzx_reader_set_progress(
    alzx_reader *r,
    alzx_file_begin_fn on_begin,
    alzx_progress_fn on_progress,
    alzx_file_end_fn on_end,
    void *ctx
)
{
    if (!r) {
        return;
    }
    r->on_begin = on_begin;
    r->on_progress = on_progress;
    r->on_end = on_end;
    r->progress_ctx = ctx;
}

void alzx_reader_close(alzx_reader **r)
{
    size_t i;

    if (!r || !*r) {
        return;
    }
    if ((*r)->queue) {
        for (i = (*r)->queue_read; i < (*r)->queue_len; i++) {
            alzx_entry_clear(&(*r)->queue[i]);
        }
        free((*r)->queue);
    }
    if ((*r)->fp) {
        fclose((*r)->fp);
    }
    free(*r);
    *r = NULL;
}

void alzx_entry_clear(alzx_entry *entry)
{
    if (!entry) {
        return;
    }
    free(entry->filename);
    free(entry->comment);
    free(entry->data);
    memset(entry, 0, sizeof(*entry));
}

alzx_status alzx_compress(
    const unsigned char *plain,
    size_t plain_len,
    alzx_level level,
    unsigned char **out,
    size_t *out_len
)
{
    alzx_buf buf;
    alzx_status st;

    if (!out || !out_len) {
        return ALZX_ERR_INVALID_ARG;
    }
    alzx_buf_init(&buf);
    st = alzx_encode_stream(plain, plain_len, level, &buf);
    if (st != ALZX_OK) {
        alzx_buf_free(&buf);
        return st;
    }
    *out = buf.data;
    *out_len = buf.len;
    return ALZX_OK;
}

alzx_status alzx_decompress(
    const unsigned char *compressed,
    size_t compressed_len,
    size_t expected_len,
    unsigned char **out,
    size_t *out_len
)
{
    return alzx_decoder_decode(compressed, compressed_len, expected_len, out, out_len,
                               NULL, NULL);
}

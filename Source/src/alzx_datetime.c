/*
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2026 amigazen project
 *
 * alzx_datetime.c - LZX packed date/time (big-endian, piecewise year).
 *
 * Year field uses four segments (1978-1999, 2000-2005, 2006-2033, 2034-2041),
 * not a flat +1970 offset.  
 */

#include "alzx.h"

#include <time.h>

alzx_status alzx_datetime_validate(const alzx_datetime *dt)
{
    if (!dt) {
        return ALZX_ERR_INVALID_ARG;
    }
    if (dt->year < 1978 || dt->year > 2041) {
        return ALZX_ERR_DATE_OUT_OF_RANGE;
    }
    if (dt->month < 1 || dt->month > 12) {
        return ALZX_ERR_DATE_OUT_OF_RANGE;
    }
    if (dt->day < 1 || dt->day > 31) {
        return ALZX_ERR_DATE_OUT_OF_RANGE;
    }
    if (dt->hour > 23 || dt->minute > 59 || dt->second > 59) {
        return ALZX_ERR_DATE_OUT_OF_RANGE;
    }
    return ALZX_OK;
}

alzx_status alzx_datetime_pack(const alzx_datetime *dt, unsigned char out[4])
{
    unsigned long year_fld;
    unsigned long month_on_disk;
    unsigned long temp;
    alzx_status st;

    if (!dt || !out) {
        return ALZX_ERR_INVALID_ARG;
    }
    st = alzx_datetime_validate(dt);
    if (st != ALZX_OK) {
        return st;
    }

    if (dt->year >= 1978 && dt->year <= 1999) {
        year_fld = dt->year - 1970;
    } else if (dt->year >= 2000 && dt->year <= 2005) {
        year_fld = dt->year - 1942;
    } else if (dt->year >= 2006 && dt->year <= 2033) {
        year_fld = dt->year - 1976;
    } else {
        year_fld = dt->year - 2034;
    }

    month_on_disk = (unsigned long)(dt->month - 1) & 0x0ful;
    temp = ((unsigned long)dt->day << 27)
         | (month_on_disk << 23)
         | (year_fld << 17)
         | ((unsigned long)dt->hour << 12)
         | ((unsigned long)dt->minute << 6)
         | (unsigned long)dt->second;

    out[0] = (unsigned char)((temp >> 24) & 0xffu);
    out[1] = (unsigned char)((temp >> 16) & 0xffu);
    out[2] = (unsigned char)((temp >> 8) & 0xffu);
    out[3] = (unsigned char)(temp & 0xffu);
    return ALZX_OK;
}

void alzx_datetime_unpack(const unsigned char in[4], alzx_datetime *dt)
{
    unsigned long temp;
    unsigned long year_fld;

    if (!dt || !in) {
        return;
    }
    temp = ((unsigned long)in[0] << 24)
         | ((unsigned long)in[1] << 16)
         | ((unsigned long)in[2] << 8)
         | (unsigned long)in[3];
    year_fld = (temp >> 17) & 63ul;
    if (year_fld <= 7ul) {
        dt->year = (unsigned short)(year_fld + 2034);
    } else if (year_fld <= 29ul) {
        dt->year = (unsigned short)(year_fld + 1970);
    } else if (year_fld <= 57ul) {
        dt->year = (unsigned short)(year_fld + 1976);
    } else {
        dt->year = (unsigned short)(year_fld + 1942);
    }
    dt->day = (unsigned char)((temp >> 27) & 31ul);
    dt->month = (unsigned char)(((temp >> 23) & 15ul) + 1);
    dt->hour = (unsigned char)((temp >> 12) & 31ul);
    dt->minute = (unsigned char)((temp >> 6) & 63ul);
    dt->second = (unsigned char)(temp & 63ul);
}

void alzx_datetime_from_time_t(alzx_datetime *dt, long t)
{
    struct tm *tm;
    time_t tt;

    if (!dt) {
        return;
    }
    tt = (time_t)t;
    tm = localtime(&tt);
    if (!tm) {
        dt->year = 1978;
        dt->month = 1;
        dt->day = 1;
        dt->hour = 0;
        dt->minute = 0;
        dt->second = 0;
        return;
    }
    dt->year = (unsigned short)(tm->tm_year + 1900);
    dt->month = (unsigned char)(tm->tm_mon + 1);
    dt->day = (unsigned char)tm->tm_mday;
    dt->hour = (unsigned char)tm->tm_hour;
    dt->minute = (unsigned char)tm->tm_min;
    dt->second = (unsigned char)tm->tm_sec;
}

int alzx_datetime_compare(const alzx_datetime *a, const alzx_datetime *b)
{
    if (a->year != b->year) {
        return (a->year < b->year) ? -1 : 1;
    }
    if (a->month != b->month) {
        return (a->month < b->month) ? -1 : 1;
    }
    if (a->day != b->day) {
        return (a->day < b->day) ? -1 : 1;
    }
    if (a->hour != b->hour) {
        return (a->hour < b->hour) ? -1 : 1;
    }
    if (a->minute != b->minute) {
        return (a->minute < b->minute) ? -1 : 1;
    }
    if (a->second != b->second) {
        return (a->second < b->second) ? -1 : 1;
    }
    return 0;
}

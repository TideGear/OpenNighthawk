/* inputlog.c - see inputlog.h. */
#include "inputlog.h"

#include <stdlib.h>
#include <string.h>

enum { HEADER_LINE = 2048 };          /* the longest header line: the list of fixes (FIXES_TEXT) */

void inputlog_header(FILE *f, uint64_t ips, uint64_t time_us)
{
    fprintf(f, "# f117r-input ips=%llu time_us=%llu\n",
            (unsigned long long)ips, (unsigned long long)time_us);
}

void inputlog_fixes(FILE *f, const char *ids)
{
    if (ids && *ids) fprintf(f, "# f117r-fixes %s\n", ids);
}

void inputlog_adlib_effects(FILE *f, int on)
{
    fprintf(f, "# f117r-adlib-effects %d\n", on ? 1 : 0);
}

int inputlog_read_adlib_effects(const char *path, int *on)
{
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[HEADER_LINE];
    int seen = 0;
    while (fgets(line, sizeof line, f) && line[0] == '#') {
        if (strncmp(line, "# f117r-adlib-effects ", 22)) continue;
        int v;
        char extra;
        if (sscanf(line + 22, "%d %c", &v, &extra) == 1 && (v == 0 || v == 1)) { *on = v; seen = 1; }
        break;
    }
    fclose(f);
    return seen;
}

void inputlog_cadence(FILE *f, unsigned hz)
{
    if (hz == 15) fprintf(f, "# f117r-sim-hz 15\n");
}

int inputlog_read_cadence(const char *path, unsigned *hz)
{
    *hz = 8;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[HEADER_LINE];
    int valid = 1, seen = 0;
    while (fgets(line, sizeof line, f) && line[0] == '#') {
        if (strncmp(line, "# f117r-sim-hz", 14)) continue;
        unsigned value;
        char extra;
        if (seen++ || sscanf(line + 14, "%u %c", &value, &extra) != 1
            || (value != 8 && value != 15)) { valid = 0; break; }
        *hz = value;
    }
    fclose(f);
    return valid;
}

void inputlog_read_fixes(const char *path, char *ids, size_t n)
{
    if (n) ids[0] = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[HEADER_LINE];
    while (fgets(line, sizeof line, f) && line[0] == '#') {
        if (strncmp(line, "# f117r-fixes ", 14)) continue;
        line[strcspn(line, "\r\n")] = 0;
        snprintf(ids, n, "%s", line + 14);
        break;
    }
    fclose(f);
}

int inputlog_format(char *line, size_t size, const machine_input *in)
{
    if (size) line[0] = 0;
    switch (in->type) {
    case INPUT_KEY:
        return snprintf(line, size, "K %llu %02X\n", (unsigned long long)in->at, in->byte);
    case INPUT_MOUSE:
        return snprintf(line, size, "M %llu %d %d %u %d %d\n", (unsigned long long)in->at,
                in->x, in->y, in->buttons, in->dx, in->dy);
    case INPUT_JOY:
        return snprintf(line, size, "J %llu %u %u %u %u %u %u\n", (unsigned long long)in->at, in->present,
                in->axis[0], in->axis[1], in->axis[2], in->axis[3], in->buttons);
    default: return 0;
    }
}

void inputlog_write(FILE *f, const machine_input *in)
{
    char line[160];
    if (inputlog_format(line, sizeof line, in) > 0) fputs(line, f);
}

void inputlog_read_header(const char *path, uint64_t *ips, uint64_t *time_us)
{
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    if (fgets(line, sizeof line, f) && !strncmp(line, "# f117r-input", 13)) {
        const char *p = strstr(line, "ips=");
        if (p && ips) *ips = strtoull(p + 4, NULL, 10);
        p = strstr(line, "time_us=");
        if (p && time_us) *time_us = strtoull(p + 8, NULL, 10);
    }
    fclose(f);
}

struct inputlog_reader {
    FILE *f;
    machine_input next;
    int have;              /* `next` holds an input not yet queued */
    int eof;
};

static int parse(const char *line, machine_input *in)
{
    memset(in, 0, sizeof *in);
    unsigned long long at;
    int a, b, c2, d, e;
    unsigned u0, u1, u2, u3, u4, u5;
    if (line[0] == 'K' && sscanf(line + 1, "%llu %x", &at, &u0) == 2) {
        in->at = at; in->type = INPUT_KEY; in->byte = (uint8_t)u0;
        return 1;
    }
    if (line[0] == 'M' && sscanf(line + 1, "%llu %d %d %d %d %d", &at, &a, &b, &c2, &d, &e) == 6) {
        in->at = at; in->type = INPUT_MOUSE; in->x = (int16_t)a; in->y = (int16_t)b;
        in->buttons = (uint16_t)c2; in->dx = (int16_t)d; in->dy = (int16_t)e;
        return 1;
    }
    if (line[0] == 'J' && sscanf(line + 1, "%llu %u %u %u %u %u %u", &at, &u0, &u1, &u2, &u3, &u4, &u5) == 7) {
        in->at = at; in->type = INPUT_JOY; in->present = (uint8_t)u0;
        in->axis[0] = (uint16_t)u1; in->axis[1] = (uint16_t)u2;
        in->axis[2] = (uint16_t)u3; in->axis[3] = (uint16_t)u4;
        in->buttons = (uint16_t)u5;
        return 1;
    }
    return 0;
}

static void advance(inputlog_reader *r)
{
    char line[256];
    r->have = 0;
    while (!r->eof) {
        if (!fgets(line, sizeof line, r->f)) { r->eof = 1; break; }
        if (parse(line, &r->next)) { r->have = 1; break; }
    }
}

inputlog_reader *inputlog_open(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    inputlog_reader *r = (inputlog_reader *)calloc(1, sizeof *r);
    if (!r) { fclose(f); return NULL; }
    r->f = f;
    advance(r);
    return r;
}

void inputlog_feed(inputlog_reader *r, machine_t *m, uint64_t horizon)
{
    while (r && r->have && r->next.at < horizon) {
        machine_input_at(m, &r->next);
        advance(r);
    }
}

int inputlog_done(const inputlog_reader *r)
{
    return !r || !r->have;
}

void inputlog_close(inputlog_reader *r)
{
    if (!r) return;
    fclose(r->f);
    free(r);
}

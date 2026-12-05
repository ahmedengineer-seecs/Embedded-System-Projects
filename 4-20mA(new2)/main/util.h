#pragma once

#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* Fixed-size string builder over a caller-owned buffer. Output is always
 * NUL-terminated; if it would overflow, `overflow` is set and text is cut. */
typedef struct {
    char  *buf;
    size_t cap;
    size_t len;
    int    overflow;
} strbuf_t;

void sb_init(strbuf_t *sb, char *buf, size_t cap);
void sb_printf(strbuf_t *sb, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
/* Appends `s` as a quoted, escaped JSON string. */
void sb_json_str(strbuf_t *sb, const char *s);

/* In-place decode of application/x-www-form-urlencoded text ('+' and %XX). */
void url_decode(char *s);

int64_t now_ms(void);

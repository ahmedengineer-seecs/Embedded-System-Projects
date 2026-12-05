#include "util.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "esp_timer.h"

void sb_init(strbuf_t *sb, char *buf, size_t cap)
{
    sb->buf = buf;
    sb->cap = cap;
    sb->len = 0;
    sb->overflow = 0;
    if (cap) {
        buf[0] = '\0';
    }
}

void sb_printf(strbuf_t *sb, const char *fmt, ...)
{
    if (sb->len + 1 >= sb->cap) {
        sb->overflow = 1;
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(sb->buf + sb->len, sb->cap - sb->len, fmt, ap);
    va_end(ap);
    if (n < 0) {
        return;
    }
    if ((size_t)n >= sb->cap - sb->len) {
        sb->len = sb->cap - 1;
        sb->overflow = 1;
    } else {
        sb->len += n;
    }
}

void sb_json_str(strbuf_t *sb, const char *s)
{
    sb_printf(sb, "\"");
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        switch (c) {
        case '"':  sb_printf(sb, "\\\""); break;
        case '\\': sb_printf(sb, "\\\\"); break;
        case '\n': sb_printf(sb, "\\n");  break;
        case '\r': sb_printf(sb, "\\r");  break;
        case '\t': sb_printf(sb, "\\t");  break;
        default:
            if (c < 0x20) {
                sb_printf(sb, "\\u%04x", c);
            } else {
                sb_printf(sb, "%c", c);
            }
        }
    }
    sb_printf(sb, "\"");
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    c = (char)tolower((unsigned char)c);
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

void url_decode(char *s)
{
    char *out = s;
    while (*s) {
        if (*s == '+') {
            *out++ = ' ';
            s++;
        } else if (*s == '%' && hexval(s[1]) >= 0 && hexval(s[2]) >= 0) {
            *out++ = (char)(hexval(s[1]) << 4 | hexval(s[2]));
            s += 3;
        } else {
            *out++ = *s++;
        }
    }
    *out = '\0';
}

int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

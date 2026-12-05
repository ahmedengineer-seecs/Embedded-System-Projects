#include "m95.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "util.h"

#define M95_UART        UART_NUM_1
#define M95_RX_PIN      18   /* ESP32-S3 RX  <- M95 TX */
#define M95_TX_PIN      17 /* ESP32-S3 TX  -> M95 RX */
#define M95_PWRKEY_PIN  8
#define M95_PWRKEY_ON   1       /* GPIO level that asserts PWRKEY (boards invert it with a transistor) */
#define M95_BAUD        115200
#define TCP_CHUNK       1400    /* AT+QISEND accepts at most 1460 bytes */
#define M95_LOG_AT      0      /* 1 = log every AT command and modem reply; 0 = only the key ones */
#define SEARCH_LOG_EVERY 5      /* network search: print progress every 5 polls (10 s) */

static const char *TAG = "m95";

/* Response buffer, only touched by the task that drives the modem. */
static char   s_rx[1024];
static size_t s_rx_len;

static m95_info_t   s_info = { .state = "Starting", .csq = 99 };
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

#define TOKENS(...) ((const char *const[]){ __VA_ARGS__, NULL })

static void set_state(const char *state, bool online)
{
    taskENTER_CRITICAL(&s_mux);
    s_info.state = state;
    s_info.online = online;
    taskEXIT_CRITICAL(&s_mux);
    ESP_LOGI(TAG, "%s", state);
}

/* ---------------- low-level AT I/O ---------------- */

static void rx_poll(uint32_t ms);

/* Joins the lines of a modem reply with " | " so it fits on one log line. */
static const char *one_line(const char *s)
{
    static char buf[sizeof(s_rx)];
    size_t n = 0;
    bool   sep = false;
    for (; *s && n + 4 < sizeof(buf); s++) {
        if (*s == '\r' || *s == '\n') {
            sep = n > 0;
            continue;
        }
        if (sep) {
            memcpy(buf + n, " | ", 3);
            n += 3;
            sep = false;
        }
        buf[n++] = *s;
    }
    buf[n] = '\0';
    return buf;
}

static void rx_clear(void)
{
#if M95_LOG_AT
    /* Show unsolicited messages ("+CREG: 2", "Call Ready", "CLOSED", ...) before discarding them. */
    s_rx_len = 0;
    rx_poll(0);
    const char *urc = one_line(s_rx);
    if (urc[0]) {
        ESP_LOGI(TAG, "unsolicited: %s", urc);
    }
#endif
    uart_flush_input(M95_UART);
    s_rx_len = 0;
    s_rx[0] = '\0';
}

static void rx_poll(uint32_t ms)
{
    if (s_rx_len > sizeof(s_rx) - 128) {
        /* Keep only the tail; every token we look for is short. */
        const size_t keep = 256;
        memmove(s_rx, s_rx + s_rx_len - keep, keep);
        s_rx_len = keep;
    }
    int n = uart_read_bytes(M95_UART, s_rx + s_rx_len, sizeof(s_rx) - 1 - s_rx_len, pdMS_TO_TICKS(ms));
    for (int i = 0; i < n; i++) {
        if (s_rx[s_rx_len + i] == '\0') {
            s_rx[s_rx_len + i] = ' ';   /* keep strstr() working across stray NULs */
        }
    }
    if (n > 0) {
        s_rx_len += n;
    }
    s_rx[s_rx_len] = '\0';
}

/* Waits until one of `tokens` shows up in the buffer. Returns its index, or -1 on timeout. */
static int rx_wait(uint32_t timeout_ms, const char *const *tokens)
{
    int64_t end = now_ms() + timeout_ms;
    for (;;) {
        for (int i = 0; tokens[i]; i++) {
            if (strstr(s_rx, tokens[i])) {
                return i;
            }
        }
        if (now_ms() >= end) {
            return -1;
        }
        rx_poll(20);
    }
}

static void uart_puts(const char *s)
{
    uart_write_bytes(M95_UART, s, strlen(s));
}

static int at_cmd(const char *cmd, uint32_t timeout_ms, const char *const *tokens)
{
    rx_clear();
    uart_puts(cmd);
    uart_puts("\r");
    int r = rx_wait(timeout_ms, tokens);
#if M95_LOG_AT
    ESP_LOGI(TAG, "%s -> %s%s", cmd, r < 0 ? "TIMEOUT " : "", one_line(s_rx));
#endif
    return r;
}

static bool at_ok(const char *cmd, uint32_t timeout_ms)
{
    return at_cmd(cmd, timeout_ms, TOKENS("OK", "ERROR")) == 0;
}

/* Prints the reply to `cmd`, the command just sent. Used for the few commands that show
 * whether the modem can get online (SIM, registration, signal, GPRS). */
static void show_reply(const char *cmd)
{
#if !M95_LOG_AT   /* otherwise at_cmd() has printed it already */
    const char *reply = one_line(s_rx);
    ESP_LOGI(TAG, "%s -> %s", cmd, reply[0] ? reply : "(no reply)");
#endif
}

static bool at_ok_show(const char *cmd, uint32_t timeout_ms)
{
    bool ok = at_ok(cmd, timeout_ms);
    show_reply(cmd);
    return ok;
}

/* ---------------- power ---------------- */

static void pwrkey_pulse(uint32_t ms)
{
    gpio_set_level(M95_PWRKEY_PIN, M95_PWRKEY_ON);
    vTaskDelay(pdMS_TO_TICKS(ms));
    gpio_set_level(M95_PWRKEY_PIN, !M95_PWRKEY_ON);
}

static bool modem_sync(int attempts)
{
    for (int i = 0; i < attempts; i++) {
        if (at_ok("AT", 500)) {
            return true;
        }
    }
    return false;
}

static bool modem_power_on(void)
{
    /* Only pulse PWRKEY when the modem is silent: a pulse on a running M95 turns it off. */
    if (modem_sync(3)) {
        return true;
    }
    set_state("Powering on modem", false);
    pwrkey_pulse(1100);
    return modem_sync(20);
}

void m95_init(void)
{
    const uart_config_t uc = {
        .baud_rate  = M95_BAUD,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(M95_UART, 2048, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(M95_UART, &uc));
    ESP_ERROR_CHECK(uart_set_pin(M95_UART, M95_TX_PIN, M95_RX_PIN, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));

    const gpio_config_t io = { .pin_bit_mask = 1ULL << M95_PWRKEY_PIN, .mode = GPIO_MODE_OUTPUT };
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level(M95_PWRKEY_PIN, !M95_PWRKEY_ON);
}

void m95_power_cycle(void)
{
    set_state("Restarting modem", false);
    if (at_cmd("AT+QPOWD=1", 5000, TOKENS("POWER DOWN", "ERROR")) != 0) {
        pwrkey_pulse(1100);   /* modem hung: force it off (or on; m95_connect() copes with both) */
    }
    vTaskDelay(pdMS_TO_TICKS(3000));
}

/* ---------------- network ---------------- */

/* +CREG <stat>: 0 not searching, 1 home, 2 searching, 3 denied, 5 roaming; -1 if no answer. */
static const char *creg_text(int stat)
{
    switch (stat) {
    case 0: return "not registered, not searching";
    case 1: return "registered, home network";
    case 2: return "not registered, searching";
    case 3: return "registration denied";
    case 4: return "unknown";
    case 5: return "registered, roaming";
    }
    return "no answer";
}

static int creg_stat(void)
{
    int mode, stat = -1;
    if (at_ok("AT+CREG?", 1000)) {
        const char *p = strstr(s_rx, "+CREG:");
        if (p) {
            sscanf(p, "+CREG: %d,%d", &mode, &stat);
        }
    }
    return stat;
}

/* Reads the signal quality (0-31, 99 = no signal) and publishes it for the status page. */
static int query_csq(void)
{
    int csq = 99;
    if (at_ok("AT+CSQ", 1000)) {
        const char *p = strstr(s_rx, "+CSQ:");
        if (p) {
            sscanf(p, "+CSQ: %d", &csq);
        }
    }
    taskENTER_CRITICAL(&s_mux);
    s_info.csq = csq;
    taskEXIT_CRITICAL(&s_mux);
    return csq;
}

static void query_signal(void)
{
    char op[sizeof(s_info.operator_name)] = "";

    query_csq();
    if (at_ok("AT+COPS?", 2000)) {
        const char *p = strstr(s_rx, "+COPS:");
        const char *q = p ? strchr(p, '"') : NULL;
        const char *e = q ? strchr(q + 1, '"') : NULL;
        if (e) {
            size_t len = (size_t)(e - q - 1);
            if (len >= sizeof(op)) {
                len = sizeof(op) - 1;
            }
            memcpy(op, q + 1, len);
            op[len] = '\0';
        }
    }

    taskENTER_CRITICAL(&s_mux);
    memcpy(s_info.operator_name, op, sizeof(op));
    taskEXIT_CRITICAL(&s_mux);
}

static void log_signal(int csq)
{
    if (csq >= 0 && csq <= 31) {
        ESP_LOGI(TAG, "  signal: CSQ %d = %d dBm", csq, m95_csq_to_dbm(csq));
    } else {
        ESP_LOGI(TAG, "  signal: CSQ %d = no signal (check antenna)", csq);
    }
}

bool m95_refresh(void)
{
    int stat = creg_stat();
    bool registered = stat == 1 || stat == 5;
    query_signal();
    ESP_LOGI(TAG, "GSM check: %s, %s, %d dBm (CSQ %d)", creg_text(stat),
             s_info.operator_name[0] ? s_info.operator_name : "no operator", m95_csq_to_dbm(s_info.csq), s_info.csq);
    if (!registered) {
        set_state("Network registration lost", false);
    }
    return registered;
}

bool m95_connect(const char *apn, const char *user, const char *pass)
{
    char cmd[160];

    if (!modem_power_on()) {
        set_state("Modem not responding (check power / wiring)", false);
        return false;
    }
    at_ok("ATE0", 500);
    at_ok("AT+CMEE=1", 500);
    at_ok_show("ATI", 1000);      /* model and firmware revision */
    at_ok_show("AT+GSN", 1000);   /* IMEI */

    set_state("Checking SIM card", false);
    bool sim = false;
    for (int i = 0; i < 10 && !sim; i++) {
        sim = at_ok("AT+CPIN?", 2000) && strstr(s_rx, "READY");
        if (!sim) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    show_reply("AT+CPIN?");       /* "+CME ERROR: 10" = no SIM, "+CPIN: SIM PIN" = PIN locked */
    if (!sim) {
        set_state("SIM card not detected or PIN locked", false);
        return false;
    }
    at_ok_show("AT+CCID", 1000);  /* SIM serial number */

    set_state("Searching for network", false);
    bool registered = false;
    int  stat = -1, idle = 0, last_stat = -2;
    for (int i = 0; i < 60; i++) {
        stat = creg_stat();
        if ((registered = stat == 1 || stat == 5)) {   /* home or roaming */
            break;
        }
        if (stat != last_stat || i % SEARCH_LOG_EVERY == 0) {
            ESP_LOGI(TAG, "Network search %2d s: +CREG stat %d (%s)", i * 2, stat, creg_text(stat));
            log_signal(query_csq());
            last_stat = stat;
        }
        /* The modem stops searching after the network rejects it; restart the search once. */
        idle = (stat == 0 || stat == 3) ? idle + 1 : 0;
        if (idle == 5) {
            ESP_LOGW(TAG, "Modem stopped searching, restarting automatic operator selection");
            at_ok_show("AT+COPS=0", 180000);
        }
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
    query_signal();
    ESP_LOGI(TAG, "Network search done: +CREG stat %d (%s)", stat, creg_text(stat));
    log_signal(s_info.csq);
    if (!registered) {
        set_state("No network (check antenna / signal)", false);
        return false;
    }
    ESP_LOGI(TAG, "Registered on %s, signal %d dBm", s_info.operator_name[0] ? s_info.operator_name : "network",
             m95_csq_to_dbm(s_info.csq));

    set_state("Attaching GPRS", false);
    bool attached = at_ok_show("AT+CGATT?", 1000) && strstr(s_rx, "+CGATT: 1");
    if (!attached && !at_ok_show("AT+CGATT=1", 75000)) {
        set_state("GPRS attach failed", false);
        return false;
    }

    /* Reset the TCP/IP stack to IP INITIAL, then configure and activate the PDP context. */
    at_cmd("AT+QIDEACT", 40000, TOKENS("DEACT OK", "ERROR"));
    at_ok("AT+QIFGCNT=0", 1000);
    if (user[0]) {
        snprintf(cmd, sizeof(cmd), "AT+QICSGP=1,\"%s\",\"%s\",\"%s\"", apn, user, pass);
    } else {
        snprintf(cmd, sizeof(cmd), "AT+QICSGP=1,\"%s\"", apn);
    }
    ESP_LOGI(TAG, "APN \"%s\"%s", apn, user[0] ? " with username/password" : "");
    at_ok(cmd, 1000);
    show_reply("AT+QICSGP");   /* not `cmd`: keep the APN password out of the log */
    at_ok("AT+QIMUX=0", 1000);
    at_ok("AT+QIMODE=0", 1000);
    at_ok("AT+QIHEAD=0", 1000);

    set_state("Activating GPRS", false);
    bool active = at_ok_show("AT+QIREGAPP", 5000) &&
                  (at_ok_show("AT+QIACT=1", 150000) || at_ok_show("AT+QIACT", 150000));   /* stock M95 firmware only takes the bare form */
    if (!active) {
        set_state("GPRS activation failed (check APN / data balance)", false);
        return false;
    }
    /* Required step before AT+QIOPEN; the reply is the IP address the network gave us. */
    char ip[16] = "";
    if (at_cmd("AT+QILOCIP", 5000, TOKENS(".", "ERROR")) == 0) {
        rx_poll(100);   /* "." matches mid-address; let the rest arrive */
        sscanf(s_rx, " %15[0-9.]", ip);
    }
    show_reply("AT+QILOCIP");

    set_state("Online (GPRS connected)", true);
    ESP_LOGI(TAG, "Internet connected, IP %s", ip[0] ? ip : "unknown");
    return true;
}

/* ---------------- HTTP over TCP ---------------- */

static bool parse_url(const char *url, char *host, size_t host_len, unsigned *port, const char **path)
{
    if (strncmp(url, "http://", 7) != 0) {
        return false;
    }
    const char *h = url + 7;
    const char *slash = strchr(h, '/');
    const char *end = slash ? slash : h + strlen(h);
    const char *colon = memchr(h, ':', (size_t)(end - h));
    size_t len = (size_t)((colon ? colon : end) - h);
    if (len == 0 || len >= host_len) {
        return false;
    }
    memcpy(host, h, len);
    host[len] = '\0';
    *port = colon ? (unsigned)atoi(colon + 1) : 80;
    *path = slash ? slash : "/";
    return *port > 0 && *port < 65536;
}

static bool is_ip_address(const char *host)
{
    for (; *host; host++) {
        if (!isdigit((unsigned char)*host) && *host != '.') {
            return false;
        }
    }
    return true;
}

static bool tcp_send(const char *data, size_t len)
{
    char cmd[24];
    while (len > 0) {
        size_t n = len > TCP_CHUNK ? TCP_CHUNK : len;
        snprintf(cmd, sizeof(cmd), "AT+QISEND=%u", (unsigned)n);
        if (at_cmd(cmd, 5000, TOKENS(">", "ERROR")) != 0) {
            return false;
        }
        uart_write_bytes(M95_UART, data, n);
        if (rx_wait(30000, TOKENS("SEND OK", "SEND FAIL", "ERROR")) != 0) {
            return false;
        }
        data += n;
        len -= n;
    }
    return true;
}

/* Days since 1970-01-01 for a Gregorian date (H. Hinnant's days_from_civil). */
static int64_t days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int     yoe = (int)(y - era * 400);
    int     doy = (153 * (m > 2 ? m - 3 : m + 9) + 2) / 5 + d - 1;
    int     doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

/* Sets the system clock (UTC) from a "Date: Fri, 25 Sep 2026 10:53:00 GMT" header. */
static void sync_clock(const char *headers)
{
    const char *p = strstr(headers, "\nDate:");
    if (!p) {
        p = strstr(headers, "\ndate:");
    }
    char mon[4];
    int  d, y, hh, mm, ss;
    if (!p || sscanf(p + 6, " %*3s, %d %3s %d %d:%d:%d", &d, mon, &y, &hh, &mm, &ss) != 6) {
        return;
    }
    const char *m = strstr("JanFebMarAprMayJunJulAugSepOctNovDec", mon);
    if (!m) {
        return;
    }
    struct timeval tv = {
        .tv_sec = (time_t)(days_from_civil(y, (int)(m - "JanFebMarAprMayJunJulAugSepOctNovDec") / 3 + 1, d) * 86400
                           + hh * 3600 + mm * 60 + ss),
    };
    settimeofday(&tv, NULL);
}

/* The M95 prints received TCP data straight to the UART (AT+QIHEAD=0) and "CLOSED"
 * when the server hangs up. Returns the status code; the body goes to `body`. */
static int read_http_response(uint32_t timeout_ms, char *body, size_t body_len)
{
    int64_t     end = now_ms() + timeout_ms;
    const char *p, *h;
    body[0] = '\0';
    for (;;) {
        p = strstr(s_rx, "HTTP/1.");
        h = p ? strstr(p, "\r\n\r\n") : NULL;
        if (h) {
            break;
        }
        if (strstr(s_rx, "CLOSED") || now_ms() >= end) {
            return -1;
        }
        rx_poll(20);
    }
    int status = atoi(p + 9);
    ESP_LOGI(TAG, "Response: %.*s", (int)strcspn(p, "\r\n"), p);   /* e.g. "HTTP/1.1 403 Forbidden" */
    sync_clock(p);

    /* Copy the body out of s_rx chunk by chunk so rx_poll() never trims it away. */
    size_t n = strlcpy(body, h + 4, body_len);
    bool   closed = strstr(h, "CLOSED") != NULL;
    while (!closed && now_ms() < end) {
        s_rx_len = 0;
        rx_poll(20);
        closed = strstr(s_rx, "CLOSED") != NULL;
        if (n < body_len) {
            n += strlcpy(body + n, s_rx, body_len - n);
        }
    }
    char *c = strstr(body, "CLOSED");
    if (c) {
        *c = '\0';
    }
    for (n = strlen(body); n > 0 && isspace((unsigned char)body[n - 1]); n--) {
        body[n - 1] = '\0';
    }
    return status;
}

int m95_http_request(const char *method, const char *url, const char *app_id, const char *body,
                     char *resp, size_t resp_len, char *msg, size_t msg_len)
{
    char        host[96];
    unsigned    port;
    const char *path;
    resp[0] = '\0';
    if (!parse_url(url, host, sizeof(host), &port, &path)) {
        snprintf(msg, msg_len, "Invalid API URL");
        return -1;
    }

    if (!body) {
        body = "";
    }
    size_t body_len = strlen(body);
    size_t cap = body_len + strlen(path) + strlen(host) + strlen(app_id) + 256;
    char  *req = malloc(cap);
    if (!req) {
        snprintf(msg, msg_len, "Out of memory");
        return -1;
    }
    strbuf_t sb;
    sb_init(&sb, req, cap);
    sb_printf(&sb, "%s %s HTTP/1.1\r\nHost: %s", method, path, host);
    if (port != 80) {
        sb_printf(&sb, ":%u", port);
    }
    /* Host, Content-Length and Connection are HTTP/1.1 framing; the only API headers are these two. */
    sb_printf(&sb, "\r\nContent-Type: application/json\r\n");
    if (app_id[0]) {
        sb_printf(&sb, "X-Parse-Application-Id: %s\r\n", app_id);
    }
    sb_printf(&sb, "Content-Length: %u\r\nConnection: close\r\n\r\n", (unsigned)body_len);
    ESP_LOGI(TAG, "Request to %s:%u\n%.*s", host, port, (int)sb.len - 4, req);   /* headers, without the blank line */
    sb_printf(&sb, "%s", body);

    char cmd[160];
    int  status = -1;

    at_cmd("AT+QICLOSE", 3000, TOKENS("CLOSE OK", "ERROR"));   /* drop any stale socket */
    at_ok(is_ip_address(host) ? "AT+QIDNSIP=0" : "AT+QIDNSIP=1", 1000);
    snprintf(cmd, sizeof(cmd), "AT+QIOPEN=\"TCP\",\"%s\",\"%u\"", host, port);

    int open = at_cmd(cmd, 75000, TOKENS("CONNECT OK", "ALREADY CONNECT", "FAIL", "ERROR"));
    show_reply(cmd);
    if (open != 0) {
        snprintf(msg, msg_len, "Cannot connect to %s:%u", host, port);
    } else if (!tcp_send(req, sb.len)) {
        snprintf(msg, msg_len, "Sending request failed");
    } else if ((status = read_http_response(30000, resp, resp_len)) < 0) {
        snprintf(msg, msg_len, "No response from server");
    } else {
        snprintf(msg, msg_len, "HTTP %d", status);
    }

    at_cmd("AT+QICLOSE", 5000, TOKENS("CLOSE OK", "ERROR"));
    free(req);
    return status;
}

/* ---------------- status ---------------- */

void m95_get_info(m95_info_t *out)
{
    taskENTER_CRITICAL(&s_mux);
    *out = s_info;
    taskEXIT_CRITICAL(&s_mux);
}

int m95_csq_to_dbm(int csq)
{
    return (csq >= 0 && csq <= 31) ? -113 + 2 * csq : 0;
}

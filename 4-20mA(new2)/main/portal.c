#include "portal.h"

#include <inttypes.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "m95.h"
#include "sdkconfig.h"
#include "sensor.h"
#include "temp.h"
#include "telemetry.h"
#include "util.h"

#define AP_SSID         "4-20mA"   /* fixed: the settings page cannot change the hotspot */
#define AP_PASS         "eie@12345"      /* WPA2, at least 8 characters */
#define AP_CHANNEL      6
#define AP_MAX_CLIENTS  4
#define FORM_MAX        4096
#define COUNT_OF(a)     (sizeof(a) / sizeof((a)[0]))

static const char *TAG = "portal";

extern const char index_html_start[] asm("_binary_index_html_start");
extern const char index_html_end[]   asm("_binary_index_html_end");

static char    s_portal_url[32];   /* must outlive the DHCP server (option 114 keeps the pointer) */
static uint8_t s_ap_ip[4];

/* ---------------- settings <-> form/JSON mapping ---------------- */

typedef enum { F_STR, F_DOUBLE, F_U8, F_U32, F_SCALE, F_CAL } field_type_t;

typedef struct {
    const char  *key;
    field_type_t type;
    uint16_t     offset;
    uint16_t     size;
} field_t;

#define FIELD_AS(key, type, member) \
    { key, type, offsetof(app_config_t, member), sizeof(((app_config_t *)0)->member) }
#define FIELD(type, member) FIELD_AS(#member, type, member)

/* Sensor n's settings are named s<n>_type, s<n>_name, ... (n counts from 1). */
#define SENSOR_FIELDS(n)                                         \
    FIELD_AS("s" #n "_type", F_STR, sensor[n - 1].type),         \
    FIELD_AS("s" #n "_name", F_STR, sensor[n - 1].name),         \
    FIELD_AS("s" #n "_unit", F_STR, sensor[n - 1].unit),         \
    FIELD_AS("s" #n "_scale", F_SCALE, sensor[n - 1].scale),     \
    FIELD_AS("s" #n "_cal", F_CAL, sensor[n - 1].cal),           \
    FIELD_AS("s" #n "_decimals", F_U8, sensor[n - 1].decimals)

_Static_assert(SENSOR_COUNT == 2, "list SENSOR_FIELDS for every sensor");

/* Field names are the form input names used by web/index.html. */
static const field_t FIELDS[] = {
    SENSOR_FIELDS(1),              SENSOR_FIELDS(2),
    FIELD(F_STR, tank_object_id),  FIELD(F_STR, device_name),
    FIELD(F_DOUBLE, latitude),     FIELD(F_DOUBLE, longitude),
    FIELD(F_STR, api_url),         FIELD(F_STR, api_key),       FIELD(F_U32, send_interval_s),
    FIELD(F_STR, apn),             FIELD(F_STR, apn_user),      FIELD(F_STR, apn_pass),
};

/* Both calibration tables travel as one string, "mA:x,mA:x,...", in both directions:
 * x is the value in the sensor unit (scale) or the converter voltage (cal). */
static void scale_to_json(const scale_table_t *t, strbuf_t *sb)
{
    sb_printf(sb, "\"");
    for (int i = 0; i < t->count; i++) {
        sb_printf(sb, "%s%g:%g", i ? "," : "", t->pt[i].ma, t->pt[i].value);
    }
    sb_printf(sb, "\"");
}

static void cal_to_json(const cal_table_t *t, strbuf_t *sb)
{
    sb_printf(sb, "\"");
    for (int i = 0; i < t->count; i++) {
        sb_printf(sb, "%s%g:%.3f", i ? "," : "", t->pt[i].ma, t->pt[i].v);
    }
    sb_printf(sb, "\"");
}

/* Parses up to `max` "mA:x" pairs into `pt`, sorted by current. Returns the count, or -1. */
static int parse_pairs(const char *s, float pt[][2], int max)
{
    int count = 0;
    while (*s) {
        if (count == max) {
            return -1;
        }
        char *end;
        float ma = strtof(s, &end);
        if (end == s || *end != ':') {
            return -1;
        }
        s = end + 1;
        float x = strtof(s, &end);
        if (end == s || (*end != ',' && *end != '\0')) {
            return -1;
        }
        s = *end ? end + 1 : end;

        int k = count++;
        while (k > 0 && pt[k - 1][0] > ma) {
            pt[k][0] = pt[k - 1][0];
            pt[k][1] = pt[k - 1][1];
            k--;
        }
        pt[k][0] = ma;
        pt[k][1] = x;
    }
    return count;
}

static const char *parse_scale(const char *s, scale_table_t *t)
{
    float pt[SCALE_MAX_POINTS][2];
    int   n = parse_pairs(s, pt, SCALE_MAX_POINTS);
    if (n < 0) {
        return "Sensor calibration table is not valid (at most 20 points)";
    }
    t->count = n;
    for (int i = 0; i < n; i++) {
        t->pt[i].ma = pt[i][0];
        t->pt[i].value = pt[i][1];
    }
    return NULL;
}

static const char *parse_cal(const char *s, cal_table_t *t)
{
    float pt[CAL_MAX_POINTS][2];
    int   n = parse_pairs(s, pt, CAL_MAX_POINTS);
    if (n < 0) {
        return "Converter calibration table is not valid (at most 10 points)";
    }
    t->count = n;
    for (int i = 0; i < n; i++) {
        t->pt[i].ma = pt[i][0];
        t->pt[i].v = pt[i][1];
    }
    return NULL;
}

static void config_to_json(const app_config_t *c, strbuf_t *sb)
{
    sb_printf(sb, "{");
    for (size_t i = 0; i < COUNT_OF(FIELDS); i++) {
        const field_t *f = &FIELDS[i];
        const void    *p = (const uint8_t *)c + f->offset;
        sb_printf(sb, "%s\"%s\":", i ? "," : "", f->key);
        switch (f->type) {
        case F_STR:    sb_json_str(sb, p); break;
        case F_DOUBLE: sb_printf(sb, "%.6f", *(const double *)p); break;
        case F_U8:     sb_printf(sb, "%u", *(const uint8_t *)p); break;
        case F_U32:    sb_printf(sb, "%" PRIu32, *(const uint32_t *)p); break;
        case F_SCALE:  scale_to_json(p, sb); break;
        case F_CAL:    cal_to_json(p, sb); break;
        }
    }
    sb_printf(sb, "}");
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') {
        s++;
    }
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
    return s;
}

/* Applies every field present in the urlencoded form. Returns an error message or NULL. */
static const char *form_to_config(const char *form, app_config_t *c, char *err, size_t err_len)
{
    static char raw[1024];   /* a 20-point table, urlencoded */
    for (size_t i = 0; i < COUNT_OF(FIELDS); i++) {
        const field_t *f = &FIELDS[i];
        esp_err_t r = httpd_query_key_value(form, f->key, raw, sizeof(raw));
        if (r == ESP_ERR_NOT_FOUND) {
            continue;
        }
        if (r != ESP_OK) {
            snprintf(err, err_len, "Value of %s is too long", f->key);
            return err;
        }
        url_decode(raw);
        char *val = trim(raw);
        void *p = (uint8_t *)c + f->offset;

        if (f->type == F_STR) {
            if (strlen(val) >= f->size) {
                snprintf(err, err_len, "%s is too long (max %u characters)", f->key, f->size - 1);
                return err;
            }
            strlcpy(p, val, f->size);
            continue;
        }
        if (f->type == F_SCALE || f->type == F_CAL) {
            const char *table_err = f->type == F_SCALE ? parse_scale(val, p) : parse_cal(val, p);
            if (table_err) {
                return table_err;
            }
            continue;
        }

        char  *end;
        double num = strtod(val, &end);
        if (end == val || *end != '\0') {
            snprintf(err, err_len, "%s must be a number", f->key);
            return err;
        }
        switch (f->type) {
        case F_DOUBLE: *(double *)p = num; break;
        case F_U8:     *(uint8_t *)p = (num < 0 || num > 255) ? 255 : (uint8_t)num; break;
        case F_U32:    *(uint32_t *)p = (num < 0 || num > 4e9) ? 0 : (uint32_t)num; break;
        default: break;
        }
    }
    return NULL;
}

/* ---------------- HTTP handlers ---------------- */

static esp_err_t send_json(httpd_req_t *req, const char *json)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, json);
}

static esp_err_t send_result(httpd_req_t *req, bool ok, const char *msg)
{
    char     buf[192];
    strbuf_t sb;
    sb_init(&sb, buf, sizeof(buf));
    sb_printf(&sb, "{\"ok\":%s,\"msg\":", ok ? "true" : "false");
    sb_json_str(&sb, msg);
    sb_printf(&sb, "}");
    return send_json(req, buf);
}

static esp_err_t root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    /* EMBED_TXTFILES appends a NUL terminator that must not be sent. */
    return httpd_resp_send(req, index_html_start, index_html_end - index_html_start - 1);
}

static esp_err_t config_get(httpd_req_t *req)
{
    static app_config_t cfg;   /* httpd runs handlers one at a time */
    static char         buf[3072];
    strbuf_t sb;

    app_config_get(&cfg);
    sb_init(&sb, buf, sizeof(buf));
    config_to_json(&cfg, &sb);
    return send_json(req, buf);
}

static esp_err_t config_post(httpd_req_t *req)
{
    static app_config_t old, cfg;
    char        errbuf[160];
    const char *err = NULL;

    size_t len = req->content_len;
    if (len == 0 || len >= FORM_MAX) {
        return send_result(req, false, "Invalid request size");
    }
    char *form = malloc(len + 1);
    if (!form) {
        return send_result(req, false, "Out of memory");
    }
    size_t got = 0;
    while (got < len) {
        int n = httpd_req_recv(req, form + got, len - got);
        if (n == HTTPD_SOCK_ERR_TIMEOUT) {
            continue;
        }
        if (n <= 0) {
            free(form);
            return ESP_FAIL;
        }
        got += n;
    }
    form[len] = '\0';

    app_config_get(&old);
    cfg = old;
    err = form_to_config(form, &cfg, errbuf, sizeof(errbuf));
    free(form);
    if (!err) {
        err = app_config_validate(&cfg, errbuf, sizeof(errbuf));
    }
    if (!err && app_config_save(&cfg) != ESP_OK) {
        err = "Could not save settings to flash";
    }

    if (err) {
        return send_result(req, false, err);
    }

    bool apn_changed = strcmp(old.apn, cfg.apn) || strcmp(old.apn_user, cfg.apn_user) ||
                       strcmp(old.apn_pass, cfg.apn_pass);
    if (apn_changed) {
        telemetry_reconnect();
    }
    ESP_LOGI(TAG, "Settings saved");
    return send_result(req, true, "Settings saved");
}

static esp_err_t status_get(httpd_req_t *req)
{
    static app_config_t cfg;
    static char         buf[1280];
    m95_info_t          m;
    telemetry_status_t  t;
    app_config_get(&cfg);
    m95_get_info(&m);
    telemetry_get_status(&t);

    int64_t  now = now_ms();
    strbuf_t sb;
    sb_init(&sb, buf, sizeof(buf));

    sb_printf(&sb, "{\"sensors\":[");
    for (int i = 0; i < SENSOR_COUNT; i++) {
        const sensor_config_t *s = &cfg.sensor[i];
        sensor_reading_t       r;
        sensor_get(i, &r);
        sb_printf(&sb, "%s{\"name\":", i ? "," : "");
        sb_json_str(&sb, s->name);
        sb_printf(&sb, ",\"unit\":");
        sb_json_str(&sb, s->unit);
        /* Share of the calibrated range; the table ends differ (validated), and value stays between them. */
        float lo = s->scale.pt[0].value, hi = s->scale.pt[s->scale.count - 1].value;
        sb_printf(&sb,
                  ",\"input\":\"%s\",\"valid\":%s,\"dec\":%u,\"value\":%.*f,\"pct\":%.1f,\"ma\":%.2f,\"v\":%.3f,"
                  "\"status\":\"%s\"}",
                  sensor_input_name(i), r.valid ? "true" : "false", s->decimals, s->decimals, r.value,
                  100.0f * (r.value - lo) / (hi - lo), r.current_ma, r.voltage_v, sensor_status_str(r.status));
    }
    sb_printf(&sb, "]");

    float celsius;
    if (temp_get(&celsius)) {
        sb_printf(&sb, ",\"temp\":%.1f", celsius);
    } else {
        sb_printf(&sb, ",\"temp\":null");
    }

    sb_printf(&sb, ",\"gsm\":{\"state\":");
    sb_json_str(&sb, m.state);
    sb_printf(&sb, ",\"online\":%s,\"csq\":%d,\"dbm\":%d,\"op\":", m.online ? "true" : "false", m.csq,
              m95_csq_to_dbm(m.csq));
    sb_json_str(&sb, m.operator_name);
    sb_printf(&sb, "}");

    long long ago  = t.last_attempt_ms ? (now - t.last_attempt_ms) / 1000 : -1;
    long long next = t.next_send_ms > now ? (t.next_send_ms - now) / 1000 : 0;
    sb_printf(&sb, ",\"upload\":{\"enabled\":%s,\"last\":", cfg.api_url[0] ? "true" : "false");
    sb_json_str(&sb, t.last_result);
    sb_printf(&sb, ",\"ago\":%lld,\"next\":%lld,\"ok\":%" PRIu32 ",\"fail\":%" PRIu32 "}", ago, next,
              t.ok_count, t.fail_count);

    sb_printf(&sb, ",\"uptime\":%lld}", (long long)(now / 1000));
    return send_json(req, buf);
}

static esp_err_t payload_get(httpd_req_t *req)
{
    static char buf[1024];
    telemetry_build_payload(buf, sizeof(buf));
    return send_json(req, buf);
}

static esp_err_t send_post(httpd_req_t *req)
{
    static app_config_t cfg;
    app_config_get(&cfg);
    if (!cfg.api_url[0]) {
        return send_result(req, false, "Set the API URL first");
    }
    telemetry_send_now();
    return send_result(req, true, "Upload started");
}

/* Anything unknown (OS connectivity checks, other hosts) goes to the portal page. */
static esp_err_t redirect_404(httpd_req_t *req, httpd_err_code_t err)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", s_portal_url);
    /* iOS only shows the portal when the redirect has a body. */
    return httpd_resp_sendstr(req, "Redirecting to setup page");
}

static void start_http_server(void)
{
    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.stack_size = 6144;
    hc.max_uri_handlers = 8;
    hc.lru_purge_enable = true;
    /* httpd needs 3 sockets of its own and the DNS server one more. */
    hc.max_open_sockets = CONFIG_LWIP_MAX_SOCKETS - 4 < 7 ? CONFIG_LWIP_MAX_SOCKETS - 4 : 7;

    httpd_handle_t server;
    ESP_ERROR_CHECK(httpd_start(&server, &hc));

    const httpd_uri_t uris[] = {
        { .uri = "/",            .method = HTTP_GET,  .handler = root_get    },
        { .uri = "/api/config",  .method = HTTP_GET,  .handler = config_get  },
        { .uri = "/api/config",  .method = HTTP_POST, .handler = config_post },
        { .uri = "/api/status",  .method = HTTP_GET,  .handler = status_get  },
        { .uri = "/api/payload", .method = HTTP_GET,  .handler = payload_get },
        { .uri = "/api/send",    .method = HTTP_POST, .handler = send_post   },
    };
    for (size_t i = 0; i < COUNT_OF(uris); i++) {
        httpd_register_uri_handler(server, &uris[i]);
    }
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, redirect_404);
}

/* ---------------- DNS: answer every A query with our own IP ---------------- */

static int dns_build_reply(uint8_t *buf, int len, int cap)
{
    /* Single-question standard query only. */
    if (len < 12 || (buf[2] & 0xF8) != 0 || buf[4] != 0 || buf[5] != 1) {
        return -1;
    }
    int p = 12;
    while (p < len && buf[p]) {
        if (buf[p] & 0xC0) {
            return -1;
        }
        p += buf[p] + 1;
    }
    if (p + 5 > len) {
        return -1;
    }
    uint16_t qtype = (uint16_t)(buf[p + 1] << 8 | buf[p + 2]);
    p += 5;                              /* root label + QTYPE + QCLASS; drop anything after (EDNS) */

    buf[2] = 0x84 | (buf[2] & 0x01);     /* response, authoritative, keep RD */
    buf[3] = 0x80;                       /* recursion available, no error */
    memset(buf + 6, 0, 6);               /* AN/NS/AR counts */

    if (qtype == 1 && p + 16 <= cap) {   /* A record; other types get an empty answer */
        static const uint8_t answer[] = { 0xC0, 0x0C, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4 };
        buf[7] = 1;
        memcpy(buf + p, answer, sizeof(answer));
        memcpy(buf + p + sizeof(answer), s_ap_ip, 4);
        p += sizeof(answer) + 4;
    }
    return p;
}

static void dns_task(void *arg)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (sock < 0 || bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "DNS server failed to start");
        if (sock >= 0) {
            close(sock);
        }
        vTaskDelete(NULL);
        return;
    }

    uint8_t buf[512];
    for (;;) {
        struct sockaddr_in from;
        socklen_t          from_len = sizeof(from);
        int n = recvfrom(sock, buf, sizeof(buf), 0, (struct sockaddr *)&from, &from_len);
        int reply = dns_build_reply(buf, n, sizeof(buf));
        if (reply > 0) {
            sendto(sock, buf, reply, 0, (struct sockaddr *)&from, from_len);
        }
    }
}

/* ---------------- Wi-Fi hotspot ---------------- */

static void start_hotspot(void)
{
    esp_netif_t *ap = esp_netif_create_default_wifi_ap();

    wifi_init_config_t wic = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wic));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    wifi_config_t wc = { 0 };
    strlcpy((char *)wc.ap.ssid, AP_SSID, sizeof(wc.ap.ssid));
    wc.ap.ssid_len = strlen((char *)wc.ap.ssid);
    strlcpy((char *)wc.ap.password, AP_PASS, sizeof(wc.ap.password));
    wc.ap.channel = AP_CHANNEL;
    wc.ap.max_connection = AP_MAX_CLIENTS;
    wc.ap.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wc));
    ESP_ERROR_CHECK(esp_wifi_start());

    esp_netif_ip_info_t ip;
    ESP_ERROR_CHECK(esp_netif_get_ip_info(ap, &ip));
    memcpy(s_ap_ip, &ip.ip.addr, 4);
    snprintf(s_portal_url, sizeof(s_portal_url), "http://" IPSTR "/", IP2STR(&ip.ip));

    /* DHCP option 114 lets Android 11+ / iOS 14+ open the page without probing. */
    esp_netif_dhcps_stop(ap);
    esp_netif_dhcps_option(ap, ESP_NETIF_OP_SET, ESP_NETIF_CAPTIVEPORTAL_URI, s_portal_url, strlen(s_portal_url));
    esp_netif_dhcps_start(ap);

    ESP_LOGI(TAG, "Hotspot \"%s\" (WPA2) - settings page at %s", AP_SSID, s_portal_url);
}

void portal_start(void)
{
    /* Captive-portal traffic produces lots of harmless request warnings. */
    esp_log_level_set("httpd_uri", ESP_LOG_ERROR);
    esp_log_level_set("httpd_txrx", ESP_LOG_ERROR);
    esp_log_level_set("httpd_parse", ESP_LOG_ERROR);

    start_hotspot();
    start_http_server();
    xTaskCreate(dns_task, "dns", 3072, NULL, 5, NULL);
}

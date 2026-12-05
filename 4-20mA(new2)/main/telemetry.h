#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    char     last_result[48];   /* "HTTP 200", "Cannot connect ...", "" = nothing sent yet */
    int64_t  last_attempt_ms;   /* 0 = never */
    int64_t  next_send_ms;
    uint32_t ok_count;
    uint32_t fail_count;
    bool     sending;           /* an upload (with its retries) is in progress */
    bool     last_ok;           /* the last finished upload got a 2xx answer */
} telemetry_status_t;

/* Starts the task that keeps the M95 online and uploads readings. */
void telemetry_start(void);

/* Upload as soon as possible (web page "Send now"). */
void telemetry_send_now(void);

/* Re-open GPRS, e.g. after the APN changed. */
void telemetry_reconnect(void);

void telemetry_get_status(telemetry_status_t *out);

/* Builds the JSON body that is POSTed to the API. Returns its length. */
size_t telemetry_build_payload(char *buf, size_t cap);

#pragma once

#include <stdbool.h>
#include <stddef.h>

/* Quectel M95 GSM/GPRS driver (UART AT commands, plain HTTP over TCP).
 * All functions except m95_get_info() must be called from one task. */

typedef struct {
    const char *state;             /* human-readable modem state */
    bool        online;            /* GPRS context active */
    int         csq;               /* 0-31, 99 = unknown */
    char        operator_name[24];
} m95_info_t;

void m95_init(void);

/* Powers the modem on if needed, waits for SIM + network and opens GPRS. Blocking. */
bool m95_connect(const char *apn, const char *user, const char *pass);

/* Updates signal/operator. Returns false if network registration is lost. */
bool m95_refresh(void);

/* Switches the modem off so the next m95_connect() starts from a cold boot. */
void m95_power_cycle(void);

/* Sends `method` ("PUT", "GET", ...) with an optional JSON body to an http:// URL, with
 * the X-Parse-Application-Id header when `app_id` is set. Returns the HTTP status code,
 * or -1. The response body goes to `resp`, a short result text ("HTTP 200",
 * "Cannot connect ...") to `msg`. The server's Date header also sets the system clock. */
int m95_http_request(const char *method, const char *url, const char *app_id, const char *body,
                     char *resp, size_t resp_len, char *msg, size_t msg_len);

/* Thread-safe snapshot of the modem state for the status page. */
void m95_get_info(m95_info_t *out);

int m95_csq_to_dbm(int csq);

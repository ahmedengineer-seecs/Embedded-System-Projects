#!/usr/bin/env python3
"""Send dummy tank telemetry to the server, the same way the firmware does.

Mirrors telemetry.c / m95.c: a JSON body with tank_volume, tank_pressure, temp, ping_time and
electricityStatus (plus tank_object_ID when given), sent with Content-Type: application/json and
an X-Parse-Application-Id header. The device only ever PUTs to the existing tank object.

Examples:
    python send_test_data.py --url http://myserver:1337 --url-api /parse/classes/Tank/abc123 --app-id MYAPP
    python send_test_data.py --url http://myserver:1337 --url-api /parse/classes/Tank/abc123 --method GET
    python send_test_data.py --url http://myserver:1337 --url-api /parse/classes/Tank/abc123 --volume 1520.5 --repeat 5 --interval 10

Only the Python standard library is used.
"""

import argparse
import json
import random
import sys
import time
import urllib.error
import urllib.request

# Defaults: edit these, or override them on the command line.
DEFAULT_URL = "http://157.173.219.76:1338"
DEFAULT_URL_API = "/parse/classes/tank/1invtaD47M"
DEFAULT_APP_ID = "mcl2AppId"


def build_payload(args):
    """Dummy body with the same fields and formatting as telemetry_build_payload()."""
    volume = args.volume if args.volume is not None else random.uniform(0, 5000)
    pressure = args.pressure if args.pressure is not None else random.uniform(0, 10)
    temp = args.temp if args.temp is not None else random.uniform(20, 35)

    body = {}
    if args.object_id:
        body["tank_object_ID"] = args.object_id
    body["tank_volume"] = round(volume, args.decimals)
    body["tank_pressure"] = round(pressure, args.decimals)
    if not args.no_temp:
        body["temp"] = round(temp, 1)
    body["ping_time"] = int(time.time() * 1000)   # Unix time in ms (UTC), like JS Date.now()
    body["electricityStatus"] = True
    return body


def send(method, full_url, app_id, body, timeout):
    data = None
    if body is not None:
        # Compact separators, like the firmware's hand-built JSON.
        data = json.dumps(body, separators=(",", ":")).encode("utf-8")

    req = urllib.request.Request(full_url, data=data, method=method)
    req.add_header("Content-Type", "application/json")
    if app_id:
        req.add_header("X-Parse-Application-Id", app_id)

    print(f"\n>>> {method} {full_url}")
    for k, v in req.header_items():
        print(f"    {k}: {v}")
    if data:
        print(f"    Body: {data.decode()}")

    start = time.monotonic()
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            status, reason, text = resp.status, resp.reason, resp.read().decode("utf-8", "replace")
            date = resp.headers.get("Date")
    except urllib.error.HTTPError as e:
        status, reason, text = e.code, e.reason, e.read().decode("utf-8", "replace")
        date = e.headers.get("Date") if e.headers else None
    except (urllib.error.URLError, OSError) as e:
        print(f"<<< No response from server: {e}")
        return -1
    except ValueError as e:   # malformed URL
        print(f"<<< Invalid URL: {e}")
        return -1
    elapsed = (time.monotonic() - start) * 1000

    print(f"<<< HTTP {status} {reason} ({elapsed:.0f} ms)")
    if date:
        print(f"    Date: {date}")   # the firmware sets its clock from this header
    try:
        print("    " + json.dumps(json.loads(text), indent=2).replace("\n", "\n    "))
    except ValueError:
        print(f"    {text}")
    return status


def main():
    p = argparse.ArgumentParser(description="Send dummy tank telemetry to the server API.")
    p.add_argument("--url", default=DEFAULT_URL, help=f"server base URL (default: {DEFAULT_URL})")
    p.add_argument("--url-api", default=DEFAULT_URL_API, help=f"API path appended to --url (default: {DEFAULT_URL_API})")
    p.add_argument("--app-id", default=DEFAULT_APP_ID, help="value for the X-Parse-Application-Id header (the API key on the device page)")
    p.add_argument("--method", default="PUT", choices=["PUT", "POST", "GET"], help="HTTP method (default: PUT, as the device)")
    p.add_argument("--object-id", default="", help="include tank_object_ID in the body")
    p.add_argument("--volume", type=float, help="tank_volume value (default: random)")
    p.add_argument("--pressure", type=float, help="tank_pressure value (default: random)")
    p.add_argument("--temp", type=float, help="temp value in degC (default: random)")
    p.add_argument("--no-temp", action="store_true", help="leave temp out, as when the DS18B20 is not answering")
    p.add_argument("--decimals", type=int, default=2, help="decimals for volume and pressure (default: 2)")
    p.add_argument("--repeat", type=int, default=1, help="number of requests to send (default: 1)")
    p.add_argument("--interval", type=float, default=5, help="seconds between repeated requests (default: 5)")
    p.add_argument("--timeout", type=float, default=30, help="request timeout in seconds (default: 30)")
    args = p.parse_args()

    full_url = args.url.rstrip("/") + "/" + args.url_api.lstrip("/")
    ok = 0
    for i in range(args.repeat):
        if i:
            time.sleep(args.interval)
        body = None if args.method == "GET" else build_payload(args)
        status = send(args.method, full_url, args.app_id, body, args.timeout)
        ok += 200 <= status < 300

    print(f"\n{ok}/{args.repeat} requests succeeded")
    return 0 if ok == args.repeat else 1


if __name__ == "__main__":
    sys.exit(main())

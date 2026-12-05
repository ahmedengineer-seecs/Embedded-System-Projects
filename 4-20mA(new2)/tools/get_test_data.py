#!/usr/bin/env python3
"""Read the tank object back from the server, the same way the firmware does before its first upload.

Sends a GET with Content-Type: application/json and an X-Parse-Application-Id header, prints the
response, and summarises the telemetry fields the device writes (with ping_time as a readable date).
The URL, API path and app ID defaults are shared with send_test_data.py.

Examples:
    python get_test_data.py
    python get_test_data.py --url http://myserver:1337 --url-api /parse/classes/Tank/abc123 --app-id MYAPP
    python get_test_data.py --keys tank_volume,tank_pressure,temp,ping_time
    python get_test_data.py --repeat 10 --interval 30      # watch the device's uploads arrive

Only the Python standard library is used.
"""

import argparse
import json
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from datetime import datetime, timezone

from send_test_data import DEFAULT_APP_ID, DEFAULT_URL, DEFAULT_URL_API

TELEMETRY_FIELDS = ("tank_object_ID", "tank_volume", "tank_pressure", "temp", "ping_time", "electricityStatus")


def get(full_url, app_id, timeout):
    """GET the URL; returns (status, parsed JSON or raw text). status is -1 when the server did not answer."""
    req = urllib.request.Request(full_url, method="GET")
    req.add_header("Content-Type", "application/json")
    if app_id:
        req.add_header("X-Parse-Application-Id", app_id)

    print(f"\n>>> GET {full_url}")
    for k, v in req.header_items():
        print(f"    {k}: {v}")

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
        return -1, None
    except ValueError as e:   # malformed URL
        print(f"<<< Invalid URL: {e}")
        return -1, None
    elapsed = (time.monotonic() - start) * 1000

    print(f"<<< HTTP {status} {reason} ({elapsed:.0f} ms)")
    if date:
        print(f"    Date: {date}")   # the firmware sets its clock from this header
    try:
        data = json.loads(text)
        print("    " + json.dumps(data, indent=2).replace("\n", "\n    "))
    except ValueError:
        data = text
        print(f"    {text}")
    return status, data


def print_summary(data):
    """The fields the device sends, with ping_time as a UTC date and its age."""
    if not isinstance(data, dict):
        return
    print("\n    Telemetry:")
    for field in TELEMETRY_FIELDS:
        value = data.get(field, "(not set)")
        if field == "ping_time" and isinstance(value, (int, float)):
            when = datetime.fromtimestamp(value / 1000, tz=timezone.utc)
            age = time.time() - value / 1000
            value = f"{value}  ({when:%Y-%m-%d %H:%M:%S} UTC, {age:.0f} s ago)"
        print(f"      {field:<18} {value}")
    if "updatedAt" in data:
        print(f"      {'updatedAt':<18} {data['updatedAt']}")


def main():
    p = argparse.ArgumentParser(description="Read the tank object from the server API.")
    p.add_argument("--url", default=DEFAULT_URL, help=f"server base URL (default: {DEFAULT_URL})")
    p.add_argument("--url-api", default=DEFAULT_URL_API, help=f"API path appended to --url (default: {DEFAULT_URL_API})")
    p.add_argument("--app-id", default=DEFAULT_APP_ID, help="value for the X-Parse-Application-Id header (the API key on the device page)")
    p.add_argument("--keys", default="", help="comma-separated fields to return, e.g. tank_volume,temp (Parse 'keys' parameter)")
    p.add_argument("--repeat", type=int, default=1, help="number of requests to send (default: 1)")
    p.add_argument("--interval", type=float, default=5, help="seconds between repeated requests (default: 5)")
    p.add_argument("--timeout", type=float, default=30, help="request timeout in seconds (default: 30)")
    args = p.parse_args()

    full_url = args.url.rstrip("/") + "/" + args.url_api.lstrip("/")
    if args.keys:
        sep = "&" if "?" in full_url else "?"
        full_url += sep + urllib.parse.urlencode({"keys": args.keys})

    ok = 0
    for i in range(args.repeat):
        if i:
            time.sleep(args.interval)
        status, data = get(full_url, args.app_id, args.timeout)
        if 200 <= status < 300:
            ok += 1
            print_summary(data)

    print(f"\n{ok}/{args.repeat} requests succeeded")
    return 0 if ok == args.repeat else 1


if __name__ == "__main__":
    sys.exit(main())

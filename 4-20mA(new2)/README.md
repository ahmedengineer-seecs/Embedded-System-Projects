# 4-20 mA Industrial Sensor GSM Telemetry Station (ESP32-S3 + Quectel M95)

Firmware for a remote monitoring node for industrial 4-20 mA sensors (tank level and pressure transmitters). It reads the 4-20 mA loops, converts them to engineering units and uploads them over GPRS, so sensors can be monitored at sites with no Wi-Fi or wired network.

Reads two 4-20 mA sensors, tank volume and tank pressure, each through its own HW-685 current-to-voltage converter, and uploads the values as JSON over GPRS.
The ESP32 runs its own Wi-Fi hotspot. When a phone joins it, the settings page opens by itself (captive portal).
From that page you set the sensor, the API and the GSM options.

## Wiring

| ESP32-S3 | Connects to |
|----------|-------------|
| GPIO 9 (SDA) / GPIO 10 (SCL) | ADS1115 I2C bus (address 0x48) |
| ADS1115 A1 | Sensor 1 (tank volume): HW-685 output (V+) |
| ADS1115 A0 | Sensor 2 (tank pressure): second HW-685 output (V+) |
| 3.3 V    | ADS1115 VDD (use 3.3 V so its I2C pull-ups are safe for the ESP32-S3) |
| GND      | ADS1115, both HW-685 converters and M95 (common ground) |
| GPIO 1   | DS18B20 data, 4.7k pull-up to 3.3 V |
| GPIO 40 / 41 / 42 | RGB status LED red / green / blue, each through a ~220-330 Ω resistor |
| GPIO 16 (RX) | M95 TX |
| GPIO 17 (TX) | M95 RX |
| GPIO 15  | M95 PWRKEY (through the board's transistor: HIGH = key pressed) |

The M95 needs its own supply that can deliver 2 A peaks (3.4-4.5 V). Do not power it from the ESP32's 3.3 V pin.

## Status LED

The first matching line wins, so the LED always shows the most important state.

| LED | Meaning |
|-----|---------|
| White | Starting: first sensor readings not taken yet |
| Blue, fast blink | Sending data to the server |
| Purple, slow blink | A sensor is in fault, under range or over range (check its loop wiring) |
| Yellow, slow blink | No GSM/GPRS connection (connecting, no SIM, no signal or wrong APN) |
| Red | The last upload failed (server unreachable or it refused the data) |
| Cyan | Uploads are off because no API URL is set |
| Green | Everything OK |

The colours are set in the `LOOK` table in [main/led.c](main/led.c). For a common-anode LED (common pin to 3.3 V) set `LED_ACTIVE_LOW` to 1 there.

## Requirements

- ESP-IDF v5.x (the project uses `idf.py`)
- ESP32-S3 board, ADS1115, 2x HW-685 current-to-voltage converters, DS18B20, Quectel M95 GSM module with its own 2 A supply

## Build and flash

```
idf.py set-target esp32s3
idf.py build flash monitor
```

## First-time setup

1. Power the board. It opens a Wi-Fi hotspot named `4-20mA-Setup`. The default password is set by `AP_PASS` in [main/portal.c](main/portal.c); change it before deploying stations.
2. Join it from your phone. The settings page opens by itself; if it doesn't, browse to `http://192.168.4.1`.
   If Android warns that the network has no internet, choose **Stay connected**.
3. Fill in both sensors and their calibrations, the API URL and the APN, then tap **Save settings**.

Settings are stored in flash and take effect right away.
The hotspot name and password are fixed in the firmware (`AP_SSID` and `AP_PASS` in [main/portal.c](main/portal.c)) and cannot be changed from the page.
Hold the **BOOT** button for 5 seconds to go back to factory settings.

Each sensor has its own section on the page (name, unit, decimals, sensor calibration and converter calibration),
headed with the GPIO it is read on. Its **Capture** buttons take that sensor's live reading.
Settings saved by older firmware are kept as sensor 1. Sensor 2 then starts as `Pressure`, 0-10 bar, with a
converter table of 4 mA = 0.4 V and 20 mA = 2.6 V, so capture its converter and sensor tables on site.

## How to calibrate a sensor

How to calibrate a 4-20 mA industrial sensor on the station. Each sensor needs two tables, and they must be done **in this order**:

1. **Converter calibration** (voltage → loop current): corrects the HW-685 converter.
2. **Sensor calibration** (loop current → value): turns the current into the unit you upload (Liter, bar, ...).

Do this once per sensor, per station. No two HW-685 boards are set exactly alike, so never copy one converter's table to another.

### What you need

- A phone or laptop to open the settings page
- A 4-20 mA loop calibrator (or an adjustable current source) for the converter step
- A multimeter that measures mA in the loop (to verify)
- The real tank or process, brought to known levels or pressures, for the sensor step

### 0. Open the settings page

1. Power the station and join the Wi-Fi hotspot `4-20mA-Setup`.
2. The settings page opens by itself. If not, browse to `http://192.168.4.1`.
3. Each sensor has its own section, headed with the pin it is read on. Its **Capture** buttons take that sensor's live reading.

### 1. Converter calibration (advanced)

Open **Converter calibration (advanced)** inside the sensor's section. The table holds up to 10 points; each is a loop current and the voltage the converter gives at that current (entry range 0-4.096 V).

**Set the pots first** (on the HW-685):

1. Apply 20 mA and turn the **SPAN** pot so the output is about **2.6 V**. Near 2.9 V the signal flattens (18 mA and 20 mA differ by only 0.06 V) and accuracy is lost.
2. Apply 4 mA and turn the **ZERO** pot so the output is about **0.3-0.5 V**. Then a broken wire (0 V) shows up as `fault` instead of the minimum value.

> Keep the converter output at or below the ADS1115 supply voltage. With VDD at 3.3 V, never let A0/A1 go above 3.3 V. Use a divider if your converter can output more.

**Then capture the points:**

1. For each row, set the calibrator to that current (for example 4, 6, 8, 10, 14, 18, 20 mA).
2. Wait for the reading to settle.
3. Tap **Capture** on that row.
4. Use at least **4 mA and 20 mA**. Extra points in between (8, 12, 16 mA) correct non-linearity.
5. Tap **Save settings**.

If you move either pot later, capture **every** point again.

### 2. Sensor calibration

This table turns loop current into the uploaded value, for example `4 mA = 0 Liter`, `8 mA = 30 Liter`.

Rules:
- 5 to 20 points.
- The value must keep rising (or keep falling) as the current rises.
- Between points the firmware draws a straight line, so a tank that is not a straight cylinder still reads correctly.
- Below the first point or above the last, that point's value is used.

Steps:

1. Bring the tank (or process) to a known level or pressure.
2. Tap **Capture** to take the live current.
3. Type the real value for that point (for example 30 Liter).
4. Repeat at several levels spread across the full range (empty, quarter, half, three-quarter, full).
5. Tap **Save settings**.

### 3. Verify

1. Open the status page and check that the sensor status is `ok`.
2. Compare `ma` on the page with a multimeter in the loop. If they agree but the value is wrong, fix the **sensor** table. If they disagree, fix the **converter** table or wiring.
3. Check the value at a known level. Use **Preview data** to see exactly what will be uploaded.
4. The status LED should turn solid green (see the [Status Indication Guide](docs/Status_Indication_Guide.pdf)).

### Troubleshooting

| Status | Loop current | Likely cause | Check |
|--------|--------------|--------------|-------|
| `ok` | 3.9 to 20.5 mA | Normal | None |
| `under_range` | 3.6 to 3.9 mA | Transmitter below its zero, or calibration offset | Transmitter zero, then the tables |
| `over_range` | Above 20.5 mA or ADC saturated | Transmitter above full scale, a short, or converter output too high | Transmitter span, wiring, HW-685 output voltage |
| `fault` | Below 3.6 mA | Broken loop, loop supply off, failed transmitter | Loop supply, terminals, cable continuity |

A purple blinking LED means one of these statuses on either sensor.

### Factory reset

Hold the **BOOT** button for 5 seconds to restore factory settings, then calibrate again.

## Upload format

`HTTP PUT` to the tank object URL with `Content-Type: application/json`, and `X-Parse-Application-Id: <id>` if one is set:

```json
{
  "tank_object_ID": "1213243rw4r23",
  "tank_volume": 42.50,
  "tank_pressure": 3.20,
  "temp": 24.5,
  "ping_time": 1791561600000,
  "electricityStatus": true
}
```

`tank_object_ID` is the **Tank object ID** from the Station section of the page; it is left out until one is entered.
The **Device name** set there (for example `FIC Faisalabad`) is shown at the top of the page and in the log, and is never uploaded.
`tank_volume` is sensor 1 and `tank_pressure` is sensor 2, each with the decimals set for that sensor.
`temp` is left out while the DS18B20 is not answering, and `ping_time` while the clock is not set yet.
To match a different API, edit `telemetry_build_payload()` in [main/telemetry.c](main/telemetry.c).
The **Preview data** button on the page shows exactly what will be sent.

Only `http://` URLs work, because the M95 cannot make HTTPS requests in this firmware.

## Code layout

| File | Purpose |
|------|---------|
| `main/main.c` | Startup and the BOOT-button factory reset |
| `main/app_config.c` | Settings struct, defaults, validation, NVS storage |
| `main/sensor.c` | ADS1115 sampling, filtering, mA and engineering-unit conversion |
| `main/m95.c` | Quectel M95 AT driver: power, SIM, network, GPRS, HTTP POST over TCP |
| `main/telemetry.c` | Upload scheduling, retry and recovery, JSON payload |
| `main/led.c` | RGB status LED colours |
| `main/portal.c` | Wi-Fi hotspot, catch-all DNS, web server and JSON API for the page |
| `main/web/index.html` | The settings page, embedded in the firmware |

## Documentation

- [Calibration Guide](docs/Calibration_Guide.md): standalone copy of the calibration section above
- [Status Indication Guide](docs/Status_Indication_Guide.pdf): LED colours, faults and what to check

## License

Released under the [MIT License](LICENSE).

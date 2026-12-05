# Calibration Guide

How to calibrate a 4-20 mA industrial sensor on the station. Each sensor needs two tables, and they must be done **in this order**:

1. **Converter calibration** (voltage → loop current): corrects the HW-685 converter.
2. **Sensor calibration** (loop current → value): turns the current into the unit you upload (Liter, bar, ...).

Do this once per sensor, per station. No two HW-685 boards are set exactly alike, so never copy one converter's table to another.

## What you need

- A phone or laptop to open the settings page
- A 4-20 mA loop calibrator (or an adjustable current source) for the converter step
- A multimeter that measures mA in the loop (to verify)
- The real tank or process, brought to known levels or pressures, for the sensor step

## 0. Open the settings page

1. Power the station and join the Wi-Fi hotspot `4-20mA-Setup`.
2. The settings page opens by itself. If not, browse to `http://192.168.4.1`.
3. Each sensor has its own section, headed with the pin it is read on. Its **Capture** buttons take that sensor's live reading.

## 1. Converter calibration (advanced)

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

## 2. Sensor calibration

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

## 3. Verify

1. Open the status page and check that the sensor status is `ok`.
2. Compare `ma` on the page with a multimeter in the loop. If they agree but the value is wrong, fix the **sensor** table. If they disagree, fix the **converter** table or wiring.
3. Check the value at a known level. Use **Preview data** to see exactly what will be uploaded.
4. The status LED should turn solid green (see the [Status Indication Guide](Status_Indication_Guide.pdf)).

## Troubleshooting

| Status | Loop current | Likely cause | Check |
|--------|--------------|--------------|-------|
| `ok` | 3.9 to 20.5 mA | Normal | None |
| `under_range` | 3.6 to 3.9 mA | Transmitter below its zero, or calibration offset | Transmitter zero, then the tables |
| `over_range` | Above 20.5 mA or ADC saturated | Transmitter above full scale, a short, or converter output too high | Transmitter span, wiring, HW-685 output voltage |
| `fault` | Below 3.6 mA | Broken loop, loop supply off, failed transmitter | Loop supply, terminals, cable continuity |

A purple blinking LED means one of these statuses on either sensor.

## Factory reset

Hold the **BOOT** button for 5 seconds to restore factory settings, then calibrate again.

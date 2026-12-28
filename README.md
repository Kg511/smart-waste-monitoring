# ♽ GreenWay Smart Bin

ESP32-based IoT waste monitoring system with Supabase and dashboard.

An IoT smart waste bin that measures its fill level and weight, shows live status on an OLED display, reads its GPS location, and streams all readings to a cloud database every 5 seconds. A companion web app lets citizens find the nearest available bin and view statistics.

<p align="center">
  <img src="assets/smart-bin.jpg" alt="GreenWay Smart Bin prototype" width="500">
</p>

**Live app:** https://lisbon-route-smart.lovable.app

---

## Contents

How It Works - Hardware Required - Wiring - 3D-Printed Enclosure - Database Setup (Supabase) - Firmware Setup - Calibrating the Load Cell - The Web App - Troubleshooting - Repository Structure - Credits

---

## How It Works

```mermaid
flowchart LR
  A["HC-SR04<br/>Ultrasonic sensor"] --> D["ESP32-C3<br/>Super Mini"]
  B["HX711 +<br/>Load cell"] --> D
  C["GPS module"] --> D
  D --> E["SSD1306<br/>OLED display"]
  D -- "WiFi / HTTPS" --> F["Supabase<br/>PostgreSQL"]
  F --> G["GreenWay Web App<br/>(Lovable)"]
```

1. The **ultrasonic sensor** measures the distance from the top of the bin to the waste surface.
2. The **load cell** (via the HX711 amplifier) measures the weight of the contents.
3. The ESP32 combines both into a **fullness percentage**: weight fullness and distance fullness are each capped at 0-100%, and the final value is their average.
4. The **OLED** shows the live fullness percentage and a progress bar.
5. Every 5 seconds, the ESP32 sends a reading (bin ID, GPS coordinates, weight, distance, fullness) to a **Supabase** table via HTTPS.
6. The **web app** reads from the same database and displays bin status on a map.

---

## Hardware Required

| Component | Notes |
| --- | --- |
| ESP32-C3 Super Mini | Any ESP32-C3 / ESP32 dev board works, but pin numbers in the firmware are set up for the C3 Super Mini |
| HC-SR04 ultrasonic sensor | Measures fill distance |
| HX711 amplifier + load cell (e.g. 500 g-5 kg) | Measures weight |
| SSD1306 OLED 128x32 (I2C) | Address `0x3C` |
| GPS module (NEO-6M or Grove GPS) | UART, 9600 baud |
| 5V power supply or USB power bank | Powers the ESP32 and sensors |
| Breadboard / perfboard + jumper wires | |
| 2 resistors (1 kΩ + 2 kΩ) | For the Echo pin voltage divider (see wiring) |

---

## Wiring

> **Important:** the ESP32-C3 is a **3.3 V** board. The HC-SR04 runs at 5 V and its Echo pin outputs 5 V, so use a voltage divider (1 kΩ + 2 kΩ) on Echo to avoid damaging the GPIO.

### HC-SR04 (ultrasonic)

| HC-SR04 | ESP32-C3 |
| --- | --- |
| VCC | 5V |
| GND | GND |
| TRIG | GPIO 6 |
| ECHO | GPIO 7 *(through a 1 kΩ / 2 kΩ voltage divider)* |

### HX711 + load cell

| Load cell wire | HX711 |
| --- | --- |
| Red (E+) | E+ |
| Black (E-) | E- |
| White (A-) | A- |
| Green (A+) | A+ |

| HX711 | ESP32-C3 |
| --- | --- |
| VCC | 3.3V |
| GND | GND |
| DT (DOUT) | GPIO 4 |
| SCK | GPIO 5 |

### SSD1306 OLED (I2C)

| OLED | ESP32-C3 |
| --- | --- |
| VCC | 3.3V |
| GND | GND |
| SDA | GPIO 8 |
| SCL | GPIO 9 |

### GPS module (UART1, 9600 baud)

| GPS | ESP32-C3 |
| --- | --- |
| VCC | 3.3V (check your module: some need 5V) |
| GND | GND |
| TX | GPIO 20 (ESP32 RX) |
| RX | GPIO 21 (ESP32 TX) |

---

## 3D-Printed Enclosure

The bin body and lid are 3D-printable. The STL files are in the [`stl/`](stl/) folder and the 3MF files (with slicer-ready print settings) in the [`3mf/`](3mf/) folder:

| File | Part |
| --- | --- |
| `stl/bin_body.stl` | Main bin body (mount the load cell under the base) |
| `stl/bin_lid.stl` | Lid, with cut-outs for the ultrasonic sensor and OLED |
| `3mf/bin_body.3mf` | Same parts as 3MF projects with suggested print settings |
| `3mf/bin_lid.3mf` | |

Suggested print settings:

- Material: PLA or PETG
- Layer height: 0.2 mm
- Infill: 15-20%
- Supports: only for the lid cut-outs, if needed

Assembly tips:

- Mount the **ultrasonic sensor facing down** from the underside of the lid, so it measures the distance to the waste surface.
- Mount the **load cell** between the bin base and a fixed frame, so the weight of the contents passes through it.
- Keep the ESP32 and wiring accessible through the lid or a side hatch.

>  **Note:** the lid's ultrasonic sensor mount  was designed for the exact HC-SR04 unit used in this build. Sensor dimensions vary slightly between manufacturers and clones, so you may need to adjust the cut-out in the STL/3MF file to fit your particular sensor. Measure your sensor and tweak the model in your CAD tool of choice (e.g. Tinkercad, Fusion 360, FreeCAD) before printing.

## Database Setup (Supabase)

1. Create a free project at [supabase.com](https://supabase.com).
2. Open **SQL Editor** and run:

```sql
create table if not exists bins (
  id         text primary key,
  name       text,
  latitude   double precision,
  longitude  double precision,
  created_at timestamptz default now()
);

create table if not exists measurements (
  id          bigint generated always as identity primary key,
  bin_id      text references bins(id),
  latitude    double precision,
  longitude   double precision,
  weight_g    real,
  distance_cm real,
  fullness    real,
  created_at  timestamptz default now()
);

alter table measurements enable row level security;

create policy "allow_anon_insert"
  on measurements for insert
  to anon
  with check (true);
```

3. Insert your bin:

```sql
insert into bins (id, name, latitude, longitude)
values ('bin-001', 'Bin 1', 38.7169, -9.1399);
```

4. In **Project Settings -> API**, copy your **Project URL** and your **anon (public) key**. You will paste them into the firmware.

> ! Never use the `service_role` key in firmware. The anon key is safe to expose only if Row Level Security is enabled, as in the SQL above.

---

##  Firmware Setup

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. Install ESP32 board support: **File -> Preferences -> Additional Board URLs** -> add `https://raw.githubusercontent.com/espressif/arduino-esp32/gh-pages/package_esp32_index.json`, then install **esp32** in **Boards Manager**. Select the **ESP32C3 Dev Module** board.
3. Install these libraries via **Library Manager**:
   - `ArduinoJson` (Benoit Blanchon)
   - `Adafruit GFX` + `Adafruit SSD1306`
   - `HX711` (bogde)
4. Open [`firmware/smart_bin.ino`](firmware/smart_bin.ino) and fill in the values at the top:

| Constant | Your value |
| --- | --- |
| `WIFI_SSID` | Your 2.4 GHz WiFi name (ESP32 does not support 5 GHz) |
| `WIFI_PASS` | Your WiFi password |
| `SUPABASE_URL` | `https://<project-ref>.supabase.co/rest/v1/measurements` |
| `SUPABASE_KEY` | Your Supabase **anon** key |
| `BIN_ID` | The bin ID you inserted in the `bins` table (e.g. `bin-001`) |

5. Adjust the sensor configuration to your bin's dimensions:

```cpp
float calibration_factor = -100; // see calibration section
float max_distance = 15.0;        // cm, sensor to empty-bin bottom
float min_distance = 1.5;         // cm, sensor to full-bin surface
float max_weight   = 500.0;       // grams, your load cell range
```

6. Connect the ESP32 over USB, select the correct port, and click **Upload**.
7. Open the Serial Monitor at **115200 baud**. You should see sensor readings and `Supabase response: 201` every 5 seconds, meaning rows are landing in your database.

---

##  Calibrating the Load Cell

The `calibration_factor` converts raw HX711 readings into grams. To calibrate for your load cell:

1. Temporarily add this to `loop()` and upload:

```cpp
scale.set_scale();
scale.tare();
Serial.println(scale.get_units(10)); // raw reading
```

2. Place an object of **known weight** (e.g. a 100 g weight) on the load cell and note the raw reading.
3. Compute the factor:

```
calibration_factor = raw_reading / known_weight_in_grams
```

4. Enter the value in `calibration_factor` (keep the sign that makes readings positive, in this project it is negative) and remove the test code.

---

## The Web App

The citizen-facing web app is built with [Lovable](https://lovable.app) and reads directly from the same Supabase tables:

**https://lisbon-route-smart.lovable.app**

Features:

- Interactive map showing all bins and their live fullness
- Route suggestions to the nearest bin that is not full
- Personal statistics and recycling history

To connect your own copy of the app to your database, duplicate the project in Lovable and set your Supabase URL and anon key in the app's environment settings.

---

## Troubleshooting

| Symptom | Fix |
| --- | --- |
| `HX711 not found` in Serial Monitor | Check DT/SCK wiring and that the load cell is wired to E+/E-/A+/A+ correctly |
| Distance always `15.0` (max) | Echo signal missing: check the voltage divider on Echo, and that 5V goes to VCC |
| OLED shows nothing | Confirm I2C address is `0x3C` and SDA/SCL are on GPIO 8/9 |
| `GPS: No fix` | GPS needs a clear view of the sky; first fix can take a few minutes. Until then, fallback coordinates are sent |
| HTTP response `401`/`403` | Wrong anon key, or the RLS insert policy from the SQL above is missing |
| HTTP response `404` | `SUPABASE_URL` is wrong; it must end with `/rest/v1/measurements` |
| WiFi never connects | The ESP32 only supports 2.4 GHz networks |

---

## Repository Structure

```
smart-waste-monitoring/
├── firmware/
│   └── smart_bin.ino        # ESP32 firmware
├── stl/
│   ├── bin_body.stl         # 3D-printable bin body
│   └── bin_lid.stl          # 3D-printable lid
├── 3mf/
│   ├── bin_body.3mf         # Slicer-ready project (kept print settings)
│   └── bin_lid.3mf
└── README.md
```

---


# Spesifikasi Sistem IoT Smart Humidifier (Auramist)

> **Versi:** 2.1 — 3 Desember 2026
> **Board:** ESP32-C6 + BME680 + LCD ST7789 240×240

Dokumen ini merangkum arsitektur perangkat keras, pemetaan pin GPIO, protokol komunikasi, arsitektur **FreeRTOS (Single-Core RISC-V)**, struktur data Firebase, alur koneksi WiFi (Captive Portal), serta logika kendali sistem otomasi humidifier **Auramist**.

---

## 1. Spesifikasi Perangkat Keras (Hardware)

* **Mikrokontroler:** ESP32-C6 (WiFi 6, Single-Core 32-bit RISC-V @ 160 MHz, FreeRTOS, NVS Flash)
* **Sensor Lingkungan:** BME680 (Suhu, Kelembapan Relatif, Tekanan Udara Barometrik, *Gas Resistance* / VOC) — I2C `100 kHz`, alamat `0x77`
* **Tampilan Lokal:** LCD TFT ST7789 1,3" (Hardware SPI `20 MHz`, 240×240 piksel, tanpa pin CS / `SPI_MODE3`)
* **Aktuator Utama:** Modul Relay 1-Channel yang dirangkai paralel dengan tombol fisik humidifier (*button emulation*)
  * Idle: `HIGH`
  * "Menekan tombol": tarik `LOW` selama **100 ms**, lalu kembali `HIGH`
  * Tidak menahan relay aktif; setiap pulse membalik state humidifier
* **Indikator & Peringatan:**
  * 1× LED Kuning (status koneksi WiFi)
  * 1× Buzzer Aktif ***Active-Low*** & *Normally OFF* (umpan balik tombol, notifikasi ON/OFF, alarm kualitas udara)
* **Antarmuka Input:** 3× modul tombol 3-pin (`VCC`/`GND`/`OUT`) — `MODE`, `DOWN`, `UP` — **Active-High** (`INPUT_PULLDOWN`, idle `LOW`, ditekan `HIGH`)
* **Manajemen Tangki Air:** Pengecekan visual manual oleh pengguna

---

## 2. Pemetaan Pin GPIO & Protokol Komunikasi ESP32-C6

| Komponen | Pin Komponen | Pin ESP32-C6 | Mode / Keterangan |
| :--- | :--- | :--- | :--- |
| **LCD ST7789 (SPI `20 MHz`)** | `SCK` | `GPIO 2` | SPI Clock (`20 MHz`) |
| **LCD ST7789 (SPI `20 MHz`)** | `SDA` (MOSI) | `GPIO 3` | SPI Data (`SPI_MODE3`) |
| **LCD ST7789 (SPI `20 MHz`)** | `RES` | `GPIO 4` | Reset LCD |
| **LCD ST7789 (SPI `20 MHz`)** | `DC` | `GPIO 5` | Data / Command LCD |
| **LCD ST7789 (SPI `20 MHz`)** | `BLK` | `3.3V` | Backlight layar |
| **BME680 (I2C `100 kHz`)** | `SDA` | `GPIO 6` | I2C Data — alamat `0x77` |
| **BME680 (I2C `100 kHz`)** | `SCL` | `GPIO 7` | I2C Clock |
| **Modul Relay Humidifier** | `IN` | `GPIO 22` | `OUTPUT` — *pulse emulation*: idle `HIGH`, tekan `LOW` **100 ms**, lalu `HIGH` |
| **Buzzer Aktif (*Active-Low*)** | `IN`/`IO` (sinyal) | `GPIO 1` | `OUTPUT` — `HIGH` = diam, `LOW` = bunyi; idle `HIGH` saat boot |
| **Tombol MODE** | `OUT` | `GPIO 19` | *Active-High* (`INPUT_PULLDOWN`) — idle `LOW`, ditekan `HIGH` |
| **Tombol DOWN** | `OUT` | `GPIO 20` | *Active-High* (`INPUT_PULLDOWN`) |
| **Tombol UP** | `OUT` | `GPIO 21` | *Active-High* (`INPUT_PULLDOWN`) |
| **LED Kuning (Status WiFi)** | Anoda (`+`) | `GPIO 23` | `OUTPUT` — resistor `220–330 Ω`, katoda ke `GND` |

---

## 3. Library Arduino yang Dibutuhkan

* **Layar LCD:** `Adafruit ST7735 and ST7789 Library`, `Adafruit GFX Library`, `Adafruit BusIO`
* **Sensor Lingkungan:** `Adafruit BME680 Library`, `Adafruit Unified Sensor`
* **Konektivitas & Penyimpanan:** `WiFi`, `WebServer`, `DNSServer`, `Preferences` (NVS), `WiFiClientSecure`, `HTTPClient`
* **Sistem Operasi:** `freertos/FreeRTOS.h`, `freertos/task.h`, `freertos/semphr.h`, `freertos/queue.h`
* **Catatan:** Firebase diakses lewat **REST API langsung** (HTTPClient), tanpa `FirebaseClient`/`ArduinoJson`. Parser JSON minimal dibuat sendiri untuk schema `config`.

---

## 4. Arsitektur Firmware (FreeRTOS, Single-Core RISC-V)

ESP32-C6 hanya memiliki satu inti. Pemisahan tugas ke **Task FreeRTOS eksplisit** mencegah transaksi jaringan/TLS, pembacaan I2C, maupun render SPI memblokir respons tombol dan presisi buzzer.

### 4.1 Struktur File

```
auramist-modular/
├── auramist-modular.ino   # setup(): init modul + buat 4 task; loop(): idle
├── config.h               # pin, konstanta waktu, enum, struct, kredensial Firebase
├── shared.h / shared.cpp  # g_state, mutex, queue, snapshot helper
├── settings.h / settings.cpp  # Preferences: config + WiFi
├── display_ui.h / display_ui.cpp  # LCD ST7789 + Task_Display_UI
├── sensor.h / sensor.cpp  # BME680 + Task_Sensor_Control
├── input.h / input.cpp    # tombol, menu, relay pulse, buzzer, LED + Task_Input_Actuator
├── network.h / network.cpp# WiFi STA + captive portal + Task_Network
└── firebase.h / firebase.cpp  # NTP + live/config/history (REST)
```

Urutan inisialisasi di `setup()`:

1. `sharedInit()` — mutex & queue
2. `settingsInit()` — buka NVS, muat config + kredensial WiFi
3. `inputInit()` — latch pin relay/buzzer/LED, mode tombol
4. `displayInit()` — SPI + ST7789
5. `sensorInit()` — I2C + BME680
6. `networkInit()` — daftar route portal
7. Buat 4 task FreeRTOS

### 4.2 Pembagian Task FreeRTOS

| Nama Task | Fungsi | Prioritas | Stack | Periode | Tanggung Jawab |
| :--- | :--- | :---: | :---: | :--- | :--- |
| **`Task_Input_Actuator`** | `taskInputActuator` | `3` (Tinggi) | `3072 B` | `20 ms` (`vTaskDelayUntil`) | Debounce 3 tombol, deteksi *short press* & *long press* 3 dtk, navigasi menu, **relay pulse state machine** (HIGH→LOW 100 ms→HIGH + state logis ON/OFF), timer buzzer, pola kedip LED |
| **`Task_Sensor_Control`** | `taskSensorControl` | `2` (Sedang) | `4096 B` | `1000 ms` | Baca BME680 (suhu, kelembapan, tekanan, gas resistance), evaluasi alarm VOC + histeresis pemulihan (`voc_limit + 10 kΩ`) |
| **`Task_Display_UI`** | `taskDisplayUI` | `2` (Sedang) | `4096 B` | `100 ms` | Render LCD 240×240; *partial redraw* berbasis perubahan nilai/status; halaman Home, menu setting, portal, dan WiFi read-only |
| **`Task_Network_Firebase`** | `taskNetwork` | `1` (Rendah) | `8192 B` | `20 ms` (loop) | WiFi STA + reconnect, Captive Portal, NTP, sinkronisasi Firebase (`live` 2 dtk, `config` GET 5 dtk + PATCH lokal, `history` 5 menit) |

Catatan:
* Task network berjalan tiap 20 ms agar portal web responsif; interval Firebase diatur terpisah di dalamnya.
* `loop()` Arduino hanya `delay(1000)` — seluruh pekerjaan ada di task.

### 4.3 Sinkronisasi & Keamanan Data Antar-Task

1. **Mutex `g_mutex`** melindungi `SharedState` (sensor, config, UI, status jaringan, RSSI/SSID).
2. **Snapshot pattern:** task display/input/firebase mengambil salinan (`takeSnapshot()` / `takeInputView()`) lalu melepas mutex sebelum melakukan operasi lambat (menggambar LCD, TLS, dll).
3. **Queue:**
   * `qBuzzer` — event beep (`durasi ms`) dari task mana pun; dikonsumsi task input.
   * `qConfigSync` — penanda perubahan config lokal; dikonsumsi task network/firebase.
   * `qNetCmd` — perintah buka/tutup captive portal dari tombol.
4. **Yielding:** semua task memakai `vTaskDelayUntil()`; tidak ada busy-wait.

### 4.4 Ringkasan Konstanta Waktu

| Konstanta | Nilai | Fungsi |
| :--- | :---: | :--- |
| `TICK_INPUT_MS` | 20 ms | Siklus task input |
| `TICK_SENSOR_MS` | 1000 ms | Siklus baca BME680 |
| `TICK_DISPLAY_MS` | 100 ms | Siklus render LCD |
| `TICK_NETWORK_MS` | 20 ms | Siklus task network (portal) |
| `DEBOUNCE_MS` | 50 ms | Debounce tombol |
| `LONGPRESS_MS` | 3000 ms | MODE tahan → portal |
| `RELAY_PULSE_MS` | 100 ms | Durasi "tekan tombol" humidifier |
| `BEEP_MODE_MS` | 60 ms | Beep navigasi MODE |
| `BEEP_ON_MS` / `BEEP_OFF_MS` | 200 ms | Notifikasi humidifier ON/OFF |
| `ALARM_ON_MS` / `ALARM_PERIOD_MS` | 200 ms / 2200 ms | Pola alarm VOC |
| `ALARM_CLEAR_MARGIN` | 10 kΩ | Histeresis pemulihan alarm |
| `SNOOZE_MS` | 60000 ms | Durasi snooze |
| `MENU_IDLE_TIMEOUT_MS` | 20000 ms | Kembali otomatis ke Home jika tidak ada aktivitas tombol |
| `STA_TIMEOUT_MS` | 15000 ms | Batas waktu koneksi WiFi awal |
| `RECONNECT_MS` | 10000 ms | Interval percobaan reconnect |
| `PORTAL_TIMEOUT_MS` | 180000 ms | Auto-close portal |
| `FB_LIVE_MS` | 2000 ms | PATCH telemetri live |
| `FB_CONFIG_MS` | 5000 ms | Polling GET config |
| `FB_HISTORY_MS` | 300000 ms | POST history |
| `FB_LOCAL_LOCK_MS` | 5000 ms | Local lock konfigurasi |
| `FB_IDLE_POLL_MS` | 2000 ms | Syarat idle untuk polling config |

---

## 5. Alur WiFi & Captive Portal

Sistem **Offline-First**: kontrol humidifier tetap berjalan lokal dari NVS tanpa internet.

### 5.1 Penyimpanan
* Hanya **satu jaringan** disimpan: key NVS `ssid` dan `pass` (namespace `auramist`).
* Migrasi sekali dari skema multi-WiFi lama (`wifi0_ssid`/`wifi0_pass`) bila ada.

### 5.2 Booting
1. Muat config + kredensial dari NVS.
2. **Tidak ada SSID** → langsung masuk **Captive Portal**.
3. **Ada SSID** → STA, timeout **15 detik**; gagal → mode reconnect (coba lagi tiap **10 detik**), LED kedip lambat.
4. Berhasil → LED solid, NTP dimulai, Firebase sync berjalan.

### 5.3 Captive Portal (`Auramist-Setup`)
* AP terbuka, `DNSServer` + `WebServer` di `192.168.4.1`, timeout **180 detik**.
* Halaman portal **hanya** berisi:
  * Input **SSID manual**
  * Input **Password**
  * Tombol **Simpan & Hubungkan**
* Tidak ada pemindaian jaringan, daftar dBm, hapus, atau reset di portal.
* Simpan → kredensial ditulis ke NVS → restart otomatis.
* Keluar tanpa simpan: timeout 180 dtk, atau tahan **MODE 3 dtk**.
* LCD menampilkan instruksi koneksi; LED kedip cepat (0,2 dtk).

---

## 6. Sinkronisasi Firebase RTDB

Akses memakai **REST API** (`HTTPClient` + `WiFiClientSecure`, `setReuse(true)`).

### 6.1 Tabel Sinkronisasi

| Data | Arah | Interval / Pemicu | Syarat |
| :--- | :--- | :--- | :--- |
| **`live`** | ESP32 → Firebase (`PATCH`) | **2 detik** | Sensor berhasil membaca |
| **`config` (tarik)** | Firebase → ESP32 (`GET`) | **Sekali setelah connect**, lalu **5 detik** | WiFi + NTP siap; layar Home; idle tombol ≥2 dtk; tidak dalam local lock |
| **`config` (kirim)** | ESP32 → Firebase (`PATCH`) | **Seketika** saat setting diubah tombol | Antrean `qConfigSync` diproses task network |
| **`history`** | ESP32 → Firebase (`POST`) | **5 menit (300 dtk)** | Sensor berhasil membaca |
| **NTP** | ESP32 → `pool.ntp.org` | Sekali setelah connect | WiFi terhubung |

> **Catatan timeout menu:** GET config mensyaratkan layar Home. Timeout 20 detik mengembalikan perangkat dari halaman setting/WiFi ke Home sehingga polling config dapat berjalan lagi.

### 6.2 Resolusi Konflik (Last-Write-Wins, Prioritas Lokal)

* Perubahan tombol lokal: simpan NVS → kirim `PATCH config` → aktifkan **local lock 5 detik**.
* Selama local lock, incoming config dari cloud **diabaikan**.
* Setelah lock berakhir, polling GET berikutnya dapat menerapkan config cloud.

### 6.3 Struktur Data Firebase

```json
{
  "auramist": {
    "live": {
      "temp": 26.4,
      "hum": 58.2,
      "press": 1008.5,
      "voc": 145.0,
      "humidifier_on": true,
      "last_sync": 1732450000
    },
    "config": {
      "mode": 0,
      "setpoint": 60,
      "hysteresis": 3,
      "voc_limit": 200.0,
      "manual_on": false,
      "buzzer_en": true
    },
    "history": {
      "-O9x1A2b3c4d": {
        "ts": 1732453200,
        "temp": 26.8,
        "hum": 55.0,
        "press": 1008.2,
        "voc": 140.2
      }
    }
  }
}
```

Keterangan:
* **`temp`** °C, **`hum`** %RH, **`press`** hPa (`bme.pressure / 100.0`), **`voc`** kΩ (`bme.gas_resistance / 1000.0`, makin rendah makin buruk).
* **`humidifier_on`** = state logis humidifier hasil pulse relay.
* **`last_sync`** = epoch NTP saat telemetri terakhir dikirim (indikator heartbeat; dashboard disarankan menandai OFFLINE bila `now - last_sync > 10 dtk`).
* **`mode`**: `0` AUTO, `1` MANUAL.
* **`setpoint`** %RH (default 60), **`hysteresis`** % (default 3), **`voc_limit`** kΩ (default 200).
* **`manual_on`**: keinginan state humidifier saat MANUAL.
* **`buzzer_en`**: saklar utama seluruh suara buzzer.
* **`history`**: key push Firebase, berisi `ts` (epoch UTC), `temp`, `hum`, `press`, `voc` — **tanpa** field `time` (format jam diturunkan dashboard dari `ts`).

---

## 7. Logika Kendali & Antarmuka Pengguna

### 7.1 Relay Humidifier — Emulasi Tombol (GPIO 22)

Relay diparalel dengan tombol fisik humidifier, sehingga setiap "tekan" membalik state ON/OFF perangkat.

* **Idle:** `HIGH`
* **Pulse tekan:** `LOW` selama **100 ms**, lalu `HIGH`
* **State logis:** `gHumidifierOn` (di LCD/Firebase = `humidifier_on`)
* **Boot:** humidifier selalu dianggap **OFF** (`manual_on` di-reset `false`); pulse pertama = ON, pulse kedua = OFF, dst.
* **AUTO (`mode == 0`):**
  * Desired `ON` jika `hum < setpoint − hysteresis`
  * Desired `OFF` jika `hum ≥ setpoint`
  * Di antara keduanya: pertahankan state (hysteresis)
  * Pulse dikirim **hanya jika** `desired != state`
* **MANUAL (`mode == 1`):**
  * `UP` di Home = keinginan **ON**; `DOWN` = keinginan **OFF**
  * Pulse hanya terjadi jika state berbeda
* **Notifikasi buzzer:** setiap perubahan state berbunyi **200 ms** (ON dan OFF simetris).

### 7.2 Buzzer (GPIO 1 — Active-Low)

* Idle `HIGH` (diam); bunyi `LOW`.
* `buzzer_en == false` → seluruh suara dimatikan.
* Kejadian:
  1. **MODE ditekan pendek** → beep **60 ms** (navigasi menu)
  2. **Humidifier ON → OFF** → beep **200 ms**
  3. **Humidifier OFF → ON** → beep **200 ms**
  4. **Alarm VOC** (`gas < voc_limit`) → pola **ON 200 ms / OFF 2000 ms** hingga pulih (`gas ≥ voc_limit + 10 kΩ`) atau *snooze*
* **Snooze:** tombol `DOWN` di Home saat alarm aktif → senyap **60 detik**; alarm visual di LCD tetap.
* Beep tombol tetap berbunyi meski alarm sedang snooze (selama `buzzer_en` aktif).

### 7.3 Tampilan LCD ST7789 (240×240)

**Home Dashboard**
* Nilai sensor: Suhu (°C), Kelembapan (%RH), Tekanan (hPa), VOC (kΩ)
* `Humidifier: ON/OFF` (state logis)
* `Mode: AUTO/MANUAL`
* `Buzzer: ON/OFF`
* `Udara: BAIK/BURUK/--` (BURUK saat alarm VOC; -- bila sensor belum valid)
* Tag WiFi kanan atas: `STA` (terhubung), `REC` (menyambung ulang), `AP` (portal), `OFF`

**Menu (MODE pendek)**
`Home → Setpoint → Hysteresis → VOC Limit → Mode → Buzzer → WiFi → Home`

* `UP/DOWN` mengubah nilai: Setpoint ±1 %RH (20–90), Hysteresis ±1 % (1–10), VOC Limit ±10 kΩ (50–1000), Mode (UP=MANUAL/DOWN=AUTO), Buzzer (UP=ON/DOWN=OFF)
* Keluar dari halaman Buzzer → simpan NVS + sinkron Firebase
* **Timeout menu 20 dtk:** jika tidak ada aktivitas tombol selama **20 detik** di halaman mana pun selain Home (termasuk halaman WiFi), tampilan otomatis kembali ke Home. Timeout tidak berlaku saat portal aktif.
* **Halaman WiFi (read-only):** hanya menampilkan **nama WiFi** dan **status Terhubung / Tidak terhubung**; pengelolaan WiFi (SSID/password) hanya lewat portal.

**Tombol**
* `MODE` pendek: pindah halaman menu; pada halaman WiFi kembali ke Home
* `MODE` tahan 3 dtk: buka/tutup captive portal (dari halaman mana pun)
* `UP/DOWN`: ubah nilai setting; di Home MANUAL = minta ON/OFF humidifier; `DOWN` saat alarm VOC = snooze

### 7.4 LED Kuning (GPIO 23)

| Pola | Arti | Implementasi |
| :--- | :--- | :--- |
| Menyala terus | WiFi terhubung | `NET_CONNECTED` |
| Kedip lambat (periode 1 dtk) | Menyambung ulang / offline | `(now % 1000) < 500` |
| Kedip cepat (periode 0,2 dtk) | Captive portal aktif | `(now % 200) < 100` |

---

## 8. Penyimpanan NVS (`Preferences`, namespace `auramist`)

| Key | Tipe | Keterangan |
| :--- | :--- | :--- |
| `mode` | uint8 | 0 AUTO / 1 MANUAL |
| `setpoint` | uint8 | %RH (20–90) |
| `hysteresis` | uint8 | % (1–10) |
| `voclim` | uint16 | kΩ (50–1000) |
| `manual` | bool | Keinginan manual; **di-reset OFF saat boot** |
| `buzz` | bool | Saklar buzzer |
| `ssid` | string | Satu jaringan WiFi |
| `pass` | string | Password WiFi |

* Migrasi otomatis `wifi0_ssid`/`wifi0_pass` → `ssid`/`pass` bila ada.
* Boot: `manual_on` dipaksa `false` agar humidifier mulai OFF.

---

## 9. Batasan & Catatan Keamanan

1. **Satu jaringan WiFi**; tidak ada daftar multi-jaringan.
2. **Portal terbuka tanpa password AP** dan tidak punya tombol reset; reset/hapus hanya lewat reflash atau perubahan NVS.
3. **Config GET dibatasi** syarat Home/idle/local lock; perubahan dari dashboard bisa tertunda hingga ±5 detik + syarat tersebut.
4. **`live` selalu ditimpa** ESP32 tiap 2 detik; dashboard tidak boleh mengubah `live` untuk mengendalikan perangkat — gunakan `config`.
5. **State humidifier bersifat logis**; jika pulse gagal menekan tombol fisik (wiring/relay rusak), state bisa berbeda dari kondisi sebenarnya.
6. **TLS memakai `setInsecure()`** (tanpa verifikasi sertifikat) dan **database secret tertulis di source**; untuk produksi gunakan root CA, aturan database yang ketat, dan jangan publikasikan secret.
7. **Tanpa OTA** pada skema Huge APP; update firmware lewat USB.
8. Tidak ada buffer history lokal di perangkat; jika offline saat jadwal kirim, entri tersebut dilewati.


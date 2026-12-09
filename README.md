# IoT-Based Flood Monitoring & Early Warning System

**Hardware:** ESP32 + sensor ultrasonik HC-SR04 (+ kabel jumper, wadah air)
**Software:** Arduino IDE · ThingSpeak · GitHub (Pages)

```
flood-monitoring/
├── index.html                                   → Dashboard (upload ke GitHub)
├── README.md                                    → Panduan ini
└── arduino/FloodMonitor_ESP32/FloodMonitor_ESP32.ino → Kode ESP32
```

---

## LANGKAH 1 — Buat channel ThingSpeak (±10 menit)
1. Buka thingspeak.com → **Sign Up** / login (akun MathWorks gratis).
2. **Channels → My Channels → New Channel**. Isi:
   - Name: `Monitoring Banjir` (nama ini tampil di dashboard)
   - Centang Field 1–5 dan beri nama:

   | Field | Nama |
   |---|---|
   | 1 | Tinggi Air (cm) |
   | 2 | Laju Kenaikan (cm/menit) |
   | 3 | Status (0 Aman, 1 Waspada, 2 Bahaya) |
   | 4 | Jarak Sensor (cm) |
   | 5 | Persentase Isi (%) |
3. Klik **Save Channel**.
4. Tab **Sharing** → pilih **Share channel view with everyone** (supaya dashboard bisa membaca tanpa Read Key).
5. Tab **API Keys** → catat:
   - **Channel ID** (angka, di bagian atas halaman)
   - **Write API Key** (untuk ESP32 & input manual)

## LANGKAH 2 — Rakit hardware
| Pin HC-SR04 | Pin ESP32 |
|---|---|
| VCC | **3V3** (coba dulu) — jika sensor tidak membaca, pindah ke **VIN/5V** |
| GND | GND |
| TRIG | GPIO 5 (D5) |
| ECHO | GPIO 18 (D18) |

- Pasang sensor di **atas wadah**, menghadap **tegak lurus ke bawah** ke permukaan air.
- Ukur dengan penggaris:
  - **Jarak sensor ke dasar wadah** → `TINGGI_SENSOR_CM`
  - **Kedalaman maksimum air** → `KEDALAMAN_BENDUNGAN_CM` (minimal 3 cm lebih kecil dari jarak sensor)

> ⚠️ HC-SR04 biasa dirancang untuk 5V. Jika VCC ke 5V, pin ECHO mengeluarkan 5V, sedangkan ESP32 bekerja di 3.3V. Untuk praktikum singkat biasanya berjalan, tapi itu di luar spesifikasi ESP32. Versi **HC-SR04P / RCWL-1601** aman langsung di 3V3.

## LANGKAH 3 — Upload kode ke ESP32 (Arduino IDE)
1. Arduino IDE → **File → Preferences → Additional Boards Manager URLs**, tempel:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. **Tools → Board → Boards Manager** → cari `esp32` → Install **esp32 by Espressif Systems**.
3. Buka `FloodMonitor_ESP32.ino`. Ganti semua `ISI_...`:
   - `ISI_NAMA_WIFI`, `ISI_PASSWORD_WIFI` → WiFi **2.4 GHz** (hotspot HP juga bisa)
   - `ISI_WRITE_API_KEY_THINGSPEAK` → Write API Key dari Langkah 1
   - `TINGGI_SENSOR_CM`, `KEDALAMAN_BENDUNGAN_CM` → hasil ukur Langkah 2
4. **Tools → Board → ESP32 Dev Module**, **Tools → Port** → pilih port COM ESP32.
   (Jika port tidak muncul: kabel USB harus kabel data; install driver CP210x/CH340 sesuai chip board.)
5. Klik **Upload** (→). Jika macet di "Connecting....", tahan tombol **BOOT** di ESP32 sampai upload berjalan.
6. Buka **Tools → Serial Monitor**, baud **115200**. Hasil yang benar:
   ```
   Menyambung WiFi.... TERHUBUNG
   Jarak:18.2 cm | Tinggi:11.8 cm (47%) | Laju:0.00 cm/mnt | AMAN
   >> Kirim ThingSpeak: HTTP 200, entri = 1 (OK)
   ```
7. Cek di ThingSpeak tab **Private View/Public View**: grafik Field 1–5 mulai terisi.

LED biru bawaan ESP32: mati = AMAN, kedip pelan = WASPADA, kedip cepat = BAHAYA.

## LANGKAH 4 — Siapkan dashboard
1. Buka `index.html` dengan Notepad / VS Code / editor apa pun. Cari `ISI_`:
   - `CHANNEL_ID: "ISI_CHANNEL_ID"` → contoh `"2781234"`
   - `READ_API_KEY: "ISI_READ_API_KEY"` → ganti `""` (karena channel sudah Public)
   - `ISI_NAMA_LOKASI_BENDUNGAN` → opsional (otomatis diganti nama channel)
2. Simpan. Uji dulu: klik ganda `index.html` → terbuka di browser → status **Online (ThingSpeak)**.
3. Atur slider **Kedalaman bendungan** dan ambang batas agar **sama** dengan nilai di kode ESP32.

## LANGKAH 5 — Upload dashboard ke GitHub Pages
1. github.com → login → **New repository** → nama `flood-monitoring` → **Public** → Create.
2. **Add file → Upload files** → seret `index.html`, `README.md`, dan folder `arduino` → **Commit changes**.
3. **Settings → Pages** → Source: **Deploy from a branch** → Branch: `main` / `(root)` → **Save**.
4. Tunggu 1–2 menit. Link dashboard: `https://USERNAME-GITHUB.github.io/flood-monitoring/`
   → link ini dicantumkan di laporan ("Link akses ke Dashboard").

## LANGKAH 6 — Uji & demo peringatan
1. Buka link dashboard → **klik sekali di halaman** (browser mewajibkan klik sebelum suara boleh bunyi; status pojok kanan atas berubah jadi "🔊 Suara alarm aktif"). Izinkan notifikasi jika diminta.
2. **Tes cepat:** klik **🔔 Tes Peringatan** → muncul popup merah **"!" DANGEROUS** + catatan bahaya + sirene.
3. **Uji nyata:** tuang air ke wadah sampai ≥ 80% kedalaman → dalam ±20–40 detik popup BAHAYA muncul otomatis.
4. **Mode simulasi (untuk presentasi tanpa alat):** centang *Mode simulasi* → geser slider tinggi air.
5. Tombol **SAYA MENGERTI** menyenyapkan 5 menit; garis merah di atas layar tetap ada selama BAHAYA. Kejadian BAHAYA baru memunculkan popup lagi.
6. Semua kejadian BAHAYA tersimpan di panel **❗ CATATAN BAHAYA**.

## Logika sistem
- **Tinggi air** = `TINGGI_SENSOR_CM − jarak terukur` (median 5 sampel + filter loncatan > 5 cm + penghalus EMA)
- **Laju** = (tinggi sekarang − tinggi ±60 detik lalu) / selang waktu → cm/menit. **CEPAT** jika ≥ `LAJU_CEPAT_CM_MNT` (default 2), selain itu **LAMBAT**
- **Matriks keputusan:**

| Zona tinggi \ Kecepatan | LAMBAT | CEPAT |
|---|---|---|
| AMAN (< 50%) | a. AMAN | b. WASPADA |
| WASPADA (50–80%) | c. WASPADA | d. **BAHAYA (alarm)** |
| BAHAYA (≥ 80%) | e. **BAHAYA (alarm)** | f. **BAHAYA (alarm)** |

- **Notifikasi**: popup merah "!" DANGEROUS + catatan bahaya + sirene + notifikasi browser + LED ESP32 kedip cepat

## Profil lokasi (penelitian)
Panel **📍 Profil Lokasi** di dashboard: nama, jenis badan air, alamat, koordinat, elevasi, tanggal pasang, peneliti, Channel ID, ukuran wadah, ambang batas, catatan kondisi.
Bisa banyak lokasi (tiap lokasi = 1 channel ThingSpeak). Profil disimpan di browser; export CSV otomatis menyertakan metadata lokasi.

## AI add-on (di dashboard)
- **Prediksi**: regresi linear 20 data terakhir → tinggi +5/15/30/60 menit, status prediksi, estimasi waktu menuju BAHAYA, R².
- **Deteksi anomali**: lonjakan (z-score > 3), nilai di luar rentang fisik, nilai konstan ≥ 10 data (sensor macet), data terputus.

## Pengujian sensor
Panel **📏 Pengujian Sensor**: ukur tinggi air dengan penggaris → isi → klik Catat (nilai sensor diambil dari data terakhir). Ulangi di beberapa ketinggian (mis. 5, 10, 15, 20 cm). Hasil: error, MAE, MAPE, akurasi → export CSV untuk bab "Hasil Pengujian Sensor".

## Pemetaan ke isi laporan
| Bab laporan | Bahan dari project |
|---|---|
| Perancangan arsitektur | ESP32 + HC-SR04 → WiFi/HTTP → ThingSpeak → GitHub Pages |
| Hasil pengujian sensor | Bandingkan "Jarak" di Serial Monitor vs penggaris (beberapa ketinggian air) |
| Pengiriman data | Screenshot Serial Monitor (`HTTP 200, entri = …`) |
| Tampilan platform (back end) | Screenshot channel ThingSpeak (grafik Field 1–5) |
| Dashboard (front end) | Link GitHub Pages + screenshot panel Historis, Laju, Klasifikasi, Fitur tambahan |
| AI add-on | Screenshot panel Prediksi & Deteksi Anomali |

## Masalah umum
| Gejala | Solusi |
|---|---|
| `Sensor tidak membaca` | Cek kabel; pindah VCC dari 3V3 ke VIN/5V |
| `entri = 0` | Write API Key salah, atau kirim < 15 detik |
| WiFi `GAGAL` | Pastikan WiFi 2.4 GHz, nama/password benar |
| Dashboard "Gagal ambil data" | CHANNEL_ID salah, atau channel belum Public |
| Tidak ada suara | Klik sekali di halaman; cek volume browser/laptop |
| Tinggi air terbalik/negatif | `TINGGI_SENSOR_CM` belum diukur dengan benar |

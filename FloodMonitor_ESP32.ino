/* =====================================================================
   SISTEM MONITORING BANJIR & PERINGATAN DINI - ESP32 + HC-SR04 + ThingSpeak
   ---------------------------------------------------------------------
   Alur: Sensor ukur jarak -> hitung tinggi air -> hitung laju kenaikan
         -> klasifikasi (AMAN / WASPADA / BAHAYA) -> LED + buzzer alarm
         -> kirim ke ThingSpeak tiap 20 detik.
   Semua yang ditulis HURUF KAPITAL diawali "ISI_" WAJIB kamu ganti.
   ===================================================================== */

#include <WiFi.h>          // Library WiFi bawaan ESP32 (untuk konek internet)
#include <HTTPClient.h>    // Library HTTP bawaan ESP32 (untuk kirim data ke ThingSpeak)

// ---------------- 1. KONEKSI (WAJIB DIISI) ----------------
const char* WIFI_SSID     = "ISI_NAMA_WIFI";               // Nama WiFi / hotspot HP
const char* WIFI_PASSWORD = "ISI_PASSWORD_WIFI";           // Password WiFi
const char* WRITE_API_KEY = "ISI_WRITE_API_KEY_THINGSPEAK"; // ThingSpeak > Channel > API Keys > Write API Key

// ---------------- 2. GEOMETRI BENDUNGAN (SESUAIKAN PROTOTIPE) ----------------
// Sensor dipasang di ATAS bendungan, menghadap ke BAWAH ke permukaan air.
const float TINGGI_SENSOR_CM       = 110.0; // ISI_JARAK SENSOR KE DASAR BENDUNGAN (cm)
const float KEDALAMAN_BENDUNGAN_CM = 100.0; // ISI_KEDALAMAN MAKSIMUM BENDUNGAN (cm) - samakan dgn dashboard

// ---------------- 3. AMBANG KLASIFIKASI (SAMAKAN DENGAN DASHBOARD) ----------------
const float BATAS_WASPADA_PERSEN = 50.0; // >= 50% kedalaman  -> WASPADA
const float BATAS_BAHAYA_PERSEN  = 80.0; // >= 80% kedalaman  -> BAHAYA
const float LAJU_WASPADA_CM_MNT  = 2.0;  // naik >= 2 cm/menit -> minimal WASPADA
const float LAJU_BAHAYA_CM_MNT   = 5.0;  // naik >= 5 cm/menit -> BAHAYA

// ---------------- 4. PIN (ubah kalau wiring kamu beda) ----------------
const int PIN_TRIG      = 5;   // HC-SR04 TRIG
const int PIN_ECHO      = 18;  // HC-SR04 ECHO (pakai pembagi tegangan 1k/2k, ECHO keluar 5V!)
const int PIN_BUZZER    = 23;  // Buzzer aktif (+) ; (-) ke GND
const int PIN_LED_HIJAU = 25;  // LED AMAN
const int PIN_LED_KUNING= 26;  // LED WASPADA
const int PIN_LED_MERAH = 27;  // LED BAHAYA

// ---------------- 5. WAKTU ----------------
const unsigned long INTERVAL_UKUR_MS  = 1000;  // ukur tiap 1 detik (alarm lokal responsif)
const unsigned long INTERVAL_KIRIM_MS = 20000; // kirim tiap 20 detik (ThingSpeak gratis min. 15 detik)

// ---------------- Variabel global (tidak perlu diubah) ----------------
float tinggiAir = 0, jarakCm = 0, persen = 0, laju = 0;
float tinggiKirimSebelumnya = -1;       // tinggi air saat pengiriman sebelumnya
unsigned long waktuKirimSebelumnya = 0; // waktu pengiriman sebelumnya (ms)
unsigned long tUkur = 0, tKirim = 0, tBuzzer = 0;
int status = 0;                         // 0 = AMAN, 1 = WASPADA, 2 = BAHAYA
bool buzzerNyala = false;

// =====================================================================
// Baca jarak 1x (cm). Prinsip: kirim pulsa suara, ukur lama pantulan.
// jarak = waktu x kecepatan suara (0.0343 cm/us) / 2 (pergi-pulang)
// =====================================================================
float bacaJarakSekali() {
  digitalWrite(PIN_TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10);   // pulsa pemicu 10 us
  digitalWrite(PIN_TRIG, LOW);
  long durasi = pulseIn(PIN_ECHO, HIGH, 30000);          // timeout 30 ms (~5 m)
  if (durasi == 0) return -1;                            // tidak ada pantulan = gagal
  return durasi * 0.0343 / 2.0;
}

// Filter MEDIAN 5 sampel: buang nilai "loncat" akibat noise (seperti ambil nilai tengah dari 5 juri)
float bacaJarakMedian() {
  float s[5]; int n = 0;
  for (int i = 0; i < 5; i++) {
    float d = bacaJarakSekali();
    if (d > 2 && d < 400) s[n++] = d;                    // rentang valid HC-SR04: 2-400 cm
    delay(30);
  }
  if (n == 0) return -1;
  for (int i = 0; i < n - 1; i++)                        // urutkan (bubble sort)
    for (int j = 0; j < n - 1 - i; j++)
      if (s[j] > s[j + 1]) { float t = s[j]; s[j] = s[j + 1]; s[j + 1] = t; }
  return s[n / 2];                                       // ambil nilai tengah
}

// Klasifikasi: ambil status TERTINGGI dari (level air) dan (laju kenaikan)
int klasifikasi(float pct, float lajuCm) {
  int sLevel = (pct >= BATAS_BAHAYA_PERSEN) ? 2 : (pct >= BATAS_WASPADA_PERSEN) ? 1 : 0;
  int sLaju  = (lajuCm >= LAJU_BAHAYA_CM_MNT) ? 2 : (lajuCm >= LAJU_WASPADA_CM_MNT) ? 1 : 0;
  return max(sLevel, sLaju);
}

// LED sesuai status + buzzer berbunyi putus-putus (200 ms) HANYA saat BAHAYA
void updateIndikator() {
  digitalWrite(PIN_LED_HIJAU,  status == 0);
  digitalWrite(PIN_LED_KUNING, status == 1);
  if (status == 2) {
    if (millis() - tBuzzer >= 200) {                     // toggle tiap 200 ms tanpa delay()
      tBuzzer = millis();
      buzzerNyala = !buzzerNyala;
      digitalWrite(PIN_BUZZER, buzzerNyala);
      digitalWrite(PIN_LED_MERAH, buzzerNyala);          // LED merah ikut berkedip
    }
  } else {
    buzzerNyala = false;
    digitalWrite(PIN_BUZZER, LOW);
    digitalWrite(PIN_LED_MERAH, LOW);
  }
}

void sambungWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.print("Menyambung WiFi");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) { delay(500); Serial.print("."); }
  Serial.println(WiFi.status() == WL_CONNECTED ? " OK" : " GAGAL (coba lagi nanti)");
}

// Kirim ke ThingSpeak lewat HTTP GET. Balasan = nomor entri (0 berarti gagal/terlalu cepat)
void kirimThingSpeak() {
  sambungWiFi();
  if (WiFi.status() != WL_CONNECTED) return;
  String url = "http://api.thingspeak.com/update?api_key=" + String(WRITE_API_KEY) +
               "&field1=" + String(tinggiAir, 2) +   // Field1: Tinggi air (cm)
               "&field2=" + String(laju, 2) +        // Field2: Laju kenaikan (cm/menit)
               "&field3=" + String(status) +         // Field3: Status 0/1/2
               "&field4=" + String(jarakCm, 2) +     // Field4: Jarak mentah sensor (cm)
               "&field5=" + String(persen, 1);       // Field5: Persentase isi bendungan (%)
  HTTPClient http;
  http.begin(url);
  int kode = http.GET();
  String balasan = http.getString();
  http.end();
  Serial.printf("[ThingSpeak] HTTP %d, entry=%s\n", kode, balasan.c_str());
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_TRIG, OUTPUT);  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  pinMode(PIN_LED_HIJAU, OUTPUT); pinMode(PIN_LED_KUNING, OUTPUT); pinMode(PIN_LED_MERAH, OUTPUT);
  sambungWiFi();
}

void loop() {
  unsigned long now = millis();

  // ---- A. Ukur tiap 1 detik ----
  if (now - tUkur >= INTERVAL_UKUR_MS) {
    tUkur = now;
    float d = bacaJarakMedian();
    if (d < 0) {
      Serial.println("Sensor error: tidak ada pantulan");
    } else {
      jarakCm   = d;
      tinggiAir = constrain(TINGGI_SENSOR_CM - jarakCm, 0, KEDALAMAN_BENDUNGAN_CM); // tinggi = jarak sensor-dasar - jarak sensor-air
      persen    = tinggiAir / KEDALAMAN_BENDUNGAN_CM * 100.0;
      status    = klasifikasi(persen, laju);
      Serial.printf("Tinggi:%.1f cm  Persen:%.1f%%  Laju:%.2f cm/mnt  Status:%s\n",
                    tinggiAir, persen, laju, status == 2 ? "BAHAYA" : status == 1 ? "WASPADA" : "AMAN");
    }
  }

  // ---- B. Kirim tiap 20 detik + hitung laju ----
  if (now - tKirim >= INTERVAL_KIRIM_MS) {
    tKirim = now;
    if (tinggiKirimSebelumnya >= 0) {
      float dtMenit = (now - waktuKirimSebelumnya) / 60000.0;
      laju = (tinggiAir - tinggiKirimSebelumnya) / dtMenit;   // laju = Δtinggi / Δwaktu
    }
    tinggiKirimSebelumnya = tinggiAir;
    waktuKirimSebelumnya  = now;
    status = klasifikasi(persen, laju);
    kirimThingSpeak();
  }

  // ---- C. Alarm lokal selalu jalan ----
  updateIndikator();
}

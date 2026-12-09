/* =====================================================================
   SISTEM MONITORING BANJIR - ESP32 + SENSOR ULTRASONIK (HC-SR04) + ThingSpeak
   ---------------------------------------------------------------------
   Hardware: HANYA ESP32 + sensor ultrasonik. (LED biru bawaan ESP32 dipakai
             sebagai indikator: kedip cepat = BAHAYA, kedip pelan = WASPADA)
   Alur    : ukur jarak -> haluskan -> tinggi air -> laju kenaikan
             -> klasifikasi AMAN/WASPADA/BAHAYA -> kirim ke ThingSpeak tiap 20 detik
   Yang WAJIB diganti: semua tulisan "ISI_..." (huruf kapital).
   ===================================================================== */

#include <WiFi.h>        // bawaan ESP32: koneksi WiFi
#include <HTTPClient.h>  // bawaan ESP32: kirim data lewat HTTP

// ===== 1. KONEKSI (WAJIB DIISI) =====
const char* WIFI_SSID     = "ISI_NAMA_WIFI";                // nama WiFi / hotspot HP (2.4 GHz)
const char* WIFI_PASSWORD = "ISI_PASSWORD_WIFI";            // password WiFi
const char* WRITE_API_KEY = "ISI_WRITE_API_KEY_THINGSPEAK"; // ThingSpeak > channel > API Keys > Write API Key

// ===== 2. UKURAN BENDUNGAN / WADAH (WAJIB DIUKUR) =====
// Sensor dipasang di ATAS wadah, menghadap ke BAWAH.
const float TINGGI_SENSOR_CM       = 30.0; // ISI_JARAK SENSOR KE DASAR WADAH (cm), ukur pakai penggaris
const float KEDALAMAN_BENDUNGAN_CM = 25.0; // ISI_KEDALAMAN MAKSIMUM AIR (cm) - samakan dengan slider dashboard
// Catatan: TINGGI_SENSOR_CM harus > KEDALAMAN_BENDUNGAN_CM + 3 (sensor tidak bisa baca < 2-3 cm)

// ===== 3. AMBANG KLASIFIKASI (samakan dengan profil lokasi di dashboard) =====
const float BATAS_WASPADA_PERSEN = 50.0; // tinggi >= 50% kedalaman -> zona WASPADA
const float BATAS_BAHAYA_PERSEN  = 80.0; // tinggi >= 80% kedalaman -> zona BAHAYA
const float LAJU_CEPAT_CM_MNT    = 2.0;  // laju >= 2 cm/menit    -> CEPAT
const float LAJU_SURUT_CM_MNT    = -0.5; // laju <= -0.5 cm/menit -> SURUT (air turun). Di antaranya = LAMBAT

// ===== 3b. LOKASI PENGUKURAN (dikirim ke ThingSpeak bersama data) =====
const char* LATITUDE  = "ISI_LATITUDE";  // contoh "-6.914744"  (biarkan ISI_ jika tidak mau dikirim)
const char* LONGITUDE = "ISI_LONGITUDE"; // contoh "107.609810"

// ===== 4. PIN =====
const int PIN_TRIG = 5;   // TRIG sensor -> GPIO 5
const int PIN_ECHO = 18;  // ECHO sensor -> GPIO 18
const int PIN_LED  = 2;   // LED biru bawaan board ESP32 DevKit (tidak perlu dipasang)

// ===== 5. WAKTU =====
const unsigned long INTERVAL_UKUR_MS  = 1000;  // ukur tiap 1 detik
const unsigned long INTERVAL_KIRIM_MS = 20000; // kirim tiap 20 detik (ThingSpeak gratis minimal 15 detik)
const float ALPHA = 0.3;                       // kekuatan penghalus (0-1). Kecil = lebih halus
const float LONCAT_MAKS_CM = 5.0;              // bacaan yang loncat > 5 cm dalam 1 detik dianggap noise...
const int   KONFIRMASI     = 3;                // ...kecuali muncul 3x berturut-turut (berarti perubahan nyata)

// ===== Variabel global (tidak perlu diubah) =====
float tinggiAir = 0, jarakCm = 0, persen = 0, laju = 0;
bool  adaData = false;
int   hitungLoncat = 0;                       // berapa kali berturut-turut bacaan loncat
// buffer 4 data kiriman terakhir (~60 detik) untuk menghitung laju agar tidak terpengaruh noise
const int NBUF = 4;
float bufTinggi[NBUF]; unsigned long bufWaktu[NBUF]; int nBuf = 0;
unsigned long tUkur = 0, tKirim = 0, tLed = 0;
int status = 0;  // 0 AMAN, 1 WASPADA, 2 BAHAYA
bool led = false;

// ---------------------------------------------------------------------
// Ukur jarak 1 kali. Rumus: jarak = waktu pantul (us) x 0.0343 cm/us / 2
// ---------------------------------------------------------------------
float bacaJarakSekali() {
  digitalWrite(PIN_TRIG, LOW);  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH); delayMicroseconds(10);  // pulsa pemicu 10 us
  digitalWrite(PIN_TRIG, LOW);
  long durasi = pulseIn(PIN_ECHO, HIGH, 30000);         // tunggu pantulan maks 30 ms
  if (durasi == 0) return -1;                           // tidak ada pantulan
  return durasi * 0.0343 / 2.0;
}

// Median dari 5 pengukuran: buang nilai ngawur (ambil nilai tengah)
float bacaJarakMedian() {
  float s[5]; int n = 0;
  for (int i = 0; i < 5; i++) {
    float d = bacaJarakSekali();
    if (d > 2 && d < 400) s[n++] = d;                   // rentang valid sensor
    delay(30);
  }
  if (n == 0) return -1;
  for (int i = 0; i < n - 1; i++)                       // urutkan kecil -> besar
    for (int j = 0; j < n - 1 - i; j++)
      if (s[j] > s[j + 1]) { float t = s[j]; s[j] = s[j + 1]; s[j + 1] = t; }
  return s[n / 2];
}

// LOGIKA KEPUTUSAN (matriks a-i). Baris = zona tinggi, kolom = kecepatan
//               SURUT       LAMBAT        CEPAT
//  AMAN      g. AMAN     a. AMAN       b. WASPADA
//  WASPADA   h. AMAN     c. WASPADA    d. BAHAYA (alarm)
//  BAHAYA    i. AMAN     e. BAHAYA     f. BAHAYA (alarm)
const int MATRIKS[3][3] = { {0, 0, 1},   // zona AMAN    : {surut, lambat, cepat}
                            {0, 1, 2},   // zona WASPADA : {surut, lambat, cepat}
                            {0, 2, 2} }; // zona BAHAYA  : {surut, lambat, cepat}
int klasifikasi(float pct, float lajuCm) {
  int zona = (pct >= BATAS_BAHAYA_PERSEN) ? 2 : (pct >= BATAS_WASPADA_PERSEN) ? 1 : 0; // baris
  int kec  = (lajuCm <= LAJU_SURUT_CM_MNT) ? 0                                        // kolom: surut
           : (lajuCm >= LAJU_CEPAT_CM_MNT) ? 2                                        //        cepat
           : 1;                                                                        //        lambat
  return MATRIKS[zona][kec];                                                          // 0 AMAN, 1 WASPADA, 2 BAHAYA
}

// LED bawaan: mati = AMAN, kedip 1 detik = WASPADA, kedip 0.15 detik = BAHAYA
void updateLed() {
  if (status == 0) { digitalWrite(PIN_LED, LOW); return; }
  unsigned long periode = (status == 2) ? 150 : 1000;
  if (millis() - tLed >= periode) { tLed = millis(); led = !led; digitalWrite(PIN_LED, led); }
}

void sambungWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.print("Menyambung WiFi");
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) { delay(500); Serial.print("."); }
  Serial.println(WiFi.status() == WL_CONNECTED ? " TERHUBUNG" : " GAGAL (cek nama/password, harus 2.4 GHz)");
}

// Kirim ke ThingSpeak. Balasan server = nomor entri; "0" = gagal (key salah / terlalu cepat)
void kirimThingSpeak() {
  sambungWiFi();
  if (WiFi.status() != WL_CONNECTED) return;
  String url = "http://api.thingspeak.com/update?api_key=" + String(WRITE_API_KEY) +
               "&field1=" + String(tinggiAir, 2) +  // Field 1: tinggi air (cm)
               "&field2=" + String(laju, 2) +       // Field 2: laju kenaikan (cm/menit)
               "&field3=" + String(status) +        // Field 3: status 0/1/2
               "&field4=" + String(jarakCm, 2) +    // Field 4: jarak mentah sensor (cm)
               "&field5=" + String(persen, 1) +     // Field 5: persentase isi (%)
               "&status=" + String(status == 2 ? "BAHAYA" : status == 1 ? "WASPADA" : "AMAN"); // teks status
  if (String(LATITUDE).indexOf("ISI_") < 0)                           // kirim koordinat jika sudah diisi
    url += "&lat=" + String(LATITUDE) + "&long=" + String(LONGITUDE);
  HTTPClient http;
  http.begin(url);
  int kode = http.GET();
  String balasan = http.getString();
  http.end();
  Serial.printf(">> Kirim ThingSpeak: HTTP %d, entri = %s %s\n", kode, balasan.c_str(),
                balasan == "0" ? "(GAGAL: cek Write API Key)" : "(OK)");
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_LED, OUTPUT);
  sambungWiFi();
}

void loop() {
  unsigned long now = millis();

  // ---- A. UKUR tiap 1 detik ----
  if (now - tUkur >= INTERVAL_UKUR_MS) {
    tUkur = now;
    float d = bacaJarakMedian();
    if (d < 0) {
      Serial.println("Sensor tidak membaca: cek kabel TRIG/ECHO/VCC/GND");
    } else if (adaData && fabs(d - jarakCm) > LONCAT_MAKS_CM && ++hitungLoncat < KONFIRMASI) {
      Serial.printf("Bacaan %.1f cm diabaikan (loncat, kemungkinan noise)\n", d);   // filter outlier
    } else {
      hitungLoncat = 0;
      jarakCm = adaData ? ALPHA * d + (1 - ALPHA) * jarakCm : d; // penghalus EMA (rata-rata bergerak)
      adaData = true;
      tinggiAir = constrain(TINGGI_SENSOR_CM - jarakCm, 0.0f, KEDALAMAN_BENDUNGAN_CM); // tinggi = jarak sensor-dasar - jarak sensor-air
      persen    = tinggiAir / KEDALAMAN_BENDUNGAN_CM * 100.0;
      status    = klasifikasi(persen, laju);
      Serial.printf("Jarak:%.1f cm | Tinggi:%.1f cm (%.0f%%) | Laju:%.2f cm/mnt | %s\n",
                    jarakCm, tinggiAir, persen, laju,
                    status == 2 ? "BAHAYA" : status == 1 ? "WASPADA" : "AMAN");
    }
  }

  // ---- B. HITUNG LAJU + KIRIM tiap 20 detik ----
  if (adaData && now - tKirim >= INTERVAL_KIRIM_MS) {
    tKirim = now;
    if (nBuf == NBUF) {                                  // geser buffer (buang data paling lama)
      for (int i = 0; i < NBUF - 1; i++) { bufTinggi[i] = bufTinggi[i + 1]; bufWaktu[i] = bufWaktu[i + 1]; }
      nBuf--;
    }
    bufTinggi[nBuf] = tinggiAir; bufWaktu[nBuf] = now; nBuf++;
    if (nBuf >= 2) {                                     // laju = (tinggi sekarang - tinggi ~60 dtk lalu) / selang waktu
      float dtMenit = (bufWaktu[nBuf - 1] - bufWaktu[0]) / 60000.0;
      laju = (bufTinggi[nBuf - 1] - bufTinggi[0]) / dtMenit;
    }
    status = klasifikasi(persen, laju);
    kirimThingSpeak();
  }

  // ---- C. Indikator LED ----
  updateLed();
}

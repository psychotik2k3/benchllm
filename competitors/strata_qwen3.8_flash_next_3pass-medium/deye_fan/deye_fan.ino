/*
 * deye_fan.ino — Simulateur de tachymetre pour onduleur Deye SUN-8K-SG05LP1-EU-AM2-P
 *
 * BUT
 *   Deux ventilateurs Noctua (NF-A9 FLX 92 mm et NF-A6x25 FLX 60 mm) remplacent
 *   les NMB d'origine. Le tachymetre Noctua livre 2 impulsions par tour
 *   (spec Noctua, collecteur ouvert). Le Deye attend les RPM plus eleves des
 *   NMB d'origine. Ce programme :
 *     - mesure la periode du tach de chaque Noctua sur son propre canal,
 *     - reemmet vers le Deye un signal carre 50 % de frequence = f_entree * ratio,
 *     - ratio reglable par canal via interface web, persistant (EEPROM),
 *     - WiFi AP + STA simultanes,
 *     - LED : ALLUMEE = simulation active, ETEINTE = en attente de signal.
 *
 * ARCHITECTURE D'ISOLATION (point critique du cahier des charges)
 *   Toute la chaine tach (mesure des entrees + generation des sorties) vit dans
 *   des ISR IRAM :
 *     - entrees : interruptions GPIO (RISING) sur les broches tach, ISR en IRAM,
 *       filtrage glosseur + mediane 3 en arithmetique entiere 32 bits uniquement ;
 *     - sortie  : timer1 materiel ESP8266 (TIM_DIV16, 0,2 us de resolution) en
 *       mode ONE-SHOT. Chaque basculement re-arme le timer pour la prochaine
 *       echeance absolue du canal le plus proche. Aucune boucle logicielle,
 *       aucun millis() (version slow), aucun delay() dans le chemin critique.
 *   Le serveur web, WiFi, EEPROM, l'affichage ne tournent que dans loop() ;
 *   ils ne partagent avec les ISR que des variables uint32/uint8 volatiles
 *   (lecture/ecriture atomiques sur ESP8266). Le jitter d'entree/sortie du
 *   signal Deye reste de l'ordre de 1-2 us (latence materielle du timer1),
 *   independant de la charge reseau ou d'une requete HTTP.
 *   WiFi.setSleep(false) desactive le modem-sleep qui, sinon, ajoute du jitter.
 *
 * NIVEAUX ELECTRIQUES (voir README.md pour le schema complet)
 *   Entrees : tach Noctua = collecteur ouvert -> pull-up 10k vers 3,3 V +
 *     serie 1k + 100n (filtre RC). Aucune connaissance de la tension Deye requise.
 *   Sorties : collecteur ouvert NPN (BC547) cote du tach Deye : c'est le Deye
 *     qui tire sa propre broche tach vers SA tension interne (3,3 / 5 / 12 V).
 *     Le transistor ne voit que cette tension (Vceo 45 V) -> compatible 3,3, 5
 *     et 12 V sans modification materielle.
 *
 * CARTE : LOLIN(WEMOS) D1 mini (ESP-12S) — Arduino IDE, core ESP8266 >= 2.7
 *   CH1 (92 mm) tach entree : D1 (GPIO5)   sortie : D5 (GPIO14)
 *   CH2 (60 mm) tach entree : D2 (GPIO4)   sortie : D6 (GPIO12)
 *   LED statut : D7 (GPIO13) via 330 ohm (active haute)
 */

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>
#include <EEPROM.h>

// ---------------------------------------------------------------------------
// Brochage
// ---------------------------------------------------------------------------
#define CH1_TACH_PIN  D1   // GPIO5  entree tach Noctua NF-A9 FLX
#define CH2_TACH_PIN  D2   // GPIO4  entree tach Noctua NF-A6x25 FLX
#define CH1_OUT_PIN   D5   // GPIO14 sortie vers broche tach Deye (canal 92 mm)
#define CH2_OUT_PIN   D6   // GPIO12 sortie vers broche tach Deye (canal 60 mm)
#define LED_PIN       D7   // GPIO13 LED de statut

#define CH1_OUT_BIT   (1U << 14)   // masque registre GPIO brut (IRAM-safe)
#define CH2_OUT_BIT   (1U << 12)

#define TACH_PPR      2U           // impulsions par tour (spec Noctua)
#define SIGNAL_TIMEOUT_US  2000000 // 2 s sans impulsion => canal inactif
#define DEBOUNCE_MIN_US    500     // rejet des glitches (< 500 us)
#define PERIOD_MAX_US   1700000    // periode maximale retenue (~17,6 RPM)
#define RATIO_Q         8          // ratio en Q8 : ratio_reel = ratio_q / 256
#define RATIO_Q_MIN     26         // 0,10 minimum
#define RATIO_Q_MAX     2560       // 10,0 maximum

// ---------------------------------------------------------------------------
// Reglages persistants (EEPROM)
// ---------------------------------------------------------------------------
struct Settings {
  uint16_t magic;          // 0xDFE1
  uint16_t ratio1_q;       // canal 1 (92 mm) en Q8
  uint16_t ratio2_q;       // canal 2 (60 mm) en Q8
  char     ssid[33];       // WiFi STA
  char     wpass[65];
  char     apssid[33];     // WiFi AP
  char     appass[65];
};
#define SETTINGS_MAGIC 0xDFE1

// ---------------------------------------------------------------------------
// Etat partage ISR <-> loop (uniquement des entiers 32 bits / 8 bits volatiles)
// ---------------------------------------------------------------------------
volatile uint32_t g_period1 = 0;    // periode tach entree CH1 (us), 0 = inactif
volatile uint32_t g_period2 = 0;
volatile uint32_t g_lastEdge1 = 0;  // derniere impulsion valide (us absolues)
volatile uint32_t g_lastEdge2 = 0;
volatile uint8_t  g_active1 = 0;    // signal present sur CH1
volatile uint8_t  g_active2 = 0;
volatile uint32_t g_ratio1q = 448;  // 1,75 par defaut
volatile uint32_t g_ratio2q = 448;

// Memoire glissant pour la mediane de 3 periodes (par canal)
static uint32_t s_p1a, s_p1b, s_p1c;
static uint32_t s_p2a, s_p2b, s_p2c;

// Echeances absolues des prochains basculements de sortie (us, wrap-safe)
static uint32_t s_evOut1, s_evOut2;

Settings g_set;

// ---------------------------------------------------------------------------
// ISR ENTREE (IRAM) — capture du tach Noctua
// ---------------------------------------------------------------------------
static inline uint32_t median3(uint32_t a, uint32_t b, uint32_t c) {
  return max(min(a, b), min(max(a, b), c));
}

IRAM_ATTR void tachIsr1() {
  uint32_t now = system_get_time();          // micros() brut, IRAM, sans wrap
  uint32_t p   = now - g_lastEdge1;          // arithmetique modulo 2^32
  g_lastEdge1  = now;
  if (p < DEBOUNCE_MIN_US) return;           // glitch / rebond
  if (p > PERIOD_MAX_US) {                   // trou (ventilateur arrete)
    g_period1 = 0;
    g_active1 = 0;
    return;
  }
  s_p1a = s_p1b; s_p1b = s_p1c; s_p1c = p;   // glissement de fenetre
  g_period1 = median3(s_p1a, s_p1b, s_p1c);  // robuste aux pics reseau
  g_active1 = 1;
}

IRAM_ATTR void tachIsr2() {
  uint32_t now = system_get_time();
  uint32_t p   = now - g_lastEdge2;
  g_lastEdge2  = now;
  if (p < DEBOUNCE_MIN_US) return;
  if (p > PERIOD_MAX_US) { g_period2 = 0; g_active2 = 0; return; }
  s_p2a = s_p2b; s_p2b = s_p2c; s_p2c = p;
  g_period2 = median3(s_p2a, s_p2b, s_p2c);
  g_active2 = 1;
}

// ---------------------------------------------------------------------------
// ISR SORTIE (IRAM) — timer1 materiel, one-shot, 0,2 us de resolution
// ---------------------------------------------------------------------------
IRAM_ATTR void outIsr() {
  uint32_t now = system_get_time();

  if (g_active1) {
    if ((int32_t)(now - s_evOut1) >= 0) {            // echeance atteinte
      uint32_t per = g_period1;
      if (per == 0) per = PERIOD_MAX_US;
      uint32_t half = (per >> 1) * 256U / g_ratio1q; // demi-periode de sortie
      if (half < 100) half = 100;                    // sortie plafonnee 5 kHz
      if (GPIO.out & CH1_OUT_BIT) GPIO_REG_WRITE(GPIO_OUT_W1TC_REG, CH1_OUT_BIT);
      else                        GPIO_REG_WRITE(GPIO_OUT_W1TS_REG, CH1_OUT_BIT);
      s_evOut1 = now + half;
    }
  } else {
    s_evOut1 = now + 100000;                         // re-polling 100 ms
  }

  if (g_active2) {
    if ((int32_t)(now - s_evOut2) >= 0) {
      uint32_t per = g_period2;
      if (per == 0) per = PERIOD_MAX_US;
      uint32_t half = (per >> 1) * 256U / g_ratio2q;
      if (half < 100) half = 100;
      if (GPIO.out & CH2_OUT_BIT) GPIO_REG_WRITE(GPIO_OUT_W1TC_REG, CH2_OUT_BIT);
      else                        GPIO_REG_WRITE(GPIO_OUT_W1TS_REG, CH2_OUT_BIT);
      s_evOut2 = now + half;
    }
  } else {
    s_evOut2 = now + 100000;
  }

  int32_t d1 = (int32_t)(s_evOut1 - now);
  int32_t d2 = (int32_t)(s_evOut2 - now);
  int32_t d  = (d1 < d2) ? d1 : d2;
  if (d < 5) d = 5;                                  // au moins 1 us
  timer1_write((uint32_t)d * 5U);                    // us -> ticks de 0,2 us
}

// ---------------------------------------------------------------------------
// Chargement / sauvegarde EEPROM
// ---------------------------------------------------------------------------
void loadSettings() {
  EEPROM.begin(sizeof(Settings));
  EEPROM.get(0, g_set);
  if (g_set.magic != SETTINGS_MAGIC) {
    g_set.magic    = SETTINGS_MAGIC;
    g_set.ratio1_q = 448;                 // 1,75
    g_set.ratio2_q = 448;
    strcpy(g_set.ssid,   "");
    strcpy(g_set.wpass,  "");
    strcpy(g_set.apssid, "DeyeFan-Config");
    strcpy(g_set.appass, "deyefan123");
    EEPROM.put(0, g_set);
    EEPROM.commit();
  }
  g_ratio1q = g_set.ratio1_q;
  g_ratio2q = g_set.ratio2_q;
}

void saveSettings() {
  g_set.ratio1_q = (uint16_t)g_ratio1q;
  g_set.ratio2_q = (uint16_t)g_ratio2q;
  EEPROM.put(0, g_set);
  EEPROM.commit();
}

// ---------------------------------------------------------------------------
// WiFi (AP + STA simultanes, reconnexion non bloquante)
// ---------------------------------------------------------------------------
DNSServer dnsServer;
ESP8266WebServer server(80);
uint32_t s_staRetryMs = 0;

void setupWiFi() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(g_set.apssid, g_set.appass);
  WiFi.softAPIP();                        // 192.168.4.1
  WiFi.setSleep(false);                   // supprime le jitter modem-sleep

  if (strlen(g_set.ssid) > 0) {
    WiFi.begin(g_set.ssid, g_set.wpass);
  }
  s_staRetryMs = millis() + 8000;
  dnsServer.start(DNS_PORT, "*", WiFi.softAPIP()); // portail captif AP
}

void tickWiFi() {
  dnsServer.processNextRequest();
  if (strlen(g_set.ssid) > 0 && WiFi.status() != WL_CONNECTED) {
    if ((int32_t)(millis() - s_staRetryMs) >= 0) {
      WiFi.disconnect();
      WiFi.begin(g_set.ssid, g_set.wpass);
      s_staRetryMs = millis() + 15000;
    }
  }
}

// ---------------------------------------------------------------------------
// Interface web
// ---------------------------------------------------------------------------
const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html><html><head><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1">
<title>Deye Fan Tacho Simulator</title>
<style>body{font-family:sans-serif;margin:1em;background:#20242a;color:#e8eaed}
h1{font-size:1.3em}table{border-collapse:collapse;width:100%;max-width:640px}
td,th{padding:.4em .6em;border-bottom:1px solid #3a3f46;text-align:left}
.on{color:#4caf50;font-weight:bold}.off{color:#f44336}
input[type=number]{width:6em}button{padding:.4em 1em}
.box{background:#2a2f37;padding:1em;border-radius:8px;max-width:640px;margin-bottom:1em}</style></head><body>
<h1>Simulateur tachymetre Deye — Noctua</h1>
<div class=box><table><tr><th>Canal</th><th>RPM lus</th><th>RPM simules</th><th>Etat</th></tr>
<tr><td>1 (92 mm)</td><td id=r1>-</td><td id=s1>-</td><td id=a1>-</td></tr>
<tr><td>2 (60 mm)</td><td id=r2>-</td><td id=s2>-</td><td id=a2>-</td></tr></table></div>
<div class=box><h3>Ratios (valables immediatement, sauvegardes)</h3>
CH1: <input id=v1 type=number step=0.05 min=0.1 max=10>
<button onclick=setRatio(1)>OK</button><br><br>
CH2: <input id=v2 type=number step=0.05 min=0.1 max=10>
<button onclick=setRatio(2)>OK</button></div>
<div class=box><h3>WiFi (STA)</h3>
SSID: <input id=ssid><br>Mot de passe: <input id=wpass type=password><br>
<button onclick=setWifi()>Connecter & sauvegarder</button></div>
<div class=box><h3>AP</h3>SSID: <span id=aps>-</span> — IP: <span id=apip>-</span><br>
STA IP: <span id=stip>-</span> — Uptime: <span id=up>-</span></div>
<script>
async function refresh(){
 const r=await fetch('/api/status');const j=await r.json();
 r1.textContent=j.ch1.rpm; s1.textContent=j.ch1.sim;
 a1.innerHTML=j.ch1.active?'<span class=on>SIMULATION</span>':'<span class=off>attente</span>';
 r2.textContent=j.ch2.rpm; s2.textContent=j.ch2.sim;
 a2.innerHTML=j.ch2.active?'<span class=on>SIMULATION</span>':'<span class=off>attente</span>';
 v1.value=j.ch1.ratio; v2.value=j.ch2.ratio;
 aps.textContent=j.apssid; apip.textContent=j.apip; stip.textContent=j.staip;
 up.textContent=j.uptime+' s';
 ssid.placeholder=j.ssid; wpass.placeholder='****';
}
async function setRatio(ch){
 const v=ch==1?v1.value:v2.value;
 await fetch('/api/ratio?ch='+ch+'&v='+encodeURIComponent(v));refresh();
}
async function setWifi(){
 await fetch('/api/wifi?ssid='+encodeURIComponent(ssid.value)+'&pass='+encodeURIComponent(wpass.value));
 setTimeout(refresh,3000);
}
refresh();setInterval(refresh,1000);
</script></body></html>)rawliteral";

void jsonStatus(String& out) {
  uint32_t p1 = g_period1, p2 = g_period2;
  uint32_t r1q = g_ratio1q, r2q = g_ratio2q;
  uint32_t rpm1 = p1 ? (60000000UL / (p1 * TACH_PPR)) : 0;
  uint32_t rpm2 = p2 ? (60000000UL / (p2 * TACH_PPR)) : 0;
  uint32_t sim1 = (uint32_t)(((uint64_t)rpm1 * r1q) >> RATIO_Q);
  uint32_t sim2 = (uint32_t)(((uint64_t)rpm2 * r2q) >> RATIO_Q);
  out.reserve(400);
  out = "{";
  out += "\"ch1\":{\"rpm\":" + String(rpm1) + ",\"sim\":" + String(sim1) +
         ",\"ratio\":" + String(r1q / 256.0, 2) + ",\"active\":" + (g_active1 ? "true" : "false") + "}";
  out += ",\"ch2\":{\"rpm\":" + String(rpm2) + ",\"sim\":" + String(sim2) +
         ",\"ratio\":" + String(r2q / 256.0, 2) + ",\"active\":" + (g_active2 ? "true" : "false") + "}";
  out += ",\"apssid\":\"" + String(g_set.apssid) + "\"";
  out += ",\"apip\":\"" + WiFi.softAPIP().toString() + "\"";
  out += ",\"staip\":\"" + WiFi.localIP().toString() + "\"";
  out += ",\"ssid\":\"" + String(g_set.ssid) + "\"";
  out += ",\"uptime\":" + String(millis() / 1000);
  out += "}";
}

void handleIndex()  { server.send_P(200, "text/html", INDEX_HTML); }
void handleStatus() { String j; jsonStatus(j); server.send(200, "application/json", j); }

void handleRatio() {
  int ch = server.arg("ch").toInt();
  float v = server.arg("v").toFloat();
  if (v < 0.1f) v = 0.1f;
  if (v > 10.0f) v = 10.0f;
  uint32_t q = (uint32_t)(v * 256.0f + 0.5f);
  if (q < RATIO_Q_MIN) q = RATIO_Q_MIN;
  if (q > RATIO_Q_MAX) q = RATIO_Q_MAX;
  if (ch == 2) g_ratio2q = q; else g_ratio1q = q;
  saveSettings();
  handleStatus();
}

void handleWifi() {
  const String s = server.arg("ssid");
  const String p = server.arg("pass");
  if (s.length() > 0 && s.length() < 32) {
    strncpy(g_set.ssid, s.c_str(), 32); g_set.ssid[32] = 0;
    strncpy(g_set.wpass, p.c_str(), 64); g_set.wpass[64] = 0;
    EEPROM.put(0, g_set);
    EEPROM.commit();
    WiFi.disconnect();
    WiFi.begin(g_set.ssid, g_set.wpass);
    s_staRetryMs = millis() + 15000;
  }
  handleStatus();
}

// ---------------------------------------------------------------------------
// setup / loop
// ---------------------------------------------------------------------------
void setup() {
  pinMode(CH1_TACH_PIN, INPUT);   // pull-up externe 10k sur le circuit
  pinMode(CH2_TACH_PIN, INPUT);
  pinMode(CH1_OUT_PIN, OUTPUT);
  pinMode(CH2_OUT_PIN, OUTPUT);
  digitalWrite(CH1_OUT_PIN, LOW); // transistor de sortie bloque au demarrage
  digitalWrite(CH2_OUT_PIN, LOW);
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  loadSettings();

  attachInterrupt(digitalPinToInterrupt(CH1_TACH_PIN), tachIsr1, RISING);
  attachInterrupt(digitalPinToInterrupt(CH2_TACH_PIN), tachIsr2, RISING);

  uint32_t now = system_get_time();
  s_evOut1 = now + 100000;
  s_evOut2 = now + 100000;
  timer1_isr_init();
  timer1_attachInterrupt(outIsr);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_SINGLE); // 5 MHz, one-shot
  timer1_write(500000);

  setupWiFi();
  server.on("/", handleIndex);
  server.on("/api/status", handleStatus);
  server.on("/api/ratio", handleRatio);
  server.on("/api/wifi", handleWifi);
  server.onNotFound(handleIndex);   // portail captif AP
  server.begin();
}

void loop() {
  server.handleClient();
  tickWiFi();

  // Timeout d'entree (double filet de securite hors ISR)
  uint32_t now = system_get_time();
  if (g_active1 && (int32_t)(now - g_lastEdge1) > SIGNAL_TIMEOUT_US) {
    g_active1 = 0; g_period1 = 0;
  }
  if (g_active2 && (int32_t)(now - g_lastEdge2) > SIGNAL_TIMEOUT_US) {
    g_active2 = 0; g_period2 = 0;
  }

  // LED : allumee si au moins un canal simule activement
  digitalWrite(LED_PIN, (g_active1 || g_active2) ? HIGH : LOW);

  ESP.wdtFeed();
}

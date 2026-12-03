/******************************************************************************
 * deye_fan.ino — Simulateur de tachymetre pour ventilateurs Noctua
 *                sur onduleur Deye SUN-8K-SG05LP1-EU-AM2-P
 *
 * BUT: les 2 ventilateurs d'origine (NMB 06025VE-12N-CL 60 mm ~7000 RPM /
 * 09225VE-12N-CU 92 mm ~4500 RPM) sont remplaces par des Noctua
 * NF-A6x25-FLX (~3000 RPM) et NF-A9-FLX (~1800 RPM), doubles pour
 * compenser leur debit. L'onduleur surveille le signal tach de chaque
 * connecteur: ce module lit le tach reel des Noctua et re-emet vers
 * l'onduleur un tach dont la frequence est multipliee par un ratio
 * reglable, pour qu'il voie les RPM "d'origine".
 *
 * CARTE   : LOLIN(WEMOS) D1 mini (ESP-12S / ESP8266), core Arduino >= 3.0
 * FICHIER : un seul .ino, ZERO library externe (WiFi, WebServer, EEPROM
 *           fournis avec le core ESP8266).
 *
 * PINOUT (broches Arduino / etiquette Wemos):
 *   D5 (GPIO14) : entree tach canal A (Noctua 9 cm)  — pull-up 10k -> 3V3
 *   D6 (GPIO12) : entree tach canal B (Noctua 6 cm)  — pull-up 10k -> 3V3
 *   D7 (GPIO13) : sortie tach simulee canal A -> base R 1k -> NPN collecteur
 *   D8 (GPIO15) : sortie tach simulee canal B -> base R 1k -> NPN collecteur
 *                 (GPIO15 a un pull-down interne: transistor bloque au boot,
 *                 ligne tach Deye laisse a son pull-up = etat "ventilateur OK")
 *   D4 (GPIO2)  : LED de statut (anode -> R 1k -> GND, active HIGH)
 *
 * ARCHITECTURE D'ISOLATION (exigence cle):
 *   1. GENERATION DES SORTIES = timer materiel 1 uniquement.
 *      L'ISR timer1 (IRAM_ATTR, executee depuis la RAM critique, jamais
 *      depuis la flash) bascule les 2 broches de sortie avec un
 *      accumulateur de phase Q20 quantifie a 12,5 ns (80 MHz, prescale /1).
 *      Le loop() (HTTP, JSON, WiFi, EEPROM) ne touche JAMAIS D7/D8: une
 *      requete, un scan RF ou un commit flash ne deplace aucune frontiere.
 *      Le timer1 est un peripherique materiel autonome, arme en 23 bits:
 *      sa frequence reste exacte meme quand la pile WiFi monopolise le
 *      CPU pendant des dizaines de ms.
 *   2. MESURE DES ENTREES = ISR GPIO (IRAM) + timer 2 configure en
 *      compteur libre 32 bits (T2V, 80 MHz, jamais utilise par le core).
 *      Chaque front montant est horodate a ±12,5 ns; la periode est
 *      filtree par une EMA entiere calculee DANS l'ISR, donc independante
 *      du loop() (qui peut etre bloque par un send() HTTP).
 *   3. Echanges loop() <-> ISR: variables 32 bits "volatile" (lecture/
 *      ecriture atomiques sur Xtensa) + compteur de fronts comme heartbeat.
 *
 * PERSISTANCE: ratios + identifiants WiFi en EEPROM (flash emulate).
 * WiFi: AP (toujours actif) + STA (optionnel) simultanes (WIFI_AP_STA).
 * WiFi.setSleep(false) supprime les reveils DTIM qui ajoutent du jitter
 * IRQ. Le seul moment ou l'ISR timer1 peut etre retarde de qq centaines de
 * µs est le commit EEPROM (clic utilisateur, jamais pendant une requete).
 ******************************************************************************/

#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <ESP8266WebServer.h>
#include <EEPROM.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Brochage
// ---------------------------------------------------------------------------
#define PIN_TACH_IN_A   D5    // GPIO14 — tach Noctua 9 cm (entree)
#define PIN_TACH_IN_B   D6    // GPIO12 — tach Noctua 6 cm (entree)
#define PIN_TACH_OUT_A  D7    // GPIO13 — tach simule canal A (vers Deye)
#define PIN_TACH_OUT_B  D8    // GPIO15 — tach simule canal B (vers Deye)
#define PIN_LED         D4    // GPIO2  — LED de statut (active HIGH)

#define BIT_OUT_A       (1UL << 13)   // bits GPIO pour GPOS / GPOC
#define BIT_OUT_B       (1UL << 15)
#define BIT_LED         (1UL << 2)

// ---------------------------------------------------------------------------
// Constantes de temps / bornes
// ---------------------------------------------------------------------------
#define FIRMWARE_VERSION "1.0.0"

// Timer1: prescale /1 => 1 tick = 12,5 ns a 80 MHz.
// Periode ISR = 100 us = 8000 ticks (23 bits OK). Frontiere de sortie
// quantifiee a 12,5 ns soit ~0,0004 % sur 33 ms — tres en dessous du
// seuil de declenchement des alarmes tach de l'onduleur.
#define TICKS_PER_US    80UL
#define TICK_TICKS      8000UL

// Phase Q20: un tour de 2^20 = une periode de sortie. Un seul carry par
// tick est garanti car la periode emise n'est jamais sous OUT_PERIOD_MIN
// (160 us > 100 us): inc = 104857600/160 = 655360 < 2^20.
#define PHASE_Q         20
#define PHASE_ONE       (1UL << PHASE_Q)          // 2^20
#define PHASE_HALF      (1UL << (PHASE_Q - 1))    // 2^19
#define PHASE_MASK      (PHASE_ONE - 1)

// Fenetre de plausibilite d'une periode tach mesuree (microsecondes):
// 2 ms = 30 000 RPM (impossible) a 1,5 s = 40 RPM. Hors fenetre = jete
// (parasite, relance du ventilateur au demarrage).
#define PERIOD_MIN_US   2000UL
#define PERIOD_MAX_US   1500000UL

// Anti-rebond: 2 fronts montants a moins de 5 ms = un seul (collecteur
// ouvert au bord lent + rayonnement du bus DC de l'onduleur).
#define DEBOUNCE_US     5000UL
#define DEBOUNCE_TICKS  (DEBOUNCE_US * TICKS_PER_US)

// "Signal absent" si aucun front pendant ce delai (ms).
#define STALE_TIMEOUT_MS 1500UL

// Ratio reglable par canal (interface web, x100): 1.00 ... 10.00.
#define RATIO_MIN       100
#define RATIO_MAX       1000

// Periode emise clampée: 160 us = 6250 Hz = 375 000 RPM simules max
// (limite physique du schema de phase) a 500 ms = 120 RPM min.
#define OUT_PERIOD_MIN  160UL
#define OUT_PERIOD_MAX  500000UL

// EMA de la periode mesuree: alpha = 1/16 (IIR entier, sans flottant).
#define EMA_SHIFT       4

// EEPROM
#define EEPROM_SIZE     512
#define CFG_MAGIC       0xDE7Eu
#define CFG_VERSION     1

// ---------------------------------------------------------------------------
// Configuration persistante
// ---------------------------------------------------------------------------
struct Config {
  uint16_t magic;          // signature
  uint16_t version;        // version du format
  uint16_t ratioA;         // canal A (9 cm) x100 (250 = 2.50)
  uint16_t ratioB;         // canal B (6 cm) x100
  char     ssid[33];       // STA: SSID ('\0' = desactive)
  char     pass[65];       // STA: cle WPA
  uint16_t crc;            // CRC16 du reste
};

// ---------------------------------------------------------------------------
// Etat d'un canal (partage ISR <-> loop)
// ---------------------------------------------------------------------------
struct Channel {
  // —— ecrits par l'ISR GPIO, lus par le loop() ——
  volatile uint32_t periodUs;         // periode tach mesuree, EMA (0=inconnu)
  volatile uint32_t edgeCount;        // fronts montants vus (heartbeat)
  volatile uint8_t  haveEdge;         // 1 des qu'une periode plausible existe

  // —— ecrits par le loop(), lus par l'ISR timer1 (32 bits atomiques) ——
  volatile uint32_t outPeriodUs;      // periode emise vers l'onduleur (us)
  volatile uint8_t  simActive;        // 1 = simulation active, 0 = attente

  // —— horodatages utilises uniquement dans l'ISR GPIO ——
  volatile uint32_t lastRiseTicks;    // T2V du dernier front montant
  volatile uint32_t lastCaptureTicks; // T2V du dernier front non rebond

  // —— usage loop() uniquement ——
  uint32_t lastEdgeCount;
  uint32_t lastEdgeMs;
  uint8_t  stale;
};

static Channel g_chA;
static Channel g_chB;

// Phases de sortie: manipulees uniquement dans l'ISR timer1 (Q20).
static volatile uint32_t g_phaseA = 0;
static volatile uint32_t g_phaseB = 0;

// Increment de phase par tick, recalcule hors ISR (division 64 bits) a
// chaque changement de periode; lecture/ecriture 32 bits atomiques.
static volatile uint32_t g_incA = 0;
static volatile uint32_t g_incB = 0;

// Compteur de ticks timer1 (100 us) — horloge des clignotements LED dans
// l'ISR (millis() n'est pas IRAM-safe: jamais appelee depuis une ISR).
static volatile uint32_t g_tickCount = 0;

static Config   g_cfg;
static uint32_t g_bootMs           = 0;
static uint8_t  g_staWantReconnect = 0;
static uint32_t g_staLastRetryMs   = 0;

static ESP8266WebServer g_server(80);

// ---------------------------------------------------------------------------
// CRC16 CCITT (sans table — 512 octets, negligeable)
// ---------------------------------------------------------------------------
static uint16_t crc16(const uint8_t* data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= (uint16_t)data[i] << 8;
    for (int b = 0; b < 8; b++)
      crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

// ---------------------------------------------------------------------------
// EEPROM: chargement / sauvegarde
// ---------------------------------------------------------------------------
static void configLoad() {
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.get(0, g_cfg);

  uint16_t stored = g_cfg.crc;
  g_cfg.crc = 0;
  uint16_t calc = crc16(reinterpret_cast<const uint8_t*>(&g_cfg), sizeof(g_cfg));
  g_cfg.crc = stored;

  if (g_cfg.magic != CFG_MAGIC || g_cfg.version != CFG_VERSION || calc != stored) {
    // Premier demarrage / donnees corrompues: valeurs par defaut derivees
    // des RPM nominaux — NF-A9 1800 RPM x 2.50 = 4500 (regime NMB 9 cm);
    // NF-A6x25 3000 RPM x 2.33 = ~7000 (regime NMB 6 cm).
    g_cfg.magic   = CFG_MAGIC;
    g_cfg.version = CFG_VERSION;
    g_cfg.ratioA  = 250;
    g_cfg.ratioB  = 233;
    g_cfg.ssid[0] = '\0';
    g_cfg.pass[0] = '\0';
    g_cfg.crc = crc16(reinterpret_cast<const uint8_t*>(&g_cfg), sizeof(g_cfg));
    EEPROM.put(0, g_cfg);
    EEPROM.commit();
  }
  if (g_cfg.ratioA < RATIO_MIN) g_cfg.ratioA = RATIO_MIN;
  if (g_cfg.ratioA > RATIO_MAX) g_cfg.ratioA = RATIO_MAX;
  if (g_cfg.ratioB < RATIO_MIN) g_cfg.ratioB = RATIO_MIN;
  if (g_cfg.ratioB > RATIO_MAX) g_cfg.ratioB = RATIO_MAX;
}

static void configSave() {
  g_cfg.crc = crc16(reinterpret_cast<const uint8_t*>(&g_cfg), sizeof(g_cfg));
  EEPROM.put(0, g_cfg);
  EEPROM.commit();   // uniquement sur clic utilisateur, jamais en ISR
}

// ---------------------------------------------------------------------------
// Calcul d'increment de phase (hors ISR, division 64 bits)
//   inc = TICK_TICKS * 2^20 / (periode_en_ticks)
// periode_en_ticks = periode_us * 80. Garde: inc < 2^20 car
// periode >= 160 us > 100 us (periode ISR).
// ---------------------------------------------------------------------------
static void computeInc(Channel& ch, volatile uint32_t* incOut) {
  uint32_t p = ch.outPeriodUs;
  if (p < OUT_PERIOD_MIN) p = OUT_PERIOD_MIN;
  if (p > OUT_PERIOD_MAX) p = OUT_PERIOD_MAX;
  ch.outPeriodUs = p;
  uint64_t ticks = (uint64_t)p * TICKS_PER_US;
  uint64_t inc   = ((uint64_t)TICK_TICKS << PHASE_Q) / ticks;
  *incOut = (uint32_t)(inc ? inc : 1);
}

static void applyOutPeriod(Channel& ch, uint32_t periodUs, volatile uint32_t* incOut) {
  ch.outPeriodUs = periodUs;          // volatile 32 bits: ecriture atomique
  computeInc(ch, incOut);
}

// ---------------------------------------------------------------------------
// ISR GPIO — mesure des entrees tach (100% IRAM, aucun appel externe)
// ---------------------------------------------------------------------------
// Le core ESP8266 partage le vecteur d'interruption GPIO et dispatche
// vers ces callbacks; l'acquisition T2V se fait au plus pres du front.
void IRAM_ATTR gpioIsrA() {
  uint32_t now = T2V;                          // compteur libre 80 MHz
  if (now - g_chA.lastCaptureTicks >= DEBOUNCE_TICKS) {
    uint32_t dTicks = now - g_chA.lastRiseTicks;
    g_chA.lastCaptureTicks = now;
    g_chA.lastRiseTicks    = now;
    uint32_t dUs = dTicks / TICKS_PER_US;      // /80: multi-pli par constante
    if (dUs >= PERIOD_MIN_US && dUs <= PERIOD_MAX_US) {
      if (g_chA.periodUs == 0) g_chA.periodUs = dUs;
      else g_chA.periodUs += (uint32_t)((int32_t)(dUs - g_chA.periodUs) >> EMA_SHIFT);
      g_chA.haveEdge = 1;
    }
    g_chA.edgeCount++;
  }
}

void IRAM_ATTR gpioIsrB() {
  uint32_t now = T2V;
  if (now - g_chB.lastCaptureTicks >= DEBOUNCE_TICKS) {
    uint32_t dTicks = now - g_chB.lastRiseTicks;
    g_chB.lastCaptureTicks = now;
    g_chB.lastRiseTicks    = now;
    uint32_t dUs = dTicks / TICKS_PER_US;
    if (dUs >= PERIOD_MIN_US && dUs <= PERIOD_MAX_US) {
      if (g_chB.periodUs == 0) g_chB.periodUs = dUs;
      else g_chB.periodUs += (uint32_t)((int32_t)(dUs - g_chB.periodUs) >> EMA_SHIFT);
      g_chB.haveEdge = 1;
    }
    g_chB.edgeCount++;
  }
}

// ---------------------------------------------------------------------------
// ISR timer1 — GENERATION des 2 signaux de sortie (100% IRAM)
// ---------------------------------------------------------------------------
// UNIQUE endroit qui ecrit sur D7/D8. ~20 instructions: aucun appel de
// fonction, aucune allocation, aucun acces flash — insensible au WiFi,
// au serveur web et au scheduler.
//   carry bit 20 => debut de periode -> sortie HIGH (GPOS)
//   bit 19       => mi-periode       -> sortie LOW  (GPOC)
// Duty 50 %, frontieres a ±12,5 ns pres.
void IRAM_ATTR timer1Isr() {
  timer1_write(TICK_TICKS);                // re-arme l'auto-reload 23 bits
  g_tickCount++;

  uint32_t ph = g_phaseA + g_incA;
  if (ph & PHASE_ONE) {
    ph &= PHASE_MASK;
    GPOS = BIT_OUT_A;
  } else if (ph & PHASE_HALF) {
    GPOC = BIT_OUT_A;
  }
  g_phaseA = ph;

  ph = g_phaseB + g_incB;
  if (ph & PHASE_ONE) {
    ph &= PHASE_MASK;
    GPOS = BIT_OUT_B;
  } else if (ph & PHASE_HALF) {
    GPOC = BIT_OUT_B;
  }
  g_phaseB = ph;

  // LED de statut (horloge = compteur de ticks ISR, jamais millis()):
  //   fixe          = les 2 canaux simulent          -> "je triche activement"
  //   clignote ~0,4s = au moins 1 canal en attente
  //   clignote ~0,8s = aucun canal                   -> "attente signal"
  uint8_t both = g_chA.simActive && g_chB.simActive;
  uint8_t any  = g_chA.simActive || g_chB.simActive;
  uint8_t on;
  if (both)      on = 1;
  else if (any)  on = (g_tickCount >> 11) & 1;   // 2048 x 100 us = 0,205 s / phase
  else           on = (g_tickCount >> 12) & 1;   // 0,41 s / phase
  if (on) GPOS = BIT_LED;
  else    GPOC = BIT_LED;
}

// ---------------------------------------------------------------------------
// Demarrage des timers materiels
// ---------------------------------------------------------------------------
static void timersBegin() {
  // Timer 2: compteur libre 32 bits montants a 80 MHz (prescale /1,
  // auto-reload a 0 au wrap, interruption desarmee). Le core n'utilise
  // jamais T2: parfait horodateur a 12,5 ns pour les ISR GPIO
  // (T2V est en lecture seule: la soustraction non signee gere le wrap).
  T2I = 0;
  T2C = 0;
  T2L = 0;
  T2C = (1 << TCTE) | (1 << TCAR);

  // Timer 1: horloge maitresse des sorties — 12,5 ns x 8000 = 100 us,
  // mode front + auto-reload (TIM_DIV1 / TIM_EDGE / TIM_LOOP).
  timer1_isr_init();
  timer1_attachInterrupt(timer1Isr);
  timer1_enable(TIM_DIV1, TIM_EDGE, TIM_LOOP);
  timer1_write(TICK_TICKS);
}

// ---------------------------------------------------------------------------
// WiFi — AP permanent + STA optionnel, simultanes
// ---------------------------------------------------------------------------
static void wifiBegin() {
  WiFi.persistent(false);           // ne pas re-ecrire la config en flash
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1),
                    IPAddress(192, 168, 4, 1),
                    IPAddress(255, 255, 255, 0));
  String apName = "DEYE-FAN-" + String(ESP.getChipId(), HEX);
  WiFi.softAP(apName.c_str(), "deye12345");
  WiFi.setSleep(false);             // supprime les reveils DTIM (jitter IRQ)
  if (g_cfg.ssid[0] != '\0') {
    WiFi.begin(g_cfg.ssid, g_cfg.pass);   // client DHCP
  }
}

// ---------------------------------------------------------------------------
// Serveur web
// ---------------------------------------------------------------------------
static void handleState() {
  char ra[8], rb[8];
  snprintf(ra, sizeof(ra), "%d.%02d", g_cfg.ratioA / 100, g_cfg.ratioA % 100);
  snprintf(rb, sizeof(rb), "%d.%02d", g_cfg.ratioB / 100, g_cfg.ratioB % 100);

  uint32_t pa = g_chA.periodUs, pb = g_chB.periodUs;
  uint32_t oa = g_chA.outPeriodUs, ob = g_chB.outPeriodUs;

  String j;
  j.reserve(600);
  j = "{";
  j += "\"fw\":\"" FIRMWARE_VERSION "\",";
  j += "\"uptime\":" + String((millis() - g_bootMs) / 1000) + ",";
  j += "\"apIp\":\"" + WiFi.softAPIP().toString() + "\",";
  j += "\"staIp\":\"" + WiFi.localIP().toString() + "\",";
  j += "\"staRssi\":" + String(WiFi.RSSI()) + ",";
  j += "\"staConnected\":" + String(WiFi.status() == WL_CONNECTED ? 1 : 0) + ",";
  j += "\"staSsid\":\"" + String(g_cfg.ssid) + "\",";
  j += "\"channels\":[";
  j += "{\"name\":\"A (Noctua 9 cm)\","
       "\"measRpm\":" + String(pa ? 60000000UL / pa : 0) + ","
       "\"simRpm\":"  + String(oa ? 60000000UL / oa : 0) + ","
       "\"measPeriodUs\":" + String(pa) + ","
       "\"simPeriodUs\":"  + String(oa) + ","
       "\"ratio\":\"" + String(ra) + "\","
       "\"active\":" + String(g_chA.simActive ? 1 : 0) + ","
       "\"stale\":"  + String(g_chA.stale ? 1 : 0) + "},";
  j += "{\"name\":\"B (Noctua 6 cm)\","
       "\"measRpm\":" + String(pb ? 60000000UL / pb : 0) + ","
       "\"simRpm\":"  + String(ob ? 60000000UL / ob : 0) + ","
       "\"measPeriodUs\":" + String(pb) + ","
       "\"simPeriodUs\":"  + String(ob) + ","
       "\"ratio\":\"" + String(rb) + "\","
       "\"active\":" + String(g_chB.simActive ? 1 : 0) + ","
       "\"stale\":"  + String(g_chB.stale ? 1 : 0) + "}";
  j += "]}";
  g_server.send(200, "application/json", j);
}

static void handleSetRatio() {
  String ch = g_server.arg("channel");
  int ratio = g_server.arg("ratio").toInt();      // x100: 250 -> 2.50
  if (ratio < RATIO_MIN) ratio = RATIO_MIN;
  if (ratio > RATIO_MAX) ratio = RATIO_MAX;
  if (ch == "A")      g_cfg.ratioA = (uint16_t)ratio;
  else if (ch == "B") g_cfg.ratioB = (uint16_t)ratio;
  else { g_server.send(400, "text/plain", "channel=A|B requis"); return; }
  configSave();
  g_server.send(200, "text/plain", "OK");
}

static void handleSetWifi() {
  String ssid = g_server.arg("ssid");
  String pass = g_server.arg("pass");
  if (ssid.length() > 32) ssid = ssid.substring(0, 32);
  if (pass.length() > 64) pass = pass.substring(0, 64);
  ssid.toCharArray(g_cfg.ssid, sizeof(g_cfg.ssid));
  pass.toCharArray(g_cfg.pass, sizeof(g_cfg.pass));
  configSave();
  g_staWantReconnect = 1;
  g_server.send(200, "text/html",
    "<!doctype html><meta charset=utf-8><title>WiFi</title>"
    "<p>WiFi enregistre, reconnexion...</p>"
    "<meta http-equiv='refresh' content='3;url=/'>");
}

static const char PAGE[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="fr"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>DEYE Fan Simulator</title>
<style>
 body{font-family:system-ui,Arial,sans-serif;background:#101418;color:#e8edf2;
      margin:1rem auto;max-width:760px;padding:0 1rem}
 h1{font-size:1.3rem;margin-bottom:.2rem} h2{font-size:1rem;margin:.6rem 0 .3rem}
 .grid{display:grid;grid-template-columns:1fr 1fr;gap:.8rem}
 .card{background:#1a2129;border:1px solid #2c3742;border-radius:10px;padding:.8rem}
 .rpm{font-size:2.1rem;font-weight:700;line-height:1.1}
 .small{color:#8fa3b5;font-size:.85rem}
 input[type=number]{width:5.5rem;padding:.3rem;background:#0d1116;
   border:1px solid #2c3742;color:#e8edf2;border-radius:6px}
 input[type=text],input[type=password]{width:100%;padding:.35rem;background:#0d1116;
   border:1px solid #2c3742;color:#e8edf2;border-radius:6px;box-sizing:border-box}
 button{padding:.35rem .9rem;background:#2f81f7;border:0;color:#fff;
   border-radius:6px;cursor:pointer}
 .badge{display:inline-block;padding:.12rem .5rem;border-radius:999px;
   font-size:.75rem;font-weight:600;margin-top:.4rem}
 .ok{background:#1e7d3c;color:#fff}.wait{background:#8a6d1a;color:#fff}
 footer{color:#5c6b78;font-size:.8rem;margin-top:1rem}
</style></head><body>
<h1>DEYE Fan Simulator <span class="small" id="fw"></span></h1>
<p class="small">Tach envoye au Deye = tach Noctua mesure x ratio.
Reglage en direct, sans recompiler ni ouvrir le boitier.</p>
<div class="grid" id="cards"></div>
<h2>Reglage des ratios</h2>
<div class="grid">
 <div class="card"><h2>Canal A — Noctua NF-A9 (9 cm)</h2>
  <label>Ratio x <input type="number" id="ra" min="1" max="10" step="0.05">
  <button onclick="setRatio('A','ra')">Appliquer</button></label></div>
 <div class="card"><h2>Canal B — Noctua NF-A6x25 (6 cm)</h2>
  <label>Ratio x <input type="number" id="rb" min="1" max="10" step="0.05">
  <button onclick="setRatio('B','rb')">Appliquer</button></label></div>
</div>
<h2>WiFi client (optionnel)</h2>
<div class="card">
 <label>SSID <input type="text" id="ssid" maxlength="32"></label><br><br>
 <label>Cle <input type="password" id="pass" maxlength="64"></label><br><br>
 <button onclick="setWifi()">Enregistrer</button>
 <span class="small">SSID vide = STA desactive. Le point d'acces
 <b>DEYE-FAN-xxxx</b> / <b>deye12345</b> reste toujours actif.</span>
</div>
<footer><span id="net"></span><br>Ratios + WiFi persistes en flash;
relus a chaque remise sous tension de l'onduleur.</footer>
<script>
function render(d){
  document.getElementById('fw').textContent='v'+d.fw+' — uptime '+d.uptime+' s';
  let h='';
  d.channels.forEach(c=>{
    h+='<div class="card"><h2>'+c.name+'</h2>'
     +'<div class="rpm">'+c.measRpm+' <span class="small">RPM lus</span></div>'
     +'<div class="rpm">'+c.simRpm+' <span class="small">RPM simules</span></div>'
     +'<div class="small">periode lue '+(c.measPeriodUs/1000).toFixed(1)+' ms — '
     +'emise '+(c.simPeriodUs/1000).toFixed(3)+' ms — ratio x'+c.ratio+'</div>'
     +(c.active?'<span class="badge ok">SIMULATION ACTIVE</span>'
               :'<span class="badge wait">ATTENTE SIGNAL</span>')
     +'</div>';
  });
  document.getElementById('cards').innerHTML=h;
  if(document.activeElement.tagName!=='INPUT'){
    document.getElementById('ra').value=d.channels[0].ratio;
    document.getElementById('rb').value=d.channels[1].ratio;
  }
  if(document.activeElement.tagName!=='INPUT')
    document.getElementById('ssid').value=d.staSsid;
  document.getElementById('net').innerHTML='AP '+d.apIp
    +(d.staConnected?' — STA '+d.staIp+' (RSSI '+d.staRssi+' dBm)'
                    :' — STA deconnecte / non configure');
}
async function refresh(){
  try{const r=await fetch('/api/state');render(await r.json());}catch(e){}
}
function setRatio(ch,id){
  const v=Math.round(parseFloat(document.getElementById(id).value)*100);
  if(isNaN(v))return;
  fetch('/set?channel='+ch+'&ratio='+v).then(refresh);
}
function setWifi(){
  const s=document.getElementById('ssid').value;
  const p=document.getElementById('pass').value;
  fetch('/wifi?ssid='+encodeURIComponent(s)+'&pass='+encodeURIComponent(p))
    .then(()=>setTimeout(refresh,2500));
}
setInterval(refresh,1000);refresh();
</script></body></html>)rawliteral";

static void handleRoot()     { g_server.send_P(200, "text/html", PAGE); }
static void handleNotFound() { g_server.send(404, "text/plain", "introuvable"); }

// ---------------------------------------------------------------------------
// Metier d'un canal (loop, hors chemin critique de generation)
// ---------------------------------------------------------------------------
static void updateChannel(Channel& ch, uint16_t ratio, uint32_t nowMs,
                          volatile uint32_t* incOut) {
  // Battement: au moins un front vu dans STALE_TIMEOUT_MS => signal present.
  if (ch.edgeCount != ch.lastEdgeCount) {
    ch.lastEdgeCount = ch.edgeCount;
    ch.lastEdgeMs    = nowMs;
    ch.stale         = 0;
  } else if (ch.haveEdge && (nowMs - ch.lastEdgeMs) > STALE_TIMEOUT_MS) {
    ch.stale = 1;
  }

  uint8_t active = ch.haveEdge && !ch.stale && ch.periodUs != 0;
  ch.simActive   = active;

  if (active) {
    // periode emise = periode lue / ratio (x100, arondi au plus proche)
    uint32_t p = (uint32_t)(((uint64_t)ch.periodUs * 100ULL + ratio / 2) / ratio);
    applyOutPeriod(ch, p, incOut);
  }
  // Si le tach Noctua disparait: la derniere periode valide continue d'etre
  // emise par le timer1. L'onduleur voit un RPM fige au lieu d'un tach a
  // zero => pas d'alarme "ventilateur arrete" pendant un demarrage differe
  // des deux connecteurs.
}

// ---------------------------------------------------------------------------
// setup / loop
// ---------------------------------------------------------------------------
void setup() {
  g_bootMs = millis();

  // Entrees tach: Noctua = collecteur ouvert; pull-up externe 10k vers 3V3
  // (+ pull-up interne 3,3 V en secours). Niveau toujours <= 3,3 V cote ESP.
  pinMode(PIN_TACH_IN_A, INPUT_PULLUP);
  pinMode(PIN_TACH_IN_B, INPUT_PULLUP);

  // Sorties: 3,3 V cote ESP, mais cote Deye c'est le collecteur ouvert du
  // transistor qui laisse la broche tach de l'onduleur (pull-up interne
  // 3,3/5/12 V inconnu) remonter librement — compatible dans les 3 cas.
  pinMode(PIN_TACH_OUT_A, OUTPUT);
  pinMode(PIN_TACH_OUT_B, OUTPUT);
  digitalWrite(PIN_TACH_OUT_A, LOW);
  digitalWrite(PIN_TACH_OUT_B, LOW);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  memset(&g_chA, 0, sizeof(g_chA));
  memset(&g_chB, 0, sizeof(g_chB));

  configLoad();

  // Consigne sure avant la 1re mesure: 13,33 ms = 4500 RPM simules
  // (regime nominal NMB 9 cm) — l'onduleur est satisfait des la mise sous
  // tension, avant meme que les Noctua demarrent.
  g_chA.outPeriodUs = 13333;
  g_chB.outPeriodUs = 13333;

  timersBegin();

  g_incA = 0; g_incB = 0;
  computeInc(g_chA, &g_incA);
  computeInc(g_chB, &g_incB);
  g_chA.lastRiseTicks    = T2V;
  g_chB.lastRiseTicks    = T2V;
  g_chA.lastCaptureTicks = 0;
  g_chB.lastCaptureTicks = 0;

  // Fronts montants sur les 2 entrees; le core partage le vecteur GPIO
  // et dispatche vers ces 2 callbacks IRAM.
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_IN_A), gpioIsrA, RISING);
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_IN_B), gpioIsrB, RISING);

  wifiBegin();

  g_server.on("/",          HTTP_GET, handleRoot);
  g_server.on("/api/state", HTTP_GET, handleState);
  g_server.on("/set",       HTTP_GET, handleSetRatio);
  g_server.on("/wifi",      HTTP_GET, handleSetWifi);
  g_server.onNotFound(handleNotFound);
  g_server.begin();
}

void loop() {
  // Tout ce bloc peut etre retarde par le WiFi/HTTP: AUCUN impact sur les
  // frontieres emises (timer1 materiel) ni sur l'horodatage des entrees
  // (ISR GPIO + T2V).
  g_server.handleClient();

  uint32_t now = millis();
  updateChannel(g_chA, g_cfg.ratioA, now, &g_incA);
  updateChannel(g_chB, g_cfg.ratioB, now, &g_incB);

  // STA: reessai lent si le reseau disparait (l'AP, lui, ne bouge jamais).
  if (g_staWantReconnect) {
    g_staWantReconnect = 0;
    WiFi.disconnect(true, true);
    if (g_cfg.ssid[0] != '\0') {
      WiFi.mode(WIFI_AP_STA);
      WiFi.begin(g_cfg.ssid, g_cfg.pass);
    } else {
      WiFi.mode(WIFI_AP);
    }
  }
  if (g_cfg.ssid[0] != '\0' && WiFi.status() != WL_CONNECTED
      && (now - g_staLastRetryMs) > 10000) {
    g_staLastRetryMs = now;
    WiFi.disconnect(true, true);
    WiFi.mode(WIFI_AP_STA);
    WiFi.begin(g_cfg.ssid, g_cfg.pass);
  }

  delay(2);   // cede le CPU a la pile WiFi; l'ISR timer1 reste materielle
}

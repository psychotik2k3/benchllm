/*
 * ============================================================================
 *  Deye SUN-8K-SG05LP1-EU-AM2-P — Adaptateur Tachymètre Noctua (ESP8266)
 * ============================================================================
 *  Carte cible : LOLIN(WEMOS) D1 mini (V2.3.0 / ESP-12S / ESP8266)
 *  IDE         : Arduino IDE avec package esp8266 (2.7.x ou 3.x)
 *                Aucune bibliothèque externe requise.
 *
 *  ARCHITECTURE D'ISOLATION TEMPS RÉEL (Zéro jitter WiFi/HTTP) :
 *  -------------------------------------------------------------
 *  1. Lecture des entrées tach (Noctua 9 cm et 6 cm) :
 *     - Interruptions matérielles GPIO (FALLING) en IRAM (IRAM_ATTR).
 *     - Horodatage par compteur de cycles CPU matériel (CCOUNT, 12,5 ns à 80 MHz).
 *     - Filtrage anti-glitch matériel + moyenne exponentielle (EMA) en entiers.
 *     - Calcul du demi-période de sortie directement en virgule fixe Q14
 *       (uniquement multiplication 32 bits + décalages, zéro float, zéro division).
 *
 *  2. Génération des sorties tach simulées (vers onduleur Deye) :
 *     - Timer matériel FRC1 (Timer1) en mode NMI (Non-Maskable Interrupt),
 *       non masquable par le SDK WiFi, la pile TCP/IP ou le serveur HTTP.
 *     - 100 % exécuté en IRAM, accès direct aux registres GPIO (GPOS / GPOC).
 *     - Accumulation de phase exacte sur CCOUNT : zéro dérive de fréquence,
 *       jitter inférieur à 1 µs même sous trafic HTTP/WiFi soutenu.
 *     - Watchdog d'arrêt ventilateur (timeout 1,5 s) intégré dans la NMI.
 *     - Communication 100 % lock-free entre GPIO ISR, Timer1 NMI et loop().
 *
 *  3. Tâches non critiques dans loop() :
 *     - WiFi simultané AP + STA (WIFI_AP_STA) avec reconnexion non bloquante.
 *     - Serveur Web embarqué (interface temps réel + API JSON).
 *     - Persistance EEPROM avec signature magique et CRC32.
 *     - Pilotage de la LED d'état (D4 intégrée + miroir sur D7).
 *
 *  NOTE IMPORTANTE : Ne jamais utiliser analogWrite() ni tone() dans ce sketch,
 *  car ils utilisent également Timer1.
 * ============================================================================
 */

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <EEPROM.h>
#include <math.h>

extern "C" {
  #include "ets_sys.h"
  #include "osapi.h"
}

// ============================================================================
//  BROCHAGE WEMOS D1 MINI V2.3.0 (broches sans conflit de boot-strap)
// ============================================================================
static const uint8_t PIN_IN_CH1  = D5;  // GPIO14 : Entrée tach Noctua 9 cm (NF-A9-FLX)
static const uint8_t PIN_OUT_CH1 = D1;  // GPIO5  : Sortie tach simulée -> NPN Q1 -> Deye 9 cm

static const uint8_t PIN_IN_CH2  = D6;  // GPIO12 : Entrée tach Noctua 6 cm (NF-A6x25-FLX)
static const uint8_t PIN_OUT_CH2 = D2;  // GPIO4  : Sortie tach simulée -> NPN Q2 -> Deye 6 cm

static const uint8_t PIN_LED_INT = LED_BUILTIN; // D4 / GPIO2 (actif BAS)
static const uint8_t PIN_LED_EXT = D7;          // GPIO13 (actif HAUT, LED externe optionnelle)

// ============================================================================
//  CONSTANTES TACHYMÈTRE & TIMING
// ============================================================================
// Ventilateurs PC/industriels 3 broches standard (Noctua & NMB) : 2 impulsions / tour.
// Fréquence (Hz) = RPM * 2 / 60 = RPM / 30.
static const uint32_t PULSES_PER_REV = 2;

// Bornes de ratio configurable
static const float RATIO_MIN = 0.50f;
static const float RATIO_MAX = 10.00f;

// Ratios par défaut :
// - NMB 09225VE (~5600 RPM) / Noctua NF-A9-FLX (1600 RPM) = 3.50
// - NMB 06025VE (~7000 RPM) / Noctua NF-A6x25-FLX (3000 RPM) = 2.33
static const float DEFAULT_RATIO_CH1 = 3.50f;
static const float DEFAULT_RATIO_CH2 = 2.33f;

// Seuils temporels en microsecondes
static const uint32_t MIN_INPUT_PERIOD_US = 1000UL;     // 1 ms -> 30 000 RPM max (filtre anti-glitch)
static const uint32_t MAX_INPUT_PERIOD_US = 250000UL;   // 250 ms -> 120 RPM min mesurable
static const uint32_t FAN_TIMEOUT_US      = 1500000UL;  // 1,5 s sans impulsion -> ventilateur arrêté
static const uint32_t MIN_OUT_HALF_US     = 250UL;      // 250 µs -> 2 kHz / 60 000 RPM plafond sécurité

// Timer1 (FRC1) avec prédiviseur TIM_DIV16 : 80 MHz / 16 = 5 MHz (0,2 µs / tick)
static const uint32_t T1_MIN_TICKS = 25UL;      // 5 µs minimum entre deux NMI
static const uint32_t T1_MAX_TICKS = 250000UL;  // 50 ms maximum (réveil watchdog & détection démarrage)

// ============================================================================
//  CONFIGURATION PERSISTANTE (EEPROM + CRC32)
// ============================================================================
static const uint32_t CONFIG_MAGIC   = 0x44455945UL; // "DEYE"
static const uint16_t CONFIG_VERSION = 1;
static const size_t   EEPROM_SIZE    = 512;

struct Config {
  uint32_t magic;
  uint16_t version;
  uint16_t reserved;
  float    ratioCh1;
  float    ratioCh2;
  char     staSsid[33];
  char     staPass[65];
  char     apSsid[33];
  char     apPass[65];
  uint32_t crc32;
};

static Config g_cfg;

// ============================================================================
//  ÉTAT TEMPS RÉEL DES CANAUX (100 % RAM, LOCK-FREE, ACCÈS ISR/NMI)
// ============================================================================
struct TachChannel {
  // Constantes configurées au démarrage (lecture seule en ISR/NMI)
  uint32_t outMask;

  // Écrit uniquement par loop() lors d'un changement de ratio (atomique 32 bits)
  // halfInvRatioQ14 = round(8192.0 / ratio) = round((2^14 / 2) / ratio)
  // Ainsi : halfPeriodOut = ((periodIn >> 8) * halfInvRatioQ14) >> 6
  volatile uint32_t halfInvRatioQ14;

  // Écrit uniquement par GPIO ISR (onTachEdge)
  volatile uint32_t prevEdgeCycle;
  volatile uint32_t lastEdgeCycle;
  volatile uint32_t avgPeriodCycles;
  volatile uint32_t halfPeriodCycles;
  volatile uint32_t edgeSeq;
  volatile uint8_t  primed;

  // Écrit uniquement par Timer1 NMI (onTimer1NMI)
  volatile uint32_t lastSeenSeq;
  volatile uint32_t nmiLastEdgeCycle;
  volatile uint32_t nextEdgeCycle;
  volatile uint8_t  nmiRunning;
  volatile uint8_t  outState;
};

static TachChannel g_ch[2];

// Constantes de cycles précalculées au démarrage selon F_CPU (80 ou 160 MHz)
static volatile uint32_t g_minInputCycles = 0;
static volatile uint32_t g_maxInputCycles = 0;
static volatile uint32_t g_timeoutCycles  = 0;
static volatile uint32_t g_minOutHalfCycles = 0;
static volatile uint8_t  g_cycleToT1Shift = 4; // 4 à 80 MHz (/16), 5 à 160 MHz (/32)

// ============================================================================
//  SERVEUR WEB & GESTION WIFI
// ============================================================================
static ESP8266WebServer g_server(80);
static unsigned long g_lastStaRetryMs = 0;
static const unsigned long STA_RETRY_INTERVAL_MS = 30000UL;

// ============================================================================
//  FONCTIONS BAS NIVEAU IRAM (ZERO ACCÈS FLASH)
// ============================================================================
static inline uint32_t IRAM_ATTR readCycleCount() {
  uint32_t c;
  asm volatile("rsr %0, ccount" : "=a"(c));
  return c;
}

static inline void IRAM_ATTR handleTachEdge(TachChannel &ch) {
  const uint32_t now = readCycleCount();

  // Si la NMI considère le ventilateur arrêté, on exige 2 fronts valides consécutifs
  // afin d'éliminer tout parasite isolé et tout débordement de CCOUNT (53 s / 26 s).
  if (!ch.nmiRunning) {
    if (!ch.primed) {
      ch.prevEdgeCycle = now;
      ch.primed = 1;
      return;
    }

    const uint32_t dt = now - ch.prevEdgeCycle;
    if (dt < g_minInputCycles) {
      // Impulsion parasite trop courte : on l'ignore
      return;
    }
    if (dt > g_maxInputCycles) {
      // Trop long depuis le premier front : on réamorce sur ce front
      ch.prevEdgeCycle = now;
      return;
    }

    // Deuxième front valide : initialisation immédiate sans rampe lente
    ch.prevEdgeCycle   = now;
    ch.avgPeriodCycles = dt;

    uint32_t half = ((dt >> 8) * ch.halfInvRatioQ14) >> 6;
    if (half < g_minOutHalfCycles) {
      half = g_minOutHalfCycles;
    }

    ch.halfPeriodCycles = half;
    ch.lastEdgeCycle    = now;
    ch.primed           = 0;
    ch.edgeSeq          = ch.edgeSeq + 1;
    return;
  }

  // Ventilateur déjà actif : mesure continue + filtrage EMA (alpha = 1/4)
  const uint32_t dt = now - ch.prevEdgeCycle;
  if (dt < g_minInputCycles) {
    // Glitch électrique : ignoré sans altérer prevEdgeCycle
    return;
  }

  ch.prevEdgeCycle = now;

  if (dt > g_maxInputCycles) {
    // Impulsion manquée ou ralentissement extrême : on ne pollue pas la moyenne
    return;
  }

  // Moyenne mobile exponentielle entière : avg = (3 * avg + dt) / 4
  uint32_t avg = ch.avgPeriodCycles;
  avg = ((avg << 1) + avg + dt) >> 2;
  ch.avgPeriodCycles = avg;

  uint32_t half = ((avg >> 8) * ch.halfInvRatioQ14) >> 6;
  if (half < g_minOutHalfCycles) {
    half = g_minOutHalfCycles;
  }

  ch.halfPeriodCycles = half;
  ch.lastEdgeCycle    = now;
  ch.edgeSeq          = ch.edgeSeq + 1;
}

void IRAM_ATTR onTachEdgeCh1() {
  handleTachEdge(g_ch[0]);
}

void IRAM_ATTR onTachEdgeCh2() {
  handleTachEdge(g_ch[1]);
}

// ============================================================================
//  TIMER1 NMI — GÉNÉRATEUR DE SIGNAUX TACH SANS JITTER (ISOLÉ DU WIFI)
// ============================================================================
void IRAM_ATTR onTimer1NMI() {
  T1I = 0; // Acquitte l'interruption FRC1

  const uint32_t now = readCycleCount();
  const uint8_t  shift = g_cycleToT1Shift;
  uint32_t minNextTicks = T1_MAX_TICKS;

  for (uint8_t i = 0; i < 2; i++) {
    TachChannel &ch = g_ch[i];

    // 1. Vérifie si un nouveau front d'entrée a été capturé par la GPIO ISR
    const uint32_t seq = ch.edgeSeq;
    if (seq != ch.lastSeenSeq) {
      ch.lastSeenSeq      = seq;
      ch.nmiLastEdgeCycle = ch.lastEdgeCycle;
      if (!ch.nmiRunning) {
        ch.nmiRunning    = 1;
        ch.nextEdgeCycle = now; // Démarre immédiatement la sortie
      }
    }

    if (!ch.nmiRunning) {
      // Canal inactif : transistor NPN bloqué (collecteur ouvert = repos)
      if (ch.outState) {
        ch.outState = 0;
        GPOC = ch.outMask;
      }
      continue;
    }

    // 2. Watchdog d'arrêt ventilateur (détection autonome dans la NMI)
    if ((uint32_t)(now - ch.nmiLastEdgeCycle) > g_timeoutCycles) {
      ch.nmiRunning = 0;
      ch.outState   = 0;
      GPOC          = ch.outMask;
      continue;
    }

    const uint32_t half = ch.halfPeriodCycles;
    if (half == 0) {
      continue;
    }

    // 3. Basculement GPIO à échéance exacte (accumulation de phase sur CCOUNT)
    int32_t remaining = (int32_t)(ch.nextEdgeCycle - now);
    if (remaining <= 0) {
      ch.outState ^= 1;
      if (ch.outState) {
        GPOS = ch.outMask;
      } else {
        GPOC = ch.outMask;
      }

      ch.nextEdgeCycle += half;
      remaining = (int32_t)(ch.nextEdgeCycle - now);

      // Si l'échéance est très en retard (ex: forte accélération ou reprise),
      // on resynchronise proprement sur l'instant présent.
      if (remaining <= 0) {
        ch.nextEdgeCycle = now + half;
        remaining = (int32_t)half;
      }
    }

    uint32_t ticks = ((uint32_t)remaining) >> shift;
    if (ticks < T1_MIN_TICKS) {
      ticks = T1_MIN_TICKS;
    }
    if (ticks < minNextTicks) {
      minNextTicks = ticks;
    }
  }

  T1L = (minNextTicks & 0x7FFFFFUL);
}

// ============================================================================
//  OUTILS DE CALCUL & PERSISTANCE EEPROM
// ============================================================================
static uint32_t calcCrc32(const uint8_t *data, size_t len) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t b = 0; b < 8; b++) {
      if (crc & 1) {
        crc = (crc >> 1) ^ 0xEDB88320UL;
      } else {
        crc >>= 1;
      }
    }
  }
  return ~crc;
}

static float clampRatio(float r) {
  if (isnan(r) || isinf(r)) return 1.0f;
  if (r < RATIO_MIN) return RATIO_MIN;
  if (r > RATIO_MAX) return RATIO_MAX;
  return r;
}

static void applyRatiosToChannels() {
  // halfInvRatioQ14 = round(8192 / ratio)
  g_ch[0].halfInvRatioQ14 = (uint32_t)lroundf(8192.0f / g_cfg.ratioCh1);
  g_ch[1].halfInvRatioQ14 = (uint32_t)lroundf(8192.0f / g_cfg.ratioCh2);
}

static void setDefaultConfig() {
  memset(&g_cfg, 0, sizeof(g_cfg));
  g_cfg.magic    = CONFIG_MAGIC;
  g_cfg.version  = CONFIG_VERSION;
  g_cfg.ratioCh1 = DEFAULT_RATIO_CH1;
  g_cfg.ratioCh2 = DEFAULT_RATIO_CH2;
  strlcpy(g_cfg.staSsid, "", sizeof(g_cfg.staSsid));
  strlcpy(g_cfg.staPass, "", sizeof(g_cfg.staPass));
  strlcpy(g_cfg.apSsid,  "DeyeFan-Config", sizeof(g_cfg.apSsid));
  strlcpy(g_cfg.apPass,  "deyefan1234",    sizeof(g_cfg.apPass));
}

static void startTachTimerNMI() {
  timer1_disable();
  ETS_FRC_TIMER1_INTR_ATTACH(NULL, NULL);
  ETS_FRC_TIMER1_NMI_INTR_ATTACH(onTimer1NMI);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_SINGLE);
  timer1_write(500); // Premier déclenchement dans 100 µs
}

static void stopTachTimerNMI() {
  timer1_disable();
}

static bool saveConfig() {
  g_cfg.magic   = CONFIG_MAGIC;
  g_cfg.version = CONFIG_VERSION;
  g_cfg.crc32   = calcCrc32(reinterpret_cast<const uint8_t *>(&g_cfg),
                            sizeof(Config) - sizeof(uint32_t));

  // Mise en pause très brève (~10 ms) du Timer1 uniquement lors d'une écriture
  // Flash explicite par l'utilisateur (jamais durant le trafic HTTP normal).
  stopTachTimerNMI();
  EEPROM.put(0, g_cfg);
  bool ok = EEPROM.commit();
  startTachTimerNMI();
  return ok;
}

static void loadConfig() {
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.get(0, g_cfg);

  const uint32_t expectedCrc = calcCrc32(reinterpret_cast<const uint8_t *>(&g_cfg),
                                         sizeof(Config) - sizeof(uint32_t));

  bool valid = (g_cfg.magic == CONFIG_MAGIC) &&
               (g_cfg.version == CONFIG_VERSION) &&
               (g_cfg.crc32 == expectedCrc);

  if (!valid) {
    setDefaultConfig();
    saveConfig();
  } else {
    g_cfg.ratioCh1 = clampRatio(g_cfg.ratioCh1);
    g_cfg.ratioCh2 = clampRatio(g_cfg.ratioCh2);
    g_cfg.staSsid[sizeof(g_cfg.staSsid) - 1] = '\0';
    g_cfg.staPass[sizeof(g_cfg.staPass) - 1] = '\0';
    g_cfg.apSsid[sizeof(g_cfg.apSsid) - 1]   = '\0';
    g_cfg.apPass[sizeof(g_cfg.apPass) - 1]   = '\0';
    if (strlen(g_cfg.apSsid) == 0) {
      strlcpy(g_cfg.apSsid, "DeyeFan-Config", sizeof(g_cfg.apSsid));
    }
  }
}

// ============================================================================
//  LECTURE DES RPM INSTANTANÉS (POUR AFFICHAGE WEB)
// ============================================================================
struct ChannelTelemetry {
  bool     active;
  uint32_t rpmIn;
  uint32_t rpmOut;
};

static ChannelTelemetry readChannelTelemetry(uint8_t idx) {
  ChannelTelemetry t = { false, 0, 0 };
  const TachChannel &ch = g_ch[idx];

  // Lecture cohérente sans bloquer la NMI (noInterrupts() ne masque pas la NMI)
  noInterrupts();
  const uint8_t  running = ch.nmiRunning;
  const uint32_t avgIn   = ch.avgPeriodCycles;
  const uint32_t halfOut = ch.halfPeriodCycles;
  interrupts();

  if (!running || avgIn == 0 || halfOut == 0) {
    return t;
  }

  t.active = true;
  // RPM = (60 * F_CPU) / (PULSES_PER_REV * periodCycles)
  const double cyclesPerMin = (double)F_CPU * (60.0 / (double)PULSES_PER_REV);
  t.rpmIn  = (uint32_t)llround(cyclesPerMin / (double)avgIn);
  t.rpmOut = (uint32_t)llround(cyclesPerMin / (double)(halfOut * 2.0));
  return t;
}

// ============================================================================
//  WIFI AP + STA SIMULTANÉ
// ============================================================================
static void configureWiFi() {
  WiFi.persistent(false);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.mode(WIFI_AP_STA);

  // Point d'accès toujours actif (mot de passe >= 8 caractères requis pour WPA2)
  if (strlen(g_cfg.apPass) >= 8) {
    WiFi.softAP(g_cfg.apSsid, g_cfg.apPass);
  } else {
    WiFi.softAP(g_cfg.apSsid);
  }

  // Connexion STA si un SSID est configuré
  if (strlen(g_cfg.staSsid) > 0) {
    WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
  } else {
    WiFi.disconnect(false);
  }
  g_lastStaRetryMs = millis();
}

static void maintainStaConnection() {
  if (strlen(g_cfg.staSsid) == 0) {
    return;
  }
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }
  const unsigned long now = millis();
  if (now - g_lastStaRetryMs >= STA_RETRY_INTERVAL_MS) {
    g_lastStaRetryMs = now;
    WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
  }
}

// ============================================================================
//  LED D'ÉTAT (D4 INTÉGRÉE + D7 EXTERNE)
//  - 2 canaux actifs : allumée fixe
//  - 1 canal actif   : clignotement rapide (200 ms ON / 200 ms OFF)
//  - En attente      : clignotement lent   (100 ms ON / 1900 ms OFF)
// ============================================================================
static void setStatusLed(bool on) {
  digitalWrite(PIN_LED_INT, on ? LOW : HIGH);  // D4 actif BAS
  digitalWrite(PIN_LED_EXT, on ? HIGH : LOW);  // D7 actif HAUT
}

static void updateStatusLed() {
  const uint8_t activeCount = (g_ch[0].nmiRunning ? 1 : 0) + (g_ch[1].nmiRunning ? 1 : 0);
  const unsigned long now = millis();

  if (activeCount == 2) {
    setStatusLed(true);
  } else if (activeCount == 1) {
    setStatusLed(((now / 200UL) & 1UL) == 0);
  } else {
    setStatusLed((now % 2000UL) < 100UL);
  }
}

// ============================================================================
//  INTERFACE WEB EMBARQUÉE (STOCKÉE EN PROGMEM)
// ============================================================================
static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Deye Fan Tach Adapter</title>
<style>
  :root{--bg:#0f172a;--card:#1e293b;--line:#334155;--txt:#f1f5f9;--mut:#94a3b8;--acc:#38bdf8;--ok:#22c55e;--wait:#f59e0b;--err:#ef4444}
  *{box-sizing:border-box}
  body{margin:0;padding:16px;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--txt)}
  .wrap{max-width:860px;margin:0 auto}
  h1{margin:0 0 4px;font-size:1.45rem}
  .sub{color:var(--mut);font-size:.9rem;margin-bottom:18px}
  .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:14px;margin-bottom:16px}
  .card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px}
  .hdr{display:flex;justify-content:space-between;align-items:center;margin-bottom:12px}
  .hdr h2{margin:0;font-size:1.05rem}
  .badge{padding:3px 10px;border-radius:999px;font-size:.78rem;font-weight:700;text-transform:uppercase}
  .b-ok{background:rgba(34,197,94,.18);color:var(--ok);border:1px solid var(--ok)}
  .b-wait{background:rgba(245,158,11,.18);color:var(--wait);border:1px solid var(--wait)}
  .metrics{display:grid;grid-template-columns:1fr 1fr;gap:10px}
  .m{background:rgba(15,23,42,.6);border:1px solid var(--line);border-radius:8px;padding:10px}
  .m .lbl{font-size:.75rem;color:var(--mut)}
  .m .val{font-size:1.55rem;font-weight:700;margin-top:2px;font-variant-numeric:tabular-nums}
  .m .unit{font-size:.8rem;color:var(--mut);font-weight:400}
  .row{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:10px}
  @media(max-width:560px){.row{grid-template-columns:1fr}}
  label{display:block;font-size:.82rem;color:var(--mut);margin-bottom:4px}
  input{width:100%;padding:9px 10px;border-radius:8px;border:1px solid var(--line);background:#0b1220;color:var(--txt);font-size:.95rem}
  button{background:var(--acc);color:#082f49;border:none;border-radius:8px;padding:10px 16px;font-weight:700;cursor:pointer;font-size:.92rem}
  button:hover{filter:brightness(1.08)}
  .msg{margin-left:10px;font-size:.85rem}
  .net{display:flex;flex-wrap:wrap;gap:14px;font-size:.84rem;color:var(--mut);margin-top:8px}
  .net b{color:var(--txt)}
</style>
</head>
<body>
<div class="wrap">
  <h1>Deye SUN-8K — Adaptateur Tachymètre Noctua</h1>
  <div class="sub">Génération matérielle Timer1 NMI isolée du WiFi &bull; Mise à jour temps réel</div>

  <div class="grid">
    <div class="card">
      <div class="hdr">
        <h2>Canal 1 — 9 cm (NF-A9-FLX)</h2>
        <span id="st1" class="badge b-wait">En attente</span>
      </div>
      <div class="metrics">
        <div class="m"><div class="lbl">RPM lus (Noctua)</div><div class="val"><span id="in1">0</span> <span class="unit">RPM</span></div></div>
        <div class="m"><div class="lbl">RPM simulés (Deye)</div><div class="val"><span id="out1">0</span> <span class="unit">RPM</span></div></div>
      </div>
    </div>

    <div class="card">
      <div class="hdr">
        <h2>Canal 2 — 6 cm (NF-A6x25-FLX)</h2>
        <span id="st2" class="badge b-wait">En attente</span>
      </div>
      <div class="metrics">
        <div class="m"><div class="lbl">RPM lus (Noctua)</div><div class="val"><span id="in2">0</span> <span class="unit">RPM</span></div></div>
        <div class="m"><div class="lbl">RPM simulés (Deye)</div><div class="val"><span id="out2">0</span> <span class="unit">RPM</span></div></div>
      </div>
    </div>
  </div>

  <div class="card" style="margin-bottom:16px">
    <h2 style="margin:0 0 12px;font-size:1.05rem">Ratios multiplicateurs (0.50 – 10.00)</h2>
    <form id="fRatios">
      <div class="row">
        <div>
          <label for="r1">Ratio Canal 1 — 9 cm (défaut 3.50)</label>
          <input id="r1" name="r1" type="number" step="0.01" min="0.50" max="10.00" required>
        </div>
        <div>
          <label for="r2">Ratio Canal 2 — 6 cm (défaut 2.33)</label>
          <input id="r2" name="r2" type="number" step="0.01" min="0.50" max="10.00" required>
        </div>
      </div>
      <button type="submit">Appliquer &amp; sauvegarder</button>
      <span id="msgR" class="msg"></span>
    </form>
  </div>

  <div class="card">
    <h2 style="margin:0 0 12px;font-size:1.05rem">Configuration WiFi (AP + STA simultané)</h2>
    <form id="fWifi">
      <div class="row">
        <div>
          <label for="staSsid">WiFi local (STA) — SSID (vide = désactivé)</label>
          <input id="staSsid" name="staSsid" type="text" maxlength="32" autocomplete="off">
        </div>
        <div>
          <label for="staPass">WiFi local (STA) — Mot de passe</label>
          <input id="staPass" name="staPass" type="password" maxlength="64" placeholder="Laisser vide pour conserver">
        </div>
      </div>
      <div class="row">
        <div>
          <label for="apSsid">Point d'accès (AP) — SSID</label>
          <input id="apSsid" name="apSsid" type="text" maxlength="32" required>
        </div>
        <div>
          <label for="apPass">Point d'accès (AP) — Mot de passe (min 8 car.)</label>
          <input id="apPass" name="apPass" type="password" maxlength="64" placeholder="Laisser vide pour conserver">
        </div>
      </div>
      <button type="submit">Enregistrer WiFi</button>
      <span id="msgW" class="msg"></span>
    </form>
    <div class="net">
      <div>AP IP : <b id="apIp">-</b></div>
      <div>STA : <b id="staStatus">-</b> (<b id="staIp">-</b>)</div>
      <div>RSSI : <b id="rssi">-</b></div>
      <div>Uptime : <b id="up">-</b></div>
    </div>
  </div>
</div>

<script>
let initDone = false;
const $ = id => document.getElementById(id);

function setBadge(el, active) {
  el.textContent = active ? 'Simulation active' : 'En attente';
  el.className = 'badge ' + (active ? 'b-ok' : 'b-wait');
}

function fmtUp(s) {
  const d = Math.floor(s / 86400), h = Math.floor((s % 86400) / 3600),
        m = Math.floor((s % 3600) / 60), sec = s % 60;
  return (d ? d + 'j ' : '') + h + 'h ' + m + 'm ' + sec + 's';
}

async function poll() {
  try {
    const res = await fetch('/api/status', { cache: 'no-store' });
    if (!res.ok) return;
    const d = await res.json();
    $('in1').textContent  = d.ch1.rpmIn;
    $('out1').textContent = d.ch1.rpmOut;
    setBadge($('st1'), d.ch1.active);

    $('in2').textContent  = d.ch2.rpmIn;
    $('out2').textContent = d.ch2.rpmOut;
    setBadge($('st2'), d.ch2.active);

    $('apIp').textContent      = d.wifi.apIp;
    $('staStatus').textContent = d.wifi.staConnected ? 'Connecté' : 'Déconnecté';
    $('staIp').textContent     = d.wifi.staIp;
    $('rssi').textContent      = d.wifi.staConnected ? (d.wifi.rssi + ' dBm') : '-';
    $('up').textContent        = fmtUp(d.uptime);

    if (!initDone) {
      $('r1').value      = Number(d.ch1.ratio).toFixed(2);
      $('r2').value      = Number(d.ch2.ratio).toFixed(2);
      $('staSsid').value = d.wifi.staSsid;
      $('apSsid').value  = d.wifi.apSsid;
      initDone = true;
    }
  } catch (e) {}
}

$('fRatios').addEventListener('submit', async e => {
  e.preventDefault();
  const body = new URLSearchParams({ r1: $('r1').value, r2: $('r2').value });
  const msg = $('msgR');
  msg.textContent = 'Enregistrement...';
  try {
    const res = await fetch('/api/ratios', { method: 'POST', body });
    const txt = await res.text();
    msg.style.color = res.ok ? 'var(--ok)' : 'var(--err)';
    msg.textContent = txt;
  } catch (err) {
    msg.style.color = 'var(--err)';
    msg.textContent = 'Erreur réseau';
  }
});

$('fWifi').addEventListener('submit', async e => {
  e.preventDefault();
  const body = new URLSearchParams({
    staSsid: $('staSsid').value,
    staPass: $('staPass').value,
    apSsid:  $('apSsid').value,
    apPass:  $('apPass').value
  });
  const msg = $('msgW');
  msg.textContent = 'Application WiFi...';
  try {
    const res = await fetch('/api/wifi', { method: 'POST', body });
    const txt = await res.text();
    msg.style.color = res.ok ? 'var(--ok)' : 'var(--err)';
    msg.textContent = txt;
    $('staPass').value = '';
    $('apPass').value  = '';
  } catch (err) {
    msg.style.color = 'var(--err)';
    msg.textContent = 'Erreur réseau';
  }
});

poll();
setInterval(poll, 500);
</script>
</body>
</html>
)rawliteral";

// ============================================================================
//  ROUTES HTTP (ZÉRO ALLOCATION DYNAMIQUE SUR /api/status)
// ============================================================================
static void jsonEscape(const char *src, char *dst, size_t dstSize) {
  size_t j = 0;
  for (size_t i = 0; src[i] != '\0' && j + 2 < dstSize; i++) {
    const char c = src[i];
    if (c == '"' || c == '\\') {
      dst[j++] = '\\';
      dst[j++] = c;
    } else if ((uint8_t)c >= 0x20) {
      dst[j++] = c;
    }
  }
  dst[j] = '\0';
}

static void handleRoot() {
  g_server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

static void handleApiStatus() {
  const ChannelTelemetry t1 = readChannelTelemetry(0);
  const ChannelTelemetry t2 = readChannelTelemetry(1);

  const bool staConn = (WiFi.status() == WL_CONNECTED);
  const IPAddress apIp  = WiFi.softAPIP();
  const IPAddress staIp = staConn ? WiFi.localIP() : IPAddress(0, 0, 0, 0);

  char escSta[70];
  char escAp[70];
  jsonEscape(g_cfg.staSsid, escSta, sizeof(escSta));
  jsonEscape(g_cfg.apSsid,  escAp,  sizeof(escAp));

  char json[512];
  snprintf(json, sizeof(json),
    "{\"ch1\":{\"active\":%s,\"rpmIn\":%lu,\"rpmOut\":%lu,\"ratio\":%.2f},"
    "\"ch2\":{\"active\":%s,\"rpmIn\":%lu,\"rpmOut\":%lu,\"ratio\":%.2f},"
    "\"wifi\":{\"apSsid\":\"%s\",\"apIp\":\"%u.%u.%u.%u\","
    "\"staSsid\":\"%s\",\"staConnected\":%s,\"staIp\":\"%u.%u.%u.%u\",\"rssi\":%d},"
    "\"uptime\":%lu}",
    t1.active ? "true" : "false", (unsigned long)t1.rpmIn, (unsigned long)t1.rpmOut, g_cfg.ratioCh1,
    t2.active ? "true" : "false", (unsigned long)t2.rpmIn, (unsigned long)t2.rpmOut, g_cfg.ratioCh2,
    escAp,  apIp[0],  apIp[1],  apIp[2],  apIp[3],
    escSta, staConn ? "true" : "false", staIp[0], staIp[1], staIp[2], staIp[3],
    staConn ? WiFi.RSSI() : 0,
    (unsigned long)(millis() / 1000UL)
  );

  g_server.sendHeader("Cache-Control", "no-store");
  g_server.send(200, "application/json", json);
}

static void handleApiRatios() {
  if (!g_server.hasArg("r1") || !g_server.hasArg("r2")) {
    g_server.send(400, "text/plain; charset=utf-8", "Paramètres r1 et r2 requis");
    return;
  }

  g_cfg.ratioCh1 = clampRatio(g_server.arg("r1").toFloat());
  g_cfg.ratioCh2 = clampRatio(g_server.arg("r2").toFloat());
  applyRatiosToChannels();

  if (saveConfig()) {
    g_server.send(200, "text/plain; charset=utf-8", "Ratios appliqués et sauvegardés.");
  } else {
    g_server.send(500, "text/plain; charset=utf-8", "Ratios appliqués mais erreur EEPROM.");
  }
}

static void handleApiWifi() {
  if (!g_server.hasArg("apSsid")) {
    g_server.send(400, "text/plain; charset=utf-8", "SSID AP requis");
    return;
  }

  String apSsid  = g_server.arg("apSsid");
  String apPass  = g_server.arg("apPass");
  String staSsid = g_server.arg("staSsid");
  String staPass = g_server.arg("staPass");

  apSsid.trim();
  staSsid.trim();

  if (apSsid.length() == 0 || apSsid.length() > 32) {
    g_server.send(400, "text/plain; charset=utf-8", "SSID AP invalide (1 à 32 caractères)");
    return;
  }
  if (apPass.length() > 0 && (apPass.length() < 8 || apPass.length() > 63)) {
    g_server.send(400, "text/plain; charset=utf-8", "Mot de passe AP : 8 à 63 caractères");
    return;
  }

  strlcpy(g_cfg.apSsid,  apSsid.c_str(),  sizeof(g_cfg.apSsid));
  if (apPass.length() >= 8) {
    strlcpy(g_cfg.apPass, apPass.c_str(), sizeof(g_cfg.apPass));
  }

  const bool staSsidChanged = (strcmp(g_cfg.staSsid, staSsid.c_str()) != 0);
  strlcpy(g_cfg.staSsid, staSsid.c_str(), sizeof(g_cfg.staSsid));
  if (staPass.length() > 0 || staSsid.length() == 0) {
    strlcpy(g_cfg.staPass, staPass.c_str(), sizeof(g_cfg.staPass));
  } else if (staSsidChanged) {
    // Nouveau SSID sans mot de passe fourni -> réseau ouvert
    g_cfg.staPass[0] = '\0';
  }

  saveConfig();
  g_server.send(200, "text/plain; charset=utf-8", "Configuration WiFi sauvegardée. Reconnexion...");
  delay(200);
  configureWiFi();
}

// ============================================================================
//  SETUP & LOOP
// ============================================================================
void setup() {
  // 1. Initialisation matérielle sûre : sorties NPN à l'état BAS (transistors bloqués)
  pinMode(PIN_OUT_CH1, OUTPUT);
  digitalWrite(PIN_OUT_CH1, LOW);
  pinMode(PIN_OUT_CH2, OUTPUT);
  digitalWrite(PIN_OUT_CH2, LOW);

  pinMode(PIN_IN_CH1, INPUT_PULLUP);
  pinMode(PIN_IN_CH2, INPUT_PULLUP);

  pinMode(PIN_LED_INT, OUTPUT);
  pinMode(PIN_LED_EXT, OUTPUT);
  setStatusLed(false);

  // 2. Précalcul des constantes de cycles selon la fréquence CPU réelle (80 ou 160 MHz)
  const uint32_t cyclesPerUs = (uint32_t)(F_CPU / 1000000UL);
  g_minInputCycles   = MIN_INPUT_PERIOD_US * cyclesPerUs;
  g_maxInputCycles   = MAX_INPUT_PERIOD_US * cyclesPerUs;
  g_timeoutCycles    = FAN_TIMEOUT_US      * cyclesPerUs;
  g_minOutHalfCycles = MIN_OUT_HALF_US     * cyclesPerUs;
  g_cycleToT1Shift   = (F_CPU >= 160000000UL) ? 5 : 4;

  // 3. Initialisation des structures de canaux
  memset(g_ch, 0, sizeof(g_ch));
  g_ch[0].outMask = (1UL << PIN_OUT_CH1);
  g_ch[1].outMask = (1UL << PIN_OUT_CH2);

  // 4. Chargement configuration EEPROM & application des ratios
  loadConfig();
  applyRatiosToChannels();

  // 5. Démarrage du sous-système temps réel (GPIO ISR + Timer1 NMI)
  //    Actif immédiatement avant même l'initialisation WiFi.
  attachInterrupt(digitalPinToInterrupt(PIN_IN_CH1), onTachEdgeCh1, FALLING);
  attachInterrupt(digitalPinToInterrupt(PIN_IN_CH2), onTachEdgeCh2, FALLING);
  startTachTimerNMI();

  // 6. Démarrage WiFi AP + STA et serveur Web
  configureWiFi();

  g_server.on("/",           HTTP_GET,  handleRoot);
  g_server.on("/api/status", HTTP_GET,  handleApiStatus);
  g_server.on("/api/ratios", HTTP_POST, handleApiRatios);
  g_server.on("/api/wifi",   HTTP_POST, handleApiWifi);
  g_server.begin();
}

void loop() {
  // Seules les tâches non critiques s'exécutent ici :
  // le traitement tachymètre (entrée + sortie) tourne en IRAM sous interruptions.
  g_server.handleClient();
  maintainStaConnection();
  updateStatusLed();
}

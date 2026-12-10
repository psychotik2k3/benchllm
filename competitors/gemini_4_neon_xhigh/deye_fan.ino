/*
 * ============================================================================
 *  DEYE SUN-8K-SG05LP1-EU-AM2-P — Convertisseur / Multiplicateur Tachymétrique
 * ============================================================================
 *  Cible matérielle : LOLIN(WEMOS) D1 Mini V2.3.0 (ESP-12S / ESP8266)
 *  IDE              : Arduino IDE (Package officiel "esp8266 by ESP8266 Community" v3.x)
 *  Carte            : LOLIN(WEMOS) D1 R2 & mini (80 MHz ou 160 MHz)
 *  Dépendances      : AUCUNE bibliothèque externe requise (100 % core ESP8266)
 *
 *  CONTEXTE
 *  --------
 *  Remplacement des ventilateurs d'origine bruyants d'un onduleur solaire Deye :
 *    - Canal 0 (9 cm) : 1× NMB 09225VE-12N-CU (4500 RPM) -> 2× Noctua NF-A9-FLX   (1600 RPM)
 *      Ratio nominal par défaut : 4500 / 1600 = 2,81
 *    - Canal 1 (6 cm) : 1× NMB 06025VE-12N-CL (7000 RPM) -> 2× Noctua NF-A6x25-FLX (3000 RPM)
 *      Ratio nominal par défaut : 7000 / 3000 = 2,33
 *
 *  Les deux ventilateurs (NMB et Noctua) génèrent 2 impulsions par tour (2 PPR),
 *  signal carré 50 % en collecteur ouvert : f_tach (Hz) = RPM / 30.
 *
 *  ARCHITECTURE LOGICIELLE & ISOLATION TEMPS RÉEL (SANS JITTER)
 *  ------------------------------------------------------------
 *  L'ESP8266 est un processeur monocœur Xtensa LX106 dont la pile WiFi (NONOS SDK)
 *  utilise des interruptions de niveau 1 (masquables) et des sections critiques
 *  ETS_INTR_LOCK() pouvant bloquer les ISR GPIO classiques (`attachInterrupt`) et
 *  `loop()` pendant plusieurs millisecondes (voire ~40 ms lors d'écritures Flash).
 *
 *  Pour garantir une ISOLATION TOTALE de la lecture ET de la génération tach :
 *
 *  1. DOMAINE TEMPS RÉEL — Hardware Timer1 en mode NMI (`ETS_FRC_TIMER1_NMI_INTR_ATTACH`) :
 *     - L'interruption NMI (Non-Maskable Interrupt) possède la priorité absolue :
 *       elle préempte les interruptions WiFi/lwIP, le serveur HTTP, `ETS_INTR_LOCK()`
 *       et même les cycles d'effacement/écriture de la Flash (EEPROM.commit).
 *     - 100 % du code NMI réside en IRAM (`IRAM_ATTR`) et 100 % de ses données en DRAM
 *       (`.bss` non const, aucun accès Flash, aucun flottant, aucune division 64 bits,
 *       aucun appel SDK/Arduino, accès directs aux registres matériels GPI/GPOS/GPOC/T1L).
 *     - ÉCHANTILLONNAGE DES ENTRÉES (10 kHz / toutes les 100 µs) :
 *       Lecture directe du registre `GPI`, filtrage anti-parasites EMI à 3 échantillons
 *       consécutifs (300 µs), détection des fronts descendants (les plus nets sur un
 *       collecteur ouvert), filtrage médian-3 + lissage IIR entier sans dérive.
 *     - CONVERSION DE PÉRIODE :
 *       Multiplication virgule fixe Q24 purement entière 32×32 bits (`mul32x32_shr24`)
 *       calculée directement dans la NMI (zéro passage par `loop()`).
 *     - GÉNÉRATION DES SORTIES (Phase-Locked, < 1 µs de jitter) :
 *       Timer1 configuré en 1-shot à 80 MHz (`TIM_DIV1`, 12,5 ns/tick). La NMI planifie
 *       dynamiquement le prochain événement le plus proche parmi les 2 sorties et
 *       l'échantillonneur, se réveille ~2 µs avant chaque front de sortie et bascule
 *       `GPOS`/`GPOC` au cycle CPU exact (`CCOUNT`). L'accumulateur de phase
 *       (`nextOutEdgeCcy += outHalfCcy`) élimine toute dérive cumulée.
 *     - NOTE : N'utiliser JAMAIS `analogWrite()`, `tone()`, `Servo` ni `startWaveform()`
 *       dans ce sketch, car ils partagent le Timer1 matériel.
 *
 *  2. DOMAINE APPLICATIF (`loop()`) :
 *     - WiFi simultané AP + STA (`WIFI_AP_STA`), serveur web HTTP (port 80), mDNS,
 *       persistance EEPROM sécurisée par CRC-32, pilotage de la LED d'état.
 *     - COMMUNICATION 100 % LOCK-FREE (car `noInterrupts()` ne bloque pas une NMI) :
 *       * `loop()` -> NMI : écriture atomique alignée 32 bits (`invHalfRatioQ24` + `configGen`).
 *       * NMI -> `loop()` : Seqlock wait-free (`pubSeq` impair pendant écriture, pair au repos).
 *
 *  BROCHAGE WEMOS D1 MINI V2.3.0 (100 % sûr au démarrage — aucune broche de boot)
 *  ------------------------------------------------------------------------------
 *    D5 (GPIO14) : Entrée Tach Noctua 9 cm (pull-up externe 4,7 kΩ -> 3V3 + R série 1 kΩ)
 *    D6 (GPIO12) : Entrée Tach Noctua 6 cm (pull-up externe 4,7 kΩ -> 3V3 + R série 1 kΩ)
 *    D1 (GPIO5)  : Sortie vers base NPN Q1 (via 1 kΩ) -> Collecteur ouvert vers Tach Deye 9 cm
 *    D2 (GPIO4)  : Sortie vers base NPN Q2 (via 1 kΩ) -> Collecteur ouvert vers Tach Deye 6 cm
 *    D4 (GPIO2)  : LED d'état intégrée Wemos (`LED_BUILTIN`, active-LOW)
 *    D7 (GPIO13) : LED d'état externe optionnelle (active-HIGH via 330 Ω -> LED -> GND)
 * ============================================================================
 */

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <EEPROM.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

extern "C" {
#include "ets_sys.h"
}

#ifndef IRAM_ATTR
#define IRAM_ATTR ICACHE_RAM_ATTR
#endif

// Barrière mémoire compilateur (empêche le réordonnancement des accès RAM/MMIO)
#define MEMBARRIER() __asm__ __volatile__("" ::: "memory")

// ============================================================================
//  1. DÉFINITION DES BROCHES (WEMOS D1 MINI V2.3.0)
// ============================================================================

static constexpr uint8_t PIN_IN_9CM       = D5;          // GPIO14 (sans contrainte de boot)
static constexpr uint8_t PIN_IN_6CM       = D6;          // GPIO12 (sans contrainte de boot)
static constexpr uint8_t PIN_OUT_9CM      = D1;          // GPIO5  (propre au boot, sans glitch)
static constexpr uint8_t PIN_OUT_6CM      = D2;          // GPIO4  (propre au boot, sans glitch)
static constexpr uint8_t PIN_LED_INTERNAL = LED_BUILTIN; // D4 / GPIO2 (active-LOW)
static constexpr uint8_t PIN_LED_EXTERNAL = D7;          // GPIO13 (active-HIGH, optionnelle)

static constexpr uint8_t NUM_CHANNELS = 2;
static constexpr uint8_t CH_9CM       = 0;
static constexpr uint8_t CH_6CM       = 1;

// ============================================================================
//  2. CONSTANTES TEMPS RÉEL (EXPRIMÉES EN TICKS APB 80 MHz : 1 µs = 80 ticks)
// ============================================================================

static constexpr uint32_t TICKS_PER_US_80     = 80UL;

// Échantillonnage des entrées à 10 kHz (période = 100 µs)
static constexpr uint32_t SAMPLE_INTERVAL_US  = 100UL;
static constexpr uint32_t SAMPLE_INTERVAL_80  = SAMPLE_INTERVAL_US * TICKS_PER_US_80; // 8 000 ticks

// Filtre anti-parasites EMI : 3 échantillons consécutifs stables = 300 µs
static constexpr uint8_t  DEBOUNCE_SAMPLES    = 3;

// Timeout perte de signal ventilateur : 6 000 × 100 µs = 600 ms (< 50 RPM -> arrêté)
static constexpr uint16_t INPUT_TIMEOUT_TICKS = 6000;

// Plage de périodes d'entrée valides (2 PPR : RPM = 30e6 / période_µs)
//   Min = 3 000 µs   -> 10 000 RPM max en entrée (Noctua max = 3 000 RPM)
//   Max = 250 000 µs ->    120 RPM min en entrée
static constexpr uint32_t MIN_IN_PERIOD_80    = 3000UL   * TICKS_PER_US_80; //    240 000
static constexpr uint32_t MAX_IN_PERIOD_80    = 250000UL * TICKS_PER_US_80; // 20 000 000

// Plage de demi-périodes de sortie valides (2 PPR : RPM = 15e6 / demi_période_µs)
//   Min = 500 µs     -> 30 000 RPM max en sortie (1 000 Hz)
//   Max = 100 000 µs ->    150 RPM min en sortie (5 Hz)
static constexpr uint32_t MIN_OUT_HALF_80     = 500UL    * TICKS_PER_US_80; //     40 000
static constexpr uint32_t MAX_OUT_HALF_80     = 100000UL * TICKS_PER_US_80; //  8 000 000

// Constantes d'ordonnancement de la NMI Timer1 (base 80 MHz)
static constexpr uint32_t DELTA_IRQ_OUT_80    = 160UL;    // 2,0 µs d'anticipation avant front sortie
static constexpr uint32_t DELTA_IRQ_SAMPLE_80 = 80UL;     // 1,0 µs d'anticipation pour échantillonnage
static constexpr uint32_t MIN_REARM_80        = 480UL;    // 6,0 µs : attente active courte dans NMI
static constexpr uint32_t MAX_ISR_DWELL_80    = 1280UL;   // 16,0 µs : durée max absolue d'une NMI
static constexpr uint32_t MIN_T1L_TICKS       = 160UL;    // 2,0 µs : reload minimal sûr (évite ré-entrée)
static constexpr uint32_t MAX_T1L_TICKS       = 800000UL; // 10,0 ms : reload maximal (< 23 bits)

// Conversion ticks 80 MHz -> RPM (2 impulsions / tour)
//   Entrée (période complète) : RPM = 30 * 80 000 000 / period80  = 2 400 000 000 / period80
//   Sortie (demi-période)     : RPM = 15 * 80 000 000 / outHalf80 = 1 200 000 000 / outHalf80
static constexpr float    RPM_IN_NUMERATOR_80  = 2400000000.0f;
static constexpr float    RPM_OUT_NUMERATOR_80 = 1200000000.0f;

// ============================================================================
//  3. CONSTANTES DE CONFIGURATION & PERSISTANCE EEPROM
// ============================================================================

static constexpr float    RATIO_MIN           = 0.25f;
static constexpr float    RATIO_MAX           = 10.00f;
static constexpr float    DEFAULT_RATIO_9CM   = 2.81f; // NMB 4500 / Noctua 1600
static constexpr float    DEFAULT_RATIO_6CM   = 2.33f; // NMB 7000 / Noctua 3000

static constexpr uint32_t CFG_MAGIC           = 0x44455945UL; // "DEYE"
static constexpr uint16_t CFG_VERSION         = 1;
static constexpr size_t   EEPROM_SIZE         = 512;

static constexpr char     DEFAULT_AP_SSID[]   = "Deye-Fan-Ctrl";
static constexpr char     DEFAULT_AP_PASS[]   = "deye1234";
static constexpr char     MDNS_HOSTNAME[]     = "deye-fan";

static const IPAddress    AP_IP(192, 168, 4, 1);
static const IPAddress    AP_GATEWAY(192, 168, 4, 1);
static const IPAddress    AP_SUBNET(255, 255, 255, 0);

// ============================================================================
//  4. STRUCTURES DE DONNÉES (DÉFINIES EN HAUT POUR LE PRÉPROCESSEUR ARDUINO)
// ============================================================================

// Configuration persistante stockée en EEPROM (protégée par CRC-32)
struct PersistentConfig {
  uint32_t magic;
  uint16_t version;
  uint16_t reserved;
  float    ratio[NUM_CHANNELS];
  char     staSsid[33];
  char     staPass[65];
  char     apSsid[33];
  char     apPass[65];
  uint32_t crc32;
};

// État d'un canal tachymétrique dans le domaine temps réel (100 % DRAM)
struct TachChannelRT {
  // --- Masques matériels (initialisés avant démarrage NMI, lecture seule en NMI) ---
  uint32_t inMask;
  uint32_t outMask;

  // --- Configuration lock-free : écriture atomique 32 bits par loop(), lecture par NMI ---
  volatile uint32_t invHalfRatioQ24; // round(2^23 / ratio) = round(2^24 / (2 * ratio))
  volatile uint32_t configGen;       // Incrémenté par loop() à chaque changement de ratio
  uint32_t          appliedConfigGen;

  // --- État interne de mesure d'entrée (modifié EXCLUSIVEMENT par la NMI) ---
  uint8_t  debouncedState;           // Dernier niveau logique stable (0 ou 1)
  uint8_t  debounceCount;            // Compteur d'échantillons consécutifs opposés
  uint8_t  havePrevEdge;             // 1 après capture du premier front descendant
  uint8_t  validPeriods;             // Nombre de périodes valides consécutives (verrouillage >= 2)
  uint8_t  histIdx;                  // Index circulaire 0..2 pour le médian-3
  uint8_t  inActive;                 // 1 si signal d'entrée valide présent
  uint16_t sampleTicksSinceEdge;     // Compteur de ticks 100 µs depuis dernier front valide

  uint32_t lastEdgeCcy;              // Compteur CCOUNT du dernier front descendant
  uint32_t histPeriods80[3];         // 3 dernières périodes brutes (en ticks 80 MHz)
  uint32_t filteredSum80;            // Somme IIR = 4 × période filtrée (évite tout biais)
  uint32_t filteredPeriod80;         // Période d'entrée filtrée courante (ticks 80 MHz)
  uint32_t pulseCount;               // Compteur cumulé d'impulsions d'entrée valides

  // --- État interne de génération de sortie (modifié EXCLUSIVEMENT par la NMI) ---
  uint8_t  outActive;                // 1 si génération active vers l'onduleur
  uint8_t  outLevel;                 // Niveau actuel du GPIO de sortie (0=NPN OFF, 1=NPN ON)
  uint16_t _pad0;
  uint32_t outHalf80;                // Demi-période de sortie courante (ticks 80 MHz)
  uint32_t nextOutEdgeCcy;           // Prochain cycle CCOUNT exact de basculement sortie

  // --- Télémétrie publiée par Seqlock wait-free : écriture NMI -> lecture loop() ---
  volatile uint32_t pubSeq;          // Impair = écriture en cours, pair = snapshot cohérent
  volatile uint32_t pubInPeriod80;
  volatile uint32_t pubOutHalf80;
  volatile uint32_t pubPulseCount;
  volatile uint8_t  pubActive;
  uint8_t           _pad1[3];
};

// État global du moteur temps réel (en DRAM, jamais en Flash)
struct TachEngineRT {
  TachChannelRT ch[NUM_CHANNELS];
  uint32_t      nextSampleCcy;       // Prochain cycle CCOUNT d'échantillonnage 100 µs
  uint8_t       initialized;
  uint8_t       _pad[3];
};

// Copie cohérente lue côté applicatif (loop / serveur web) via le Seqlock
struct ChannelSnapshot {
  uint32_t inPeriod80;
  uint32_t outHalf80;
  uint32_t pulseCount;
  bool     active;
  float    inRpm;
  float    outRpm;
  float    inHz;
  float    outHz;
};

// ============================================================================
//  5. VARIABLES GLOBALES
// ============================================================================

// Struct temps réel en DRAM (.bss non const) : toujours accessible même Flash désactivée
static TachEngineRT     g_tach;

// Configuration & services du domaine applicatif
static PersistentConfig g_cfg;
static ESP8266WebServer g_server(80);

// Planification non bloquante des actions réseau/reboot
static bool             g_pendingWifiApply = false;
static uint32_t         g_wifiApplyAtMs    = 0;
static bool             g_pendingReboot    = false;
static uint32_t         g_rebootAtMs       = 0;
static uint32_t         g_lastStaRetryMs   = 0;
static bool             g_mdnsStarted      = false;
static bool             g_scanInProgress   = false;

// ============================================================================
//  6. PROTOTYPES EXPLICITES (ÉVITE TOUTE ERREUR DU PRÉPROCESSEUR ARDUINO)
// ============================================================================

static void IRAM_ATTR tachNmiIsr(void);
static void           startTachEngine(void);
static void           applyRatiosToEngine(void);
static void           readChannelSnapshot(uint8_t idx, ChannelSnapshot &snap);
static uint32_t       computeCrc32(const uint8_t *data, size_t len);
static void           setDefaultConfig(PersistentConfig &c);
static bool           loadConfig(void);
static bool           saveConfig(void);
static void           applyWifiConfig(void);
static void           updateStatusLed(bool active0, bool active1);
static void           registerWebRoutes(void);

// ============================================================================
//  7. MOTEUR TEMPS RÉEL — DOMAINE NMI (100 % IRAM / DRAM, ZÉRO ACCÈS FLASH)
// ============================================================================

#pragma GCC push_options
#pragma GCC optimize ("O2")

// Lecture directe du compteur de cycles CPU Xtensa (1 instruction assembleur)
static inline __attribute__((always_inline)) uint32_t IRAM_ATTR getCycleCountIRAM(void) {
  uint32_t ccount;
  __asm__ __volatile__("rsr %0, ccount" : "=a"(ccount));
  return ccount;
}

// Conversion ticks 80 MHz <-> cycles CPU (gère dynamiquement 80 MHz et 160 MHz)
static inline uint32_t IRAM_ATTR t80ToCcy(uint32_t t80, bool is160) {
  return is160 ? (t80 << 1) : t80;
}

static inline uint32_t IRAM_ATTR ccyTo80(uint32_t ccy, bool is160) {
  return is160 ? (ccy >> 1) : ccy;
}

// Médiane de 3 entiers non signés (rejet instantané des impulsions aberrantes)
static inline uint32_t IRAM_ATTR median3_u32(uint32_t a, uint32_t b, uint32_t c) {
  if (a > b) { uint32_t t = a; a = b; b = t; }
  if (b > c) { b = c; }
  if (a > b) { b = a; }
  return b;
}

// Multiplication virgule fixe (a * b) >> 24 avec arrondi, 100 % en 32 bits natifs.
// Évite tout appel caché à libgcc (__muldi3 / __udivdi3) qui résiderait en Flash.
// Sûr sans débordement pour a <= 80 000 000 (26 bits) et b <= 33 554 432 (26 bits).
static inline uint32_t IRAM_ATTR mul32x32_shr24(uint32_t a, uint32_t b) {
  const uint32_t aL  = a & 0xFFFFUL;
  const uint32_t aH  = a >> 16;
  const uint32_t bL  = b & 0xFFFFUL;
  const uint32_t bH  = b >> 16;

  const uint32_t p0  = aL * bL;
  const uint32_t p1  = aH * bL;
  const uint32_t p2  = aL * bH;
  const uint32_t p3  = aH * bH;

  const uint32_t mid = p1 + p2 + (p0 >> 16);
  return (p3 << 8) + ((mid + 128UL) >> 8);
}

// Bornage de la demi-période de sortie
static inline uint32_t IRAM_ATTR clampOutHalf80(uint32_t half80) {
  if (half80 < MIN_OUT_HALF_80) return MIN_OUT_HALF_80;
  if (half80 > MAX_OUT_HALF_80) return MAX_OUT_HALF_80;
  return half80;
}

// Publication Seqlock wait-free des métriques d'un canal (appelée par la NMI)
static inline void IRAM_ATTR publishChannelTelemetry(TachChannelRT &ch) {
  const uint32_t seq = ch.pubSeq;
  ch.pubSeq = seq + 1UL; // Impair : écriture en cours
  MEMBARRIER();
  ch.pubInPeriod80 = ch.inActive  ? ch.filteredPeriod80 : 0UL;
  ch.pubOutHalf80  = ch.outActive ? ch.outHalf80        : 0UL;
  ch.pubPulseCount = ch.pulseCount;
  ch.pubActive     = ch.outActive;
  MEMBARRIER();
  ch.pubSeq = seq + 2UL; // Pair : snapshot cohérent disponible
}

// Traitement d'un échantillon 100 µs pour un canal (entrée + conversion -> sortie)
static inline void IRAM_ATTR sampleChannelInput(TachChannelRT &ch, uint32_t gpioIn, uint32_t now, bool is160) {
  const uint8_t rawState = (gpioIn & ch.inMask) ? 1U : 0U;
  bool fallingEdge = false;

  // 1) Filtre anti-rebond / anti-parasites EMI à 3 échantillons consécutifs (300 µs)
  if (rawState != ch.debouncedState) {
    ch.debounceCount++;
    if (ch.debounceCount >= DEBOUNCE_SAMPLES) {
      ch.debouncedState = rawState;
      ch.debounceCount  = 0;
      if (rawState == 0U) {
        // Front descendant validé (le collecteur ouvert du Noctua tire franchement à GND)
        fallingEdge = true;
      }
    }
  } else {
    ch.debounceCount = 0;
  }

  // 2) Traitement d'un front descendant valide
  if (fallingEdge) {
    ch.sampleTicksSinceEdge = 0;

    if (!ch.havePrevEdge) {
      ch.lastEdgeCcy  = now;
      ch.havePrevEdge = 1;
      ch.validPeriods = 0;
    } else {
      const uint32_t dtCcy       = now - ch.lastEdgeCcy;
      const uint32_t rawPeriod80 = ccyTo80(dtCcy, is160);
      ch.lastEdgeCcy = now;

      if (rawPeriod80 >= MIN_IN_PERIOD_80 && rawPeriod80 <= MAX_IN_PERIOD_80) {
        ch.pulseCount++;

        if (ch.validPeriods == 0U) {
          // Première période valide : amorçage des filtres sans encore activer la sortie
          ch.histPeriods80[0] = rawPeriod80;
          ch.histPeriods80[1] = rawPeriod80;
          ch.histPeriods80[2] = rawPeriod80;
          ch.histIdx          = 1;
          ch.filteredSum80    = rawPeriod80 << 2;
          ch.filteredPeriod80 = rawPeriod80;
          ch.validPeriods     = 1;
        } else {
          // Historique circulaire + médian-3
          ch.histPeriods80[ch.histIdx] = rawPeriod80;
          ch.histIdx = (ch.histIdx == 2U) ? 0U : (uint8_t)(ch.histIdx + 1U);

          const uint32_t med80 = median3_u32(
              ch.histPeriods80[0], ch.histPeriods80[1], ch.histPeriods80[2]);

          // Lissage IIR alpha = 1/4 : supprime l'asymétrie mécanique des 2 pôles du rotor
          ch.filteredSum80    = ch.filteredSum80 - (ch.filteredSum80 >> 2) + med80;
          ch.filteredPeriod80 = (ch.filteredSum80 + 2UL) >> 2;
          ch.inActive         = 1;

          // Calcul immédiat de la demi-période de sortie en virgule fixe Q24
          const uint32_t invQ24 = ch.invHalfRatioQ24;
          ch.appliedConfigGen   = ch.configGen;
          ch.outHalf80          = clampOutHalf80(mul32x32_shr24(ch.filteredPeriod80, invQ24));

          // Activation propre de la sortie dès la 2e période valide (3 fronts consécutifs)
          if (!ch.outActive) {
            ch.outActive      = 1;
            ch.outLevel       = 1;
            GPOS              = ch.outMask; // NPN ON -> tire la ligne tach Deye à 0 V
            ch.nextOutEdgeCcy = now + t80ToCcy(ch.outHalf80, is160);
          }

          if (ch.validPeriods < 255U) {
            ch.validPeriods++;
          }
          publishChannelTelemetry(ch);
        }
      } else {
        // Période hors plage (ex. démarrage très lent ou parasite résiduel) : réarmement doux
        ch.validPeriods = 0;
      }
    }
    return;
  }

  // 3) Application immédiate (< 100 µs) si l'utilisateur vient de modifier le ratio via le Web
  const uint32_t curGen = ch.configGen;
  if (ch.appliedConfigGen != curGen) {
    ch.appliedConfigGen = curGen;
    if (ch.inActive && ch.filteredPeriod80 > 0UL) {
      const uint32_t invQ24 = ch.invHalfRatioQ24;
      ch.outHalf80          = clampOutHalf80(mul32x32_shr24(ch.filteredPeriod80, invQ24));
      publishChannelTelemetry(ch);
    }
  }

  // 4) Détection d'arrêt / débranchement ventilateur (timeout 600 ms)
  if (ch.sampleTicksSinceEdge < INPUT_TIMEOUT_TICKS) {
    ch.sampleTicksSinceEdge++;
    if (ch.sampleTicksSinceEdge >= INPUT_TIMEOUT_TICKS) {
      const bool wasActive = (ch.inActive != 0U) || (ch.outActive != 0U);
      ch.inActive         = 0;
      ch.outActive        = 0;
      ch.havePrevEdge     = 0;
      ch.validPeriods     = 0;
      ch.filteredPeriod80 = 0;
      ch.filteredSum80    = 0;
      ch.outHalf80        = 0;
      ch.outLevel         = 0;
      GPOC                = ch.outMask; // NPN OFF -> collecteur ouvert haute impédance
      if (wasActive) {
        publishChannelTelemetry(ch);
      }
    }
  }
}

// ============================================================================
//  ISR NMI HARDWARE TIMER1 — CŒUR TEMPS RÉEL ISOLÉ DU WIFI ET DU SERVEUR WEB
// ============================================================================
static void IRAM_ATTR tachNmiIsr(void) {
  const bool     is160        = (CPU2X & 1UL) != 0UL;
  const uint32_t isrStartCcy  = getCycleCountIRAM();
  const uint32_t maxDwellCcy  = t80ToCcy(MAX_ISR_DWELL_80, is160);
  const uint32_t minRearmCcy  = t80ToCcy(MIN_REARM_80, is160);
  const uint32_t sampleStep   = t80ToCcy(SAMPLE_INTERVAL_80, is160);

  uint32_t earliestCcy   = g_tach.nextSampleCcy;
  bool     earliestIsOut = false;

  // Boucle courte permettant de servir au cycle près plusieurs événements quasi-simultanés
  // (ex. basculement sortie canal 0 + sortie canal 1 à < 6 µs d'intervalle)
  for (;;) {
    const uint32_t now = getCycleCountIRAM();

    // --- PRIORITÉ 1 : Génération des fronts de sortie (jitter < 1 µs) ---
    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
      TachChannelRT &ch = g_tach.ch[i];
      if (ch.outActive) {
        if ((int32_t)(now - ch.nextOutEdgeCcy) >= 0) {
          // Basculement direct du registre matériel GPIO (sans appel Arduino)
          if (ch.outLevel) {
            GPOC        = ch.outMask; // GPIO LOW  -> NPN bloqué (High-Z vers Deye)
            ch.outLevel = 0;
          } else {
            GPOS        = ch.outMask; // GPIO HIGH -> NPN saturé (0 V vers Deye)
            ch.outLevel = 1;
          }

          // Avance verrouillée en phase (zéro dérive cumulée)
          const uint32_t halfCcy = t80ToCcy(ch.outHalf80, is160);
          ch.nextOutEdgeCcy += halfCcy;

          // Garde-fou défensif si décalage extrême (ne devrait jamais survenir en NMI)
          if ((int32_t)(now - ch.nextOutEdgeCcy) >= 0) {
            ch.nextOutEdgeCcy = now + halfCcy;
          }
        }
      }
    }

    // --- PRIORITÉ 2 : Échantillonnage des entrées tach toutes les 100 µs ---
    if ((int32_t)(now - g_tach.nextSampleCcy) >= 0) {
      const uint32_t gpioIn = GPI; // Lecture atomique unique de tous les GPIO 0..15
      sampleChannelInput(g_tach.ch[CH_9CM], gpioIn, now, is160);
      sampleChannelInput(g_tach.ch[CH_6CM], gpioIn, now, is160);

      g_tach.nextSampleCcy += sampleStep;
      if ((int32_t)(now - g_tach.nextSampleCcy) >= 0) {
        g_tach.nextSampleCcy = now + sampleStep;
      }
    }

    // --- Calcul du prochain événement le plus imminent ---
    const uint32_t now2 = getCycleCountIRAM();
    earliestCcy   = g_tach.nextSampleCcy;
    earliestIsOut = false;
    int32_t minDelta = (int32_t)(earliestCcy - now2);

    for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
      const TachChannelRT &ch = g_tach.ch[i];
      if (ch.outActive) {
        const int32_t d = (int32_t)(ch.nextOutEdgeCcy - now2);
        if (d < minDelta) {
          minDelta      = d;
          earliestCcy   = ch.nextOutEdgeCcy;
          earliestIsOut = true;
        }
      }
    }

    // Sortir dès que le prochain événement est à > 6 µs ou que la borne de 16 µs est atteinte
    const uint32_t dwellCcy = now2 - isrStartCcy;
    if (minDelta > (int32_t)minRearmCcy || dwellCcy >= maxDwellCcy) {
      break;
    }
  }

  // --- Programmation 1-shot du Hardware Timer1 (toujours cadencé à 80 MHz APB) ---
  const uint32_t nowEnd = getCycleCountIRAM();
  const int32_t  remCcy = (int32_t)(earliestCcy - nowEnd);
  uint32_t       wait80 = (remCcy > 0) ? ccyTo80((uint32_t)remCcy, is160) : MIN_T1L_TICKS;

  // Anticipation de la latence matérielle NMI pour viser le cycle exact des fronts de sortie
  const uint32_t lead80 = earliestIsOut ? DELTA_IRQ_OUT_80 : DELTA_IRQ_SAMPLE_80;
  if (wait80 > (lead80 + MIN_T1L_TICKS)) {
    wait80 -= lead80;
  } else {
    wait80 = MIN_T1L_TICKS;
  }

  if (wait80 > MAX_T1L_TICKS) {
    wait80 = MAX_T1L_TICKS;
  }

  // Écriture directe du registre de chargement Timer1 (23 bits, 12,5 ns/tick)
  T1L = wait80;
}

#pragma GCC pop_options

// ============================================================================
//  8. INTERFACE DOMAINE APPLICATIF <-> MOTEUR NMI (LOCK-FREE)
// ============================================================================

static uint32_t ratioToInvHalfQ24(float ratio) {
  if (isnan(ratio) || isinf(ratio)) ratio = 1.0f;
  if (ratio < RATIO_MIN) ratio = RATIO_MIN;
  if (ratio > RATIO_MAX) ratio = RATIO_MAX;
  // invHalfRatioQ24 = round(2^24 / (2 * ratio)) = round(2^23 / ratio)
  const double inv = 8388608.0 / (double)ratio;
  return (uint32_t)(inv + 0.5);
}

static void applyRatiosToEngine(void) {
  for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
    g_tach.ch[i].invHalfRatioQ24 = ratioToInvHalfQ24(g_cfg.ratio[i]);
    MEMBARRIER();
    g_tach.ch[i].configGen = g_tach.ch[i].configGen + 1UL;
    MEMBARRIER();
  }
}

static void startTachEngine(void) {
  // Initialisation sûre des GPIO avant d'armer la NMI
  pinMode(PIN_IN_9CM, INPUT_PULLUP);  // Pull-up externe 4,7 kΩ recommandé (interne en secours)
  pinMode(PIN_IN_6CM, INPUT_PULLUP);

  pinMode(PIN_OUT_9CM, OUTPUT);
  pinMode(PIN_OUT_6CM, OUTPUT);
  digitalWrite(PIN_OUT_9CM, LOW);     // NPN Q1 bloqué (collecteur ouvert High-Z)
  digitalWrite(PIN_OUT_6CM, LOW);     // NPN Q2 bloqué (collecteur ouvert High-Z)

  memset(&g_tach, 0, sizeof(g_tach));

  const uint32_t initialGpio = GPI;
  const uint8_t  inPins[NUM_CHANNELS]  = { PIN_IN_9CM,  PIN_IN_6CM  };
  const uint8_t  outPins[NUM_CHANNELS] = { PIN_OUT_9CM, PIN_OUT_6CM };

  for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
    TachChannelRT &ch = g_tach.ch[i];
    ch.inMask               = 1UL << inPins[i];
    ch.outMask              = 1UL << outPins[i];
    ch.debouncedState       = (initialGpio & ch.inMask) ? 1U : 0U;
    ch.sampleTicksSinceEdge = INPUT_TIMEOUT_TICKS;
    ch.invHalfRatioQ24      = ratioToInvHalfQ24(g_cfg.ratio[i]);
    ch.configGen            = 1;
    ch.appliedConfigGen     = 1;
  }

  const bool is160 = (CPU2X & 1UL) != 0UL;
  g_tach.nextSampleCcy = getCycleCountIRAM() + t80ToCcy(SAMPLE_INTERVAL_80, is160);
  g_tach.initialized   = 1;
  MEMBARRIER();

  // Démarrage du Hardware Timer1 en mode NMI 1-shot à 80 MHz (TIM_DIV1)
  timer1_disable();
  ETS_FRC_TIMER1_INTR_ATTACH(NULL, NULL);
  ETS_FRC_TIMER1_NMI_INTR_ATTACH(tachNmiIsr);
  timer1_enable(TIM_DIV1, TIM_EDGE, TIM_SINGLE);
  timer1_write(800UL); // Premier déclenchement dans 10 µs
}

// Lecture cohérente et sans blocage (Seqlock) des métriques d'un canal
static void readChannelSnapshot(uint8_t idx, ChannelSnapshot &snap) {
  const TachChannelRT &ch = g_tach.ch[idx];
  uint32_t s1, s2;
  uint32_t inP80, outH80, pulses;
  uint8_t  act;

  // Boucle Seqlock : réussit en 1 seule passe >99,99 % du temps, sans désactiver d'IRQ
  do {
    s1 = ch.pubSeq;
    if (s1 & 1UL) {
      continue; // NMI en cours de publication (< 0,2 µs)
    }
    MEMBARRIER();
    inP80  = ch.pubInPeriod80;
    outH80 = ch.pubOutHalf80;
    pulses = ch.pubPulseCount;
    act    = ch.pubActive;
    MEMBARRIER();
    s2 = ch.pubSeq;
  } while (s1 != s2);

  snap.inPeriod80 = inP80;
  snap.outHalf80  = outH80;
  snap.pulseCount = pulses;
  snap.active     = (act != 0U) && (inP80 > 0UL) && (outH80 > 0UL);

  if (snap.active) {
    snap.inRpm  = RPM_IN_NUMERATOR_80  / (float)inP80;
    snap.outRpm = RPM_OUT_NUMERATOR_80 / (float)outH80;
    snap.inHz   = snap.inRpm  / 30.0f;
    snap.outHz  = snap.outRpm / 30.0f;
  } else {
    snap.inRpm  = 0.0f;
    snap.outRpm = 0.0f;
    snap.inHz   = 0.0f;
    snap.outHz  = 0.0f;
  }
}

// ============================================================================
//  9. PERSISTANCE EEPROM AVEC INTÉGRITÉ CRC-32
// ============================================================================

static uint32_t computeCrc32(const uint8_t *data, size_t len) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      if (crc & 1UL) {
        crc = (crc >> 1) ^ 0xEDB88320UL;
      } else {
        crc >>= 1;
      }
    }
  }
  return ~crc;
}

static void setDefaultConfig(PersistentConfig &c) {
  memset(&c, 0, sizeof(c));
  c.magic         = CFG_MAGIC;
  c.version       = CFG_VERSION;
  c.ratio[CH_9CM] = DEFAULT_RATIO_9CM;
  c.ratio[CH_6CM] = DEFAULT_RATIO_6CM;
  c.staSsid[0]    = '\0';
  c.staPass[0]    = '\0';
  strlcpy(c.apSsid, DEFAULT_AP_SSID, sizeof(c.apSsid));
  strlcpy(c.apPass, DEFAULT_AP_PASS, sizeof(c.apPass));
  c.crc32 = computeCrc32((const uint8_t *)&c, offsetof(PersistentConfig, crc32));
}

static void sanitizeConfig(PersistentConfig &c) {
  for (uint8_t i = 0; i < NUM_CHANNELS; i++) {
    if (isnan(c.ratio[i]) || isinf(c.ratio[i])) {
      c.ratio[i] = (i == CH_9CM) ? DEFAULT_RATIO_9CM : DEFAULT_RATIO_6CM;
    }
    if (c.ratio[i] < RATIO_MIN) c.ratio[i] = RATIO_MIN;
    if (c.ratio[i] > RATIO_MAX) c.ratio[i] = RATIO_MAX;
  }
  c.staSsid[sizeof(c.staSsid) - 1] = '\0';
  c.staPass[sizeof(c.staPass) - 1] = '\0';
  c.apSsid[sizeof(c.apSsid) - 1]   = '\0';
  c.apPass[sizeof(c.apPass) - 1]   = '\0';

  if (c.apSsid[0] == '\0') {
    strlcpy(c.apSsid, DEFAULT_AP_SSID, sizeof(c.apSsid));
  }
  const size_t apPassLen = strlen(c.apPass);
  if (apPassLen > 0 && apPassLen < 8) {
    strlcpy(c.apPass, DEFAULT_AP_PASS, sizeof(c.apPass));
  }
}

static bool loadConfig(void) {
  PersistentConfig tmp;
  EEPROM.get(0, tmp);

  const uint32_t expectedCrc = computeCrc32(
      (const uint8_t *)&tmp, offsetof(PersistentConfig, crc32));

  if (tmp.magic != CFG_MAGIC || tmp.version != CFG_VERSION || tmp.crc32 != expectedCrc) {
    setDefaultConfig(g_cfg);
    return false;
  }

  g_cfg = tmp;
  sanitizeConfig(g_cfg);
  return true;
}

static bool saveConfig(void) {
  sanitizeConfig(g_cfg);
  g_cfg.magic   = CFG_MAGIC;
  g_cfg.version = CFG_VERSION;
  g_cfg.crc32   = computeCrc32(
      (const uint8_t *)&g_cfg, offsetof(PersistentConfig, crc32));

  EEPROM.put(0, g_cfg);
  // Note : Pendant EEPROM.commit() (~30 ms), la Flash est verrouillée et les IRQ niveau 1
  // sont masquées, mais notre NMI Timer1 en IRAM continue de générer les sorties sans jitter !
  return EEPROM.commit();
}

// ============================================================================
//  10. GESTION WIFI SIMULTANÉE AP + STA
// ============================================================================

static void applyWifiConfig(void) {
  // Empêche le SDK de réécrire automatiquement la Flash WiFi à chaque reconnexion
  WiFi.persistent(false);
  WiFi.setSleepMode(WIFI_NONE_SLEEP); // Réponse HTTP rapide, sans latence d'économie d'énergie
  WiFi.mode(WIFI_AP_STA);
  WiFi.hostname(MDNS_HOSTNAME);

  // Configuration et démarrage du Point d'Accès (toujours actif)
  WiFi.softAPConfig(AP_IP, AP_GATEWAY, AP_SUBNET);
  if (strlen(g_cfg.apPass) >= 8) {
    WiFi.softAP(g_cfg.apSsid, g_cfg.apPass);
  } else {
    WiFi.softAP(g_cfg.apSsid); // Réseau ouvert si mot de passe AP laissé vide
  }

  // Configuration du mode Station (STA) non bloquant
  if (g_cfg.staSsid[0] != '\0') {
    WiFi.setAutoReconnect(true);
    WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
    g_lastStaRetryMs = millis();
  } else {
    // Pas de SSID STA configuré : on reste en WIFI_AP_STA sans lancer de scans inutiles
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false);
  }
}

static void maintainWifiAndMdns(void) {
  // Application différée d'un changement WiFi (laisse le temps au client de recevoir la réponse HTTP)
  if (g_pendingWifiApply && (int32_t)(millis() - g_wifiApplyAtMs) >= 0) {
    g_pendingWifiApply = false;
    applyWifiConfig();
  }

  // Redémarrage différé demandé par l'interface Web
  if (g_pendingReboot && (int32_t)(millis() - g_rebootAtMs) >= 0) {
    g_pendingReboot = false;
    ESP.restart();
  }

  // Reconnexion STA douce toutes les 60 s si le routeur a redémarré (ne perturbe pas l'AP)
  if (g_cfg.staSsid[0] != '\0' && WiFi.status() != WL_CONNECTED) {
    if ((uint32_t)(millis() - g_lastStaRetryMs) >= 60000UL) {
      g_lastStaRetryMs = millis();
      WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
    }
  }

  // Démarrage / entretien mDNS (http://deye-fan.local)
  if (!g_mdnsStarted && (WiFi.status() == WL_CONNECTED || WiFi.softAPgetStationNum() > 0)) {
    if (MDNS.begin(MDNS_HOSTNAME)) {
      MDNS.addService("http", "tcp", 80);
      g_mdnsStarted = true;
    }
  }
  if (g_mdnsStarted) {
    MDNS.update();
  }
}

// ============================================================================
//  11. PILOTAGE DE LA LED D'ÉTAT (NON BLOQUANT, SANS `analogWrite`)
// ============================================================================
//  Indications visuelles :
//    - 2 canaux en simulation active : LED ALLUMÉE FIXE
//    - 1 canal  en simulation active : CLIGNOTEMENT RAPIDE (2 Hz : 250 ms ON / 250 ms OFF)
//    - 0 canal  (en attente signal)  : BREF FLASH DE VEILLE (100 ms ON / 1 900 ms OFF)

static void updateStatusLed(bool active0, bool active1) {
  static int8_t lastState = -1;
  bool ledOn = false;

  if (active0 && active1) {
    // Simulation active sur les 2 canaux : fixe ON
    ledOn = true;
  } else if (active0 || active1) {
    // Simulation active sur 1 seul canal : clignotement rapide 2 Hz
    ledOn = ((millis() % 500UL) < 250UL);
  } else {
    // En attente de signal tach : bref flash toutes les 2 secondes
    ledOn = ((millis() % 2000UL) < 100UL);
  }

  const int8_t state = ledOn ? 1 : 0;
  if (state != lastState) {
    lastState = state;
    // LED intégrée Wemos D1 Mini (D4/GPIO2) câblée en active-LOW
    digitalWrite(PIN_LED_INTERNAL, ledOn ? LOW : HIGH);
    // LED externe optionnelle (D7/GPIO13) câblée en active-HIGH
    digitalWrite(PIN_LED_EXTERNAL, ledOn ? HIGH : LOW);
  }
}

// ============================================================================
//  12. UTILITAIRES JSON (SANS ALLOCATION DYNAMIQUE `String` RÉPÉTÉE)
// ============================================================================

// Échappe une chaîne C pour l'insérer proprement dans un littéral JSON
static size_t jsonEscape(char *dst, size_t dstSize, const char *src) {
  if (dstSize == 0) return 0;
  size_t pos = 0;
  for (size_t i = 0; src[i] != '\0' && (pos + 2) < dstSize; i++) {
    const char c = src[i];
    if (c == '"' || c == '\\') {
      dst[pos++] = '\\';
      dst[pos++] = c;
    } else if ((uint8_t)c >= 0x20U) {
      dst[pos++] = c;
    }
  }
  dst[pos] = '\0';
  return pos;
}

static const char *wifiStatusLabel(wl_status_t st) {
  switch (st) {
    case WL_CONNECTED:       return "Connecté";
    case WL_NO_SSID_AVAIL:   return "SSID introuvable";
    case WL_CONNECT_FAILED:  return "Échec authentification";
    case WL_CONNECTION_LOST: return "Connexion perdue";
    case WL_WRONG_PASSWORD:  return "Mot de passe incorrect";
    case WL_DISCONNECTED:    return "Déconnecté";
    default:                 return "En cours...";
  }
}

// ============================================================================
//  13. INTERFACE WEB EMBARQUÉE (STOCKÉE EN PROGMEM, 100 % AUTONOME HORS-LIGNE)
// ============================================================================

static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Deye SUN-8K — Contrôleur Tachymétrique Noctua</title>
<style>
:root{
  --bg:#0f172a;--card:#1e293b;--card2:#273549;--border:#334155;
  --text:#f1f5f9;--muted:#94a3b8;--accent:#38bdf8;--ok:#22c55e;
  --warn:#f59e0b;--err:#ef4444;--btn:#0284c7;--btnH:#0369a1;
}
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--text);line-height:1.45;padding:16px}
.wrap{max-width:980px;margin:0 auto}
header{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:12px;margin-bottom:18px;padding-bottom:14px;border-bottom:1px solid var(--border)}
h1{font-size:1.3rem;font-weight:700;letter-spacing:-.01em}
.sub{font-size:.82rem;color:var(--muted)}
.pill{display:inline-flex;align-items:center;gap:8px;padding:6px 12px;border-radius:999px;font-size:.82rem;font-weight:600;background:var(--card);border:1px solid var(--border)}
.dot{width:10px;height:10px;border-radius:50%;background:var(--muted)}
.dot.ok{background:var(--ok);box-shadow:0 0 8px var(--ok)}
.dot.warn{background:var(--warn);box-shadow:0 0 8px var(--warn)}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:14px;margin-bottom:14px}
.card{background:var(--card);border:1px solid var(--border);border-radius:12px;padding:16px}
.card h2{font-size:1rem;font-weight:650;margin-bottom:10px;display:flex;justify-content:space-between;align-items:center;gap:8px}
.badge{font-size:.72rem;font-weight:700;padding:3px 9px;border-radius:999px;text-transform:uppercase;letter-spacing:.03em}
.badge.on{background:rgba(34,197,94,.16);color:#4ade80;border:1px solid rgba(34,197,94,.35)}
.badge.idle{background:rgba(148,163,184,.14);color:var(--muted);border:1px solid var(--border)}
.rpm-row{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin:10px 0}
.rpm-box{background:var(--card2);border:1px solid var(--border);border-radius:10px;padding:12px;text-align:center}
.rpm-label{font-size:.74rem;color:var(--muted);text-transform:uppercase;letter-spacing:.04em}
.rpm-val{font-size:1.95rem;font-weight:800;font-variant-numeric:tabular-nums;margin:2px 0}
.rpm-val.in{color:var(--accent)}
.rpm-val.out{color:#4ade80}
.rpm-hz{font-size:.78rem;color:var(--muted);font-variant-numeric:tabular-nums}
.meta{display:flex;justify-content:space-between;font-size:.8rem;color:var(--muted);padding-top:8px;border-top:1px solid var(--border)}
.field{margin-bottom:12px}
.field label{display:flex;justify-content:space-between;font-size:.84rem;color:var(--muted);margin-bottom:5px}
.field label strong{color:var(--text)}
.row{display:flex;gap:8px;align-items:center}
input[type=text],input[type=password],input[type=number],select{
  width:100%;padding:9px 11px;border-radius:8px;border:1px solid var(--border);
  background:var(--bg);color:var(--text);font-size:.92rem
}
input[type=number]{width:105px;text-align:right;font-variant-numeric:tabular-nums}
input[type=range]{flex:1;accent-color:var(--accent);cursor:pointer}
.btn{
  display:inline-flex;align-items:center;justify-content:center;gap:6px;
  padding:9px 14px;border-radius:8px;border:1px solid transparent;
  background:var(--btn);color:#fff;font-size:.86rem;font-weight:600;cursor:pointer
}
.btn:hover{background:var(--btnH)}
.btn.sec{background:var(--card2);border-color:var(--border);color:var(--text)}
.btn.sec:hover{background:#334155}
.btn.danger{background:rgba(239,68,68,.15);border-color:rgba(239,68,68,.4);color:#fca5a5}
.btn.danger:hover{background:rgba(239,68,68,.28)}
.actions{display:flex;flex-wrap:wrap;gap:8px;margin-top:12px}
.net-info{display:grid;grid-template-columns:1fr 1fr;gap:8px;background:var(--card2);border:1px solid var(--border);border-radius:8px;padding:10px;margin-bottom:12px;font-size:.8rem}
.net-info div span{display:block;color:var(--muted);font-size:.72rem}
.net-info div strong{font-variant-numeric:tabular-nums}
.hint{font-size:.75rem;color:var(--muted);margin-top:4px}
.chk{display:flex;align-items:center;gap:7px;font-size:.8rem;color:var(--muted);margin-top:6px;cursor:pointer}
.toast{position:fixed;bottom:18px;right:18px;padding:11px 16px;border-radius:10px;font-size:.86rem;font-weight:600;display:none;z-index:99;box-shadow:0 8px 24px rgba(0,0,0,.4)}
.toast.ok{background:#166534;color:#dcfce7;border:1px solid #22c55e}
.toast.err{background:#7f1d1d;color:#fee2e2;border:1px solid #ef4444}
footer{margin-top:12px;text-align:center;font-size:.76rem;color:var(--muted)}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <div>
      <h1>Deye SUN-8K — Multiplicateur RPM Noctua</h1>
      <div class="sub">Isolation matérielle Timer1 NMI (IRAM) • Wemos D1 Mini V2.3.0</div>
    </div>
    <div class="pill">
      <span id="gDot" class="dot"></span>
      <span id="gState">Connexion...</span>
    </div>
  </header>

  <div class="grid">
    <!-- Canal 0 : 9 cm -->
    <div class="card">
      <h2>
        <span>Canal 1 — Ventilateur 9 cm</span>
        <span id="b0" class="badge idle">En attente</span>
      </h2>
      <div class="sub" style="margin-bottom:6px">2× Noctua NF-A9-FLX (1600 RPM) → Deye NMB 09225VE (4500 RPM)</div>
      <div class="rpm-row">
        <div class="rpm-box">
          <div class="rpm-label">RPM Lus (Noctua)</div>
          <div id="inRpm0" class="rpm-val in">0</div>
          <div id="inHz0" class="rpm-hz">0.0 Hz</div>
        </div>
        <div class="rpm-box">
          <div class="rpm-label">RPM Simulés (Deye)</div>
          <div id="outRpm0" class="rpm-val out">0</div>
          <div id="outHz0" class="rpm-hz">0.0 Hz</div>
        </div>
      </div>
      <div class="meta">
        <span>Ratio actif : <strong id="rat0">×2.81</strong></span>
        <span>Impulsions : <strong id="pul0">0</strong></span>
      </div>
    </div>

    <!-- Canal 1 : 6 cm -->
    <div class="card">
      <h2>
        <span>Canal 2 — Ventilateur 6 cm</span>
        <span id="b1" class="badge idle">En attente</span>
      </h2>
      <div class="sub" style="margin-bottom:6px">2× Noctua NF-A6x25-FLX (3000 RPM) → Deye NMB 06025VE (7000 RPM)</div>
      <div class="rpm-row">
        <div class="rpm-box">
          <div class="rpm-label">RPM Lus (Noctua)</div>
          <div id="inRpm1" class="rpm-val in">0</div>
          <div id="inHz1" class="rpm-hz">0.0 Hz</div>
        </div>
        <div class="rpm-box">
          <div class="rpm-label">RPM Simulés (Deye)</div>
          <div id="outRpm1" class="rpm-val out">0</div>
          <div id="outHz1" class="rpm-hz">0.0 Hz</div>
        </div>
      </div>
      <div class="meta">
        <span>Ratio actif : <strong id="rat1">×2.33</strong></span>
        <span>Impulsions : <strong id="pul1">0</strong></span>
      </div>
    </div>
  </div>

  <div class="grid">
    <!-- Configuration Ratios -->
    <div class="card">
      <h2><span>Configuration des Ratios</span></h2>
      <form id="fRatios">
        <div class="field">
          <label for="nR0">
            <span>Ratio Canal 1 (9 cm)</span>
            <strong id="pR0">1600 → 4496 RPM</strong>
          </label>
          <div class="row">
            <input id="sR0" type="range" min="0.25" max="10.00" step="0.01" value="2.81">
            <input id="nR0" name="ratio0" type="number" min="0.25" max="10.00" step="0.01" value="2.81">
          </div>
        </div>

        <div class="field">
          <label for="nR1">
            <span>Ratio Canal 2 (6 cm)</span>
            <strong id="pR1">3000 → 6990 RPM</strong>
          </label>
          <div class="row">
            <input id="sR1" type="range" min="0.25" max="10.00" step="0.01" value="2.33">
            <input id="nR1" name="ratio1" type="number" min="0.25" max="10.00" step="0.01" value="2.33">
          </div>
        </div>

        <div class="hint">Prise en compte instantanée (&lt;100 µs) sans redémarrage et sauvegarde persistante en EEPROM.</div>
        <div class="actions">
          <button type="submit" class="btn">Appliquer &amp; Sauvegarder</button>
          <button type="button" id="btnDefRat" class="btn sec">Défauts NMB (2.81 / 2.33)</button>
        </div>
      </form>
    </div>

    <!-- Configuration WiFi AP + STA -->
    <div class="card">
      <h2><span>Configuration WiFi (AP + STA)</span></h2>
      <div class="net-info">
        <div><span>Station (STA)</span><strong id="staSt">—</strong></div>
        <div><span>IP STA / Signal</span><strong id="staIp">—</strong></div>
        <div><span>Point d'Accès (AP)</span><strong id="apInfo">—</strong></div>
        <div><span>IP AP / Clients</span><strong id="apIp">—</strong></div>
      </div>

      <form id="fWifi">
        <div class="field">
          <label for="staSsid"><span>SSID Réseau domestique (STA)</span></label>
          <div class="row">
            <input id="staSsid" name="staSsid" type="text" maxlength="32" placeholder="Laisser vide pour AP seul">
            <button type="button" id="btnScan" class="btn sec" style="white-space:nowrap">Scanner</button>
          </div>
          <select id="scanList" style="display:none;margin-top:6px"></select>
        </div>

        <div class="field">
          <label for="staPass"><span>Mot de passe STA</span></label>
          <input id="staPass" name="staPass" type="password" maxlength="64" placeholder="Laisser vide pour conserver l'actuel">
          <label class="chk"><input id="clearStaPass" type="checkbox"> Réseau STA ouvert (effacer le mot de passe)</label>
        </div>

        <div class="field">
          <label for="apSsid"><span>SSID Point d'Accès local (AP)</span></label>
          <input id="apSsid" name="apSsid" type="text" maxlength="32" required>
        </div>

        <div class="field">
          <label for="apPass"><span>Mot de passe AP (8–63 car., ou vide = ouvert)</span></label>
          <input id="apPass" name="apPass" type="password" maxlength="63" placeholder="Laisser vide pour conserver l'actuel">
          <label class="chk"><input id="clearApPass" type="checkbox"> AP ouvert (sans mot de passe)</label>
        </div>

        <div class="actions">
          <button type="submit" class="btn">Enregistrer WiFi</button>
          <button type="button" id="btnReboot" class="btn sec">Redémarrer</button>
          <button type="button" id="btnReset" class="btn danger">Usine</button>
        </div>
      </form>
    </div>
  </div>

  <footer id="foot">Chargement télémétrie...</footer>
</div>
<div id="toast" class="toast"></div>

<script>
const $=id=>document.getElementById(id);
let formInit=false;

function toast(msg,ok=true){
  const t=$('toast');
  t.textContent=msg;
  t.className='toast '+(ok?'ok':'err');
  t.style.display='block';
  clearTimeout(t._tm);
  t._tm=setTimeout(()=>t.style.display='none',3500);
}

function updPreview(){
  const r0=parseFloat($('nR0').value)||0;
  const r1=parseFloat($('nR1').value)||0;
  $('pR0').textContent='1600 → '+Math.round(1600*r0)+' RPM';
  $('pR1').textContent='3000 → '+Math.round(3000*r1)+' RPM';
}

function bindSlider(sId,nId){
  $(sId).addEventListener('input',()=>{$(nId).value=$(sId).value;updPreview();});
  $(nId).addEventListener('input',()=>{
    const v=parseFloat($(nId).value);
    if(!isNaN(v))$(sId).value=Math.min(10,Math.max(0.25,v));
    updPreview();
  });
}
bindSlider('sR0','nR0');
bindSlider('sR1','nR1');

$('btnDefRat').addEventListener('click',()=>{
  $('nR0').value=$('sR0').value='2.81';
  $('nR1').value=$('sR1').value='2.33';
  updPreview();
});

$('fRatios').addEventListener('submit',async e=>{
  e.preventDefault();
  const body=new URLSearchParams({ratio0:$('nR0').value,ratio1:$('nR1').value});
  try{
    const r=await fetch('/api/ratios',{method:'POST',body});
    const d=await r.json();
    toast(d.msg||(r.ok?'Ratios enregistrés':'Erreur'),r.ok);
  }catch(_){toast('Erreur de communication',false);}
});

$('fWifi').addEventListener('submit',async e=>{
  e.preventDefault();
  const body=new URLSearchParams({
    staSsid:$('staSsid').value.trim(),
    staPass:$('staPass').value,
    clearStaPass:$('clearStaPass').checked?'1':'0',
    apSsid:$('apSsid').value.trim(),
    apPass:$('apPass').value,
    clearApPass:$('clearApPass').checked?'1':'0'
  });
  try{
    const r=await fetch('/api/wifi',{method:'POST',body});
    const d=await r.json();
    toast(d.msg||(r.ok?'WiFi enregistré':'Erreur'),r.ok);
    if(r.ok){
      $('staPass').value='';$('apPass').value='';
      $('clearStaPass').checked=false;$('clearApPass').checked=false;
    }
  }catch(_){toast('Erreur de communication',false);}
});

$('btnScan').addEventListener('click',async()=>{
  $('btnScan').textContent='Scan...';
  $('btnScan').disabled=true;
  try{
    let nets=null;
    for(let i=0;i<15;i++){
      const r=await fetch('/api/scan');
      const d=await r.json();
      if(!d.scanning){nets=d.networks||[];break;}
      await new Promise(res=>setTimeout(res,400));
    }
    const sel=$('scanList');
    sel.innerHTML='';
    if(nets&&nets.length){
      const opt0=document.createElement('option');
      opt0.value='';opt0.textContent='— Sélectionner un réseau ('+nets.length+' trouvés) —';
      sel.appendChild(opt0);
      nets.forEach(n=>{
        const o=document.createElement('option');
        o.value=n.ssid;
        o.textContent=n.ssid+' ('+n.rssi+' dBm'+(n.open?', ouvert':'')+')';
        sel.appendChild(o);
      });
      sel.style.display='block';
      sel.onchange=()=>{if(sel.value)$('staSsid').value=sel.value;};
    }else{
      toast('Aucun réseau WiFi détecté',false);
    }
  }catch(_){toast('Échec du scan WiFi',false);}
  $('btnScan').textContent='Scanner';
  $('btnScan').disabled=false;
});

$('btnReboot').addEventListener('click',async()=>{
  if(!confirm('Redémarrer le Wemos D1 Mini ?'))return;
  await fetch('/api/reboot',{method:'POST'}).catch(()=>{});
  toast('Redémarrage en cours...');
});

$('btnReset').addEventListener('click',async()=>{
  if(!confirm('Réinitialiser tous les paramètres (ratios et WiFi) aux valeurs usine ?'))return;
  await fetch('/api/reset',{method:'POST'}).catch(()=>{});
  toast('Réinitialisation usine — redémarrage...');
});

function fmtUptime(s){
  const d=Math.floor(s/86400),h=Math.floor((s%86400)/3600),m=Math.floor((s%3600)/60),sec=s%60;
  return (d?d+'j ':'')+String(h).padStart(2,'0')+':'+String(m).padStart(2,'0')+':'+String(sec).padStart(2,'0');
}

async function poll(){
  try{
    const r=await fetch('/api/status',{cache:'no-store'});
    const d=await r.json();
    let actCnt=0;
    d.ch.forEach((c,i)=>{
      if(c.active)actCnt++;
      $('inRpm'+i).textContent=Math.round(c.inRpm);
      $('outRpm'+i).textContent=Math.round(c.outRpm);
      $('inHz'+i).textContent=c.inHz.toFixed(1)+' Hz';
      $('outHz'+i).textContent=c.outHz.toFixed(1)+' Hz';
      $('rat'+i).textContent='×'+c.ratio.toFixed(2);
      $('pul'+i).textContent=c.pulses;
      const b=$('b'+i);
      b.textContent=c.active?'Simulation active':'En attente';
      b.className='badge '+(c.active?'on':'idle');
    });

    const dot=$('gDot'),st=$('gState');
    if(actCnt===2){dot.className='dot ok';st.textContent='Simulation active (2/2 canaux)';}
    else if(actCnt===1){dot.className='dot warn';st.textContent='Simulation active (1/2 canal)';}
    else{dot.className='dot';st.textContent='En attente de signal tach';}

    $('staSt').textContent=d.wifi.staSsid?(d.wifi.staSsid+' — '+d.wifi.staStatus):'Non configuré';
    $('staIp').textContent=d.wifi.staConnected?(d.wifi.staIp+' ('+d.wifi.rssi+' dBm)'):'—';
    $('apInfo').textContent=d.wifi.apSsid+(d.wifi.apOpen?' (ouvert)':' (WPA2)');
    $('apIp').textContent=d.wifi.apIp+' ('+d.wifi.apClients+' cl.)';

    if(!formInit){
      formInit=true;
      $('nR0').value=$('sR0').value=d.ch[0].ratio.toFixed(2);
      $('nR1').value=$('sR1').value=d.ch[1].ratio.toFixed(2);
      $('staSsid').value=d.wifi.staSsid;
      $('apSsid').value=d.wifi.apSsid;
      updPreview();
    }

    $('foot').textContent='Uptime '+fmtUptime(d.sys.uptime)+' • CPU '+d.sys.cpuMhz+' MHz • RAM libre '+d.sys.heap+' o • Timer1 NMI actif';
  }catch(_){
    $('gDot').className='dot';
    $('gState').textContent='Hors ligne / reconnexion...';
  }
}

poll();
setInterval(poll,500);
</script>
</body>
</html>)rawliteral";

// ============================================================================
//  14. ROUTES HTTP / API REST
// ============================================================================

static void handleRoot(void) {
  g_server.sendHeader(F("Cache-Control"), F("no-cache"));
  g_server.send_P(200, PSTR("text/html; charset=utf-8"), INDEX_HTML);
}

static void handleApiStatus(void) {
  ChannelSnapshot s[NUM_CHANNELS];
  readChannelSnapshot(CH_9CM, s[CH_9CM]);
  readChannelSnapshot(CH_6CM, s[CH_6CM]);

  const bool        staConn = (WiFi.status() == WL_CONNECTED);
  const wl_status_t staSt   = WiFi.status();

  char escStaSsid[72];
  char escApSsid[72];
  char escStaStatus[48];
  jsonEscape(escStaSsid,   sizeof(escStaSsid),   g_cfg.staSsid);
  jsonEscape(escApSsid,    sizeof(escApSsid),    g_cfg.apSsid);
  jsonEscape(escStaStatus, sizeof(escStaStatus), wifiStatusLabel(staSt));

  const IPAddress staIp = staConn ? WiFi.localIP() : IPAddress(0, 0, 0, 0);
  const IPAddress apIp  = WiFi.softAPIP();

  char json[768];
  snprintf(
      json, sizeof(json),
      "{\"ch\":["
        "{\"active\":%s,\"inRpm\":%.1f,\"outRpm\":%.1f,\"inHz\":%.2f,\"outHz\":%.2f,\"ratio\":%.2f,\"pulses\":%lu},"
        "{\"active\":%s,\"inRpm\":%.1f,\"outRpm\":%.1f,\"inHz\":%.2f,\"outHz\":%.2f,\"ratio\":%.2f,\"pulses\":%lu}"
      "],\"wifi\":{"
        "\"staSsid\":\"%s\",\"staConnected\":%s,\"staStatus\":\"%s\","
        "\"staIp\":\"%u.%u.%u.%u\",\"rssi\":%d,"
        "\"apSsid\":\"%s\",\"apOpen\":%s,\"apIp\":\"%u.%u.%u.%u\",\"apClients\":%u"
      "},\"sys\":{"
        "\"uptime\":%lu,\"heap\":%u,\"cpuMhz\":%u"
      "}}",
      s[0].active ? "true" : "false", s[0].inRpm, s[0].outRpm, s[0].inHz, s[0].outHz,
      g_cfg.ratio[0], (unsigned long)s[0].pulseCount,
      s[1].active ? "true" : "false", s[1].inRpm, s[1].outRpm, s[1].inHz, s[1].outHz,
      g_cfg.ratio[1], (unsigned long)s[1].pulseCount,
      escStaSsid, staConn ? "true" : "false", escStaStatus,
      staIp[0], staIp[1], staIp[2], staIp[3], staConn ? (int)WiFi.RSSI() : 0,
      escApSsid, (strlen(g_cfg.apPass) < 8) ? "true" : "false",
      apIp[0], apIp[1], apIp[2], apIp[3], (unsigned int)WiFi.softAPgetStationNum(),
      (unsigned long)(millis() / 1000UL), (unsigned int)ESP.getFreeHeap(),
      (unsigned int)ESP.getCpuFreqMHz());

  g_server.sendHeader(F("Cache-Control"), F("no-store"));
  // Utilise l'overload send(int, const char*, const char*) : zéro allocation String sur le tas
  g_server.send(200, "application/json", json);
}

static void handleApiRatios(void) {
  if (!g_server.hasArg("ratio0") || !g_server.hasArg("ratio1")) {
    g_server.send(400, F("application/json"), F("{\"ok\":false,\"msg\":\"Paramètres ratio0/ratio1 manquants\"}"));
    return;
  }

  const float r0 = g_server.arg("ratio0").toFloat();
  const float r1 = g_server.arg("ratio1").toFloat();

  if (isnan(r0) || isnan(r1) || r0 < RATIO_MIN || r0 > RATIO_MAX || r1 < RATIO_MIN || r1 > RATIO_MAX) {
    g_server.send(400, F("application/json"), F("{\"ok\":false,\"msg\":\"Ratios hors plage (0.25 à 10.00)\"}"));
    return;
  }

  g_cfg.ratio[CH_9CM] = r0;
  g_cfg.ratio[CH_6CM] = r1;

  // 1) Mise à jour immédiate (< 100 µs) du moteur temps réel NMI
  applyRatiosToEngine();

  // 2) Sauvegarde persistante en EEPROM (la NMI IRAM reste active sans jitter)
  const bool saved = saveConfig();

  char resp[128];
  snprintf(resp, sizeof(resp),
           "{\"ok\":%s,\"ratio0\":%.2f,\"ratio1\":%.2f,\"msg\":\"%s\"}",
           saved ? "true" : "false", r0, r1,
           saved ? "Ratios appliqués et sauvegardés" : "Appliqués, erreur écriture EEPROM");
  g_server.send(saved ? 200 : 500, "application/json", resp);
}

static void handleApiWifi(void) {
  if (!g_server.hasArg("apSsid")) {
    g_server.send(400, F("application/json"), F("{\"ok\":false,\"msg\":\"SSID AP manquant\"}"));
    return;
  }

  String newStaSsid   = g_server.arg("staSsid");
  String newStaPass   = g_server.arg("staPass");
  bool   clearStaPass = (g_server.arg("clearStaPass") == "1");
  String newApSsid    = g_server.arg("apSsid");
  String newApPass    = g_server.arg("apPass");
  bool   clearApPass  = (g_server.arg("clearApPass") == "1");

  newStaSsid.trim();
  newApSsid.trim();

  if (newApSsid.length() < 1 || newApSsid.length() > 32) {
    g_server.send(400, F("application/json"), F("{\"ok\":false,\"msg\":\"SSID AP invalide (1 à 32 car.)\"}"));
    return;
  }
  if (newStaSsid.length() > 32) {
    g_server.send(400, F("application/json"), F("{\"ok\":false,\"msg\":\"SSID STA trop long (max 32 car.)\"}"));
    return;
  }
  if (!clearApPass && newApPass.length() > 0 && (newApPass.length() < 8 || newApPass.length() > 63)) {
    g_server.send(400, F("application/json"), F("{\"ok\":false,\"msg\":\"Mot de passe AP : 8 à 63 car. (ou cocher AP ouvert)\"}"));
    return;
  }
  if (newStaPass.length() > 64) {
    g_server.send(400, F("application/json"), F("{\"ok\":false,\"msg\":\"Mot de passe STA trop long\"}"));
    return;
  }

  const bool staSsidChanged = (newStaSsid != String(g_cfg.staSsid));
  strlcpy(g_cfg.staSsid, newStaSsid.c_str(), sizeof(g_cfg.staSsid));

  if (clearStaPass || newStaSsid.length() == 0) {
    g_cfg.staPass[0] = '\0';
  } else if (newStaPass.length() > 0) {
    strlcpy(g_cfg.staPass, newStaPass.c_str(), sizeof(g_cfg.staPass));
  } else if (staSsidChanged) {
    // Nouveau SSID sans mot de passe saisi -> réseau ouvert
    g_cfg.staPass[0] = '\0';
  }

  strlcpy(g_cfg.apSsid, newApSsid.c_str(), sizeof(g_cfg.apSsid));
  if (clearApPass) {
    g_cfg.apPass[0] = '\0';
  } else if (newApPass.length() >= 8) {
    strlcpy(g_cfg.apPass, newApPass.c_str(), sizeof(g_cfg.apPass));
  }

  const bool saved = saveConfig();

  // Application différée de 600 ms pour laisser la réponse HTTP parvenir au navigateur
  g_pendingWifiApply = true;
  g_wifiApplyAtMs    = millis() + 600UL;

  g_server.send(saved ? 200 : 500, F("application/json"),
                saved ? F("{\"ok\":true,\"msg\":\"WiFi sauvegardé — reconnexion en cours...\"}")
                      : F("{\"ok\":false,\"msg\":\"Erreur écriture EEPROM\"}"));
}

// Scan WiFi asynchrone non bloquant (ne fige ni le serveur HTTP ni la NMI)
static void handleApiScan(void) {
  const int8_t n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    g_server.send(200, "application/json", "{\"scanning\":true,\"networks\":[]}");
    return;
  }
  if (n == WIFI_SCAN_FAILED) {
    if (!g_scanInProgress) {
      g_scanInProgress = true;
      WiFi.scanNetworks(true, false); // Asynchrone, ignore les SSID cachés
      g_server.send(200, "application/json", "{\"scanning\":true,\"networks\":[]}");
    } else {
      g_scanInProgress = false;
      g_server.send(200, "application/json", "{\"scanning\":false,\"networks\":[]}");
    }
    return;
  }

  // Résultats prêts
  g_scanInProgress = false;
  String out;
  out.reserve(512);
  out = F("{\"scanning\":false,\"networks\":[");

  const int count = (n > 15) ? 15 : n;
  bool first = true;
  for (int i = 0; i < count; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;
    char esc[72];
    jsonEscape(esc, sizeof(esc), ssid.c_str());

    char item[128];
    snprintf(item, sizeof(item), "%s{\"ssid\":\"%s\",\"rssi\":%d,\"open\":%s}",
             first ? "" : ",", esc, (int)WiFi.RSSI(i),
             (WiFi.encryptionType(i) == ENC_TYPE_NONE) ? "true" : "false");
    out += item;
    first = false;
  }
  out += F("]}");

  WiFi.scanDelete();
  g_server.send(200, F("application/json"), out);
}

static void handleApiReboot(void) {
  g_pendingReboot = true;
  g_rebootAtMs    = millis() + 500UL;
  g_server.send(200, F("application/json"), F("{\"ok\":true,\"msg\":\"Redémarrage...\"}"));
}

static void handleApiReset(void) {
  setDefaultConfig(g_cfg);
  applyRatiosToEngine();
  saveConfig();
  g_pendingReboot = true;
  g_rebootAtMs    = millis() + 600UL;
  g_server.send(200, F("application/json"), F("{\"ok\":true,\"msg\":\"Paramètres usine restaurés\"}"));
}

static void registerWebRoutes(void) {
  g_server.on("/",           HTTP_GET,  handleRoot);
  g_server.on("/api/status", HTTP_GET,  handleApiStatus);
  g_server.on("/api/ratios", HTTP_POST, handleApiRatios);
  g_server.on("/api/wifi",   HTTP_POST, handleApiWifi);
  g_server.on("/api/scan",   HTTP_GET,  handleApiScan);
  g_server.on("/api/reboot", HTTP_POST, handleApiReboot);
  g_server.on("/api/reset",  HTTP_POST, handleApiReset);
  g_server.onNotFound([]() {
    g_server.redirect("/");
  });
  g_server.begin();
}

// ============================================================================
//  15. SETUP & LOOP
// ============================================================================

void setup(void) {
  // LED d'état : éteinte au démarrage (active-LOW interne, active-HIGH externe)
  pinMode(PIN_LED_INTERNAL, OUTPUT);
  digitalWrite(PIN_LED_INTERNAL, HIGH);
  pinMode(PIN_LED_EXTERNAL, OUTPUT);
  digitalWrite(PIN_LED_EXTERNAL, LOW);

  Serial.begin(115200);
  Serial.println();
  Serial.println(F("[DEYE-FAN] Démarrage du multiplicateur tachymétrique..."));

  // 1) Chargement de la configuration persistante EEPROM (CRC-32)
  EEPROM.begin(EEPROM_SIZE);
  if (!loadConfig()) {
    Serial.println(F("[DEYE-FAN] EEPROM vierge ou invalide -> écriture des valeurs par défaut."));
    saveConfig();
  }
  Serial.printf("[DEYE-FAN] Ratios chargés : 9cm=x%.2f | 6cm=x%.2f\n",
                g_cfg.ratio[CH_9CM], g_cfg.ratio[CH_6CM]);

  // 2) Démarrage PRIORITAIRE du moteur temps réel Timer1 NMI AVANT le WiFi !
  //    La conversion tach fonctionne ainsi dès la première milliseconde, même
  //    pendant la négociation WiFi initiale.
  startTachEngine();
  Serial.println(F("[DEYE-FAN] Moteur temps réel Timer1 NMI démarré (isolation IRAM active)."));

  // 3) Démarrage WiFi simultané AP + STA et serveur Web HTTP
  applyWifiConfig();
  registerWebRoutes();

  Serial.printf("[DEYE-FAN] AP actif : SSID='%s' IP=%s\n",
                g_cfg.apSsid, WiFi.softAPIP().toString().c_str());
  if (g_cfg.staSsid[0] != '\0') {
    Serial.printf("[DEYE-FAN] Connexion STA lancée vers '%s'...\n", g_cfg.staSsid);
  }
}

void loop(void) {
  // Traitement des requêtes HTTP (totalement isolé du moteur Timer1 NMI)
  g_server.handleClient();

  // Entretien WiFi STA / mDNS / actions différées
  maintainWifiAndMdns();

  // Lecture légère de l'état d'activité (toutes les 50 ms) pour piloter la LED
  static uint32_t lastLedPollMs = 0;
  static bool     act0          = false;
  static bool     act1          = false;

  const uint32_t nowMs = millis();
  if ((uint32_t)(nowMs - lastLedPollMs) >= 50UL) {
    lastLedPollMs = nowMs;
    ChannelSnapshot s0, s1;
    readChannelSnapshot(CH_9CM, s0);
    readChannelSnapshot(CH_6CM, s1);
    act0 = s0.active;
    act1 = s1.active;
  }

  updateStatusLed(act0, act1);
}

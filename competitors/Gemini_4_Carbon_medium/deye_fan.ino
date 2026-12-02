/*
 * ======================================================================================
 *  DEYE SUN-8K-SG05LP1-EU-AM2-P — Simulateur / Multiplicateur Tachymétrique Double Canal
 *  Carte cible : LOLIN(WEMOS) D1 mini V2.3.0 (ESP-12S / ESP8266EX, 80 MHz ou 160 MHz)
 *  Fichier     : deye_fan.ino
 * ======================================================================================
 *
 *  CONTEXTE MATÉRIEL :
 *  - Canal 0 (9 cm) : 2x Noctua NF-A9-FLX (~1600 RPM) remplaçant NMB 09225VE-12N-CU (4500 RPM)
 *                     Ratio par défaut = 4500 / 1600 = 2.8125 (~2.81x)
 *                     Entrée ESP8266 : D5 (GPIO14) via étage tampon NPN inverseur (BC547)
 *                     Sortie ESP8266 : D1 (GPIO5)  via collecteur ouvert NPN (2N2222) -> Deye
 *
 *  - Canal 1 (6 cm) : 2x Noctua NF-A6x25-FLX (~3000 RPM) remplaçant NMB 06025VE-12N-CL (7000 RPM)
 *                     Ratio par défaut = 7000 / 3000 = 2.3333 (~2.33x)
 *                     Entrée ESP8266 : D6 (GPIO12) via étage tampon NPN inverseur (BC547)
 *                     Sortie ESP8266 : D2 (GPIO4)  via collecteur ouvert NPN (2N2222) -> Deye
 *
 *  - LED de statut  : LED bleue intégrée au Wemos D1 Mini sur D4 (GPIO2, active à l'état BAS)
 *                     * Allumée fixe        : Simulation active (au moins 1 canal émet des RPM)
 *                     * Flash bref (1.5 s)  : En attente d'un signal tachymétrique (0 RPM)
 *
 *  ARCHITECTURE LOGICIELLE D'ISOLATION TEMPS RÉEL STRICTE (NMI NIVEAU 15+) :
 *  -------------------------------------------------------------------------
 *  Sur ESP8266 (Xtensa LX106), la pile WiFi fermée d'Espressif s'exécute au niveau
 *  d'interruption 1 et masque régulièrement toutes les interruptions de niveau 1 à 14
 *  (via xt_rsil(15) / ETS_INTR_LOCK) pendant 200 à 800 µs lors des trames RF, beacons
 *  et chiffrements WPA2. Par conséquent :
 *    - attachInterrupt() (GPIO, niveau 1) subit jusqu'à ~500 µs de gigue (jitter) en lecture.
 *    - timer1_attachInterrupt() (FRC1 standard, niveau 1) subit la même gigue en émission.
 *    - loop() / Ticker subissent 10 à 100 ms de latence lors des requêtes HTTP ou accès Flash.
 *
 *  Pour garantir une ISOLATION TOTALE (lecture ET émission) vis-à-vis du WiFi, du serveur HTTP
 *  et des écritures EEPROM/Flash :
 *    1. Le Timer matériel FRC1 (Timer1, horloge APB fixe 80 MHz, résolution 12,5 ns) est attaché
 *       en mode NMI (Non-Maskable Interrupt, priorité supérieure à xt_rsil(15) et au WiFi) via
 *       ETS_FRC_TIMER1_NMI_INTR_ATTACH().
 *    2. L'intégralité du pipeline tachymétrique réside en IRAM (code) et DRAM (données) :
 *       - Échantillonnage direct du registre matériel GPI (0x60000318) à 20 kHz (toutes les 50 µs)
 *         avec intégrateur anti-parasites EMI (3 échantillons stables = 150 µs).
 *       - Horodatage sur le compteur de cycles matériel CPU 32 bits (rsr ccount).
 *       - Mesure sur 1 tour mécanique complet (2 impulsions tach = 360°) afin d'éliminer
 *         totalement l'asymétrie mécanique des pôles magnétiques du rotor brushless, suivie
 *         d'un filtre IIR entier adaptatif sans division.
 *       - Conversion de période par multiplication entière 32 bits virgule fixe (Q16) utilisant
 *         exclusivement l'instruction matérielle MULL (aucun flottant, aucune division en NMI,
 *         aucun appel vers la Flash SPI).
 *       - Ordonnancement dynamique one-shot (TIM_SINGLE) + fenêtre d'ajustement fin sur CCOUNT
 *         pilotant directement les registres GPOS / GPOC (précision < 0,2 µs, continuité de phase
 *         absolue lors des changements de vitesse ou de ratio).
 *    3. La communication entre la NMI et loop() (serveur Web) est 100 % sans verrou (lock-free) :
 *       - Seqlock (compteur de séquence pair/impair) pour la télémétrie NMI -> Web (car
 *         noInterrupts() ne peut pas masquer une NMI sur ESP8266).
 *       - Écriture atomique 32 bits alignée pour la mise à jour des ratios Web -> NMI.
 *    4. Aucun appel à analogWrite(), tone() ou Servo n'est effectué dans le firmware (même la
 *       LED est pilotée via GPOS/GPOC) afin que le générateur PWM du core Arduino ne touche
 *       jamais au Timer1.
 *
 *  CONFIGURATION ARDUINO IDE :
 *  - Type de carte : "LOLIN(WEMOS) D1 R2 & mini" ou "LOLIN(WEMOS) D1 mini" (Core ESP8266 2.7+ / 3.x)
 *  - CPU Frequency : 80 MHz ou 160 MHz (détection matérielle automatique au démarrage et en NMI)
 *  -Bibliothèques  : Uniquement les bibliothèques natives du core ESP8266 (aucune dépendance externe)
 * ======================================================================================
 */

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <EEPROM.h>
#include <stddef.h>
#include <string.h>
#include <math.h>

extern "C" {
  #include "ets_sys.h"
  #include "user_interface.h"
}

// ======================================================================================
// 1. DÉFINITION DU BROCHAGE (WEMOS D1 MINI V2.3.0 / ESP-12S)
// ======================================================================================
// Broches choisies spécifiquement hors des broches de boot-strapping critiques
// (D3/GPIO0 et D8/GPIO15 sont évitées pour garantir un démarrage 100 % fiable).
static constexpr uint8_t PIN_TACH_IN_9CM  = 14; // D5 (GPIO14) <- Collecteur Q_IN1  (Noctua 9 cm)
static constexpr uint8_t PIN_TACH_IN_6CM  = 12; // D6 (GPIO12) <- Collecteur Q_IN2  (Noctua 6 cm)
static constexpr uint8_t PIN_TACH_OUT_9CM = 5;  // D1 (GPIO5)  -> Base Q_OUT1 (2N2222 -> Deye 9 cm)
static constexpr uint8_t PIN_TACH_OUT_6CM = 4;  // D2 (GPIO4)  -> Base Q_OUT2 (2N2222 -> Deye 6 cm)
static constexpr uint8_t PIN_STATUS_LED   = 2;  // D4 (GPIO2)  -> LED intégrée Wemos (active BAS)

static constexpr uint32_t MASK_LED = (1UL << PIN_STATUS_LED);

// ======================================================================================
// 2. CONSTANTES MÉTIER, LIMITES ET PARAMÈTRES PAR DÉFAUT
// ======================================================================================
static constexpr uint8_t  NUM_CHANNELS       = 2;
static constexpr uint8_t  CH_9CM             = 0;
static constexpr uint8_t  CH_6CM             = 1;

// Ratios par défaut :
// - 9 cm : NMB 09225VE-12N-CU (4500 RPM) / Noctua NF-A9-FLX (1600 RPM)    = 2.8125
// - 6 cm : NMB 06025VE-12N-CL (7000 RPM) / Noctua NF-A6x25-FLX (3000 RPM) = 2.3333
static constexpr float    DEFAULT_RATIO_9CM  = 2.8125f;
static constexpr float    DEFAULT_RATIO_6CM  = 2.3333f;
static constexpr float    MIN_RATIO          = 0.10f;
static constexpr float    MAX_RATIO          = 10.00f;

// Paramètres WiFi par défaut (Mode AP + STA simultané)
static const char DEFAULT_AP_SSID[]          = "Deye-Fan-Sim";
static const char DEFAULT_AP_PASS[]          = "deye12345"; // >= 8 caractères (WPA2)
static const char DEFAULT_HOSTNAME[]         = "deye-fan-sim";

// Constantes temporelles du moteur NMI
static constexpr uint32_t POLL_INTERVAL_US   = 50UL;      // Échantillonnage entrées à 20 kHz
static constexpr uint8_t  DEBOUNCE_SAMPLES   = 3U;        // 3 x 50 µs = 150 µs anti-EMI
static constexpr uint32_t MIN_PULSE_US       = 2000UL;    // Anti-rebond : max 15 000 RPM en entrée
static constexpr uint32_t STALL_TIMEOUT_US   = 1200000UL; // Arrêt ventilateur détecté après 1,2 s
static constexpr uint32_t MIN_HALF_OUT_US    = 500UL;     // Plafond sécurité sortie : 30 000 RPM max
static constexpr uint32_t MAX_HALF_OUT_US    = 500000UL;  // Plancher sortie active  : 30 RPM min
static constexpr uint32_t SPIN_WINDOW_US     = 3UL;       // Fenêtre d'alignement fin CCOUNT (3 µs)
static constexpr uint32_t IRQ_LEAD_US        = 2UL;       // Avance de réveil Timer1 NMI (2 µs)

// ======================================================================================
// 3. STRUCTURES DE DONNÉES (PERSISTANCE EEPROM & ÉTAT NMI EN DRAM)
// ======================================================================================
static constexpr uint32_t CFG_MAGIC          = 0x44455938UL; // "DEY8"
static constexpr uint16_t CFG_VERSION        = 1U;
static constexpr size_t   EEPROM_BYTES       = 512U;

struct PersistedConfig {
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

// États internes de la machine à états d'acquisition par canal (exécutée en NMI)
enum ChannelSyncState : uint8_t {
  CH_STATE_IDLE  = 0, // Ventilateur à l'arrêt, sortie au repos (transistor Q_OUT bloqué)
  CH_STATE_SYNC1 = 1, // 1er front montant capturé, attente du 2e front
  CH_STATE_RUN   = 2  // Régime établi : mesure sur 1 tour complet (2 impulsions) + émission
};

// Structure d'état temps réel d'un canal — intégralement placée en DRAM (jamais en Flash)
struct TachChannelNmi {
  // Configuration statique du brochage (masques de registres GPIO)
  uint32_t inMask;
  uint32_t outMask;

  // Paramètre Web -> NMI (lecture atomique 32 bits alignée) :
  // invFactorQ16 = round(65536 / (4 * ratio)) = round(16384 / ratio)
  volatile uint32_t invFactorQ16;

  // Filtrage numérique d'entrée et détection de fronts (privé NMI)
  uint8_t  stableLevel;
  uint8_t  integrator;
  uint8_t  syncState;
  uint8_t  outLevelHigh;

  // Historique des 2 derniers fronts montants pour mesure sur 360° mécaniques
  uint32_t lastEdgeCycle;      // Front [n-1]
  uint32_t prevEdgeCycle;      // Front [n-2] (1 tour mécanique complet = 2 impulsions)
  uint32_t smoothRevCycles;    // Durée filtrée d'un tour complet en cycles CPU

  // Synthèse de sortie à continuité de phase (privé NMI)
  uint8_t  outActive;
  uint32_t halfPeriodCycles;   // Demi-période de sortie courante en cycles CPU
  uint32_t nextOutEdgeCycle;   // Prochain instant exact CCOUNT de basculement GPIO

  // Télémétrie NMI -> loop() protégée par Seqlock sans verrou
  volatile uint32_t seq;                // Pair = cohérent, Impair = écriture NMI en cours
  volatile uint32_t telRevCycles;       // Copie atomique de smoothRevCycles
  volatile uint32_t telHalfOutCycles;   // Copie atomique de halfPeriodCycles
  volatile uint32_t telInEdges;         // Compteur total d'impulsions lues
  volatile uint32_t telOutPulses;       // Compteur total d'impulsions simulées
  volatile uint8_t  telActive;          // 1 = simulation active, 0 = attente signal
};

// Variables globales en DRAM utilisées par la NMI
static TachChannelNmi g_ch[NUM_CHANNELS];
static uint32_t       g_cpuMHz             = 80UL;
static uint32_t       g_pollIntervalCycles = 4000UL;
static uint32_t       g_minPulseCycles     = 160000UL;
static uint32_t       g_stallTimeoutCycles = 96000000UL;
static uint32_t       g_minHalfOutCycles   = 40000UL;
static uint32_t       g_maxHalfOutCycles   = 40000000UL;
static uint32_t       g_spinWindowCycles   = 240UL;
static uint32_t       g_irqLeadCycles      = 160UL;
static uint32_t       g_nextPollCycle      = 0UL;

// Configuration courante et serveur HTTP (contexte loop())
static PersistedConfig  g_cfg;
static ESP8266WebServer g_server(80);

// Gestion non bloquante du WiFi STA (protection anti-saut de canal du SoftAP)
static bool     g_staConfigured       = false;
static bool     g_staConnecting       = false;
static uint32_t g_staAttemptStartMs   = 0UL;
static uint32_t g_staLastRetryMs      = 0UL;
static bool     g_wifiReloadPending   = false;
static uint32_t g_wifiReloadAtMs      = 0UL;

// Gestion non bloquante du scan WiFi
static bool     g_scanInProgress      = false;

// ======================================================================================
// 4. PRIMITIVES BAS NIVEAU IRAM (EXÉCUTÉES DANS LA NMI — ZÉRO ACCÈS FLASH / ZÉRO DIV)
// ======================================================================================

// Lecture directe en 1 instruction du registre matériel Xtensa CCOUNT
static inline __attribute__((always_inline)) IRAM_ATTR uint32_t getCycleCountIrq() {
  uint32_t ccount;
  __asm__ __volatile__("rsr %0, ccount" : "=a"(ccount));
  return ccount;
}

// Conversion cycles/tour -> demi-période de sortie en cycles CPU sans division ni 64 bits :
// halfPeriodCycles = revCycles / (4 * ratio) = (revCycles * invFactorQ16) >> 16
// Découpage 32 bits garantissant zéro dépassement (overflow) sur l'instruction MULL
// pour toute vitesse >= 40 RPM (@160 MHz) et tout ratio dans [0.10 .. 10.00].
static inline __attribute__((always_inline)) IRAM_ATTR uint32_t scaleRevToHalfCyclesIrq(
    uint32_t revCycles, uint32_t invQ16) {
  uint32_t hi = revCycles >> 16;
  uint32_t lo = (revCycles & 0xFFFFUL) >> 2; // 0 .. 16383
  uint32_t halfCyc = (hi * invQ16) + ((lo * invQ16) >> 14);
  if (halfCyc < g_minHalfOutCycles) {
    halfCyc = g_minHalfOutCycles;
  } else if (halfCyc > g_maxHalfOutCycles) {
    halfCyc = g_maxHalfOutCycles;
  }
  return halfCyc;
}

// Publication sans verrou (Seqlock) des mesures de la NMI vers loop()
static inline __attribute__((always_inline)) IRAM_ATTR void publishChannelTelemetryIrq(uint8_t chIdx) {
  TachChannelNmi &ch = g_ch[chIdx];
  uint32_t s = ch.seq;
  ch.seq = s + 1UL; // Impair : mise à jour en cours
  __asm__ __volatile__("" ::: "memory");
  ch.telRevCycles     = ch.smoothRevCycles;
  ch.telHalfOutCycles = ch.halfPeriodCycles;
  ch.telActive        = ch.outActive;
  __asm__ __volatile__("" ::: "memory");
  ch.seq = s + 2UL; // Pair : instantané cohérent
}

// Traitement de l'entrée tachymétrique d'un canal (appelé à 20 kHz depuis la NMI)
static inline __attribute__((always_inline)) IRAM_ATTR void processInputChannelIrq(
    uint8_t chIdx, uint32_t gpiReg, uint32_t nowCycles) {
  TachChannelNmi &ch = g_ch[chIdx];
  // 1. Intégrateur numérique anti-bruit EMI (exige DEBOUNCE_SAMPLES lectures identiques)
  uint8_t rawBit = (gpiReg & ch.inMask) ? 1U : 0U;
  if (rawBit != ch.stableLevel) {
    uint8_t cnt = ch.integrator + 1U;
    if (cnt >= DEBOUNCE_SAMPLES) {
      ch.stableLevel = rawBit;
      ch.integrator  = 0U;

      // Le tampon d'entrée NPN (Q_IN) inverse la sortie collecteur ouvert du Noctua :
      // Lorsque le capteur Hall du Noctua tire vigoureusement TACH à GND (front actif net),
      // Q_IN se bloque et la broche GPIO passe de BAS (0) à HAUT (1).
      if (rawBit == 1U) {
        if (ch.syncState == CH_STATE_IDLE) {
          // Premier front après arrêt : armement sans émettre tout de suite
          ch.lastEdgeCycle = nowCycles;
          ch.syncState     = CH_STATE_SYNC1;
          ch.telInEdges    = ch.telInEdges + 1UL;
        } else {
          uint32_t pulseCycles = nowCycles - ch.lastEdgeCycle;
          // Rejet des rebonds parasites anormalement courts (< 2000 µs)
          if (pulseCycles >= g_minPulseCycles) {
            ch.telInEdges = ch.telInEdges + 1UL;

            uint32_t measuredRevCycles;
            if (ch.syncState == CH_STATE_SYNC1) {
              // Dès la 2e impulsion (1/2 tour), démarrage immédiat de la simulation
              measuredRevCycles  = pulseCycles << 1;
              ch.smoothRevCycles = measuredRevCycles;
              ch.syncState       = CH_STATE_RUN;
            } else {
              // À partir de la 3e impulsion : mesure exacte sur 1 tour complet (360°, 2 pôles)
              // Annule à 100 % toute asymétrie mécanique d'aimantation du rotor !
              measuredRevCycles = nowCycles - ch.prevEdgeCycle;

              // Filtre IIR entier adaptatif (alpha = 1/4 en régime établi, saut direct si
              // variation rapide > 25 % à l'accélération/décélération du ventilateur)
              int32_t diff = (int32_t)(measuredRevCycles - ch.smoothRevCycles);
              int32_t absDiff = (diff < 0) ? -diff : diff;
              if ((uint32_t)absDiff > (ch.smoothRevCycles >> 2)) {
                ch.smoothRevCycles = measuredRevCycles;
              } else {
                ch.smoothRevCycles = (uint32_t)((int32_t)ch.smoothRevCycles + (diff >> 2));
              }
            }

            ch.prevEdgeCycle    = ch.lastEdgeCycle;
            ch.lastEdgeCycle    = nowCycles;
            ch.halfPeriodCycles = scaleRevToHalfCyclesIrq(ch.smoothRevCycles, ch.invFactorQ16);

            // Démarrage sans glitch si la sortie était au repos
            if (!ch.outActive) {
              ch.outActive        = 1U;
              ch.outLevelHigh     = 1U;
              GPOS                = ch.outMask; // Sature Q_OUT -> tire TACH Deye à GND
              ch.nextOutEdgeCycle = nowCycles + ch.halfPeriodCycles;
            }
            publishChannelTelemetryIrq(chIdx);
          }
        }
      }
    } else {
      ch.integrator = cnt;
    }
  } else {
    ch.integrator = 0U;
  }

  // 2. Surveillance d'arrêt du ventilateur (Stall / Timeout > 1,2 s sans impulsion)
  // Note : une fois en CH_STATE_IDLE, on ne soustrait plus (nowCycles - lastEdgeCycle),
  // ce qui élimine tout risque de faux réveil lors du rebouclage 32 bits de CCOUNT (26,8 s @ 160 MHz).
  if (ch.syncState != CH_STATE_IDLE) {
    if ((uint32_t)(nowCycles - ch.lastEdgeCycle) > g_stallTimeoutCycles) {
      ch.syncState        = CH_STATE_IDLE;
      ch.outActive        = 0U;
      ch.outLevelHigh     = 0U;
      ch.smoothRevCycles  = 0UL;
      ch.halfPeriodCycles = 0UL;
      GPOC                = ch.outMask; // Bloque Q_OUT -> ligne TACH Deye relâchée (0 RPM)
      publishChannelTelemetryIrq(chIdx);
    }
  }
}

// Basculement de sortie d'un canal avec alignement fin sur CCOUNT (continuité de phase)
static inline __attribute__((always_inline)) IRAM_ATTR void serviceOutputChannelIrq(uint8_t chIdx) {
  TachChannelNmi &ch = g_ch[chIdx];
  if (!ch.outActive) {
    return;
  }
  int32_t rem = (int32_t)(ch.nextOutEdgeCycle - getCycleCountIrq());
  if (rem <= (int32_t)g_spinWindowCycles) {
    // Attente active ultra-courte (<= 3 µs max) pour frapper le cycle CPU exact
    while ((int32_t)(ch.nextOutEdgeCycle - getCycleCountIrq()) > 0) {
      // Spin en IRAM (< 3 µs)
    }
    if (ch.outLevelHigh) {
      GPOC            = ch.outMask; // Relâche le collecteur ouvert (état HAUT côté Deye)
      ch.outLevelHigh = 0U;
    } else {
      GPOS            = ch.outMask; // Tire le collecteur ouvert à GND (état BAS côté Deye)
      ch.outLevelHigh = 1U;
      ch.telOutPulses = ch.telOutPulses + 1UL;
    }

    // Recalcule dynamiquement la demi-période au cas où l'utilisateur vient de modifier
    // le ratio dans l'interface Web (transition immédiate et sans discontinuité de phase !)
    uint32_t hp = scaleRevToHalfCyclesIrq(ch.smoothRevCycles, ch.invFactorQ16);
    ch.halfPeriodCycles = hp;
    ch.nextOutEdgeCycle += hp;

    // Garde-fou de resynchronisation si un événement exceptionnel avait retardé l'échéance
    uint32_t afterCycles = getCycleCountIrq();
    if ((int32_t)(afterCycles - ch.nextOutEdgeCycle) >= 0) {
      ch.nextOutEdgeCycle = afterCycles + hp;
    }
  }
}

// ======================================================================================
// 5. GESTIONNAIRE NMI MATÉRIEL (FRC1 / TIMER1 NON-MASKABLE INTERRUPT)
// ======================================================================================
static void IRAM_ATTR tachNmiIsr() {
  T1I = 0; // Acquittement immédiat du drapeau d'interruption Timer1

  uint32_t now = getCycleCountIrq();

  // A. Échantillonnage périodique des entrées à 20 kHz (toutes les 50 µs)
  if ((int32_t)(now - g_nextPollCycle) >= 0) {
    g_nextPollCycle += g_pollIntervalCycles;
    if ((int32_t)(now - g_nextPollCycle) >= 0) {
      g_nextPollCycle = now + g_pollIntervalCycles;
    }
    uint32_t gpiSnapshot = GPI; // Lecture atomique simultanée des deux canaux en 1 cycle
    processInputChannelIrq(0U, gpiSnapshot, now);
    processInputChannelIrq(1U, gpiSnapshot, now);
  }

  // B. Génération des fronts de sortie en servant en priorité l'échéance la plus proche
  //    (garantit zéro gigue mutuelle même si les canaux 9 cm et 6 cm commutent à < 1 µs d'écart)
  uint8_t firstIdx  = 0U;
  uint8_t secondIdx = 1U;
  if (g_ch[0].outActive && g_ch[1].outActive) {
    if ((int32_t)(g_ch[1].nextOutEdgeCycle - g_ch[0].nextOutEdgeCycle) < 0) {
      firstIdx  = 1U;
      secondIdx = 0U;
    }
  }
  serviceOutputChannelIrq(firstIdx);
  serviceOutputChannelIrq(secondIdx);

  // C. Calcul de la prochaine échéance matérielle (min entre prochain poll 50 µs et sorties)
  uint32_t nextWake = g_nextPollCycle;
  if (g_ch[0].outActive && ((int32_t)(g_ch[0].nextOutEdgeCycle - nextWake) < 0)) {
    nextWake = g_ch[0].nextOutEdgeCycle;
  }
  if (g_ch[1].outActive && ((int32_t)(g_ch[1].nextOutEdgeCycle - nextWake) < 0)) {
    nextWake = g_ch[1].nextOutEdgeCycle;
  }

  int32_t deltaCpuCycles = (int32_t)(nextWake - getCycleCountIrq()) - (int32_t)g_irqLeadCycles;

  // Détection directe du bit matériel Turbo (160 MHz vs 80 MHz) :
  // Le Timer1 FRC1 tourne toujours à 80 MHz (horloge APB), soit CCOUNT / 2 à 160 MHz.
  bool turbo160 = ((*(volatile uint32_t *)0x3FF00014UL) & 1UL) != 0UL;
  int32_t ticks80MHz = turbo160 ? (deltaCpuCycles >> 1) : deltaCpuCycles;

  // Bornage strict : minimum 2 µs (160 ticks @ 80 MHz) laissés au CPU principal / WiFi,
  // maximum 1 ms (80 000 ticks) par sécurité.
  if (ticks80MHz < 160L) {
    ticks80MHz = 160L;
  } else if (ticks80MHz > 80000L) {
    ticks80MHz = 80000L;
  }

  T1L  = (uint32_t)ticks80MHz & 0x7FFFFFUL;
  TEIE |= TEIE1;
}

// ======================================================================================
// 6. FONCTIONS UTILITAIRES HORS-ISR (RATIOS, TÉLÉMÉTRIE SEQLOCK, CRC32, EEPROM, LED)
// ======================================================================================

static float clampRatio(float r) {
  if (isnan(r) || isinf(r)) {
    return 1.0f;
  }
  if (r < MIN_RATIO) return MIN_RATIO;
  if (r > MAX_RATIO) return MAX_RATIO;
  return r;
}

static uint32_t ratioToInvFactorQ16(float ratio) {
  float clamped = clampRatio(ratio);
  long val = lroundf(16384.0f / clamped); // 65536 / (4 * ratio)
  if (val < 1600L)   val = 1600L;
  if (val > 200000L) val = 200000L;
  return (uint32_t)val;
}

static void applyRatioToNmi(uint8_t chIdx, float ratio) {
  if (chIdx >= NUM_CHANNELS) return;
  g_cfg.ratio[chIdx]         = clampRatio(ratio);
  g_ch[chIdx].invFactorQ16   = ratioToInvFactorQ16(g_cfg.ratio[chIdx]);
}

// Lecture cohérente sans verrou (Seqlock) des données d'un canal depuis loop()
static void readChannelTelemetry(
    uint8_t chIdx, bool &activeOut, float &rpmInOut, float &rpmSimOut,
    float &freqInHzOut, float &freqSimHzOut, uint32_t &inEdgesOut, uint32_t &outPulsesOut) {
  uint32_t s1, s2, revCyc, halfOutCyc, inCnt, outCnt;
  uint8_t act;
  TachChannelNmi &ch = g_ch[chIdx];

  do {
    s1 = ch.seq;
    __asm__ __volatile__("" ::: "memory");
    revCyc     = ch.telRevCycles;
    halfOutCyc = ch.telHalfOutCycles;
    inCnt      = ch.telInEdges;
    outCnt     = ch.telOutPulses;
    act        = ch.telActive;
    __asm__ __volatile__("" ::: "memory");
    s2 = ch.seq;
  } while ((s1 != s2) || ((s1 & 1UL) != 0UL));

  inEdgesOut   = inCnt;
  outPulsesOut = outCnt;
  activeOut    = (act != 0U) && (revCyc > 0UL);

  if (activeOut) {
    float cyclesPerSec = (float)g_cpuMHz * 1000000.0f;
    // 1 tour mécanique = revCyc cycles CPU ; 2 impulsions par tour
    float revPerSec    = cyclesPerSec / (float)revCyc;
    rpmInOut           = revPerSec * 60.0f;
    freqInHzOut        = revPerSec * 2.0f;

    if (halfOutCyc > 0UL) {
      // Période impulsion sortie = 2 * halfOutCyc ; 2 impulsions par tour simulé => 4 * halfOutCyc / tour
      freqSimHzOut = cyclesPerSec / (2.0f * (float)halfOutCyc);
      rpmSimOut    = (cyclesPerSec * 60.0f) / (4.0f * (float)halfOutCyc);
    } else {
      freqSimHzOut = 0.0f;
      rpmSimOut    = 0.0f;
    }
  } else {
    rpmInOut     = 0.0f;
    rpmSimOut    = 0.0f;
    freqInHzOut  = 0.0f;
    freqSimHzOut = 0.0f;
  }
}

// Calcul CRC32 IEEE 802.3 pour validation d'intégrité EEPROM
static uint32_t computeCrc32(const uint8_t *data, size_t len) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < len; ++i) {
    crc ^= (uint32_t)data[i];
    for (uint8_t b = 0; b < 8U; ++b) {
      if (crc & 1UL) {
        crc = (crc >> 1) ^ 0xEDB88320UL;
      } else {
        crc >>= 1;
      }
    }
  }
  return ~crc;
}

static void resetActiveConfigToDefaults() {
  memset(&g_cfg, 0, sizeof(g_cfg));
  g_cfg.magic         = CFG_MAGIC;
  g_cfg.version       = CFG_VERSION;
  g_cfg.ratio[CH_9CM] = DEFAULT_RATIO_9CM;
  g_cfg.ratio[CH_6CM] = DEFAULT_RATIO_6CM;
  strncpy(g_cfg.apSsid, DEFAULT_AP_SSID, sizeof(g_cfg.apSsid) - 1);
  strncpy(g_cfg.apPass, DEFAULT_AP_PASS, sizeof(g_cfg.apPass) - 1);
  g_cfg.staSsid[0]    = '\0';
  g_cfg.staPass[0]    = '\0';
}

static bool saveConfigToEeprom() {
  g_cfg.magic   = CFG_MAGIC;
  g_cfg.version = CFG_VERSION;
  g_cfg.ratio[CH_9CM] = clampRatio(g_cfg.ratio[CH_9CM]);
  g_cfg.ratio[CH_6CM] = clampRatio(g_cfg.ratio[CH_6CM]);
  g_cfg.crc32   = computeCrc32(reinterpret_cast<const uint8_t *>(&g_cfg),
                               offsetof(PersistedConfig, crc32));
  EEPROM.put(0, g_cfg);
  return EEPROM.commit();
}

static void loadConfigFromEeprom() {
  EEPROM.begin(EEPROM_BYTES);
  PersistedConfig stored;
  EEPROM.get(0, stored);

  uint32_t expectedCrc = computeCrc32(reinterpret_cast<const uint8_t *>(&stored),
                                      offsetof(PersistedConfig, crc32));

  if (stored.magic == CFG_MAGIC &&
      stored.version == CFG_VERSION &&
      stored.crc32 == expectedCrc) {
    g_cfg = stored;
    g_cfg.staSsid[sizeof(g_cfg.staSsid) - 1] = '\0';
    g_cfg.staPass[sizeof(g_cfg.staPass) - 1] = '\0';
    g_cfg.apSsid[sizeof(g_cfg.apSsid) - 1]   = '\0';
    g_cfg.apPass[sizeof(g_cfg.apPass) - 1]   = '\0';
    g_cfg.ratio[CH_9CM] = clampRatio(g_cfg.ratio[CH_9CM]);
    g_cfg.ratio[CH_6CM] = clampRatio(g_cfg.ratio[CH_6CM]);
    if (g_cfg.apSsid[0] == '\0') {
      strncpy(g_cfg.apSsid, DEFAULT_AP_SSID, sizeof(g_cfg.apSsid) - 1);
    }
  } else {
    resetActiveConfigToDefaults();
    saveConfigToEeprom();
  }
}

// Initialisation matérielle du moteur NMI (appelée dès le tout début de setup())
static void initTachEngineNmi() {
  // Configuration des GPIO sans passer par analogWrite/PWM :
  // Sorties mises immédiatement à l'état BAS (transistors NPN Q_OUT bloqués = 0 RPM)
  pinMode(PIN_TACH_OUT_9CM, OUTPUT);
  GPOC = (1UL << PIN_TACH_OUT_9CM);

  pinMode(PIN_TACH_OUT_6CM, OUTPUT);
  GPOC = (1UL << PIN_TACH_OUT_6CM);

  pinMode(PIN_TACH_IN_9CM, INPUT);
  pinMode(PIN_TACH_IN_6CM, INPUT);

  pinMode(PIN_STATUS_LED, OUTPUT);
  GPOS = MASK_LED; // LED éteinte initialement (active à l'état BAS)

  // Calcul des seuils en cycles CPU selon la fréquence courante (80 ou 160 MHz)
  g_cpuMHz             = (uint32_t)ESP.getCpuFreqMHz();
  g_pollIntervalCycles = POLL_INTERVAL_US * g_cpuMHz;
  g_minPulseCycles     = MIN_PULSE_US * g_cpuMHz;
  g_stallTimeoutCycles = STALL_TIMEOUT_US * g_cpuMHz;
  g_minHalfOutCycles   = MIN_HALF_OUT_US * g_cpuMHz;
  g_maxHalfOutCycles   = MAX_HALF_OUT_US * g_cpuMHz;
  g_spinWindowCycles   = SPIN_WINDOW_US * g_cpuMHz;
  g_irqLeadCycles      = IRQ_LEAD_US * g_cpuMHz;

  uint32_t initialGpi = GPI;

  memset(g_ch, 0, sizeof(g_ch));
  g_ch[CH_9CM].inMask       = (1UL << PIN_TACH_IN_9CM);
  g_ch[CH_9CM].outMask      = (1UL << PIN_TACH_OUT_9CM);
  g_ch[CH_9CM].stableLevel  = (initialGpi & g_ch[CH_9CM].inMask) ? 1U : 0U;
  g_ch[CH_9CM].invFactorQ16 = ratioToInvFactorQ16(g_cfg.ratio[CH_9CM]);

  g_ch[CH_6CM].inMask       = (1UL << PIN_TACH_IN_6CM);
  g_ch[CH_6CM].outMask      = (1UL << PIN_TACH_OUT_6CM);
  g_ch[CH_6CM].stableLevel  = (initialGpi & g_ch[CH_6CM].inMask) ? 1U : 0U;
  g_ch[CH_6CM].invFactorQ16 = ratioToInvFactorQ16(g_cfg.ratio[CH_6CM]);

  // Démarrage du Timer1 FRC1 en mode NMI (Non-Maskable Interrupt)
  timer1_disable();
  ETS_FRC_TIMER1_INTR_ATTACH(NULL, NULL);
  ETS_FRC_TIMER1_NMI_INTR_ATTACH(tachNmiIsr);
  timer1_enable(TIM_DIV1, TIM_EDGE, TIM_SINGLE);

  g_nextPollCycle = getCycleCountIrq() + g_pollIntervalCycles;
  timer1_write(800UL); // Premier déclenchement dans 10 µs (@ 80 MHz APB)
}

// Mise à jour visuelle de la LED d'état via registres directs GPOS/GPOC
// (garantit zéro interaction avec le sous-système PWM Timer1 d'Arduino)
static void updateStatusLed() {
  bool simulating = (g_ch[CH_9CM].telActive != 0U) || (g_ch[CH_6CM].telActive != 0U);
  if (simulating) {
    // Simulation active sur au moins un canal : LED ALLUMÉE FIXE (GPIO2 = BAS)
    GPOC = MASK_LED;
  } else {
    // En attente de signal tachymétrique : bref flash témoin de vie (80 ms toutes les 1500 ms)
    uint32_t phase = millis() % 1500UL;
    if (phase < 80UL) {
      GPOC = MASK_LED; // Allumée
    } else {
      GPOS = MASK_LED; // Éteinte
    }
  }
}

// ======================================================================================
// 7. GESTION WIFI SIMULTANÉE AP + STA (SANS PERTURBATION DU CANAL AP)
// ======================================================================================
static void applyWifiConfiguration() {
  // Désactive l'écriture Flash implicite du SDK Espressif à chaque connexion WiFi
  WiFi.persistent(false);
  WiFi.setAutoReconnect(false);
  WiFi.setSleepMode(WIFI_NONE_SLEEP); // Réactivité HTTP maximale et courant lissé
  WiFi.mode(WIFI_AP_STA);
  WiFi.hostname(DEFAULT_HOSTNAME);

  // Configuration du Point d'Accès (AP) permanent
  size_t apPassLen = strlen(g_cfg.apPass);
  if (apPassLen >= 8U) {
    WiFi.softAP(g_cfg.apSsid, g_cfg.apPass, 6, false, 4);
  } else {
    // Si mot de passe vide, AP ouvert ; sinon repli sur le mot de passe par défaut WPA2
    if (apPassLen == 0U) {
      WiFi.softAP(g_cfg.apSsid, NULL, 6, false, 4);
    } else {
      WiFi.softAP(g_cfg.apSsid, DEFAULT_AP_PASS, 6, false, 4);
    }
  }

  // Configuration de la Station (STA) si un SSID domestique est renseigné
  g_staConfigured = (g_cfg.staSsid[0] != '\0');
  if (g_staConfigured) {
    WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
    g_staConnecting     = true;
    g_staAttemptStartMs = millis();
    g_staLastRetryMs    = g_staAttemptStartMs;
  } else {
    WiFi.disconnect(false); // Coupe uniquement la tentative STA tout en gardant WIFI_AP_STA
    g_staConnecting = false;
  }
}

// Machine à états WiFi non bloquante :
// Sur ESP8266 (radio unique), si le routeur STA est éteint ou injoignable, une tentative STA
// infinie balaie les 13 canaux WiFi et éjecte les clients connectés au SoftAP !
// Cette supervision coupe temporairement le balayage STA après 15 s d'échec tant qu'un
// utilisateur est connecté au SoftAP, puis réessaie discrètement toutes les 60 s hors utilisation AP.
static void maintainWifiApSta() {
  if (g_wifiReloadPending && ((int32_t)(millis() - g_wifiReloadAtMs) >= 0)) {
    g_wifiReloadPending = false;
    applyWifiConfiguration();
    return;
  }

  if (!g_staConfigured) {
    return;
  }

  wl_status_t st = WiFi.status();
  if (st == WL_CONNECTED) {
    g_staConnecting = false;
    return;
  }

  uint32_t nowMs = millis();
  if (g_staConnecting) {
    if ((nowMs - g_staAttemptStartMs) > 15000UL) {
      // Échec au bout de 15 s : on fige le canal radio pour stabiliser le SoftAP
      WiFi.disconnect(false);
      g_staConnecting  = false;
      g_staLastRetryMs = nowMs;
    }
  } else {
    // Nouvelle tentative STA toutes les 60 s uniquement si aucun client n'utilise le SoftAP
    if ((WiFi.softAPgetStationNum() == 0) && ((nowMs - g_staLastRetryMs) >= 60000UL)) {
      WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
      g_staConnecting     = true;
      g_staAttemptStartMs = nowMs;
      g_staLastRetryMs    = nowMs;
    }
  }
}

// ======================================================================================
// 8. INTERFACE WEB EMBARQUÉE (100 % AUTONOME EN PROGMEM, ZÉRO CDN EXTERNE)
// ======================================================================================
static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Deye SUN-8K — Simulateur Ventilateurs Noctua</title>
<style>
:root{
  --bg:#0b111e;--card:#131d31;--border:#233252;--txt:#e6edf7;--muted:#8fa3c4;
  --accent:#38bdf8;--ok:#22c55e;--warn:#f59e0b;--danger:#ef4444;
}
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--txt);line-height:1.5;padding:16px}
.wrap{max-width:960px;margin:0 auto}
header{display:flex;flex-wrap:wrap;justify-content:space-between;align-items:center;gap:12px;padding:16px 20px;background:var(--card);border:1px solid var(--border);border-radius:12px;margin-bottom:16px}
h1{font-size:1.2rem;font-weight:700;letter-spacing:.2px}
.sub{font-size:.82rem;color:var(--muted)}
.pill{display:inline-flex;align-items:center;gap:8px;padding:6px 12px;border-radius:999px;font-size:.82rem;font-weight:600;background:#1a2742;border:1px solid var(--border)}
.dot{width:10px;height:10px;border-radius:50%;background:var(--warn);box-shadow:0 0 8px var(--warn)}
.dot.ok{background:var(--ok);box-shadow:0 0 10px var(--ok)}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:16px;margin-bottom:16px}
.card{background:var(--card);border:1px solid var(--border);border-radius:12px;padding:18px}
.card h2{font-size:1rem;margin-bottom:4px;display:flex;justify-content:space-between;align-items:center}
.tag{font-size:.73rem;padding:2px 8px;border-radius:6px;background:#1e2f4d;color:var(--accent)}
.tag.active{background:rgba(34,197,94,.16);color:var(--ok)}
.tag.wait{background:rgba(245,158,11,.16);color:var(--warn)}
.metrics{display:grid;grid-template-columns:1fr 1fr;gap:12px;margin:14px 0}
.metric{background:#0d1526;border:1px solid #1c2a46;border-radius:10px;padding:12px}
.metric .lbl{font-size:.75rem;color:var(--muted);text-transform:uppercase;letter-spacing:.5px}
.metric .val{font-size:1.65rem;font-weight:700;font-variant-numeric:tabular-nums;margin-top:2px}
.metric .val.sim{color:var(--accent)}
.metric .hz{font-size:.78rem;color:var(--muted);font-variant-numeric:tabular-nums}
.bar-bg{height:8px;background:#0d1526;border-radius:4px;overflow:hidden;margin-bottom:14px;border:1px solid #1c2a46}
.bar-fill{height:100%;width:0%;background:linear-gradient(90deg,#22c55e,#38bdf8);transition:width .35s ease}
label{display:block;font-size:.83rem;color:var(--muted);margin-bottom:5px}
.row{display:flex;gap:10px;align-items:center;margin-bottom:10px}
input[type=range]{flex:1;accent-color:var(--accent)}
input[type=number],input[type=text],input[type=password],select{
  background:#0d1526;color:var(--txt);border:1px solid var(--border);border-radius:8px;padding:8px 10px;font-size:.92rem;width:100%
}
input[type=number]{width:96px;text-align:center;font-weight:600}
.presets{display:flex;flex-wrap:wrap;gap:6px;margin-top:8px}
button{cursor:pointer;border:none;border-radius:8px;padding:9px 14px;font-size:.88rem;font-weight:600;transition:opacity .15s}
button:hover{opacity:.9}
.btn-primary{background:var(--accent);color:#061220;width:100%;margin-top:6px}
.btn-chip{background:#1c2b47;color:var(--txt);padding:5px 9px;font-size:.76rem;border:1px solid var(--border)}
.btn-outline{background:transparent;color:var(--muted);border:1px solid var(--border)}
.btn-danger{background:rgba(239,68,68,.15);color:var(--danger);border:1px solid rgba(239,68,68,.35)}
.form-grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(240px,1fr));gap:14px;margin-top:10px}
.sys-bar{display:flex;flex-wrap:wrap;gap:14px;justify-content:space-between;font-size:.8rem;color:var(--muted);padding:12px 16px;background:var(--card);border:1px solid var(--border);border-radius:12px}
.toast{position:fixed;bottom:18px;right:18px;padding:10px 16px;border-radius:8px;background:#152540;border:1px solid var(--accent);color:var(--txt);font-size:.86rem;opacity:0;pointer-events:none;transition:opacity .25s}
.toast.show{opacity:1}
</style>
</head>
<body>
<div class="wrap">
  <header>
    <div>
      <h1>Onduleur Deye SUN-8K — Simulateur RPM Noctua</h1>
      <div class="sub">Isolation matérielle NMI (FRC1 + CCOUNT) &bull; Mode WiFi AP+STA simultané</div>
    </div>
    <div class="pill"><span id="ledDot" class="dot"></span><span id="ledTxt">Initialisation...</span></div>
  </header>

  <div class="grid">
    <!-- CANAL 0 : 9 CM -->
    <div class="card">
      <h2>
        <span>Canal 1 &mdash; Ventilateur 9 cm</span>
        <span id="st0" class="tag wait">En attente</span>
      </h2>
      <div class="sub">Noctua NF-A9-FLX &rarr; NMB 09225VE-12N-CU (cible ~4500 RPM)</div>
      <div class="metrics">
        <div class="metric">
          <div class="lbl">RPM Réels (Noctua)</div>
          <div class="val" id="rpmIn0">0</div>
          <div class="hz"><span id="hzIn0">0.0</span> Hz &bull; <span id="cntIn0">0</span> imp.</div>
        </div>
        <div class="metric">
          <div class="lbl">RPM Simulés (Deye)</div>
          <div class="val sim" id="rpmOut0">0</div>
          <div class="hz"><span id="hzOut0">0.0</span> Hz &bull; &times;<span id="ratDisp0">2.81</span></div>
        </div>
      </div>
      <div class="bar-bg"><div id="bar0" class="bar-fill"></div></div>
      <label for="num0">Ratio multiplicateur Canal 9 cm (0.10 &ndash; 10.00)</label>
      <div class="row">
        <input type="range" id="rng0" min="0.10" max="6.00" step="0.01" value="2.81" oninput="syncInput(0,this.value)">
        <input type="number" id="num0" min="0.10" max="10.00" step="0.01" value="2.81" oninput="syncSlider(0,this.value)">
      </div>
      <div class="presets">
        <button type="button" class="btn-chip" onclick="setPreset(0,2.81)">Direct 1600&rarr;4500 (2.81x)</button>
        <button type="button" class="btn-chip" onclick="setPreset(0,3.60)">L.N.A 1250&rarr;4500 (3.60x)</button>
        <button type="button" class="btn-chip" onclick="setPreset(0,4.29)">U.L.N.A 1050&rarr;4500 (4.29x)</button>
        <button type="button" class="btn-chip" onclick="setPreset(0,1.00)">1:1 (1.00x)</button>
      </div>
    </div>

    <!-- CANAL 1 : 6 CM -->
    <div class="card">
      <h2>
        <span>Canal 2 &mdash; Ventilateur 6 cm</span>
        <span id="st1" class="tag wait">En attente</span>
      </h2>
      <div class="sub">Noctua NF-A6x25-FLX &rarr; NMB 06025VE-12N-CL (cible ~7000 RPM)</div>
      <div class="metrics">
        <div class="metric">
          <div class="lbl">RPM Réels (Noctua)</div>
          <div class="val" id="rpmIn1">0</div>
          <div class="hz"><span id="hzIn1">0.0</span> Hz &bull; <span id="cntIn1">0</span> imp.</div>
        </div>
        <div class="metric">
          <div class="lbl">RPM Simulés (Deye)</div>
          <div class="val sim" id="rpmOut1">0</div>
          <div class="hz"><span id="hzOut1">0.0</span> Hz &bull; &times;<span id="ratDisp1">2.33</span></div>
        </div>
      </div>
      <div class="bar-bg"><div id="bar1" class="bar-fill"></div></div>
      <label for="num1">Ratio multiplicateur Canal 6 cm (0.10 &ndash; 10.00)</label>
      <div class="row">
        <input type="range" id="rng1" min="0.10" max="6.00" step="0.01" value="2.33" oninput="syncInput(1,this.value)">
        <input type="number" id="num1" min="0.10" max="10.00" step="0.01" value="2.33" oninput="syncSlider(1,this.value)">
      </div>
      <div class="presets">
        <button type="button" class="btn-chip" onclick="setPreset(1,2.33)">Direct 3000&rarr;7000 (2.33x)</button>
        <button type="button" class="btn-chip" onclick="setPreset(1,2.92)">L.N.A 2400&rarr;7000 (2.92x)</button>
        <button type="button" class="btn-chip" onclick="setPreset(1,4.38)">U.L.N.A 1600&rarr;7000 (4.38x)</button>
        <button type="button" class="btn-chip" onclick="setPreset(1,1.00)">1:1 (1.00x)</button>
      </div>
    </div>
  </div>

  <div class="card" style="margin-bottom:16px">
    <button type="button" class="btn-primary" onclick="saveRatios()">Appliquer et sauvegarder les ratios (EEPROM)</button>
  </div>

  <!-- CONFIGURATION WIFI AP + STA -->
  <div class="card" style="margin-bottom:16px">
    <h2>
      <span>Configuration WiFi (AP + STA simultanés &amp; persistants)</span>
      <button type="button" class="btn-chip" onclick="scanWifi()" id="btnScan">Scanner les réseaux</button>
    </h2>
    <div class="form-grid">
      <div>
        <h3 style="font-size:.9rem;color:var(--accent);margin-bottom:8px">Client WiFi domestique (STA)</h3>
        <label>Réseaux détectés (optionnel)</label>
        <select id="scanList" onchange="if(this.value)document.getElementById('staSsid').value=this.value" style="margin-bottom:8px">
          <option value="">-- Cliquer sur Scanner les réseaux --</option>
        </select>
        <label for="staSsid">SSID du routeur (laisser vide pour désactiver STA)</label>
        <input type="text" id="staSsid" maxlength="32" placeholder="Nom du WiFi domestique" style="margin-bottom:8px">
        <label for="staPass">Mot de passe STA (laisser vide pour conserver l'actuel)</label>
        <input type="password" id="staPass" maxlength="64" placeholder="••••••••">
        <label style="margin-top:6px"><input type="checkbox" id="clrStaPass"> Effacer le mot de passe STA enregistré</label>
      </div>
      <div>
        <h3 style="font-size:.9rem;color:var(--accent);margin-bottom:8px">Point d'Accès local permanent (SoftAP)</h3>
        <label for="apSsid">SSID du Point d'Accès</label>
        <input type="text" id="apSsid" maxlength="32" placeholder="Deye-Fan-Sim" style="margin-bottom:8px">
        <label for="apPass">Mot de passe AP (WPA2 &ge; 8 caract., vide = conserver)</label>
        <input type="password" id="apPass" maxlength="64" placeholder="•••••••• (défaut: deye12345)">
        <div class="sub" style="margin-top:8px">
          IP AP : <strong id="apIp">192.168.4.1</strong> (<span id="apClients">0</span> client(s))<br>
          IP STA : <strong id="staIp">Non connecté</strong> <span id="staRssi"></span>
        </div>
      </div>
    </div>
    <div style="display:flex;gap:10px;flex-wrap:wrap;margin-top:14px">
      <button type="button" class="btn-primary" style="flex:2;margin-top:0" onclick="saveWifi()">Enregistrer et appliquer le WiFi</button>
      <button type="button" class="btn-danger" style="flex:1" onclick="resetDefaults()">Valeurs d'usine</button>
    </div>
  </div>

  <div class="sys-bar">
    <span>CPU : <strong id="cpuMhz">80</strong> MHz (NMI FRC1 active)</span>
    <span>Uptime : <strong id="uptime">0s</strong></span>
    <span>RAM libre : <strong id="heap">0</strong> octets</span>
  </div>
</div>
<div id="toast" class="toast"></div>

<script>
let initialized = false;
function toast(msg){
  const t=document.getElementById('toast');
  t.textContent=msg; t.classList.add('show');
  setTimeout(()=>t.classList.remove('show'),3000);
}
function syncInput(ch,v){ document.getElementById('num'+ch).value=parseFloat(v).toFixed(2); }
function syncSlider(ch,v){
  const f=parseFloat(v);
  if(!isNaN(f)) document.getElementById('rng'+ch).value=Math.min(6,Math.max(0.1,f));
}
function setPreset(ch,v){
  document.getElementById('num'+ch).value=v.toFixed(2);
  document.getElementById('rng'+ch).value=Math.min(6,v);
  saveRatios();
}
function fmtUptime(s){
  const d=Math.floor(s/86400), h=Math.floor((s%86400)/3600), m=Math.floor((s%3600)/60), sec=s%60;
  return (d?d+'j ':'')+(h?h+'h ':'')+(m?m+'m ':'')+sec+'s';
}
async function pollStatus(){
  try{
    const r=await fetch('/api/status',{cache:'no-store'});
    if(!r.ok) return;
    const d=await r.json();
    const anyAct = d.ch[0].active || d.ch[1].active;
    const dot=document.getElementById('ledDot');
    dot.className = anyAct ? 'dot ok' : 'dot';
    document.getElementById('ledTxt').textContent = anyAct ? 'LED : Simulation active' : 'LED : Attente signal';

    const maxScale=[6000, 9000];
    for(let i=0;i<2;i++){
      const c=d.ch[i];
      document.getElementById('rpmIn'+i).textContent  = Math.round(c.rpmIn);
      document.getElementById('rpmOut'+i).textContent = Math.round(c.rpmSim);
      document.getElementById('hzIn'+i).textContent   = c.hzIn.toFixed(1);
      document.getElementById('hzOut'+i).textContent  = c.hzSim.toFixed(1);
      document.getElementById('cntIn'+i).textContent  = c.edges;
      document.getElementById('ratDisp'+i).textContent= c.ratio.toFixed(2);
      const st=document.getElementById('st'+i);
      st.textContent = c.active ? 'Simulation active' : 'En attente';
      st.className   = c.active ? 'tag active' : 'tag wait';
      const pct = Math.min(100, (c.rpmSim / maxScale[i]) * 100);
      document.getElementById('bar'+i).style.width = pct.toFixed(1)+'%';
    }
    document.getElementById('apIp').textContent      = d.wifi.apIp;
    document.getElementById('apClients').textContent = d.wifi.apClients;
    document.getElementById('staIp').textContent     = d.wifi.staConnected ? d.wifi.staIp : (d.wifi.staSsid ? 'Connexion / Attente...' : 'Désactivé');
    document.getElementById('staRssi').textContent   = d.wifi.staConnected ? '('+d.wifi.rssi+' dBm)' : '';
    document.getElementById('cpuMhz').textContent    = d.sys.cpuMHz;
    document.getElementById('uptime').textContent    = fmtUptime(d.sys.uptime);
    document.getElementById('heap').textContent      = d.sys.heap;

    if(!initialized){
      initialized = true;
      for(let i=0;i<2;i++){
        document.getElementById('num'+i).value = d.ch[i].ratio.toFixed(2);
        syncSlider(i, d.ch[i].ratio);
      }
      document.getElementById('staSsid').value = d.wifi.staSsid || '';
      document.getElementById('apSsid').value  = d.wifi.apSsid  || '';
    }
  }catch(e){}
}
async function saveRatios(){
  const r0=parseFloat(document.getElementById('num0').value);
  const r1=parseFloat(document.getElementById('num1').value);
  const body=new URLSearchParams({r0:r0, r1:r1});
  try{
    const res=await fetch('/api/ratios',{method:'POST',body:body});
    const j=await res.json();
    toast(j.msg || 'Ratios mis à jour');
    pollStatus();
  }catch(e){ toast('Erreur de communication'); }
}
async function saveWifi(){
  const apPass=document.getElementById('apPass').value;
  if(apPass.length>0 && apPass.length<8){
    toast('Le mot de passe AP WPA2 doit contenir au moins 8 caractères');
    return;
  }
  const body=new URLSearchParams({
    staSsid: document.getElementById('staSsid').value.trim(),
    staPass: document.getElementById('staPass').value,
    clrSta : document.getElementById('clrStaPass').checked ? '1' : '0',
    apSsid : document.getElementById('apSsid').value.trim(),
    apPass : apPass
  });
  try{
    const res=await fetch('/api/wifi',{method:'POST',body:body});
    const j=await res.json();
    document.getElementById('staPass').value='';
    document.getElementById('apPass').value='';
    document.getElementById('clrStaPass').checked=false;
    toast(j.msg || 'Configuration WiFi enregistrée');
  }catch(e){ toast('Erreur lors de la sauvegarde WiFi'); }
}
async function scanWifi(){
  const btn=document.getElementById('btnScan');
  btn.textContent='Scan en cours...';
  try{
    for(let tries=0;tries<12;tries++){
      const r=await fetch('/api/scan',{cache:'no-store'});
      const j=await r.json();
      if(j.scanning){
        await new Promise(res=>setTimeout(res,700));
        continue;
      }
      const sel=document.getElementById('scanList');
      sel.innerHTML='<option value="">-- Sélectionner un réseau ('+j.networks.length+') --</option>';
      j.networks.forEach(n=>{
        const o=document.createElement('option');
        o.value=n.ssid;
        o.textContent=n.ssid+' ('+n.rssi+' dBm'+(n.enc?' 🔒':'')+')';
        sel.appendChild(o);
      });
      break;
    }
  }catch(e){}
  btn.textContent='Scanner les réseaux';
}
async function resetDefaults(){
  if(!confirm('Restaurer les ratios et paramètres WiFi d\'usine ?')) return;
  try{
    const r=await fetch('/api/reset',{method:'POST'});
    const j=await r.json();
    initialized=false;
    toast(j.msg || 'Paramètres restaurés');
    setTimeout(pollStatus, 600);
  }catch(e){}
}
pollStatus();
setInterval(pollStatus, 500);
</script>
</body>
</html>
)rawliteral";

// Échappement sécurisé des chaînes JSON (évite toute injection si un SSID contient " ou \)
static void appendJsonEscaped(char *dst, size_t dstSize, const char *src) {
  size_t len = strlen(dst);
  while (*src && (len + 3U < dstSize)) {
    char c = *src++;
    if (c == '"' || c == '\\') {
      dst[len++] = '\\';
      dst[len++] = c;
    } else if ((uint8_t)c >= 0x20U) {
      dst[len++] = c;
    }
  }
  dst[len] = '\0';
}

// Route GET / : sert l'interface Web depuis la Flash (PROGMEM) sans allocation dynamique géante
static void handleRoot() {
  g_server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

// Route GET /api/status : télémétrie temps réel formée sur la pile (zéro fragmentation du tas)
static void handleApiStatus() {
  bool     act0, act1;
  float    rpmIn0, rpmSim0, hzIn0, hzSim0;
  float    rpmIn1, rpmSim1, hzIn1, hzSim1;
  uint32_t edges0, pulses0, edges1, pulses1;

  readChannelTelemetry(CH_9CM, act0, rpmIn0, rpmSim0, hzIn0, hzSim0, edges0, pulses0);
  readChannelTelemetry(CH_6CM, act1, rpmIn1, rpmSim1, hzIn1, hzSim1, edges1, pulses1);

  bool staConn   = (WiFi.status() == WL_CONNECTED);
  IPAddress apIp = WiFi.softAPIP();
  IPAddress stIp = WiFi.localIP();

  char staSsidEsc[72] = {0};
  char apSsidEsc[72]  = {0};
  appendJsonEscaped(staSsidEsc, sizeof(staSsidEsc), g_cfg.staSsid);
  appendJsonEscaped(apSsidEsc,  sizeof(apSsidEsc),  g_cfg.apSsid);

  char json[768];
  snprintf(
      json, sizeof(json),
      "{\"ch\":["
      "{\"active\":%s,\"rpmIn\":%.1f,\"rpmSim\":%.1f,\"hzIn\":%.2f,\"hzSim\":%.2f,"
      "\"ratio\":%.4f,\"edges\":%lu,\"pulses\":%lu},"
      "{\"active\":%s,\"rpmIn\":%.1f,\"rpmSim\":%.1f,\"hzIn\":%.2f,\"hzSim\":%.2f,"
      "\"ratio\":%.4f,\"edges\":%lu,\"pulses\":%lu}"
      "],\"wifi\":{"
      "\"staConnected\":%s,\"staIp\":\"%u.%u.%u.%u\",\"rssi\":%d,"
      "\"apIp\":\"%u.%u.%u.%u\",\"apClients\":%u,"
      "\"staSsid\":\"%s\",\"apSsid\":\"%s\""
      "},\"sys\":{\"uptime\":%lu,\"heap\":%lu,\"cpuMHz\":%lu}}",
      act0 ? "true" : "false", rpmIn0, rpmSim0, hzIn0, hzSim0,
      g_cfg.ratio[CH_9CM], (unsigned long)edges0, (unsigned long)pulses0,
      act1 ? "true" : "false", rpmIn1, rpmSim1, hzIn1, hzSim1,
      g_cfg.ratio[CH_6CM], (unsigned long)edges1, (unsigned long)pulses1,
      staConn ? "true" : "false", stIp[0], stIp[1], stIp[2], stIp[3],
      staConn ? (int)WiFi.RSSI() : 0,
      apIp[0], apIp[1], apIp[2], apIp[3], (unsigned int)WiFi.softAPgetStationNum(),
      staSsidEsc, apSsidEsc,
      (unsigned long)(millis() / 1000UL),
      (unsigned long)ESP.getFreeHeap(),
      (unsigned long)g_cpuMHz);

  g_server.sendHeader("Cache-Control", "no-store");
  g_server.send(200, "application/json; charset=utf-8", json);
}

// Route POST /api/ratios : modification immédiate en NMI + persistance EEPROM
static void handleApiRatios() {
  if (g_server.hasArg("r0")) {
    float r0 = g_server.arg("r0").toFloat();
    applyRatioToNmi(CH_9CM, r0);
  }
  if (g_server.hasArg("r1")) {
    float r1 = g_server.arg("r1").toFloat();
    applyRatioToNmi(CH_6CM, r1);
  }
  bool ok = saveConfigToEeprom();
  char resp[160];
  snprintf(resp, sizeof(resp),
           "{\"ok\":%s,\"msg\":\"Ratios appliqués (9cm: x%.2f, 6cm: x%.2f) et sauvegardés\"}",
           ok ? "true" : "false", g_cfg.ratio[CH_9CM], g_cfg.ratio[CH_6CM]);
  g_server.send(200, "application/json; charset=utf-8", resp);
}

// Route POST /api/wifi : sauvegarde des identifiants AP + STA et application différée (300 ms)
static void handleApiWifi() {
  if (g_server.hasArg("staSsid")) {
    String ss = g_server.arg("staSsid");
    ss.trim();
    strncpy(g_cfg.staSsid, ss.c_str(), sizeof(g_cfg.staSsid) - 1);
    g_cfg.staSsid[sizeof(g_cfg.staSsid) - 1] = '\0';
  }
  if (g_server.arg("clrSta") == "1") {
    g_cfg.staPass[0] = '\0';
  } else if (g_server.hasArg("staPass") && g_server.arg("staPass").length() > 0) {
    String sp = g_server.arg("staPass");
    strncpy(g_cfg.staPass, sp.c_str(), sizeof(g_cfg.staPass) - 1);
    g_cfg.staPass[sizeof(g_cfg.staPass) - 1] = '\0';
  }

  if (g_server.hasArg("apSsid")) {
    String as = g_server.arg("apSsid");
    as.trim();
    if (as.length() > 0) {
      strncpy(g_cfg.apSsid, as.c_str(), sizeof(g_cfg.apSsid) - 1);
      g_cfg.apSsid[sizeof(g_cfg.apSsid) - 1] = '\0';
    }
  }
  if (g_server.hasArg("apPass")) {
    String ap = g_server.arg("apPass");
    if (ap.length() >= 8) {
      strncpy(g_cfg.apPass, ap.c_str(), sizeof(g_cfg.apPass) - 1);
      g_cfg.apPass[sizeof(g_cfg.apPass) - 1] = '\0';
    } else if (ap.length() > 0) {
      g_server.send(400, "application/json; charset=utf-8",
                    "{\"ok\":false,\"msg\":\"Mot de passe AP trop court (min 8 caractères)\"}");
      return;
    }
  }

  bool ok = saveConfigToEeprom();
  // Planifie le rechargement WiFi 300 ms plus tard pour laisser la réponse HTTP partir proprement
  g_wifiReloadPending = true;
  g_wifiReloadAtMs    = millis() + 300UL;

  g_server.send(200, "application/json; charset=utf-8",
                ok ? "{\"ok\":true,\"msg\":\"Paramètres WiFi sauvegardés, reconnexion en cours...\"}"
                   : "{\"ok\":false,\"msg\":\"Erreur d'écriture EEPROM\"}");
}

// Route GET /api/scan : scan WiFi 100 % asynchrone (ne bloque ni loop() ni le serveur Web)
static void handleApiScan() {
  int8_t n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) {
    g_server.send(200, "application/json; charset=utf-8", "{\"scanning\":true,\"networks\":[]}");
    return;
  }
  if (n == WIFI_SCAN_FAILED || !g_scanInProgress) {
    WiFi.scanNetworks(true, false); // true = asynchrone !
    g_scanInProgress = true;
    g_server.send(200, "application/json; charset=utf-8", "{\"scanning\":true,\"networks\":[]}");
    return;
  }

  String out = "{\"scanning\":false,\"networks\":[";
  out.reserve(512);
  bool first = true;
  for (int i = 0; i < n && i < 20; ++i) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;
    if (!first) out += ',';
    first = false;
    char esc[72] = {0};
    appendJsonEscaped(esc, sizeof(esc), ssid.c_str());
    out += "{\"ssid\":\"";
    out += esc;
    out += "\",\"rssi\":";
    out += String(WiFi.RSSI(i));
    out += ",\"enc\":";
    out += (WiFi.encryptionType(i) == ENC_TYPE_NONE) ? "false" : "true";
    out += '}';
  }
  out += "]}";
  WiFi.scanDelete();
  g_scanInProgress = false;
  g_server.send(200, "application/json; charset=utf-8", out);
}

// Route POST /api/reset : restauration complète des paramètres d'usine
static void handleApiReset() {
  resetActiveConfigToDefaults();
  applyRatioToNmi(CH_9CM, g_cfg.ratio[CH_9CM]);
  applyRatioToNmi(CH_6CM, g_cfg.ratio[CH_6CM]);
  saveConfigToEeprom();
  g_wifiReloadPending = true;
  g_wifiReloadAtMs    = millis() + 300UL;
  g_server.send(200, "application/json; charset=utf-8",
                "{\"ok\":true,\"msg\":\"Paramètres d'usine restaurés\"}");
}

static void setupHttpRoutes() {
  g_server.on("/",           HTTP_GET,  handleRoot);
  g_server.on("/api/status", HTTP_GET,  handleApiStatus);
  g_server.on("/api/ratios", HTTP_POST, handleApiRatios);
  g_server.on("/api/wifi",   HTTP_POST, handleApiWifi);
  g_server.on("/api/scan",   HTTP_GET,  handleApiScan);
  g_server.on("/api/reset",  HTTP_POST, handleApiReset);
  g_server.onNotFound([]() {
    g_server.sendHeader("Location", "/", true);
    g_server.send(302, "text/plain", "");
  });
  g_server.begin();
}

// ======================================================================================
// 9. POINTS D'ENTRÉE ARDUINO : setup() ET loop()
// ======================================================================================
void setup() {
  // ÉTAPE 1 (CRITIQUE — < 30 ms après mise sous tension d'un connecteur ventilateur) :
  // Lecture des ratios persistés puis démarrage IMMÉDIAT du moteur NMI AVANT toute
  // initialisation WiFi ou série, afin que l'onduleur Deye reçoive ses impulsions RPM
  // dès les premiers tours des ventilateurs Noctua !
  loadConfigFromEeprom();
  initTachEngineNmi();

  // ÉTAPE 2 : Journalisation série optionnelle (broches TX/RX laissées libres)
  Serial.begin(115200);
  Serial.println();
  Serial.println(F("[DEYE-FAN] Moteur NMI actif (isolation matérielle totale)"));
  Serial.printf("[DEYE-FAN] Ratios charges -> 9cm: x%.4f | 6cm: x%.4f\n",
                g_cfg.ratio[CH_9CM], g_cfg.ratio[CH_6CM]);

  // ÉTAPE 3 : Démarrage du WiFi simultané AP + STA et du serveur HTTP
  applyWifiConfiguration();
  setupHttpRoutes();

  Serial.print(F("[DEYE-FAN] Point d'acces actif : "));
  Serial.print(g_cfg.apSsid);
  Serial.print(F(" -> http://"));
  Serial.println(WiFi.softAPIP());
}

void loop() {
  // Toutes les tâches ci-dessous s'exécutent au niveau utilisateur (priorité 0) et n'ont
  // AUCUN impact sur la lecture ni la génération des signaux tachymétriques qui tournent
  // de manière autonome dans l'interruption non masquable (NMI) du Timer1 FRC1.
  g_server.handleClient();
  maintainWifiApSta();
  updateStatusLed();
  yield();
}

/*
 * ============================================================================
 *  deye_fan.ino — Simulateur / Multiplicateur de signal TACH 2 canaux
 *  Cible : Onduleur solaire Deye SUN-8K-SG05LP1-EU-AM2-P
 *          Remplacement NMB 09225VE-12N-CU (9 cm, 4500 RPM) -> 2x Noctua NF-A9-FLX (1600 RPM)
 *          Remplacement NMB 06025VE-12N-CL (6 cm, 7000 RPM) -> 2x Noctua NF-A6x25-FLX (3000 RPM)
 *  Carte : LOLIN(WEMOS) D1 R2 & mini (Wemos D1 Mini V2.3.0 / ESP-12S / ESP8266)
 * ============================================================================
 *
 *  ARCHITECTURE LOGICIELLE D'ISOLATION TEMPS RÉEL (ZÉRO JITTER SOUS WIFI/HTTP)
 *  ---------------------------------------------------------------------------
 *  L'ESP8266 ne possède qu'un seul cœur CPU (Xtensa LX106), partagé entre la
 *  pile WiFi (SDK), le serveur web HTTP, les écritures Flash/EEPROM et le code
 *  utilisateur. Pour garantir que le WiFi, les requêtes HTTP et les écritures
 *  EEPROM n'aient AUCUN impact mesurable sur la lecture ni sur la génération
 *  des signaux TACH, le firmware est strictement scindé en deux domaines :
 *
 *  1) DOMAINE TEMPS RÉEL MATÉRIEL (100 % en IRAM, zéro accès Flash, zéro float,
 *     zéro division, zéro dépendance à loop(), communication lock-free) :
 *     - Capture des entrées (Noctua 9 cm sur D5/GPIO14, 6 cm sur D6/GPIO12) :
 *       Interruptions matérielles GPIO sur front descendant (IRAM_ATTR),
 *       horodatage par le compteur matériel CPU 32 bits CCOUNT (résolution
 *       12,5 ns @ 80 MHz ou 6,25 ns @ 160 MHz), filtre anti-parasites EMI
 *       (blanking < 3 ms), moyenne glissante sur 1 tour complet (2 impulsions)
 *       + filtre IIR entier, et calcul immédiat de la demi-période de sortie
 *       en virgule fixe (multiplication 32 bits + décalage, sans division ni
 *       flottant -> aucun appel libgcc en Flash).
 *     - Génération des sorties (Deye 9 cm sur D1/GPIO5, 6 cm sur D2/GPIO4) :
 *       Timer matériel FRC1 (Timer1) configuré en Interruption Non Masquable
 *       (NMI via ETS_FRC_TIMER1_NMI_INTR_ATTACH), mode one-shot dynamique
 *       (TIM_DIV16 = 5 MHz -> pas de 0,2 µs, TIM_SINGLE).
 *       Le NMI possède la priorité matérielle maximale sur l'ESP8266 : il
 *       n'est JAMAIS masqué par cli()/noInterrupts(), ni par les écritures
 *       EEPROM/Flash, ni bloqué par le serveur HTTP.
 *       Les bascules GPIO utilisent directement les registres atomiques
 *       matériels GPOS / GPOC (aucun conflit read-modify-write avec loop()).
 *       L'ordonnancement est verrouillé en phase sur CCOUNT (accumulation
 *       exacte nextEdge += halfPeriod -> dérive fréquentielle nulle à long
 *       terme) et intègre son propre watchdog de timeout d'arrêt ventilateur.
 *
 *  2) DOMAINE APPLICATIF NON-CRITIQUE (loop() en Flash) :
 *     - WiFi simultané AP + STA (WIFI_AP_STA) non bloquant avec gestion
 *       intelligente des reconnexions STA sans perturber l'AP.
 *     - Serveur Web HTTP (port 80) : tableau de bord temps réel (JSON),
 *       réglage des ratios sans recompilation, configuration WiFi AP/STA.
 *     - Persistance EEPROM avec numéro magique + version + CRC32.
 *     - Pilotage de la LED d'état par digitalWrite() (jamais analogWrite(),
 *       qui monopoliserait Timer1).
 *
 *  PARAMÈTRES ARDUINO IDE RECOMMANDÉS :
 *  - Carte      : LOLIN(WEMOS) D1 R2 & mini
 *  - CPU Freq   : 80 MHz (ou 160 MHz — les deux sont gérés automatiquement)
 *  - Flash Size : 4MB (FS:none ou quelconque — seule l'EEPROM est utilisée)
 *  - Note       : Placer ce fichier dans un dossier nommé "deye_fan/" pour
 *                 l'ouvrir directement dans Arduino IDE.
 *
 *  BROCHAGE WEMOS D1 MINI V2.3.0 :
 *  - D5 (GPIO14) : Entrée TACH Noctua 9 cm (pull-up externe 4,7 kΩ -> 3V3)
 *  - D6 (GPIO12) : Entrée TACH Noctua 6 cm (pull-up externe 4,7 kΩ -> 3V3)
 *  - D1 (GPIO5)  : Sortie TACH vers Deye 9 cm (via R=2,2 kΩ -> Base NPN Q1)
 *  - D2 (GPIO4)  : Sortie TACH vers Deye 6 cm (via R=2,2 kΩ -> Base NPN Q2)
 *  - D4 (GPIO2)  : LED d'état intégrée (active BAS)
 *  - D7 (GPIO13) : Miroir LED d'état externe optionnelle (active HAUT, via 330 Ω)
 *  (Aucune broche de boot-strap D3/GPIO0 ou D8/GPIO15 n'est utilisée en I/O tach.)
 * ============================================================================
 */

#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <EEPROM.h>

extern "C" {
  #include "ets_sys.h"
}

// ============================================================================
//  1. DÉFINITION DES BROCHES (Wemos D1 Mini V2.3.0)
// ============================================================================
static constexpr uint8_t PIN_TACH_IN_9CM   = D5;          // GPIO14 (sans boot-strap)
static constexpr uint8_t PIN_TACH_IN_6CM   = D6;          // GPIO12 (sans boot-strap)
static constexpr uint8_t PIN_TACH_OUT_9CM  = D1;          // GPIO5  (sans boot-strap)
static constexpr uint8_t PIN_TACH_OUT_6CM  = D2;          // GPIO4  (sans boot-strap)
static constexpr uint8_t PIN_LED_INTERNAL  = LED_BUILTIN; // D4 / GPIO2 (active LOW)
static constexpr uint8_t PIN_LED_EXTERNAL  = D7;          // GPIO13 (optionnelle, active HIGH)

static constexpr uint8_t NUM_CHANNELS = 2;
static constexpr uint8_t CH_9CM       = 0;
static constexpr uint8_t CH_6CM       = 1;

// ============================================================================
//  2. CONSTANTES TEMPORELLES TEMPS RÉEL (CALCULÉES SUR F_CPU)
// ============================================================================
// Les ventilateurs Noctua et NMB génèrent 2 impulsions par tour :
//   f_tach [Hz] = RPM / 30   <=>   T_tach [µs] = 30 000 000 / RPM
static constexpr uint32_t CYCLES_PER_US         = (F_CPU / 1000000UL);

// Limites d'entrée (filtre anti-parasites EMI + vitesse minimale détectable)
//   - Max entrée : 10 000 RPM -> période min = 3 000 µs (rejette tout glitch EMI < 3 ms)
//   - Min entrée :    100 RPM -> période max = 300 000 µs (300 ms)
static constexpr uint32_t MIN_IN_PERIOD_US      = 3000UL;
static constexpr uint32_t MAX_IN_PERIOD_US      = 300000UL;
static constexpr uint32_t MIN_IN_PERIOD_CYCLES  = MIN_IN_PERIOD_US * CYCLES_PER_US;
static constexpr uint32_t MAX_IN_PERIOD_CYCLES  = MAX_IN_PERIOD_US * CYCLES_PER_US;

// Timeout d'arrêt ventilateur : si aucune impulsion valide pendant 800 ms,
// la génération de sortie s'arrête proprement (le Deye peut ainsi toujours
// détecter une panne réelle d'un ventilateur Noctua !).
static constexpr uint32_t INPUT_TIMEOUT_US      = 800000UL;
static constexpr uint32_t INPUT_TIMEOUT_CYCLES  = INPUT_TIMEOUT_US * CYCLES_PER_US;

// Limites de demi-période de sortie :
//   - Max sortie : 30 000 RPM (1000 Hz) -> demi-période min = 500 µs
//   - Min sortie :     60 RPM (2 Hz)    -> demi-période max = 250 000 µs
static constexpr uint32_t MIN_OUT_HALF_US       = 500UL;
static constexpr uint32_t MAX_OUT_HALF_US       = 250000UL;
static constexpr uint32_t MIN_OUT_HALF_CYCLES   = MIN_OUT_HALF_US * CYCLES_PER_US;
static constexpr uint32_t MAX_OUT_HALF_CYCLES   = MAX_OUT_HALF_US * CYCLES_PER_US;

// Paramètres du Timer1 FRC1 en mode NMI (TIM_DIV16 = 80 MHz / 16 = 5 MHz -> 0,2 µs/tick)
static constexpr uint32_t NMI_IDLE_POLL_US      = 10000UL; // Veille max 10 ms entre réveils NMI
static constexpr uint32_t NMI_IDLE_POLL_CYCLES  = NMI_IDLE_POLL_US * CYCLES_PER_US;
static constexpr uint32_t EDGE_LOOKAHEAD_CYCLES = 4UL * CYCLES_PER_US; // Fusionne si < 4 µs
static constexpr uint32_t NMI_MIN_TICKS         = 50UL;     // 10 µs min (sécurité WDT)
static constexpr uint32_t NMI_MAX_TICKS         = 0x7FFFFFUL;

// Précision virgule fixe pour la conversion période_entrée -> demi_période_sortie :
//   p = inPeriodCycles >> 9  (max 93 750 @ 160 MHz & 100 RPM)
//   outHalfCycles = (p * mul) >> postShift, avec mul <= 32767
//   -> p * mul <= 3,07e9 < UINT32_MAX (4,29e9) : débordement mathématiquement impossible !
static constexpr uint8_t  IN_PERIOD_SHIFT       = 9;

// Limites de ratio configurable
static constexpr float    RATIO_MIN             = 0.10f;
static constexpr float    RATIO_MAX             = 10.00f;
// Ratios par défaut calculés d'après les datasheets NMB / Noctua :
//   - Canal 9 cm : 4500 RPM (NMB 09225VE-12N-CU) / 1600 RPM (NF-A9-FLX)   = 2,8125 -> 2,81
//   - Canal 6 cm : 7000 RPM (NMB 06025VE-12N-CL) / 3000 RPM (NF-A6x25-FLX)= 2,3333 -> 2,33
static constexpr float    DEFAULT_RATIO_9CM     = 2.81f;
static constexpr float    DEFAULT_RATIO_6CM     = 2.33f;

// ============================================================================
//  3. CONFIGURATION PERSISTANTE (EEPROM + CRC32)
// ============================================================================
static constexpr uint32_t CONFIG_MAGIC          = 0xDE7EFA11UL;
static constexpr uint16_t CONFIG_VERSION        = 1;
static constexpr size_t   EEPROM_SIZE           = 512;

static const char DEFAULT_AP_SSID[]             = "Deye-Fan-Ctrl";
static const char DEFAULT_AP_PASS[]             = "deyefan123";

struct PersistentConfig {
  uint32_t magic;
  uint16_t version;
  uint16_t reserved;
  float    ratio[NUM_CHANNELS];
  char     apSsid[33];
  char     apPass[65];
  char     staSsid[33];
  char     staPass[65];
  uint32_t crc32;
};

static PersistentConfig g_cfg;

// ============================================================================
//  4. ÉTAT TEMPS RÉEL DES CANAUX (LOCK-FREE ENTRE LOOP / GPIO ISR / NMI ISR)
// ============================================================================
struct TachChannelState {
  // --- Constantes matérielles (initialisées une seule fois avant les ISR) ---
  uint8_t  inPin;
  uint8_t  outPin;
  uint32_t outPinMask;              // (1UL << outPin) pour GPOS/GPOC

  // --- Écrit par loop(), lu atomiquement par GPIO ISR ---
  // Empaquetage : bits [15:0] = mul (1..32767), bits [23:16] = postShift (0..15)
  volatile uint32_t ratioPacked;

  // --- Privé GPIO ISR (un seul écrivain : GPIO ISR) ---
  uint32_t lastEdgeCycles;
  uint32_t prevDeltaCycles;
  uint32_t isrSeenTimeoutCount;
  uint8_t  hasPrevEdge;
  uint8_t  validStreak;

  // --- Écrit par GPIO ISR (avant pulseSeq++), lu par NMI ISR & loop() ---
  volatile uint32_t filteredInPeriodCycles;
  volatile uint32_t targetOutHalfCycles;
  volatile uint32_t lastPulseCycles;
  volatile uint32_t pulseSeq;       // Compteur monotone de publication cohérente

  // --- Privé NMI ISR (un seul écrivain : NMI ISR), lu par loop()/GPIO ISR ---
  uint32_t nmiLastSeq;
  uint32_t nmiLastPulseCycles;
  uint32_t nmiHalfPeriodCycles;
  uint32_t nextEdgeCycles;
  uint8_t  outState;
  volatile uint32_t activeOutHalfCycles; // Copie atomique pour lecture télémétrie
  volatile uint32_t timeoutCount;        // Compteur monotone lu par GPIO ISR
  volatile uint32_t outputActive;        // 0 = arrêté/attente, 1 = simulation active
};

static TachChannelState g_ch[NUM_CHANNELS];

// ============================================================================
//  5. PRIMITIVES MATÉRIELLES IRAM (SANS FLASH, SANS FLOAT, SANS DIVISION)
// ============================================================================

// Lecture directe du compteur de cycles CPU 32 bits (1 seule instruction Xtensa)
static inline uint32_t IRAM_ATTR __attribute__((always_inline)) readCycleCount() {
  uint32_t c;
  asm volatile("rsr %0, ccount" : "=r"(c));
  return c;
}

// Empaquette un ratio flottant en multiplicateur entier virgule fixe (appelé hors ISR)
static uint32_t packRatioFixedPoint(float ratio) {
  if (!isfinite(ratio)) ratio = 1.0f;
  if (ratio < RATIO_MIN) ratio = RATIO_MIN;
  if (ratio > RATIO_MAX) ratio = RATIO_MAX;

  // On cherche : (mul / 2^postShift) ~= (2^(IN_PERIOD_SHIFT - 1)) / ratio = 256.0 / ratio
  const double target = static_cast<double>(1UL << (IN_PERIOD_SHIFT - 1)) / static_cast<double>(ratio);
  uint8_t bestShift = 0;
  uint32_t bestMul  = 1;

  for (uint8_t s = 0; s <= 15; ++s) {
    double scaled = target * static_cast<double>(1UL << s);
    if (scaled <= 32767.0) {
      bestShift = s;
      bestMul   = static_cast<uint32_t>(scaled + 0.5);
      if (bestMul == 0) bestMul = 1;
    } else {
      break;
    }
  }
  return (static_cast<uint32_t>(bestShift) << 16) | (bestMul & 0xFFFFUL);
}

// ============================================================================
//  6. ISR DE CAPTURE D'ENTRÉE GPIO (IRAM_ATTR — 100 % ISOLÉE DU WIFI/HTTP)
// ============================================================================
static void IRAM_ATTR handleTachInputEdge(uint8_t idx) {
  TachChannelState &ch = g_ch[idx];
  const uint32_t now = readCycleCount();

  // Si le NMI a déclaré un timeout d'arrêt, réinitialiser proprement la capture
  // (évite tout faux déclenchement même après un wrap de CCOUNT de 53,68 s)
  const uint32_t tCnt = ch.timeoutCount;
  if (tCnt != ch.isrSeenTimeoutCount) {
    ch.isrSeenTimeoutCount = tCnt;
    ch.hasPrevEdge = 0;
    ch.validStreak = 0;
  }

  if (!ch.hasPrevEdge) {
    ch.lastEdgeCycles = now;
    ch.hasPrevEdge = 1;
    ch.validStreak = 0;
    return;
  }

  const uint32_t delta = now - ch.lastEdgeCycles;

  // 1) Filtre anti-parasites EMI : rejette les fronts parasites < 3 ms (> 10 000 RPM)
  //    On NE met PAS à jour lastEdgeCycles afin de préserver la mesure de période réelle.
  if (delta < MIN_IN_PERIOD_CYCLES) {
    return;
  }

  ch.lastEdgeCycles = now;

  // 2) Période trop longue (> 300 ms, < 100 RPM) : redémarrage du ventilateur
  if (delta > MAX_IN_PERIOD_CYCLES) {
    ch.validStreak = 0;
    ch.prevDeltaCycles = 0;
    return;
  }

  // 3) Exige 2 périodes valides consécutives (1 tour complet = 2 impulsions)
  //    avant d'activer la sortie : élimine l'asymétrie des pôles Hall et tout faux pic.
  if (ch.validStreak == 0) {
    ch.prevDeltaCycles = delta;
    ch.validStreak = 1;
    return;
  }

  // Moyenne sur 1 révolution complète (pôle A + pôle B) -> annule toute asymétrie Hall
  const uint32_t revAvgPeriod = (ch.prevDeltaCycles + delta) >> 1;
  ch.prevDeltaCycles = delta;

  uint32_t filtered;
  if (ch.validStreak == 1) {
    filtered = revAvgPeriod;
    ch.validStreak = 2;
  } else {
    // Filtre passe-bas IIR entier (alpha = 0,25) : stable et réactif (~80 ms)
    const uint32_t prevFilt = ch.filteredInPeriodCycles;
    filtered = prevFilt - (prevFilt >> 2) + (revAvgPeriod >> 2);
  }

  // 4) Calcul immédiat de la demi-période de sortie en virgule fixe 32 bits
  //    (ZÉRO division, ZÉRO flottant, ZÉRO accès Flash)
  const uint32_t packed    = ch.ratioPacked; // Lecture atomique 32 bits
  const uint32_t mul       = packed & 0xFFFFUL;
  const uint32_t postShift = (packed >> 16) & 0xFFUL;

  uint32_t outHalf = ((filtered >> IN_PERIOD_SHIFT) * mul) >> postShift;
  if (outHalf < MIN_OUT_HALF_CYCLES) outHalf = MIN_OUT_HALF_CYCLES;
  if (outHalf > MAX_OUT_HALF_CYCLES) outHalf = MAX_OUT_HALF_CYCLES;

  // 5) Publication atomique lock-free vers le NMI et la télémétrie
  ch.filteredInPeriodCycles = filtered;
  ch.targetOutHalfCycles    = outHalf;
  ch.lastPulseCycles        = now;
  asm volatile("" ::: "memory"); // Barrière compilateur : garantit l'ordre avant pulseSeq++
  ch.pulseSeq               = ch.pulseSeq + 1UL;
}

static void IRAM_ATTR onTachIn9cmIsr() {
  handleTachInputEdge(CH_9CM);
}

static void IRAM_ATTR onTachIn6cmIsr() {
  handleTachInputEdge(CH_6CM);
}

// ============================================================================
//  7. GÉNÉRATEUR DE SORTIE SUR TIMER1 FRC1 EN NMI (IRAM_ATTR — PRIORITÉ MAX)
// ============================================================================
//  Propriétaire exclusif des registres FRC1 (T1L/T1I/TEIE) et des sorties D1/D2.
//  S'exécute même si les interruptions normales sont masquées ou pendant un
//  effacement/écriture de secteur Flash (EEPROM.commit()).
static void IRAM_ATTR tachOutputNmiIsr() {
  TEIE &= ~TEIE1;
  T1I = 0;

  const uint32_t now = readCycleCount();
  uint32_t minWaitCycles = NMI_IDLE_POLL_CYCLES;

  for (uint8_t i = 0; i < NUM_CHANNELS; ++i) {
    TachChannelState &ch = g_ch[i];

    // A) Vérifier si la GPIO ISR a publié un nouveau jeu de mesures cohérent
    const uint32_t seq = ch.pulseSeq;
    if (seq != ch.nmiLastSeq) {
      asm volatile("" ::: "memory");
      const uint32_t newHalf  = ch.targetOutHalfCycles;
      const uint32_t newPulse = ch.lastPulseCycles;

      ch.nmiLastSeq          = seq;
      ch.nmiLastPulseCycles  = newPulse;
      ch.nmiHalfPeriodCycles = newHalf;
      ch.activeOutHalfCycles = newHalf;

      // Démarrage propre de la génération dès réception de mesures valides
      if (!ch.outputActive) {
        ch.outputActive   = 1;
        ch.outState       = 1;
        GPOS              = ch.outPinMask; // NPN saturé -> tire Deye TACH à GND
        ch.nextEdgeCycles = now + newHalf;
      }
    }

    // B) Si canal actif : surveiller le timeout et basculer sur échéance exacte
    if (ch.outputActive) {
      if ((uint32_t)(now - ch.nmiLastPulseCycles) > INPUT_TIMEOUT_CYCLES) {
        // Ventilateur arrêté -> arrêt propre (GPIO LOW -> NPN bloqué -> Deye TACH libre)
        ch.outputActive        = 0;
        ch.outState            = 0;
        ch.activeOutHalfCycles = 0;
        GPOC                   = ch.outPinMask;
        ch.timeoutCount        = ch.timeoutCount + 1UL;
        continue;
      }

      int32_t remaining = static_cast<int32_t>(ch.nextEdgeCycles - now);
      if (remaining <= static_cast<int32_t>(EDGE_LOOKAHEAD_CYCLES)) {
        // Bascule GPIO matérielle atomique (2 cycles CPU)
        ch.outState ^= 1U;
        if (ch.outState) {
          GPOS = ch.outPinMask;
        } else {
          GPOC = ch.outPinMask;
        }

        // Accumulation verrouillée en phase (0 % de dérive fréquentielle cumulée)
        const uint32_t half = ch.nmiHalfPeriodCycles;
        ch.nextEdgeCycles += half;
        remaining = static_cast<int32_t>(ch.nextEdgeCycles - now);

        // Resynchronisation de sécurité si l'on avait pris plus d'une demi-période de retard
        if (remaining <= 0) {
          ch.nextEdgeCycles = now + half;
          remaining = static_cast<int32_t>(half);
        }
      }

      if (static_cast<uint32_t>(remaining) < minWaitCycles) {
        minWaitCycles = static_cast<uint32_t>(remaining);
      }
    }
  }

  // C) Recharger FRC1 en mode one-shot pour la prochaine échéance la plus proche
  //    Bit 0 du registre 0x3FF00014 = 1 si CPU à 160 MHz (turbo), 0 si 80 MHz.
  //    FRC1 tourne toujours à 80 MHz / 16 = 5 MHz (TIM_DIV16).
  const bool cpu160 = ((*(volatile uint32_t *)0x3FF00014) & 1UL) != 0;
  uint32_t ticks = cpu160 ? (minWaitCycles >> 5) : (minWaitCycles >> 4);

  if (ticks < NMI_MIN_TICKS) ticks = NMI_MIN_TICKS;
  if (ticks > NMI_MAX_TICKS) ticks = NMI_MAX_TICKS;

  T1L = ticks;
  TEIE |= TEIE1;
}

static void initRealTimeEngine() {
  // Configuration matérielle des broches
  pinMode(PIN_TACH_IN_9CM, INPUT); // Pull-up externe 4,7 kΩ vers 3,3 V
  pinMode(PIN_TACH_IN_6CM, INPUT); // Pull-up externe 4,7 kΩ vers 3,3 V

  pinMode(PIN_TACH_OUT_9CM, OUTPUT);
  pinMode(PIN_TACH_OUT_6CM, OUTPUT);
  digitalWrite(PIN_TACH_OUT_9CM, LOW); // NPN bloqué par défaut au démarrage
  digitalWrite(PIN_TACH_OUT_6CM, LOW);

  memset(g_ch, 0, sizeof(g_ch));

  g_ch[CH_9CM].inPin       = PIN_TACH_IN_9CM;
  g_ch[CH_9CM].outPin      = PIN_TACH_OUT_9CM;
  g_ch[CH_9CM].outPinMask  = (1UL << PIN_TACH_OUT_9CM);
  g_ch[CH_9CM].ratioPacked = packRatioFixedPoint(g_cfg.ratio[CH_9CM]);

  g_ch[CH_6CM].inPin       = PIN_TACH_IN_6CM;
  g_ch[CH_6CM].outPin      = PIN_TACH_OUT_6CM;
  g_ch[CH_6CM].outPinMask  = (1UL << PIN_TACH_OUT_6CM);
  g_ch[CH_6CM].ratioPacked = packRatioFixedPoint(g_cfg.ratio[CH_6CM]);

  // Attacher les interruptions matérielles GPIO d'entrée
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_IN_9CM), onTachIn9cmIsr, FALLING);
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_IN_6CM), onTachIn6cmIsr, FALLING);

  // Démarrer Timer1 FRC1 en NMI one-shot (TIM_DIV16 = 5 MHz -> 0,2 µs/tick)
  timer1_disable();
  ETS_FRC_TIMER1_INTR_ATTACH(NULL, NULL);
  ETS_FRC_TIMER1_NMI_INTR_ATTACH(tachOutputNmiIsr);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_SINGLE);
  timer1_write(50000); // Premier réveil dans 10 ms
}

static void applyChannelRatio(uint8_t idx, float ratio) {
  if (idx >= NUM_CHANNELS) return;
  if (!isfinite(ratio)) return;
  if (ratio < RATIO_MIN) ratio = RATIO_MIN;
  if (ratio > RATIO_MAX) ratio = RATIO_MAX;
  g_cfg.ratio[idx] = ratio;
  // Mise à jour atomique 32 bits sans jamais bloquer les ISR ni le NMI
  g_ch[idx].ratioPacked = packRatioFixedPoint(ratio);
}

// ============================================================================
//  8. PERSISTANCE EEPROM (CRC32)
// ============================================================================
static uint32_t computeCrc32(const uint8_t *data, size_t len) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (uint8_t b = 0; b < 8; ++b) {
      crc = (crc & 1UL) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
    }
  }
  return ~crc;
}

static void setDefaultConfig(PersistentConfig &cfg) {
  memset(&cfg, 0, sizeof(cfg));
  cfg.magic           = CONFIG_MAGIC;
  cfg.version         = CONFIG_VERSION;
  cfg.ratio[CH_9CM]   = DEFAULT_RATIO_9CM;
  cfg.ratio[CH_6CM]   = DEFAULT_RATIO_6CM;
  strlcpy(cfg.apSsid, DEFAULT_AP_SSID, sizeof(cfg.apSsid));
  strlcpy(cfg.apPass, DEFAULT_AP_PASS, sizeof(cfg.apPass));
  cfg.staSsid[0]      = '\0';
  cfg.staPass[0]      = '\0';
}

static bool saveConfig() {
  g_cfg.magic   = CONFIG_MAGIC;
  g_cfg.version = CONFIG_VERSION;
  g_cfg.crc32   = computeCrc32(reinterpret_cast<const uint8_t *>(&g_cfg),
                               offsetof(PersistentConfig, crc32));
  EEPROM.put(0, g_cfg);
  return EEPROM.commit();
}

static void loadConfig() {
  EEPROM.begin(EEPROM_SIZE);
  PersistentConfig tmp;
  EEPROM.get(0, tmp);

  const uint32_t expectedCrc = computeCrc32(reinterpret_cast<const uint8_t *>(&tmp),
                                            offsetof(PersistentConfig, crc32));
  const bool valid = (tmp.magic == CONFIG_MAGIC) &&
                     (tmp.version == CONFIG_VERSION) &&
                     (tmp.crc32 == expectedCrc) &&
                     isfinite(tmp.ratio[CH_9CM]) &&
                     isfinite(tmp.ratio[CH_6CM]) &&
                     (tmp.ratio[CH_9CM] >= RATIO_MIN && tmp.ratio[CH_9CM] <= RATIO_MAX) &&
                     (tmp.ratio[CH_6CM] >= RATIO_MIN && tmp.ratio[CH_6CM] <= RATIO_MAX) &&
                     (tmp.apSsid[0] != '\0');

  if (valid) {
    // Sécuriser les terminaisons nulles
    tmp.apSsid[sizeof(tmp.apSsid) - 1]   = '\0';
    tmp.apPass[sizeof(tmp.apPass) - 1]   = '\0';
    tmp.staSsid[sizeof(tmp.staSsid) - 1] = '\0';
    tmp.staPass[sizeof(tmp.staPass) - 1] = '\0';
    g_cfg = tmp;
  } else {
    setDefaultConfig(g_cfg);
    saveConfig();
  }
}

// ============================================================================
//  9. GESTION WIFI SIMULTANÉE AP + STA (NON BLOQUANTE)
// ============================================================================
static constexpr uint32_t STA_CONNECT_TIMEOUT_MS = 20000UL;
static constexpr uint32_t STA_RETRY_INTERVAL_MS  = 60000UL;

static bool     g_staConnecting      = false;
static uint32_t g_staAttemptStartMs  = 0;
static uint32_t g_staLastFailMs      = 0;

static void startWifiApSta() {
  WiFi.persistent(false);               // Persistance gérée uniquement via notre EEPROM
  WiFi.mode(WIFI_AP_STA);               // Mode AP + STA simultané obligatoire
  WiFi.setSleepMode(WIFI_NONE_SLEEP);   // Évite les rafales de réveil radio
  WiFi.setAutoReconnect(false);         // Gestion explicite pour ne jamais perturber l'AP

  // 1) Démarrage du Point d'Accès (toujours disponible sur 192.168.4.1)
  const IPAddress apIp(192, 168, 4, 1);
  const IPAddress apMask(255, 255, 255, 0);
  WiFi.softAPConfig(apIp, apIp, apMask);

  const size_t apPassLen = strlen(g_cfg.apPass);
  if (apPassLen >= 8 && apPassLen <= 63) {
    WiFi.softAP(g_cfg.apSsid, g_cfg.apPass);
  } else if (apPassLen == 0) {
    WiFi.softAP(g_cfg.apSsid); // AP ouvert si mot de passe explicitement vidé
  } else {
    WiFi.softAP(g_cfg.apSsid, DEFAULT_AP_PASS);
  }

  // 2) Démarrage non bloquant de la connexion Station (STA) si un SSID est configuré
  if (g_cfg.staSsid[0] != '\0') {
    WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
    g_staConnecting     = true;
    g_staAttemptStartMs = millis();
  } else {
    WiFi.disconnect(false); // Garde le mode WIFI_AP_STA actif sans scanner en boucle
    g_staConnecting = false;
  }
}

// Empêche le scan STA en boucle infinie (qui ferait décrocher l'AP sur la radio unique ESP8266)
static void maintainWifiSta() {
  if (g_cfg.staSsid[0] == '\0') return;

  const wl_status_t st = WiFi.status();
  const uint32_t nowMs = millis();

  if (st == WL_CONNECTED) {
    g_staConnecting = false;
    return;
  }

  if (g_staConnecting) {
    if (nowMs - g_staAttemptStartMs >= STA_CONNECT_TIMEOUT_MS) {
      // Pause temporaire du scan STA pour garder l'AP 100 % stable et accessible
      WiFi.disconnect(false);
      g_staConnecting = false;
      g_staLastFailMs = nowMs;
    }
  } else {
    if (nowMs - g_staLastFailMs >= STA_RETRY_INTERVAL_MS) {
      WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
      g_staConnecting     = true;
      g_staAttemptStartMs = nowMs;
    }
  }
}

// ============================================================================
//  10. PILOTAGE VISUEL DE LA LED D'ÉTAT (HORS TIMER1 — digitalWrite UNIQUEMENT)
// ============================================================================
//  - Allumée fixe              : 2 canaux en simulation active
//  - Clignotement rapide (2Hz) : 1 seul canal en simulation active
//  - Flash lent (150ms / 1,5s) : En attente de signal (0 canal actif)
static void setStatusLeds(bool on) {
  digitalWrite(PIN_LED_INTERNAL, on ? LOW : HIGH);  // LED intégrée Wemos active BAS
  digitalWrite(PIN_LED_EXTERNAL, on ? HIGH : LOW);  // LED externe optionnelle active HAUT
}

static uint8_t getActiveChannelCount() {
  uint8_t count = 0;
  if (g_ch[CH_9CM].outputActive) ++count;
  if (g_ch[CH_6CM].outputActive) ++count;
  return count;
}

static void updateStatusLed() {
  const uint8_t active = getActiveChannelCount();
  const uint32_t nowMs = millis();

  if (active >= 2) {
    setStatusLeds(true);                              // Fixe ON : 2 canaux actifs
  } else if (active == 1) {
    setStatusLeds(((nowMs % 500UL) < 250UL));         // Rapide : 1 canal actif
  } else {
    setStatusLeds(((nowMs % 1500UL) < 150UL));        // Pulsation lente : en attente
  }
}

// ============================================================================
//  11. TÉLÉMÉTRIE & INTERFACE WEB (ESP8266WebServer, HTML EN PROGMEM)
// ============================================================================
static ESP8266WebServer g_server(80);

struct ChannelTelemetry {
  bool  active;
  float rpmIn;
  float hzIn;
  float rpmOut;
  float hzOut;
  float ratio;
};

static ChannelTelemetry readChannelTelemetry(uint8_t idx) {
  ChannelTelemetry t = {false, 0.0f, 0.0f, 0.0f, 0.0f, g_cfg.ratio[idx]};
  const uint32_t active  = g_ch[idx].outputActive;
  const uint32_t inPer   = g_ch[idx].filteredInPeriodCycles;
  const uint32_t outHalf = g_ch[idx].activeOutHalfCycles;

  if (active && inPer > 0 && outHalf > 0) {
    t.active = true;
    const double cpuHz = static_cast<double>(F_CPU);
    t.hzIn   = static_cast<float>(cpuHz / static_cast<double>(inPer));
    t.rpmIn  = t.hzIn * 30.0f;
    t.hzOut  = static_cast<float>(cpuHz / (2.0 * static_cast<double>(outHalf)));
    t.rpmOut = t.hzOut * 30.0f;
  }
  return t;
}

// Échappement JSON sécurisé (sans allocation String)
static void jsonEscape(const char *src, char *dst, size_t dstSize) {
  if (dstSize == 0) return;
  size_t w = 0;
  for (size_t r = 0; src[r] != '\0' && w + 2 < dstSize; ++r) {
    const char c = src[r];
    if (c == '"' || c == '\\') {
      dst[w++] = '\\';
      dst[w++] = c;
    } else if (static_cast<uint8_t>(c) >= 0x20) {
      dst[w++] = c;
    }
  }
  dst[w] = '\0';
}

// Page Web complète stockée en Flash (PROGMEM) — autonome, zéro dépendance CDN
static const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Deye Fan TACH Controller</title>
<style>
:root{--bg:#0f172a;--card:#1e293b;--border:#334155;--text:#e2e8f0;--muted:#94a3b8;--ok:#22c55e;--warn:#f59e0b;--accent:#38bdf8;--err:#ef4444}
*{box-sizing:border-box;margin:0;padding:0;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
body{background:var(--bg);color:var(--text);padding:16px;max-width:920px;margin:0 auto}
h1{font-size:1.35rem;margin-bottom:4px;color:#fff}
.sub{color:var(--muted);font-size:.86rem;margin-bottom:16px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(300px,1fr));gap:14px;margin-bottom:16px}
.card{background:var(--card);border:1px solid var(--border);border-radius:12px;padding:16px}
.card-hdr{display:flex;justify-content:space-between;align-items:center;margin-bottom:12px}
.card-hdr h2{font-size:1.05rem}
.badge{padding:3px 10px;border-radius:999px;font-size:.76rem;font-weight:600}
.b-ok{background:rgba(34,197,94,.18);color:var(--ok);border:1px solid rgba(34,197,94,.4)}
.b-wait{background:rgba(245,158,11,.15);color:var(--warn);border:1px solid rgba(245,158,11,.35)}
.metrics{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.metric{background:#0f172a;border:1px solid var(--border);border-radius:8px;padding:10px}
.metric .lbl{font-size:.75rem;color:var(--muted)}
.metric .val{font-size:1.45rem;font-weight:700;color:#fff;margin-top:2px}
.metric .hz{font-size:.76rem;color:var(--accent)}
.row{display:flex;gap:10px;align-items:end;flex-wrap:wrap;margin-top:10px}
.field{flex:1;min-width:140px}
label{display:block;font-size:.8rem;color:var(--muted);margin-bottom:4px}
input[type=number],input[type=text],input[type=password]{width:100%;padding:8px 10px;border-radius:8px;border:1px solid var(--border);background:#0f172a;color:#fff;font-size:.95rem}
input:focus{outline:none;border-color:var(--accent)}
button{padding:9px 14px;border:none;border-radius:8px;background:var(--accent);color:#0f172a;font-weight:700;cursor:pointer;font-size:.9rem}
button:hover{filter:brightness(1.1)}
.btn-sec{background:#334155;color:#e2e8f0;font-weight:600;padding:6px 10px;font-size:.8rem}
.btn-danger{background:rgba(239,68,68,.2);color:var(--err);border:1px solid rgba(239,68,68,.4)}
.presets{display:flex;gap:6px;margin-top:8px;flex-wrap:wrap}
.msg{margin-top:10px;font-size:.85rem;min-height:1.2em}
.ok{color:var(--ok)}.err{color:var(--err)}
.sys{display:grid;grid-template-columns:repeat(auto-fit,minmax(160px,1fr));gap:8px;font-size:.82rem;color:var(--muted)}
.sys b{color:#fff}
.chk{display:flex;align-items:center;gap:6px;margin-top:8px;font-size:.82rem;color:var(--muted)}
</style>
</head>
<body>
<h1>Deye SUN-8K — Contrôleur TACH Noctua</h1>
<div class="sub">Acquisition GPIO IRAM + Synthèse NMI FRC1 isolée du WiFi/HTTP</div>

<div class="grid">
  <div class="card">
    <div class="card-hdr">
      <h2>Canal 1 — Ventilateur 9 cm</h2>
      <span id="st0" class="badge b-wait">En attente</span>
    </div>
    <div class="metrics">
      <div class="metric">
        <div class="lbl">Noctua NF-A9 lu</div>
        <div class="val"><span id="in0">0</span> <small style="font-size:.7rem">RPM</small></div>
        <div class="hz"><span id="hzi0">0.0</span> Hz</div>
      </div>
      <div class="metric">
        <div class="lbl">Deye simulé (×<span id="rt0">2.81</span>)</div>
        <div class="val"><span id="out0">0</span> <small style="font-size:.7rem">RPM</small></div>
        <div class="hz"><span id="hzo0">0.0</span> Hz</div>
      </div>
    </div>
  </div>

  <div class="card">
    <div class="card-hdr">
      <h2>Canal 2 — Ventilateur 6 cm</h2>
      <span id="st1" class="badge b-wait">En attente</span>
    </div>
    <div class="metrics">
      <div class="metric">
        <div class="lbl">Noctua NF-A6 lu</div>
        <div class="val"><span id="in1">0</span> <small style="font-size:.7rem">RPM</small></div>
        <div class="hz"><span id="hzi1">0.0</span> Hz</div>
      </div>
      <div class="metric">
        <div class="lbl">Deye simulé (×<span id="rt1">2.33</span>)</div>
        <div class="val"><span id="out1">0</span> <small style="font-size:.7rem">RPM</small></div>
        <div class="hz"><span id="hzo1">0.0</span> Hz</div>
      </div>
    </div>
  </div>
</div>

<div class="card" style="margin-bottom:14px">
  <h2 style="font-size:1.05rem;margin-bottom:6px">Réglage des ratios multiplicateurs</h2>
  <div class="sub" style="margin-bottom:6px">Application immédiate sans redémarrage, sauvegardée en EEPROM (plage 0.10 – 10.00).</div>
  <form id="fRatio">
    <div class="row">
      <div class="field">
        <label for="r0">Ratio Canal 1 (9 cm)</label>
        <input id="r0" name="r0" type="number" step="0.01" min="0.10" max="10.00" required>
        <div class="presets">
          <button type="button" class="btn-sec" onclick="r0.value='2.81'">NMB 4500/1600 (2.81)</button>
          <button type="button" class="btn-sec" onclick="r0.value='1.00'">×1.00</button>
        </div>
      </div>
      <div class="field">
        <label for="r1">Ratio Canal 2 (6 cm)</label>
        <input id="r1" name="r1" type="number" step="0.01" min="0.10" max="10.00" required>
        <div class="presets">
          <button type="button" class="btn-sec" onclick="r1.value='2.33'">NMB 7000/3000 (2.33)</button>
          <button type="button" class="btn-sec" onclick="r1.value='1.00'">×1.00</button>
        </div>
      </div>
      <div><button type="submit">Enregistrer ratios</button></div>
    </div>
    <div id="msgRatio" class="msg"></div>
  </form>
</div>

<div class="card" style="margin-bottom:14px">
  <h2 style="font-size:1.05rem;margin-bottom:6px">Configuration WiFi (Mode AP + STA simultané)</h2>
  <form id="fWifi">
    <div class="row">
      <div class="field">
        <label for="sta_ssid">SSID WiFi domestique (STA)</label>
        <input id="sta_ssid" name="sta_ssid" type="text" maxlength="32" placeholder="Laisser vide pour désactiver STA">
      </div>
      <div class="field">
        <label for="sta_pass">Mot de passe STA</label>
        <input id="sta_pass" name="sta_pass" type="password" maxlength="63" placeholder="Laisser vide = conserver actuel">
      </div>
    </div>
    <div class="row">
      <div class="field">
        <label for="ap_ssid">SSID Point d'Accès local (AP)</label>
        <input id="ap_ssid" name="ap_ssid" type="text" maxlength="32" required>
      </div>
      <div class="field">
        <label for="ap_pass">Mot de passe AP (8–63 car.)</label>
        <input id="ap_pass" name="ap_pass" type="password" maxlength="63" placeholder="Laisser vide = conserver actuel">
      </div>
    </div>
    <label class="chk"><input id="clear_sta" type="checkbox"> Effacer le mot de passe STA (réseau ouvert)</label>
    <div class="row" style="justify-content:space-between">
      <button type="submit">Enregistrer &amp; appliquer WiFi</button>
      <button type="button" class="btn-danger" onclick="doReset()">Réinitialiser paramètres usine</button>
    </div>
    <div id="msgWifi" class="msg"></div>
  </form>
</div>

<div class="card">
  <h2 style="font-size:1.05rem;margin-bottom:10px">État système</h2>
  <div class="sys">
    <div>IP AP : <b id="ap_ip">-</b></div>
    <div>STA : <b id="sta_st">-</b></div>
    <div>IP STA : <b id="sta_ip">-</b></div>
    <div>RSSI : <b id="rssi">-</b></div>
    <div>LED : <b id="led_st">-</b></div>
    <div>Uptime : <b id="up">-</b></div>
    <div>Heap libre : <b id="heap">-</b></div>
    <div>CPU : <b id="cpu">-</b></div>
  </div>
</div>

<script>
let initLoaded=false;
const $=id=>document.getElementById(id);

function fmtUp(s){
  const d=Math.floor(s/86400),h=Math.floor((s%86400)/3600),m=Math.floor((s%3600)/60),sc=s%60;
  return (d?d+'j ':'')+String(h).padStart(2,'0')+':'+String(m).padStart(2,'0')+':'+String(sc).padStart(2,'0');
}

async function poll(){
  try{
    const r=await fetch('/api/status',{cache:'no-store'});
    if(!r.ok) return;
    const d=await r.json();
    d.ch.forEach((c,i)=>{
      $('in'+i).textContent=Math.round(c.rpm_in);
      $('out'+i).textContent=Math.round(c.rpm_out);
      $('hzi'+i).textContent=c.hz_in.toFixed(1);
      $('hzo'+i).textContent=c.hz_out.toFixed(1);
      $('rt'+i).textContent=c.ratio.toFixed(2);
      const b=$('st'+i);
      b.textContent=c.active?'Simulation active':'En attente';
      b.className='badge '+(c.active?'b-ok':'b-wait');
    });
    $('ap_ip').textContent=d.wifi.ap_ip+' ('+d.wifi.ap_ssid+')';
    $('sta_st').textContent=d.wifi.sta_connected?'Connecté':(d.wifi.sta_ssid?'Déconnecté':'Non configuré');
    $('sta_ip').textContent=d.wifi.sta_connected?d.wifi.sta_ip:'-';
    $('rssi').textContent=d.wifi.sta_connected?(d.wifi.rssi+' dBm'):'-';
    $('led_st').textContent=d.sys.led_state;
    $('up').textContent=fmtUp(d.sys.uptime_s);
    $('heap').textContent=d.sys.free_heap+' o';
    $('cpu').textContent=d.sys.cpu_mhz+' MHz';
    if(!initLoaded){
      $('r0').value=d.ch[0].ratio.toFixed(2);
      $('r1').value=d.ch[1].ratio.toFixed(2);
      $('sta_ssid').value=d.wifi.sta_ssid;
      $('ap_ssid').value=d.wifi.ap_ssid;
      initLoaded=true;
    }
  }catch(e){}
}

$('fRatio').addEventListener('submit',async e=>{
  e.preventDefault();
  const body=new URLSearchParams({r0:$('r0').value,r1:$('r1').value});
  try{
    const r=await fetch('/api/ratios',{method:'POST',body});
    const j=await r.json();
    $('msgRatio').className='msg '+(j.ok?'ok':'err');
    $('msgRatio').textContent=j.msg;
    poll();
  }catch(err){$('msgRatio').className='msg err';$('msgRatio').textContent='Erreur réseau';}
});

$('fWifi').addEventListener('submit',async e=>{
  e.preventDefault();
  const body=new URLSearchParams({
    sta_ssid:$('sta_ssid').value,
    sta_pass:$('sta_pass').value,
    clear_sta:$('clear_sta').checked?'1':'0',
    ap_ssid:$('ap_ssid').value,
    ap_pass:$('ap_pass').value
  });
  try{
    const r=await fetch('/api/wifi',{method:'POST',body});
    const j=await r.json();
    $('msgWifi').className='msg '+(j.ok?'ok':'err');
    $('msgWifi').textContent=j.msg;
    $('sta_pass').value='';$('ap_pass').value='';$('clear_sta').checked=false;
  }catch(err){$('msgWifi').className='msg err';$('msgWifi').textContent='Reconfiguration WiFi en cours...';}
});

async function doReset(){
  if(!confirm('Réinitialiser tous les ratios et paramètres WiFi aux valeurs par défaut ?')) return;
  try{
    const r=await fetch('/api/reset',{method:'POST'});
    const j=await r.json();
    alert(j.msg);
    initLoaded=false;
    poll();
  }catch(e){}
}

poll();
setInterval(poll,500);
</script>
</body>
</html>
)rawliteral";

static void handleRoot() {
  g_server.send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

static void handleApiStatus() {
  const ChannelTelemetry t0 = readChannelTelemetry(CH_9CM);
  const ChannelTelemetry t1 = readChannelTelemetry(CH_6CM);

  const uint8_t activeCnt = getActiveChannelCount();
  const char *ledDesc = (activeCnt >= 2) ? "Fixe ON (2 canaux)"
                      : (activeCnt == 1) ? "Clignote rapide (1 canal)"
                                         : "Pulsation lente (attente)";

  char apSsidEsc[70];
  char staSsidEsc[70];
  jsonEscape(g_cfg.apSsid, apSsidEsc, sizeof(apSsidEsc));
  jsonEscape(g_cfg.staSsid, staSsidEsc, sizeof(staSsidEsc));

  const bool staConn = (WiFi.status() == WL_CONNECTED);
  const IPAddress apIp  = WiFi.softAPIP();
  const IPAddress staIp = WiFi.localIP();

  char apIpStr[20];
  char staIpStr[20];
  snprintf(apIpStr,  sizeof(apIpStr),  "%u.%u.%u.%u", apIp[0],  apIp[1],  apIp[2],  apIp[3]);
  snprintf(staIpStr, sizeof(staIpStr), "%u.%u.%u.%u", staIp[0], staIp[1], staIp[2], staIp[3]);

  char buf[768];
  snprintf(buf, sizeof(buf),
    "{\"ch\":["
      "{\"active\":%s,\"rpm_in\":%.1f,\"hz_in\":%.2f,\"rpm_out\":%.1f,\"hz_out\":%.2f,\"ratio\":%.2f},"
      "{\"active\":%s,\"rpm_in\":%.1f,\"hz_in\":%.2f,\"rpm_out\":%.1f,\"hz_out\":%.2f,\"ratio\":%.2f}"
    "],"
    "\"wifi\":{"
      "\"ap_ssid\":\"%s\",\"ap_ip\":\"%s\","
      "\"sta_ssid\":\"%s\",\"sta_connected\":%s,\"sta_ip\":\"%s\",\"rssi\":%d"
    "},"
    "\"sys\":{"
      "\"uptime_s\":%lu,\"free_heap\":%u,\"cpu_mhz\":%u,\"led_state\":\"%s\""
    "}}",
    t0.active ? "true" : "false", t0.rpmIn, t0.hzIn, t0.rpmOut, t0.hzOut, t0.ratio,
    t1.active ? "true" : "false", t1.rpmIn, t1.hzIn, t1.rpmOut, t1.hzOut, t1.ratio,
    apSsidEsc, apIpStr,
    staSsidEsc, staConn ? "true" : "false", staIpStr, staConn ? WiFi.RSSI() : 0,
    static_cast<unsigned long>(millis() / 1000UL),
    ESP.getFreeHeap(),
    ESP.getCpuFreqMHz(),
    ledDesc
  );

  g_server.sendHeader("Cache-Control", "no-store");
  g_server.send(200, "application/json; charset=utf-8", buf);
}

static void handleApiRatios() {
  if (!g_server.hasArg("r0") || !g_server.hasArg("r1")) {
    g_server.send(400, "application/json", "{\"ok\":false,\"msg\":\"Parametres r0/r1 manquants\"}");
    return;
  }

  const float r0 = g_server.arg("r0").toFloat();
  const float r1 = g_server.arg("r1").toFloat();

  if (!isfinite(r0) || !isfinite(r1) ||
      r0 < RATIO_MIN || r0 > RATIO_MAX ||
      r1 < RATIO_MIN || r1 > RATIO_MAX) {
    g_server.send(400, "application/json",
                  "{\"ok\":false,\"msg\":\"Ratios hors plage (0.10 a 10.00)\"}");
    return;
  }

  applyChannelRatio(CH_9CM, r0);
  applyChannelRatio(CH_6CM, r1);
  const bool saved = saveConfig();

  char buf[128];
  snprintf(buf, sizeof(buf),
           "{\"ok\":%s,\"msg\":\"%s\"}",
           saved ? "true" : "false",
           saved ? "Ratios appliques immediatement et sauvegardes en EEPROM."
                 : "Ratios appliques mais erreur de sauvegarde EEPROM.");
  g_server.send(saved ? 200 : 500, "application/json; charset=utf-8", buf);
}

static void handleApiWifi() {
  String staSsid  = g_server.arg("sta_ssid");
  String staPass  = g_server.arg("sta_pass");
  bool   clearSta = (g_server.arg("clear_sta") == "1");
  String apSsid   = g_server.arg("ap_ssid");
  String apPass   = g_server.arg("ap_pass");

  staSsid.trim();
  apSsid.trim();

  if (apSsid.length() == 0 || apSsid.length() > 32) {
    g_server.send(400, "application/json",
                  "{\"ok\":false,\"msg\":\"SSID AP invalide (1 a 32 caracteres)\"}");
    return;
  }
  if (staSsid.length() > 32) {
    g_server.send(400, "application/json",
                  "{\"ok\":false,\"msg\":\"SSID STA trop long (max 32 caracteres)\"}");
    return;
  }
  if (apPass.length() > 0 && (apPass.length() < 8 || apPass.length() > 63)) {
    g_server.send(400, "application/json",
                  "{\"ok\":false,\"msg\":\"Mot de passe AP doit faire 8 a 63 caracteres\"}");
    return;
  }
  if (staPass.length() > 63) {
    g_server.send(400, "application/json",
                  "{\"ok\":false,\"msg\":\"Mot de passe STA trop long (max 63 caracteres)\"}");
    return;
  }

  strlcpy(g_cfg.staSsid, staSsid.c_str(), sizeof(g_cfg.staSsid));
  if (clearSta || staSsid.length() == 0) {
    g_cfg.staPass[0] = '\0';
  } else if (staPass.length() > 0) {
    strlcpy(g_cfg.staPass, staPass.c_str(), sizeof(g_cfg.staPass));
  }

  strlcpy(g_cfg.apSsid, apSsid.c_str(), sizeof(g_cfg.apSsid));
  if (apPass.length() >= 8) {
    strlcpy(g_cfg.apPass, apPass.c_str(), sizeof(g_cfg.apPass));
  }

  const bool saved = saveConfig();

  // Répondre AVANT de reconfigurer le WiFi pour que le navigateur reçoive la confirmation
  g_server.send(saved ? 200 : 500, "application/json; charset=utf-8",
                saved ? "{\"ok\":true,\"msg\":\"Configuration WiFi enregistree. Reconnexion AP+STA en cours...\"}"
                      : "{\"ok\":false,\"msg\":\"Erreur ecriture EEPROM\"}");
  delay(250); // Laisse la trame TCP quitter le buffer (le NMI TACH continue sans interruption)
  startWifiApSta();
}

static void handleApiReset() {
  setDefaultConfig(g_cfg);
  applyChannelRatio(CH_9CM, g_cfg.ratio[CH_9CM]);
  applyChannelRatio(CH_6CM, g_cfg.ratio[CH_6CM]);
  saveConfig();

  g_server.send(200, "application/json; charset=utf-8",
                "{\"ok\":true,\"msg\":\"Parametres usine restaures. Reconnexion AP+STA...\"}");
  delay(250);
  startWifiApSta();
}

static void initWebServer() {
  g_server.on("/",           HTTP_GET,  handleRoot);
  g_server.on("/api/status", HTTP_GET,  handleApiStatus);
  g_server.on("/api/ratios", HTTP_POST, handleApiRatios);
  g_server.on("/api/wifi",   HTTP_POST, handleApiWifi);
  g_server.on("/api/reset",  HTTP_POST, handleApiReset);
  g_server.onNotFound([]() {
    g_server.sendHeader("Location", "/");
    g_server.send(302, "text/plain", "");
  });
  g_server.begin();
}

// ============================================================================
//  12. SETUP & LOOP (DOMAINE NON-CRITIQUE)
// ============================================================================
void setup() {
  pinMode(PIN_LED_INTERNAL, OUTPUT);
  pinMode(PIN_LED_EXTERNAL, OUTPUT);
  setStatusLeds(false);

  Serial.begin(115200);
  Serial.println();
  Serial.println(F("=== Deye SUN-8K Fan TACH Controller (IRAM + NMI FRC1) ==="));

  // 1) Charger la configuration persistante (ratios + WiFi)
  loadConfig();

  // 2) Démarrer IMMÉDIATEMENT le moteur temps réel TACH avant même le WiFi :
  //    l'onduleur reçoit des impulsions valides quelques millisecondes après la mise sous tension.
  initRealTimeEngine();

  // 3) Démarrer le WiFi AP+STA non bloquant et le serveur Web HTTP
  startWifiApSta();
  initWebServer();

  Serial.printf("AP actif : %s @ %s\n", g_cfg.apSsid, WiFi.softAPIP().toString().c_str());
  Serial.printf("Ratios   : 9cm=x%.2f | 6cm=x%.2f\n", g_cfg.ratio[CH_9CM], g_cfg.ratio[CH_6CM]);
}

void loop() {
  // Toute cette boucle est strictement NON-CRITIQUE pour les signaux TACH :
  // même sous charge HTTP/WiFi saturée, la capture GPIO IRAM et la génération
  // NMI FRC1 tournent de manière totalement autonome et sans jitter.
  g_server.handleClient();
  maintainWifiSta();
  updateStatusLed();
}

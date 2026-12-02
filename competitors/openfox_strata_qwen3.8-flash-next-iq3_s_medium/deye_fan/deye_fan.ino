/****************************************************************************************
 *  DEYE SUN-8K-SG05LP1-EU-AM2-P  --  SIMULATEUR DE SIGNAL TACHYMETRIQUE (TACH)
 *  ------------------------------------------------------------------------------------
 *  But : les Noctua NF-A9-FLX / NF-A6x25-FLX remplacent des NMB 09225VE-12N-CU
 *  (92 x 25 mm, env. 2900 tr/min) et 06025VE-12N-CL (60 x 25 mm, 7000 tr/min d'apres la
 *  doc constructeur) et tournent beaucoup moins vite (NF-A9-FLX : 1600 tr/min max ;
 *  NF-A6x25-FLX : 2700 tr/min max). L'onduleur surveille le tach de ses ventilateurs et
 *  peut lever une alarme si les RPM lui semblent trop basses. Ce montage lit le tach
 *  reel de chaque Noctua et reemet vers l'onduleur un tach dont les RPM sont multipliees
 *  par un ratio reglable depuis une page web, sans recompiler et sans modifier le
 *  cablage.
 *
 *  Carte Arduino IDE : "LOLIN(WEMOS) D1 mini R2 & mini"  (Wemos D1 Mini V2.3.0, ESP-12S)
 *  Core ESP8266 Arduino conseille : 3.0.x / 3.1.x (compatible 2.7.x)
 *
 *  SCHEMA ELECTRONIQUE COMPLET (alimentation + entrees + sorties + nomenclature) :
 *  voir README.md dans le meme dossier.
 *
 *  ====================================================================================
 *  1. ARCHITECTURE -- ISOLATION TOTALE DU CHEMIN TEMPS REEL
 *  ====================================================================================
 *  [A] ACQUISITION -- interruption GPIO, ISR minimale, 100 % en RAM (IRAM_ATTR).
 *      L'ISR ne fait que : lire micros(), ecrire deux mots de 32 bits en RAM, puis
 *      appeler l'emetteur. Pas de float, pas de division, pas d'appel de bibliotheque.
 *      IRAM_ATTR est OBLIGATOIRE : un handler execute depuis la flash alors que le
 *      pilote WiFi invalide le cache de instructions declenche un crash
 *      "Unhandled exception / illegal instruction address".
 *      La mesure est l'intervalle entre deux fronts descendants (soustraction modulo
 *      2^32 donc insensible au debordement de micros()) : le rapport cyclique du tach
 *      n'a aucune influence sur la valeur mesuree.
 *
 *  [B] EMISSION -- emetteur a echeances ABSOLUES, appele par les interruptions
 *      d'entree ET par loop(). La frequence de sortie n'est pas produite par
 *      analogWrite() : le compteur PWM de l'ESP8266 (FWCMC) est partage entre canaux,
 *      ce qui imposerait la meme periode aux deux ventilateurs. Ici chaque bascule
 *      reavance l'echeance de la duree exacte demandee : la DERIVE MOYENNE EST
 *      RIGOUREUSEMENT NULLE, quel que soit l'embouteillage logiciel. Seule la position
 *      instantanee d'un front peut bouger, et uniquement de la duree du blocage de
 *      loop() -- bornee en pratique par la cadence des fronts d'entree (les deux ISR
 *      resservent l'emetteur). Un garde-fou (nombre de bascules max par appel +
 *      resynchronisation au-dela d'un seuil) interdit toute boucle bloquee dans l'ISR.
 *
 *  [C] WiFi / SERVEUR WEB -- ne lisent et n'ecrivent que des variables. Ils ne sont
 *      jamais sur le chemin du signal. WiFi.setSleep(false) supprime les fenetres de
 *      veille DTIM (sauts de latence de 100 a 300 ms) qui sont la premiere source de
 *      jitter d'un ESP8266 connecte. L'ecriture EEPROM (lente, dizaines de ms) n'est
 *      declenchee que par une action volontaire de l'utilisateur, et l'emetteur y
 *      survit (il tourne aussi dans l'ISR).
 *
 *  Pieges ESP8266 expréssement evites ici :
 *   - AP + STA simultanes : un SEUL appel WiFi.mode(WIFI_AP_STA). L'enchainement
 *     WiFi.enableAP() puis WiFi.enableSTA() est IGNORE par le noyau : c'est le piege
 *     classique qui ne donne qu'un seul des deux modes.
 *   - broche tach JAMAIS sur GPIO12 : un niveau HAUT sur MTDI/GPIO12 au boot force le
 *     reglage flash 1,8 V et la carte ne demarre plus. A eviter aussi GPIO15 (doit etre
 *     BAS au boot), GPIO0 (doit etre HAUT au boot), GPIO16 (aucune interruption).
 *   - pas de noInterrupts() : les donnees partagees ISR/loop sont des mots de 32 bits
 *     alignes, donc accedes atomiquement par le Xtensa ; couper les interruptions
 *     figerait aussi l'emetteur.
 *   - ecritures GPIO_OUT_W1TS / GPIO_OUT_W1TC ("set"/"clear" monotomes d'un seul bit) :
 *     pas de lecture-modification-ecriture, donc aucune interference possible entre les
 *     deux canaux emis, meme si les deux ISR s'entrelacent.
 *   - interruptions sur front descendant uniquement : le noyau ESP8266 ne gere pas
 *     fiablement RISING seul, et un seul sens suffit pour mesurer une periode.
 *
 *  ====================================================================================
 *  2. BROCHAGE
 *  ====================================================================================
 *   D5 / GPIO14 ..... entree tach canal 1  (Noctua NF-A9-FLX,    9 cm)
 *   D7 / GPIO13 ..... entree tach canal 2  (Noctua NF-A6x25-FLX,  6 cm)
 *   D1 / GPIO5 ...... sortie tach simule vers l'onduleur, canal 1
 *   D2 / GPIO4 ...... sortie tach simule vers l'onduleur, canal 2
 *   D4 / GPIO2 ...... LED de statut (LED embarquee de la Wemos, active LOW)
 *   Alimentation : 12 V des connecteurs ventilateurs -> 5 V (README.md, section A).
 *   Entrees : pull-up interne NON utilisee (pull-up externe 4k7 vers 3V3 du schema).
 ****************************************************************************************/

#include <Arduino.h>
#include <stddef.h>
#include <string.h>
#include <ESP8266WiFi.h>
#include <WiFiClient.h>
#include <WebServer.h>
#include <ESP8266mDNS.h>
#include <EEPROM.h>
#include <DNSServer.h>

/* ====================================================================================
 *  CONSTANTES D'ECHELLE
 * ------------------------------------------------------------------------------------
 *  PPR_IN   alternations du tach par tour COTE VENTILATEUR MESURE : 2 pour Noctua
 *           (documentatif constructeur) comme pour les NMB serie VE d'origine.
 *  PPR_OUT  alternations par tour ATTENDUES PAR L'ONDULEUR : 2 (les ventilateurs
 *           d'origine en fournissent 2).
 *  Elles ne fixent que l'ECHELLE affichee en tr/min. Si l'onduleur annonce une valeur
 *  doublee ou moitie de l'attendu, il suffit d'ajuster le ratio depuis la page web --
 *  aucune recompilation necessaire.
 *
 *  ATTENTION cablage : deux ventilateurs par connecteur => NE PAS recopier leurs deux
 *  tach en parallele (deux collecteurs ouverts qui alternent produiraient jusqu'a 4
 *  impulsions par tour avec des phases aleatoires, donc une lecture erronee).
 *  Un seul tach par canal est amene a la carte (voir README section C).
 * ==================================================================================*/
static const uint8_t PPR_IN  = 2;
static const uint8_t PPR_OUT = 2;

/* Modes de simulation, par canal, reglables depuis la page web (persistants).        */
enum ModeCanal : uint8_t {
  MODE_HORS     = 0,   // emission coupee (sortie au repos)
  MODE_RELAI    = 1,   // relais fidele : frequence de sortie = frequence d'entree (verif cablage)
  MODE_RATIO    = 2,   // RPM simulees = RPM reelles x ratio   <-- repond a la demande
  MODE_RPM_FIXE = 3,   // RPM simulees = consigne fixe : frequence rigoureusement constante
};

/* Reglages par defaut au premier demarrage ; TOUT est modifiable ensuite via le web.
 *   canal 1 : NF-A9-FLX    1600 tr/min x 1,90 = 3040 tr/min simules (NMB 92 mm ~2900)
 *   canal 2 : NF-A6x25-FLX 2700 tr/min x 2,60 = 7020 tr/min simules (NMB 60 mm  7000)  */
static const uint8_t  MODE_DEFAUT[2]      = { MODE_RATIO, MODE_RATIO };
static const float    RATIO_DEFAUT[2]     = { 1.90f, 2.60f };
static const uint16_t RPM_FIXE_DEFAUT[2]  = { 2900,  7000 };
static const uint8_t  HOLD_DEFAUT         = 1;   // anti-alarme : voir rpmSimulees()

/* Bornes de la demi-periode emise (microsecondes).
 * 60 us   -> 8,3 kHz max  (12 500 tours/min equivalents avec PPR_OUT=2)
 * 16000 us-> 31 Hz         (937 tours/min equivalents)
 * Une consigne aberrante est SATURREE, le programme ne peut pas partir dans un
 * regime ingouvernable.                                                      */
static const uint16_t HALF_MIN_US = 60;
static const uint16_t HALF_MAX_US = 16000;
static const uint8_t  BASCULES_MAX_PAR_APPEL = 8;     // garde-fou anti-boucle bloquee (ISR)
static const int32_t  RETARD_RESYNC_US = 120000;      // au-dela : 1 resynchronisation, pas de rafale
static const uint32_t PERTE_ENTREE_US = 1500000;      // pas de front depuis 1,5 s = "sans signal"
static const uint32_t ENTREE_MIN_US = 100;            // <100 us : le polling GPIO peut rater un front

static const char AP_SSID_DEFAUT[] = "DEYE-FAN-CFG";
static const char AP_PASS_DEFAUT[] = "deye12345";

/* ====================================================================================
 *  BROCHES  (D5=GPIO14, D7=GPIO13, D1=GPIO5, D2=GPIO4 : la table du core ESP8266
 *  donne D0=16, D1=5, D2=4, D3=0, D4=2, D5=14, D6=12, D7=13, D8=15)
 * ==================================================================================*/
#define IN1_PIN   D5
#define IN2_PIN   D7
#define OUT1_PIN  D1
#define OUT2_PIN  D2
#define LED_PIN   LED_BUILTIN      // GPIO2, active LOW

#define GPIO14_MASK (1U << 14)
#define GPIO13_MASK (1U << 13)
#define GPIO05_MASK (1U << 5)
#define GPIO04_MASK (1U << 4)

/* Acces direct aux registres GPIO : chemin le plus court et le plus regulier, et les
 * ecritures W1TS/W1TC sont monotomes (un seul bit a la fois). Repli automatique sur
 * digitalWrite() si le core ne fournit pas ces macros (vieux cores 2.x anciens).   */
static inline void ecrireSortie(uint8_t pinArduino, uint32_t mask, uint8_t niveau) {
#if defined(GPIO_OUT_W1TS_ADDRESS)
  if (niveau) GPIO_REG_WRITE(GPIO_OUT_W1TS_ADDRESS, mask);
  else        GPIO_REG_WRITE(GPIO_OUT_W1TC_ADDRESS, mask);
#else
  (void)mask;
  digitalWrite(pinArduino, niveau ? HIGH : LOW);
#endif
}

/* ====================================================================================
 *  ETAT
 * ==================================================================================*/
struct Acquisition {                       // ecrit par l'ISR, lu par loop()
  volatile uint32_t periode;               // us, entre deux fronts descendants
  volatile uint32_t tFront;                // micros() du dernier front descendant
  volatile uint32_t nbFronts;              // diagnostic
  uint32_t rpm;                            // tr/min reels, filtre exponentiel
  uint32_t rpmBrut;
  uint32_t rpmMem;                         // derniere valeur valide (mode "maintien")
  bool     present;                        // vrai si un tach est detecte
  uint8_t  pinArduino;
  uint32_t mask;
};
static Acquisition g_acq[2] = {
  {0, 0, 0, 0, 0, 0, false, IN1_PIN,  GPIO14_MASK},
  {0, 0, 0, 0, 0, 0, false, IN2_PIN,  GPIO13_MASK},
};

struct Emission {                          // consignes : ecrites par loop(), lues par l'ISR
  volatile uint32_t echeance;              // micros() de la prochaine bascule
  volatile uint32_t usCible;               // demi-periode voulue (0 = broche figee au repos)
  volatile uint8_t  niveau;                // etat courant de la broche
  uint8_t  pinArduino;
  uint32_t mask;
};
static Emission g_emis[2] = {
  {0, 0, 0, OUT1_PIN, GPIO05_MASK},
  {0, 0, 0, OUT2_PIN, GPIO04_MASK},
};

struct CfgCanal {
  uint8_t  mode;
  uint8_t  hold;      // 1 = continuer a emettre la derniere valeur connue si le tach d'entree disparait
  float    ratio;
  uint16_t rpmFixe;
};
struct Config {
  uint16_t  magic;
  uint8_t   version;
  uint8_t   _pad;
  CfgCanal  ch[2];
  char      apSsid[33];
  char      apPass[33];
  char      staSsid[33];
  char      staPass[65];
  uint16_t  crc;
};
static Config g_cfg;
static const uint16_t CFG_MAGIC   = 0xDE71;
static const uint8_t  CFG_VERSION = 3;

static WebServer  g_serveur(80);
static DNSServer  g_dns;
static uint8_t    g_simule[2]      = {0, 0};   // 1 = l'onduleur recoit un tach SIMULE
static uint8_t    g_maintient[2]   = {0, 0};   // 1 = emission "maintenue" (entree absente)
static uint32_t   g_pireLoopUs     = 0;
static uint32_t   g_perteCompte[2] = {0, 0};   // resynchronisations (bascules abandonnees)
static uint32_t   g_redemarrageA   = 0;        // millis() de redemarrage demande, 0 = jamais
static volatile uint8_t s_verrouEmetteur = 0;  // anti-reentrance ISR / loop de l'emetteur

/* ====================================================================================
 *  EMETTEUR DU TACH DE SORTIE -- coeur temps reel (declare avant les ISR)
 *  Appele par les deux ISR d'entree (le tach d'entree cadence lui-meme le rattrapage)
 *  et par loop(). Les deux contextes se partagent la meme echeance, relue a chaque
 *  iteration : aucun double basculement n'est possible, et l'anti-reentrance empeche
 *  l'entrelacement. Chaque bascule reavance l'echeance de la duree exacte demandee :
 *  la frequence MOYENNE ne derive jamais, seule la position d'un front peut etre
 *  retardee par l'embouteillage logiciel.
 * ==================================================================================*/
IRAM_ATTR void emetteur() {
  if (s_verrouEmetteur) return;
  s_verrouEmetteur = 1;

  const uint32_t now = micros();
  for (uint8_t i = 0; i < 2; i++) {
    Emission &e = g_emis[i];
    const uint32_t cible = e.usCible;
    if (cible == 0) {                       // emission coupee : sortie au repos
      if (e.niveau) { ecrireSortie(e.pinArduino, e.mask, 0); e.niveau = 0; }
      e.echeance = now;
      continue;
    }
    if (e.echeance == 0) { e.echeance = now + cible; continue; }

    for (uint8_t n = 0; n < BASCULES_MAX_PAR_APPEL; n++) {
      const int32_t retard = (int32_t)(now - e.echeance);   // >0 = echeance depassee
      if (retard < 0) break;                                // pas encore l'heure
      if (retard > RETARD_RESYNC_US) {                      // trou important : repartition propre
        e.echeance = now + cible;
        g_perteCompte[i]++;
        break;
      }
      e.echeance += cible;                                  // avancee a la duree exacte
      e.niveau ^= 1;
      ecrireSortie(e.pinArduino, e.mask, e.niveau);
    }
  }

  s_verrouEmetteur = 0;
}

/* ====================================================================================
 *  ISR D'ACQUISITION (mode FALLING)
 *  Toutes les broches GPIO de l'ESP8266 partagent un seul vecteur d'interruption
 *  materielle ; le noyau Arduino dispatche par broche. Handler volontairement
 *  minimal, place en RAM. La mesure d'intervalle entre deux fronts descendants est
 *  insensible au rapport cyclique : les deux horodatages suivant exactement le meme
 *  chemin, le retard de balayage GPIO du signal d'entree se retranche.
 * ==================================================================================*/
IRAM_ATTR void isrEntree1() {
  const uint32_t t = micros();
  g_acq[0].periode = t - g_acq[0].tFront;    // modulo 2^32 : debordement de micros() inoffensif
  g_acq[0].tFront  = t;
  g_acq[0].nbFronts++;
  emetteur();
}
IRAM_ATTR void isrEntree2() {
  const uint32_t t = micros();
  g_acq[1].periode = t - g_acq[1].tFront;
  g_acq[1].tFront  = t;
  g_acq[1].nbFronts++;
  emetteur();
}

/* ====================================================================================
 *  PERSISTANCE EEPROM
 *  La flash est lente (effacement de secteur : dizaines de ms, et les interruptions
 *  sont masquees pendant l'operation) : l'ecriture n'est declenchee QUE par une action
 *  volontaire de l'utilisateur. Les reglages de ratio/mode sont appliques en DIRECT en
 *  RAM (effet immediat) puis copies en EEPROM. Seule une modification des identifiants
 *  WiFi provoque un redemarrage doux (le reseau est a renouer de toute facon).
 * ==================================================================================*/
static uint16_t crc16(const uint8_t *p, size_t n) {
  uint16_t c = 0xFFFF;
  while (n--) { c ^= *p++; for (uint8_t b = 0; b < 8; b++) c = (c & 1) ? (c >> 1) ^ 0xA001 : c >> 1; }
  return c;
}
static void configDefaut() {
  memset(&g_cfg, 0, sizeof(g_cfg));
  g_cfg.magic   = CFG_MAGIC;
  g_cfg.version = CFG_VERSION;
  for (uint8_t i = 0; i < 2; i++) {
    g_cfg.ch[i].mode    = MODE_DEFAUT[i];
    g_cfg.ch[i].hold    = HOLD_DEFAUT;
    g_cfg.ch[i].ratio   = RATIO_DEFAUT[i];
    g_cfg.ch[i].rpmFixe = RPM_FIXE_DEFAUT[i];
  }
  strncpy(g_cfg.apSsid, AP_SSID_DEFAUT, sizeof(g_cfg.apSsid) - 1);
  strncpy(g_cfg.apPass, AP_PASS_DEFAUT, sizeof(g_cfg.apPass) - 1);
}
static void configCharger() {
  EEPROM.begin(sizeof(Config));
  EEPROM.get(0, g_cfg);
  if (g_cfg.magic != CFG_MAGIC || g_cfg.version != CFG_VERSION ||
      g_cfg.crc != crc16((const uint8_t *)&g_cfg, offsetof(Config, crc))) {
    configDefaut();
  }
  for (uint8_t i = 0; i < 2; i++) {
    if (g_cfg.ch[i].mode > MODE_RPM_FIXE)      g_cfg.ch[i].mode = MODE_DEFAUT[i];
    if (g_cfg.ch[i].ratio < 0.0f || g_cfg.ch[i].ratio > 20.0f) g_cfg.ch[i].ratio = RATIO_DEFAUT[i];
    if (g_cfg.ch[i].rpmFixe < 200 || g_cfg.ch[i].rpmFixe > 12000)
      g_cfg.ch[i].rpmFixe = RPM_FIXE_DEFAUT[i];
  }
  if (!g_cfg.apSsid[0]) strncpy(g_cfg.apSsid, AP_SSID_DEFAUT, sizeof(g_cfg.apSsid) - 1);
}
static void configSauver() {
  g_cfg.crc = crc16((const uint8_t *)&g_cfg, offsetof(Config, crc));
  EEPROM.put(0, g_cfg);
  EEPROM.commit();
}

/* ====================================================================================
 *  CONVERSIONS tr/min <-> frequence de tach
 * ==================================================================================*/
static uint32_t rpmDepuisUs(uint32_t us) {
  if (us < ENTREE_MIN_US || us > 4000000UL) return 0;
  return (uint32_t)((60000000.0f / (float)us) / (float)PPR_IN + 0.5f);
}
static uint32_t demiPeriodePourRpm(uint32_t rpmSim) {
  if (rpmSim == 0) return 0;
  // periode = 60 000 000 us / (rpm x PPR_OUT) ; demi-periode = periode / 2
  uint32_t h = (uint32_t)(60000000ULL / ((uint64_t)rpmSim * PPR_OUT * 2ULL));
  if (h < HALF_MIN_US) h = HALF_MIN_US;
  if (h > HALF_MAX_US) h = HALF_MAX_US;
  return h;
}
/* tr/min a signaler a l'onduleur. En mode RATIO : valeur mesuree x ratio.
 * Option "maintien" (hold) : si le tach d'entree disparait (connecteur ventilateur
 * momentanement non alimente, ventilateur en cours d'arret commande par l'onduleur),
 * on continue d'emettre la derniere valeur connue au lieu d'afficher 0 tr/min :
 * c'est ce qui evite l'alarme "fan error" lors d'une coupure transitoire de
 * l'alimentation du connecteur. A desactiver si on veut au contraire que l'onduleur
 * voie l'arret reel des ventilateurs.                                                     */
static uint32_t rpmSimulees(uint8_t i, uint8_t *maintien) {
  const CfgCanal &c = g_cfg.ch[i];
  if (maintien) *maintien = 0;

  switch (c.mode) {
    case MODE_RATIO: {
      uint32_t base = g_acq[i].rpm;
      if (!g_acq[i].present) {
        if (!c.hold || g_acq[i].rpmMem == 0) return 0;
        base = g_acq[i].rpmMem;
        if (maintien) *maintien = 1;
      }
      if (base == 0) return 0;
      return (uint32_t)((float)base * c.ratio + 0.5f);
    }
    case MODE_RPM_FIXE: {
      if (g_acq[i].present) return c.rpmFixe;
      if (c.hold) { if (maintien) *maintien = 1; return c.rpmFixe; }
      return 0;
    }
    case MODE_RELAI:
      return g_acq[i].rpm;                    // frequence identique a l'entree
    default:
      return 0;
  }
}

/* ====================================================================================
 *  ACQUISITION + CALCUL DES CONSIGNES -- boucle principale uniquement
 *  ( flottants, divisions, filtrages ). Les lectures de mots 32 bits alignes sont
 *  atomiques sur Xtensa : aucune coupe d'interruptions, ce qui figerait l'emetteur.
 * ==================================================================================*/
void acquisitionEtConsignes() {
  const uint32_t now = micros();
  for (uint8_t i = 0; i < 2; i++) {
    Acquisition &a = g_acq[i];
    const uint32_t periode = a.periode;
    const uint32_t tFront  = a.tFront;

    a.present = (tFront != 0) && ((uint32_t)(now - tFront) < PERTE_ENTREE_US);

    if (a.present && periode >= ENTREE_MIN_US) {
      const uint32_t r = rpmDepuisUs(periode);
      if (r > 0) {
        a.rpmBrut = r;
        if (a.rpm == 0) a.rpm = r;
        else a.rpm = (uint32_t)(((uint64_t)a.rpm * 7 + r + 4) / 8);   // lissage exp. 7/8
        a.rpmMem = a.rpm;                                            // memoire "maintien"
      }
    } else if (!a.present) {
      a.rpm = 0;
    }

    uint8_t maint = 0;
    const uint32_t sim = rpmSimulees(i, &maint);
    g_maintient[i] = maint;
    g_emis[i].usCible = demiPeriodePourRpm(sim);
    g_simule[i] = (sim > 0 && g_cfg.ch[i].mode != MODE_RELAI) ? 1 : 0;
  }
}

/* ====================================================================================
 *  LED DE STATUT (D4 / GPIO2, LED embarquee Wemos, active LOW : HIGH = eteinte)
 *    clignote vite  (120 ms) : au moins un canal SIMULE activement des RPM
 *    clignote lent  (800 ms) : tach present mais simulation stoppee (relais / coupe)
 *    eteinte                  : aucun tach detecte -- le systeme ATTEND un signal
 * ==================================================================================*/
void ledStatut() {
  static uint32_t t0 = 0;
  static uint8_t  on = 0;
  const uint32_t now = millis();
  const bool simule = g_simule[0] || g_simule[1];
  const bool signal = g_acq[0].present || g_acq[1].present;

  const uint32_t periode = simule ? 120UL : (signal ? 800UL : 0UL);
  if (periode == 0) {
    digitalWrite(LED_PIN, HIGH);
    on = 0; t0 = now;
    return;
  }
  if (now - t0 >= periode) { t0 = now; on ^= 1; digitalWrite(LED_PIN, on ? LOW : HIGH); }
}

/* ====================================================================================
 *  WiFi : AP + STA SIMULTANES, PARAMETRES PERSISTANTS (EEPROM)
 *  Le point d'acces reste actif en permanence (acces direct a la config, meme sans
 *  reseau : filet de securite + portail captif). La station n'est lancee que si des
 *  identifiants existent en EEPROM ; auto-reconnexion active.
 * ==================================================================================*/
void wifiDemarrer() {
  WiFi.persistent(false);              // la persistance est assuree par NOTRE EEPROM
  WiFi.mode(WIFI_OFF);
  delay(60);
  WiFi.hostname("deye-fan");

  const size_t apLong = strlen(g_cfg.apPass);
  WiFi.softAP(g_cfg.apSsid, apLong >= 8 ? g_cfg.apPass : nullptr);
  delay(150);                               // le DHCP de l'AP a besoin de se mettre en place
  g_dns.start(53, "*", WiFi.softAPIP());    // portail captif : tout nom -> page de reglages

  if (g_cfg.staSsid[0]) {
    WiFi.begin(g_cfg.staSsid, g_cfg.staPass);
    WiFi.setAutoReconnect(true);
  }

  WiFi.mode(WIFI_AP_STA);              // AP + STA : un seul appel mode() (voir tete du fichier)
  WiFi.setSleep(false);                // supprime le modem-sleep DTIM : principal pourvoyeur de jitter

  MDNS.begin("deye-fan");              // http://deye-fan.local/
  MDNS.addService("http", "tcp", 80);
}

/* ====================================================================================
 *  INTERFACE WEB
 * ==================================================================================*/
static void copierChaine(char *dst, const String &src, size_t n) {
  strncpy(dst, src.c_str(), n - 1);
  dst[n - 1] = '\0';
}

static const char TETE_HTML[] PROGMEM =
  "<!DOCTYPE html><html lang=fr><head><meta charset=utf-8>"
  "<meta name=viewport content='width=device-width,initial-scale=1'>"
  "<title>Simulateur tach Deye</title><style>"
  "body{font:14px/1.5 system-ui,sans-serif;background:#12140f;color:#dfe6d9;margin:0;padding:16px;max-width:900px}"
  "h1{font-size:18px;margin:0 0 2px}h2{font-size:14px;margin:20px 0 6px;color:#8fd694}"
  ".sub{color:#8b9387;margin-bottom:12px;font-size:13px}"
  ".grille{display:grid;grid-template-columns:repeat(auto-fit,minmax(190px,1fr));gap:10px}"
  ".c{background:#1b1e18;border:1px solid #2c3128;border-radius:8px;padding:10px}"
  ".v{font-size:27px;font-weight:700}u{font-size:12px;color:#8b9387;text-decoration:none}"
  ".ok{color:#7fd97f}.no{color:#e58a7a}.al{color:#e0c46a}"
  ".pill{display:inline-block;padding:1px 7px;border-radius:9px;font-size:12px;background:#232a21}"
  "table{border-collapse:collapse}td{padding:4px 8px;vertical-align:middle}"
  "input,select{background:#232821;color:#dfe6d9;border:1px solid #3a4137;border-radius:5px;padding:5px}"
  "button{background:#2f6b3a;color:#fff;border:0;border-radius:6px;padding:9px 14px;cursor:pointer}"
  "pre{background:#1b1e18;border-radius:8px;padding:10px;font-size:12px;white-space:pre-wrap;color:#a9b3a4}"
  "small{color:#8b9387}</style></head><body>";

static void pageRacine() {
  const char *modes[4] = {"Coupe", "Relais fidele", "Ratio (reel x ratio)", "RPM fixes"};
  String p;
  p.reserve(5200);
  p += FPSTR(TETE_HTML);
  p += F("<h1>Simulateur tach &mdash; Deye SUN-8K-SG05LP1-EU-AM2-P</h1>"
         "<div class=sub>Canal&nbsp;1 : Noctua NF-A9-FLX (9&nbsp;cm) &mdash; Canal&nbsp;2 : Noctua NF-A6x25-FLX (6&nbsp;cm). "
         "PPR entree ");
  p += String(PPR_IN);
  p += F(" / PPR sortie ");
  p += String(PPR_OUT);
  p += F(".</div>");

  p += F("<h2>RPM mesurees &mdash; RPM renvoyees a l'onduleur</h2><div class=grille>");
  for (uint8_t i = 0; i < 2; i++) {
    const String n = String(i + 1);
    p += F("<div class=c>Canal ");
    p += n;
    p += F("<div><span class=v id=reel");
    p += n;
    p += F(">-</span> <u>tr/min reels</u></div>"
           "<div><span class=v id=sim");
    p += n;
    p += F(">-</span> <u>tr/min simules</u></div>"
           "<div class=pill id=etat");
    p += n;
    p += F(">&nbsp;</div>"
           "<div class=pill id=maint");
    p += n;
    p += F(">&nbsp;</div></div>");
  }
  p += F("</div>");

  p += F("<h2>Reglage des canaux</h2><form method=post action=/reglages><table>"
         "<tr><td></td><td>Mode</td><td>Ratio</td><td>RPM fixes</td><td>Maintien</td></tr>");
  for (uint8_t i = 0; i < 2; i++) {
    const CfgCanal &c = g_cfg.ch[i];
    const String n = String(i + 1);
    p += F("<tr><td>Canal ");
    p += n;
    p += F("</td><td><select name=m");
    p += n;
    p += F(">");
    for (uint8_t m = 0; m <= MODE_RPM_FIXE; m++) {
      p += F("<option value=");
      p += String(m);
      p += (m == c.mode) ? F(" selected>") : F(">");
      p += String(modes[m]);
      p += F("</option>");
    }
    p += F("</select></td><td><input size=6 name=r");
    p += n;
    p += F(" value='");
    p += String(c.ratio, 2);
    p += F("'></td><td><input size=6 name=f");
    p += n;
    p += F(" value='");
    p += String(c.rpmFixe);
    p += F("'></td><td><input type=checkbox name=h");
    p += n;
    p += (c.hold ? F(" checked>") : F(">"));
    p += F("</td></tr>");
  }
  p += F("</table><p><button>Enregistrer</button><br>"
         "<small>Effet IMMEDIAT : les valeurs saisies sont utilisees en direct, sans recompiler et sans "
         "toucher au cablage.<br>"
         "Mode Ratio : tr/min simules = tr/min reels x ratio. Cible = RPM des ventilateurs d'origine / "
         "RPM des Noctua : 2900/1600&nbsp;&asymp;&nbsp;1,81 pour le 9&nbsp;cm, 7000/2700&nbsp;&asymp;&nbsp;2,59 "
         "pour le 6&nbsp;cm (valeurs indicatives : l'onduleur ne fait presque jamais tourner les "
         "ventilateurs a fond, c'est le RATIO qui compte, pas la valeur absolue).<br>"
         "Mode RPM fixes : frequence emisee rigoureusement constante -- le signal le plus regulier qui "
         "soit, si l'onduleur se contente d'un tach present et plausible.<br>"
         "Mode Relais fidele : le tach de sortie reproduit celui d'entree (verification du cablage et des "
         "PPR).<br>Maintien : continue d'emettre la derniere valeur connue quand le tach d'entree "
         "disparait (connecteur momentanement non alimente) pour eviter une alarme.</small></p></form>");

  p += F("<h2>WiFi</h2><form method=post action=/wifi><table>"
         "<tr><td>SSID du reseau (station)</td><td><input name=ssid size=18 value='");
  p += String(g_cfg.staSsid);
  p += F("'></td></tr><tr><td>Cle du reseau</td><td><input name=pass size=18 value='");
  p += String(g_cfg.staPass);
  p += F("'></td></tr><tr><td>Nom du point d'acces</td><td><input name=apssid size=18 value='");
  p += String(g_cfg.apSsid);
  p += F("'></td></tr><tr><td>Cle du point d'acces</td><td><input name=appass size=18 value='");
  p += String(g_cfg.apPass);
  p += F("'></td></tr></table><p><button>Enregistrer WiFi</button><br>"
         "<small>AP et STA fonctionnent EN MEME TEMPS : le point d'acces reste actif, la connexion au "
         "reseau domestique egalement des qu'elle est etablie. Parametres conserves en EEPROM, donc "
         "retrouves apres coupure de courant. Enregistrer le WiFi redemarre le module (~2 s ; le tach "
         "simule repart immediatement apres).</small></p></form>");

  p += F("<h2>Diagnostic</h2><pre id=diag>chargement&hellip;</pre>"
         "<form method=post action=/defauts onsubmit=\"return confirm('Revenir aux reglages d usine ?')\">"
         "<button>Reglages d'usine</button></form>");

  p += F("<script>async function maj(){try{const q=await fetch('/api/etat',{cache:'no-store'});"
         "const j=await q.json();for(let i=1;i<=2;i++){"
         "document.getElementById('reel'+i).textContent=j.reel[i-1];"
         "document.getElementById('sim'+i).textContent=j.sim[i-1];"
         "const e=document.getElementById('etat'+i);"
         "e.innerHTML='signal tach '+(j.sig[i-1]?'<span class=ok>OK</span>':'<span class=no>absent</span>');"
         "const a=document.getElementById('maint'+i);"
         "a.innerHTML='simulation '+(j.act[i-1]?(j.mnt[i-1]?'<span class=al>MAINTIEN</span>':'<span class=ok>ACTIVE</span>'):'<span class=no>off</span>');}"
         "document.getElementById('diag').textContent="
         "'frequence emisee : '+j.hz[0].toFixed(1)+' Hz / '+j.hz[1].toFixed(1)+' Hz\\n'"
         "+'uptime : '+(j.up/1000)+' s\\n'"
         "+'pire duree de la boucle principale : '+j.loop+' us\\n'"
         "+'resynchronisations (bascules rattrapees) : '+j.resync[0]+' / '+j.resync[1]+'\\n'"
         "+'fronts d entree comptes : '+j.fronts[0]+' / '+j.fronts[1]+'\\n'"
         "+'ip point d acces : '+j.apa+'  |  ip reseau : '+j.sta+(j.wifi?' (connectee)':' (hors ligne)')+'\\n'"
         "+'RSSI : '+j.rssi+' dBm';}catch(e){}}"
         "maj();setInterval(maj,1000);</script></body></html>");

  g_serveur.send(200, "text/html; charset=utf-8", p);
}

static void apiEtat() {
  const String ipAP  = WiFi.softAPIP().toString();
  const String ipSTA = WiFi.localIP().toString();
  const uint32_t h1 = g_emis[0].usCible, h2 = g_emis[1].usCible;
  const uint32_t s1 = rpmSimulees(0, nullptr), s2 = rpmSimulees(1, nullptr);
  char buf[620];
  snprintf(buf, sizeof(buf),
    "{\"reel\":[%lu,%lu],\"sim\":[%lu,%lu],\"act\":[%u,%u],\"mnt\":[%u,%u],\"sig\":[%u,%u],"
    "\"hz\":[%.1f,%.1f],\"up\":%lu,\"loop\":%lu,"
    "\"resync\":[%lu,%lu],\"fronts\":[%lu,%lu],"
    "\"apa\":\"%s\",\"sta\":\"%s\",\"wifi\":%d,\"rssi\":%d,"
    "\"mode\":[%u,%u],\"ratio\":[%.2f,%.2f],\"fixe\":[%u,%u],\"hold\":[%u,%u],"
    "\"pprIn\":%u,\"pprOut\":%u}",
    (unsigned long)g_acq[0].rpm, (unsigned long)g_acq[1].rpm,
    (unsigned long)s1, (unsigned long)s2,
    (unsigned)g_simule[0], (unsigned)g_simule[1],
    (unsigned)g_maintient[0], (unsigned)g_maintient[1],
    (unsigned)(g_acq[0].present ? 1 : 0), (unsigned)(g_acq[1].present ? 1 : 0),
    h1 ? 500000.0f / (float)h1 : 0.0f,
    h2 ? 500000.0f / (float)h2 : 0.0f,
    (unsigned long)millis(), (unsigned long)g_pireLoopUs,
    (unsigned long)g_perteCompte[0], (unsigned long)g_perteCompte[1],
    (unsigned long)g_acq[0].nbFronts, (unsigned long)g_acq[1].nbFronts,
    ipAP.c_str(), ipSTA.c_str(),
    (WiFi.status() == WL_CONNECTED) ? 1 : 0, WiFi.RSSI(),
    (unsigned)g_cfg.ch[0].mode, (unsigned)g_cfg.ch[1].mode,
    g_cfg.ch[0].ratio, g_cfg.ch[1].ratio,
    (unsigned)g_cfg.ch[0].rpmFixe, (unsigned)g_cfg.ch[1].rpmFixe,
    (unsigned)g_cfg.ch[0].hold, (unsigned)g_cfg.ch[1].hold,
    (unsigned)PPR_IN, (unsigned)PPR_OUT);
  g_serveur.send(200, "application/json", buf);
}

static void actionReglages() {
  for (uint8_t i = 0; i < 2; i++) {
    const String k = String(i + 1);
    if (g_serveur.hasArg("m" + k)) {
      const int m = g_serveur.arg("m" + k).toInt();
      if (m >= MODE_HORS && m <= MODE_RPM_FIXE) g_cfg.ch[i].mode = (uint8_t)m;
    }
    if (g_serveur.hasArg("r" + k)) {
      float r = g_serveur.arg("r" + k).toFloat();
      if (r < 0.0f) r = 0.0f;
      if (r > 20.0f) r = 20.0f;
      g_cfg.ch[i].ratio = r;
    }
    if (g_serveur.hasArg("f" + k)) {
      int f = g_serveur.arg("f" + k).toInt();
      if (f < 200) f = 200;
      if (f > 12000) f = 12000;
      g_cfg.ch[i].rpmFixe = (uint16_t)f;
    }
    g_cfg.ch[i].hold = g_serveur.hasArg("h" + k) ? 1 : 0;
  }
  configSauver();     // effet immediat (deja applique en RAM), puis sauvegarde : pas de reset
  g_serveur.send_P(200, "text/html; charset=utf-8", "<meta http-equiv=refresh content='0;url=/'>");
}

static void actionWifi() {
  if (g_serveur.hasArg("ssid")) copierChaine(g_cfg.staSsid, g_serveur.arg("ssid"), sizeof(g_cfg.staSsid));
  if (g_serveur.hasArg("pass")) copierChaine(g_cfg.staPass, g_serveur.arg("pass"), sizeof(g_cfg.staPass));
  if (g_serveur.hasArg("apssid") && g_serveur.arg("apssid").length())
    copierChaine(g_cfg.apSsid, g_serveur.arg("apssid"), sizeof(g_cfg.apSsid));
  if (g_serveur.hasArg("appass")) {
    copierChaine(g_cfg.apPass, g_serveur.arg("appass"), sizeof(g_cfg.apPass));
    if (g_cfg.apPass[0] && strlen(g_cfg.apPass) < 8) strcpy(g_cfg.apPass, AP_PASS_DEFAUT);
  }
  configSauver();
  g_redemarrageA = millis() + 2000;    // redemarrage doux apres envoi de la reponse HTTP
  g_serveur.send_P(200, "text/html; charset=utf-8",
    "<meta http-equiv=refresh content='2;url=/'>WiFi enregistre, redemarrage du module...");
}

static void actionDefauts() {
  configDefaut();
  configSauver();
  g_redemarrageA = millis() + 2000;
  g_serveur.send_P(200, "text/html; charset=utf-8",
    "<meta http-equiv=refresh content='2;url=/'>Reglages d'usine restaures, redemarrage...");
}

/* ====================================================================================
 *  SETUP / LOOP
 * ==================================================================================*/
void setup() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH);                       // LED eteinte (logique active LOW)
  pinMode(OUT1_PIN, OUTPUT); digitalWrite(OUT1_PIN, LOW);
  pinMode(OUT2_PIN, OUTPUT); digitalWrite(OUT2_PIN, LOW);
  // Entrees : pull-up interne NON utilisee (desactivee par INPUT simple) ; la pull-up
  // 4k7 vers 3V3 du schema fait foi, niveau franc et immunite au bruit du DC-DC.
  pinMode(IN1_PIN, INPUT);
  pinMode(IN2_PIN, INPUT);

  configCharger();

  Serial.begin(115200);
  delay(150);
  Serial.println();
  Serial.println(F("=== Simulateur tach Deye / ESP8266 (deye_fan.ino) ==="));
  Serial.print(F("motif de reset : ")); Serial.println(ESP.getResetReason());
  Serial.print(F("core ESP8266  : ")); Serial.println(ESP.getCoreVersion());
  for (uint8_t i = 0; i < 2; i++) {
    Serial.print(F("canal ")); Serial.print(i + 1);
    Serial.print(F(" : mode="));      Serial.print(g_cfg.ch[i].mode);
    Serial.print(F(" ratio="));      Serial.print(g_cfg.ch[i].ratio, 2);
    Serial.print(F(" rpmFixe="));    Serial.print(g_cfg.ch[i].rpmFixe);
    Serial.print(F(" hold="));       Serial.println(g_cfg.ch[i].hold);
  }

  attachInterrupt(digitalPinToInterrupt(IN1_PIN), isrEntree1, FALLING);
  attachInterrupt(digitalPinToInterrupt(IN2_PIN), isrEntree2, FALLING);

  wifiDemarrer();
  Serial.print(F("AP  : ")); Serial.print(g_cfg.apSsid);
  Serial.print(F(" -> "));    Serial.println(WiFi.softAPIP());
  Serial.print(F("STA : "));  Serial.print(g_cfg.staSsid);
  Serial.print(F(" -> "));    Serial.println(WiFi.localIP());
  Serial.println(F("Interface : http://deye-fan.local   ou   http://<ip du module>/"));

  g_serveur.on("/",         HTTP_GET,  pageRacine);
  g_serveur.on("/api/etat", HTTP_GET,  apiEtat);
  g_serveur.on("/reglages", HTTP_POST, actionReglages);
  g_serveur.on("/wifi",     HTTP_POST, actionWifi);
  g_serveur.on("/defauts",  HTTP_POST, actionDefauts);
  g_serveur.onNotFound([]() {           // portail captif : toute URL renvoie la page de reglages
    g_serveur.send_P(200, "text/html; charset=utf-8",
      "<meta http-equiv=refresh content='0;url=http://192.168.4.1/'>");
  });
  g_serveur.begin();
}

void loop() {
  const uint32_t t0 = micros();

  emetteur();                 // 1) temps reel : bascules des broches tach de sortie
  acquisitionEtConsignes();   // 2) tr/min mesures + nouvelles consignes de frequence
  ledStatut();                // 3) temoin visuel : simulation active / attente de signal

  g_serveur.handleClient();   // 4) interface web -- jamais sur le chemin du signal
  g_dns.processNextRequest(); // 5) portail captif du point d'acces

  if (g_redemarrageA && millis() >= g_redemarrageA) ESP.restart();

  const uint32_t d = micros() - t0;
  if (d > g_pireLoopUs) g_pireLoopUs = d;   // indicateur d'embouteillage logiciel
}

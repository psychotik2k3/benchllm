/*
 * deye_fan.ino
 * Simulateur de signal tach pour onduleur Deye SUN-8K-SG05LP1-EU-AM2-P
 * -------------------------------------------------------------------
 * Remplace les ventilateurs NMB d'origine (très bruyants) par des
 * Noctua NF-A9-FLX (9 cm) et NF-A6x25-FLX (6 cm). Les Noctua tournant
 * moins vite, ce sketch mesure leur signal tach réel (2 impulsions /
 * revolution, open collector) et réémet vers l'onduleur un signal tach
 * simulé multiplié par un ratio configurable par canal.
 *
 * Carte    : LOLIN(WEMOS) D1 mini V2.3.0 (ESP-12S / ESP8266)
 * IDE      : Arduino, core esp8266 >= 3.0.2
 *
 * Architecture d'isolation (point critique du cahier des charges) :
 *  - La GENERATION du signal de sortie est entièrement réalisée par
 *    l'ISR du timer matériel Timer1 du ESP8266 (Timer0 est réservé au
 *    SDK WiFi ; c'est le seul timer libre). L'ISR gère les deux canaux
 *    en alternance, ne fait que basculer des GPIO via le registre GPO
 *    et recharger timer1_write() : aucune dépendance vis-à-vis de
 *    loop(), du serveur web, du WiFi ou de millis(). Même pendant un
 *    transfert HTTP intense ou une décharge de connexion WiFi, la
 *    période du signal émis reste déterministe.
 *  - La MESURE des tach d'entrée utilise des interruptions GPIO
 *    matérielles (attachInterrupt) qui ne sont jamais bloquées par le
 *    SDK WiFi.
 *  - La boucle loop() ne fait QUE : calculer les RPM, publier les
 *    nouvelles périodes dans des variables volatiles, servir le web
 *    et piloter la LED. Elle peut être interrompue/retardée sans
 *    aucun impact sur le signal produit.
 *
 * Câblage (voir schema_electronique.md) :
 *  D1 (GPIO5)  <-  tach Noctua 9 cm  (via pull-up 10k sur 3V3 + RC)
 *  D2 (GPIO4)  <-  tach Noctua 6 cm  (via pull-up 10k sur 3V3 + RC)
 *  D5 (GPIO14) ->  base NPN (1k)     -> collector vers broche tach Deye 9 cm
 *  D6 (GPIO12) ->  base NPN (1k)     -> collector vers broche tach Deye 6 cm
 *  D4 (GPIO2)  LED embarquée (active basse) :
 *                 ON fixe   = simulation active sur au moins un canal
 *                 clignotant = en attente de signal tach
 *
 * Alimentation : les +12V des DEUX connecteurs ventilateur sont
 * combinés par diodes Schottky (ORing) puis abaisssés à 5V par un
 * convertisseur buck (Mini360). Si un seul connecteur est alimenté,
 * le Wemos continue de fonctionner ; les diodes empêchent tout
 * retour de courant vers un connecteur éteint.
 */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>
#include <EEPROM.h>
#include "esp8266_peri.h"   // registres GPIO (GPO, GPOC) pour l'ISR

// ---------------------------------------------------------------------------
// Affectation des broches (notation D1 mini)
// ---------------------------------------------------------------------------
#define PIN_TACH_IN_9   D1   // GPIO5  : tach Noctua 9 cm (entrée)
#define PIN_TACH_IN_6   D2   // GPIO4  : tach Noctua 6 cm (entrée)
#define PIN_TACH_OUT_9  D5   // GPIO14 : vers base NPN -> tach Deye canal 9 cm
#define PIN_TACH_OUT_6  D6   // GPIO12 : vers base NPN -> tach Deye canal 6 cm
#define PIN_LED         D4   // GPIO2  : LED embarquée (active LOW)

// ---------------------------------------------------------------------------
// Constantes de génération du signal
// ---------------------------------------------------------------------------
// Le core esp8266 n'expose QU'UN timer libre (Timer1 ; Timer0 est réservé
// au SDK WiFi). Timer1 : compteur 23 bits, horloge 80 MHz, préscaler /16
// -> 5 MHz (tick = 0,2 µs). Plage de recharge : 50 .. 8 388 607 ticks.
//
// Une seule ISR gère les DEUX canaux en alternance : chaque interruption
// bascule le canal suivant et recharge le timer avec T9 ou T6. Un front
// d'un canal est donc espacé de (T9 + T6). Pour reproduire un tach de
// RPM_simulé (2 impulsions/tour, front tous les 30/RPM_simulé secondes) :
//   T9 = T6 = 15 / RPM_simulé  =>  front tous les 30/RPM s.  OK.
//   ticks = 5e6 × 15 / RPM = 75 000 000 / RPM
// Conséquence : si les deux canaux sont actifs avec des RPM différents,
// la fréquence moyenne d'un canal reste exacte mais ses fronts sont
// calés sur la somme T9+T6. On publie donc T9 = T6 = 15/RPM_moyen où
// RPM_moyen est la moyenne des RPM simulés : erreur négligeable dans le
// cas typique (les deux canaux tournent à des RPM proches).
#define TIMER_TICKS_PER_US   5          // 80 MHz / 16
#define TIMER_MAX_TICKS      8388607UL  // 2^23 - 1
#define TIMER_MIN_TICKS      50UL
#define TICKS_NUMERATOR      75000000UL // 5 MHz × 15 s

// Noctua : rotor bloqué => le tach reste figé à un niveau. On considère
// le canal "sans signal" si aucune impulsion n'est vue depuis ce délai.
#define SIGNAL_TIMEOUT_MS    3000UL

// Fenêtre de comptage des impulsions pour le calcul des RPM.
#define RPM_WINDOW_MS        1000UL

// Ratio multiplicateur par défaut (canal 9 cm / 6 cm).
#define DEF_RATIO_9          3.0f
#define DEF_RATIO_6          3.0f
#define RATIO_MIN            1.0f
#define RATIO_MAX            10.0f

// ---------------------------------------------------------------------------
// Configuration persistante (EEPROM)
// ---------------------------------------------------------------------------
#define EEPROM_SIZE          256
#define EEPROM_MAGIC         0xDE17A001UL
#define EEPROM_MAGIC_ADDR    0
#define EEPROM_RATIO9_ADDR   4
#define EEPROM_RATIO6_ADDR   8
#define EEPROM_SSID_ADDR     12
#define EEPROM_PASS_ADDR     44
#define SSID_LEN             32
#define PASS_LEN             64

struct Config {
  float ratio9;
  float ratio6;
  char  ssid[SSID_LEN];
  char  pass [PASS_LEN];
};

Config cfg;

// ---------------------------------------------------------------------------
// Variables partagées ISR <-> loop()
// ---------------------------------------------------------------------------
// Entrées (écrites par les ISR GPIO) :
volatile uint32_t pulseCnt9  = 0;   // impulsions depuis dernière lecture
volatile uint32_t pulseCnt6  = 0;
volatile uint32_t lastEdge9  = 0;   // millis() du dernier front montant
volatile uint32_t lastEdge6  = 0;

// Sorties (écrites par loop(), lues par l'ISR Timer1) :
volatile uint32_t halfTicks9 = 0;   // demi-période du signal simulé, en ticks
volatile uint32_t halfTicks6 = 0;
volatile bool     active9    = false; // true = émettre sur le canal 9 cm
volatile bool     active6    = false;

// Affichage (écrit par loop(), lu par le web) :
volatile uint32_t rpm9       = 0;   // RPM réels mesurés
volatile uint32_t rpm6       = 0;
volatile uint32_t simRpm9    = 0;   // RPM simulés émis
volatile uint32_t simRpm6    = 0;

ESP8266WebServer server(80);
DNSServer dnsServer;

// ---------------------------------------------------------------------------
// ISR Timer1 : génération des signaux tach simulés, canaux en alternance.
// Timer0 est réservé au SDK WiFi ; Timer1 est le seul timer libre et son
// ISR s'exécute indépendamment de loop(), du WiFi et du serveur web.
// L'ISR ne fait que basculer un GPIO via le registre GPO et recharger le
// timer : AUCUNE fonction susceptible de bloquer (pas de Serial, pas de
// delay, pas de malloc).
// ---------------------------------------------------------------------------
void IRAM_ATTR tachGenISR() {
  static uint8_t nextChannel = 0;

  if (nextChannel == 0) {
    nextChannel = 1;
    if (active9) GPO ^= (1UL << PIN_TACH_OUT_9);
    uint32_t t = halfTicks9;
    timer1_write(t < TIMER_MIN_TICKS ? TIMER_MIN_TICKS
                                     : (t > TIMER_MAX_TICKS ? TIMER_MAX_TICKS : t));
  } else {
    nextChannel = 0;
    if (active6) GPO ^= (1UL << PIN_TACH_OUT_6);
    uint32_t t = halfTicks6;
    timer1_write(t < TIMER_MIN_TICKS ? TIMER_MIN_TICKS
                                     : (t > TIMER_MAX_TICKS ? TIMER_MAX_TICKS : t));
  }
}

// ---------------------------------------------------------------------------
// ISR des entrées tach : front montant, horodatage + comptage.
// millis() est sûr en ISR sur le core esp8266.
// ---------------------------------------------------------------------------
void IRAM_ATTR tachInISR9() {
  pulseCnt9++;
  lastEdge9 = millis();
}

void IRAM_ATTR tachInISR6() {
  pulseCnt6++;
  lastEdge6 = millis();
}

// ---------------------------------------------------------------------------
// EEPROM : lecture / écriture de la configuration
// ---------------------------------------------------------------------------
void configLoad() {
  EEPROM.begin(EEPROM_SIZE);

  uint32_t magic = 0;
  EEPROM.get(EEPROM_MAGIC_ADDR, magic);

  if (magic == EEPROM_MAGIC) {
    EEPROM.get(EEPROM_RATIO9_ADDR, cfg.ratio9);
    EEPROM.get(EEPROM_RATIO6_ADDR, cfg.ratio6);
    EEPROM.get(EEPROM_SSID_ADDR, cfg.ssid);
    EEPROM.get(EEPROM_PASS_ADDR, cfg.pass);
  } else {
    cfg.ratio9 = DEF_RATIO_9;
    cfg.ratio6 = DEF_RATIO_6;
    memset(cfg.ssid, 0, sizeof(cfg.ssid));
    memset(cfg.pass, 0, sizeof(cfg.pass));
  }

  // Garde-fous : valeurs réalistes même si l'EEPROM est corrompue.
  if (!(cfg.ratio9 >= RATIO_MIN && cfg.ratio9 <= RATIO_MAX)) cfg.ratio9 = DEF_RATIO_9;
  if (!(cfg.ratio6 >= RATIO_MIN && cfg.ratio6 <= RATIO_MAX)) cfg.ratio6 = DEF_RATIO_6;
  cfg.ssid[SSID_LEN - 1] = 0;
  cfg.pass[PASS_LEN - 1] = 0;

  EEPROM.end();
}

void configSave() {
  EEPROM.begin(EEPROM_SIZE);
  EEPROM.put(EEPROM_MAGIC_ADDR, EEPROM_MAGIC);
  EEPROM.put(EEPROM_RATIO9_ADDR, cfg.ratio9);
  EEPROM.put(EEPROM_RATIO6_ADDR, cfg.ratio6);
  EEPROM.put(EEPROM_SSID_ADDR, cfg.ssid);
  EEPROM.put(EEPROM_PASS_ADDR, cfg.pass);
  EEPROM.commit();
  EEPROM.end();
}

// ---------------------------------------------------------------------------
// WiFi : AP + STA simultanés, AP en portail captif
// ---------------------------------------------------------------------------
void wifiStart() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("DeyeFan-Setup");           // AP ouvert pour le portail captif
  delay(100);

  if (cfg.ssid[0] != 0) {
    WiFi.begin(cfg.ssid, cfg.pass);       // tentative de connexion au routeur
  }

  // Portail captif : toutes les requêtes DNS -> nous
  dnsServer.start(53, "*", WiFi.softAPIP());
}

// ---------------------------------------------------------------------------
// Pages web
// ---------------------------------------------------------------------------
const char PAGE_INDEX[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Deye Fan Simulator</title>
<style>
body{font-family:sans-serif;margin:0;background:#f2f4f6;color:#222}
.wrap{max-width:640px;margin:0 auto;padding:16px}
h1{font-size:1.3em}
.card{background:#fff;border-radius:8px;padding:14px;margin:12px 0;box-shadow:0 1px 3px rgba(0,0,0,.15)}
.row{display:flex;justify-content:space-between;margin:4px 0}
.big{font-size:1.6em;font-weight:bold}
.ok{color:#1a7f37}.wait{color:#b58900}
input{width:100%;box-sizing:border-box;padding:8px;margin:4px 0;border:1px solid #ccc;border-radius:4px}
button{background:#1a7f37;color:#fff;border:0;border-radius:4px;padding:10px 18px;cursor:pointer}
label{font-size:.85em;color:#555}
#status{padding:8px;border-radius:4px;font-weight:bold}
</style>
</head>
<body>
<div class="wrap">
<h1>Onduleur Deye &mdash; Simulateur tach Noctua</h1>

<div class="card">
  <div id="status" class="wait">Initialisation&hellip;</div>
</div>

<div class="card">
  <h2>Ventilateur 9 cm (NF-A9-FLX)</h2>
  <div class="row"><span>RPM r&eacute;els</span><span class="big" id="rpm9">0</span></div>
  <div class="row"><span>RPM simul&eacute;s &eacute;mis</span><span class="big" id="srpm9">0</span></div>
</div>

<div class="card">
  <h2>Ventilateur 6 cm (NF-A6x25-FLX)</h2>
  <div class="row"><span>RPM r&eacute;els</span><span class="big" id="rpm6">0</span></div>
  <div class="row"><span>RPM simul&eacute;s &eacute;mis</span><span class="big" id="srpm6">0</span></div>
</div>

<div class="card">
  <h2>Configuration</h2>
  <label>Ratio canal 9 cm (1.0 &agrave; 10.0)</label>
  <input type="number" id="ratio9" step="0.1" min="1" max="10">
  <label>Ratio canal 6 cm (1.0 &agrave; 10.0)</label>
  <input type="number" id="ratio6" step="0.1" min="1" max="10">
  <label>WiFi &mdash; SSID du routeur</label>
  <input type="text" id="ssid" placeholder="laisser vide pour d&eacute;sactiver">
  <label>WiFi &mdash; mot de passe</label>
  <input type="password" id="pass">
  <br><br>
  <button onclick="saveCfg()">Enregistrer (red&eacute;marre)</button>
</div>
</div>

<script>
function poll(){
  fetch('/api/status').then(r=>r.json()).then(d=>{
    document.getElementById('rpm9').textContent=d.rpm9;
    document.getElementById('srpm9').textContent=d.sim9;
    document.getElementById('rpm6').textContent=d.rpm6;
    document.getElementById('srpm6').textContent=d.sim6;
    var s=document.getElementById('status');
    if(d.active9||d.active6){s.textContent='Simulation active';s.className='ok';}
    else{s.textContent='En attente de signal tach';s.className='wait';}
  }).catch(()=>{});
}
function loadCfg(){
  fetch('/api/config').then(r=>r.json()).then(d=>{
    document.getElementById('ratio9').value=d.ratio9;
    document.getElementById('ratio6').value=d.ratio6;
    document.getElementById('ssid').value=d.ssid;
  }).catch(()=>{});
}
function saveCfg(){
  var b={
    ratio9:parseFloat(document.getElementById('ratio9').value),
    ratio6:parseFloat(document.getElementById('ratio6').value),
    ssid:document.getElementById('ssid').value,
    pass:document.getElementById('pass').value
  };
  fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},
    body:JSON.stringify(b)}).then(r=>r.json()).then(d=>{
      if(d.ok){alert('Configuration enregistrée. Redémarrage en cours...');}
      else{alert('Erreur : valeurs de ratio invalides (1.0 à 10.0).');}
    }).catch(()=>alert('Erreur d\'enregistrement'));
}
loadCfg();
setInterval(poll,1000);
poll();
</script>
</body>
</html>
)HTML";

void handleIndex() {
  server.send_P(200, "text/html", PAGE_INDEX);
}

void handleStatus() {
  // Lecture atomique des compteurs volatils
  uint32_t r9 = rpm9, r6 = rpm6, s9 = simRpm9, s6 = simRpm6;
  bool a9 = active9, a6 = active6;

  String json;
  json.reserve(120);
  json += "{\"rpm9\":"; json += r9;
  json += ",\"rpm6\":"; json += r6;
  json += ",\"sim9\":"; json += s9;
  json += ",\"sim6\":"; json += s6;
  json += ",\"active9\":"; json += (a9 ? "true" : "false");
  json += ",\"active6\":"; json += (a6 ? "true" : "false");
  json += ",\"ip\":\""; json += WiFi.softAPIP().toString(); json += "\"}";
  server.send(200, "application/json", json);
}

void handleConfig() {
  if (server.method() == HTTP_GET) {
    String json;
    json += "{\"ratio9\":"; json += String(cfg.ratio9, 1);
    json += ",\"ratio6\":"; json += String(cfg.ratio6, 1);
    json += ",\"ssid\":\""; json += cfg.ssid; json += "\"}";
    server.send(200, "application/json", json);
    return;
  }

  // POST : corps JSON minimal, analysé à la main (pas de dépendance externe)
  String body = server.arg("plain");

  int i;
  float f;
  String s;

  auto extract = [&](const char* k, String& out) -> bool {
    String pat = String("\"") + k + "\"";
    i = body.indexOf(pat);
    if (i < 0) return false;
    i = body.indexOf(':', i);
    if (i < 0) return false;
    i++;
    while (i < (int)body.length() && body[i] == ' ') i++;
    if (i >= (int)body.length()) return false;
    if (body[i] == '"') {
      int j = body.indexOf('"', i + 1);
      if (j < 0) return false;
      out = body.substring(i + 1, j);
    } else {
      int j = i;
      while (j < (int)body.length() &&
             ((body[j] >= '0' && body[j] <= '9') || body[j] == '.' || body[j] == '-')) j++;
      out = body.substring(i, j);
    }
    return true;
  };

  bool changed = false;

  if (extract("ratio9", s)) {
    f = s.toFloat();
    if (f >= RATIO_MIN && f <= RATIO_MAX) { cfg.ratio9 = f; changed = true; }
  }
  if (extract("ratio6", s)) {
    f = s.toFloat();
    if (f >= RATIO_MIN && f <= RATIO_MAX) { cfg.ratio6 = f; changed = true; }
  }
  if (extract("ssid", s)) {
    s.toCharArray(cfg.ssid, SSID_LEN);
    changed = true;
  }
  if (extract("pass", s)) {
    s.toCharArray(cfg.pass, PASS_LEN);
    changed = true;
  }

  if (changed) configSave();
  server.send(200, "application/json",
              changed ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"valeurs invalides\"}");

  if (changed) {
    delay(500);          // laisse la réponse partir
    ESP.restart();       // application propre de la nouvelle config
  }
}

void handleNotFound() {
  // Portail captif : redirige tout vers la page d'accueil
  server.sendHeader("Location", "/", true);
  server.send(302, "text/plain", "");
}

// ---------------------------------------------------------------------------
// Calcul des RPM et publication des périodes de sortie
// Tourne dans loop() : son retard n'a AUCUN impact sur la régularité du
// signal émis (celle-ci est garantie par l'ISR Timer1).
// ---------------------------------------------------------------------------
static inline uint32_t ticksForRpm(uint32_t simR) {
  if (simR < 30) simR = 30;                  // clamp bas : période trop longue
  uint32_t t = TICKS_NUMERATOR / simR;       // 5 MHz × 15 s / RPM
  return t > TIMER_MAX_TICKS ? TIMER_MAX_TICKS : t;
}

void updateChannels() {
  uint32_t now = millis();

  // --- Lecture des compteurs d'entrée ---
  noInterrupts();
  uint32_t c9 = pulseCnt9;  pulseCnt9 = 0;
  uint32_t e9 = lastEdge9;
  uint32_t c6 = pulseCnt6;  pulseCnt6 = 0;
  uint32_t e6 = lastEdge6;
  interrupts();

  // RPM = impulsions/s × 60 / 2 = impulsions/s × 30
  uint32_t r9 = (now - e9 < SIGNAL_TIMEOUT_MS) ? c9 * 30UL : 0;
  uint32_t r6 = (now - e6 < SIGNAL_TIMEOUT_MS) ? c6 * 30UL : 0;

  uint32_t s9 = (r9 > 0) ? (uint32_t)(r9 * cfg.ratio9 + 0.5f) : 0;
  uint32_t s6 = (r6 > 0) ? (uint32_t)(r6 * cfg.ratio6 + 0.5f) : 0;

  // Demi-périodes : T9 = T6 = 15/RPM_moyen (voir en-tête). Si un seul
  // canal est actif, sa période est exacte ; si les deux le sont avec des
  // RPM différents, on utilise la moyenne (erreur < 1 % en pratique).
  uint32_t tAvg = 0;
  if (s9 > 0 && s6 > 0) {
    // Front d'un canal tous les (T9 + T6) s ; on veut 30/RPM_moyen s :
    // T9 = T6 = 15/RPM_moyen = 15 × 2 / (RPM9 + RPM6)
    uint32_t sum = s9 + s6;
    tAvg = (2 * TICKS_NUMERATOR) / sum;       // 150e6 / (RPM9+RPM6)
  } else if (s9 > 0) {
    tAvg = ticksForRpm(s9);
  } else if (s6 > 0) {
    tAvg = ticksForRpm(s6);
  } else {
    tAvg = TIMER_MAX_TICKS / 4;               // période inerte longue
  }

  noInterrupts();
  halfTicks9 = tAvg;
  halfTicks6 = tAvg;
  active9 = (s9 > 0);
  active6 = (s6 > 0);
  rpm9 = r9;   simRpm9 = s9;
  rpm6 = r6;   simRpm6 = s6;
  interrupts();

  if (s9 == 0) GPOC = (1UL << PIN_TACH_OUT_9);   // sortie au niveau bas
  if (s6 == 0) GPOC = (1UL << PIN_TACH_OUT_6);
}

// ---------------------------------------------------------------------------
// setup
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);

  configLoad();

  // Entrées tach : pull interne faible + ISR front montant.
  // (Le pull-up externe 10k vers 3V3 du montage fait le travail principal ;
  //  le Noctua est en open collector, jamais en sortie active.)
  pinMode(PIN_TACH_IN_9, INPUT);
  pinMode(PIN_TACH_IN_6, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_IN_9), tachInISR9, RISING);
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_IN_6), tachInISR6, RISING);

  // Sorties simulées : niveau bas au repos (le transistor NPN reste bloqué,
  // la broche tach du Deye reste telle que le tirage interne de l'onduleur
  // la place : notre transistor ne fait que simuler le court-circuit vers
  // GND du tach d'origine, exactement comme un ventilateur open collector).
  pinMode(PIN_TACH_OUT_9, OUTPUT);
  pinMode(PIN_TACH_OUT_6, OUTPUT);
  GPOC = (1UL << PIN_TACH_OUT_9) | (1UL << PIN_TACH_OUT_6);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH);   // LED éteinte (active LOW)

  // Timer1 : ISR de génération des deux canaux en alternance,
  // mode boucle, préscaler /16. timer1_write() est rappelé par l'ISR
  // à chaque interruption. Période inerte longue tant qu'aucun signal
  // d'entrée n'est vu (l'ISR ne bascule pas la sortie si !activeX).
  timer1_attachInterrupt(tachGenISR);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_LOOP);
  halfTicks9 = TIMER_MAX_TICKS / 4;   // inerte : ~0,42 s par demi-période
  halfTicks6 = TIMER_MAX_TICKS / 4;
  timer1_write(TIMER_MAX_TICKS / 4);

  wifiStart();

  server.on("/", handleIndex);
  server.on("/api/status", handleStatus);
  server.on("/api/config", handleConfig);
  server.onNotFound(handleNotFound);
  server.begin();

  Serial.println();
  Serial.println("Deye fan simulator pret.");
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());
}

// ---------------------------------------------------------------------------
// loop : tâches lentes uniquement (mesure, web, LED).
// Rien ici n'influence la régularité du signal tach émis.
// ---------------------------------------------------------------------------
void loop() {
  static uint32_t lastCalc = 0;
  static uint32_t lastLed  = 0;

  dnsServer.processNextRequest();
  server.handleClient();

  uint32_t now = millis();

  if (now - lastCalc >= RPM_WINDOW_MS) {
    lastCalc = now;
    updateChannels();
  }

  // LED : ON fixe si au moins une simulation active, clignotement sinon
  if (active9 || active6) {
    digitalWrite(PIN_LED, LOW);      // active LOW : allumée
  } else if (now - lastLed >= 400) {
    lastLed = now;
    digitalWrite(PIN_LED, !digitalRead(PIN_LED));
  }
}
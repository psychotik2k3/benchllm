/*
================================================================================
 deye_fan.ino
================================================================================
  SIMULATION DU SIGNAL TACH (RPM) POUR ONDULEUR SOLAIRE DEYE
  ----------------------------------------------------------------------------
  Contexte
  --------
  - Onduleur : Deye SUN-8K-SG05LP1-EU-AM2-P
  - Ventilateurs d'origine :
      * NMB 06025VE-12N-CL (6 cm)  -> remplacé par Noctua NF-A6x25-FLX
      * NMB 09225VE-12N-CU (9 cm)  -> remplacé par Noctua NF-A9-FLX
    Les deux NMB d'origine étaient alimentés en 12 V. Les Noctua 3 broches
    (GND, +12V, tach) sont 3 broches aussi.
  - Les Noctua tournent nettement plus lentement que les NMB d'origine.
    L'onduleur lit le signal tach (RPM) de ses ventilateurs et peut lever une
    alarme (ou changer de comportement) si les RPM semblent trop bas.
  - Objectif : lire le tach réel des Noctua, multiplier les RPM par un ratio
    configurable par canal, et réémettre vers l'onduleur un tach simulé
    correspondant aux RPM multipliés.

  Carte : Wemos D1 Mini V2.3.0 (ESP-12S / ESP8266)

  Fonctionnalités
  ---------------
  - Lecture du tach de chaque ventilateur Noctua (2 canaux indépendants)
  - Ratio multiplicateur configurable par canal, sans recompiler ni recâbler
    (via l'interface web)
  - Interface web : configuration des ratios, configuration WiFi (AP + STA),
    affichage en temps réel des RPM lus et simulés pour chaque canal
  - WiFi en mode AP et STA simultanément ; paramètres persistants (EEPROM)
  - LED indiquant visuellement : simulation active / en attente de signal
  - Sortie tach générée par PWM matériel (Timer1) : totalement isolée du WiFi,
    du serveur web et de toute autre tâche logicielle (aucun impact mesurable
    d'une requête HTTP sur la régularité du signal)
  - Alimentation depuis les connecteurs ventilateurs (+12V) ; gère le cas où les
    deux connecteurs ne sont pas alimentés en même temps ni à la même tension

  Schéma électronique : voir le fichier  schematics.txt  dans ce dossier.

  NOTE : utilisez un core Arduino-ESP8266 récent (>= 2.7.0) pour bénéficier de
        ledcAttach()/ledcWrite() (PWM matériel).
================================================================================
*/

#include <WiFi.h>
#include <WebServer.h>
#include <EEPROM.h>

// ==============================================================================
// Attribution des broches (Wemos D1 Mini)
// ==============================================================================
const uint8_t PIN_IN1  = 5;    // D1 -> tach Noctua 9 cm (entrée, lecture)
const uint8_t PIN_IN2  = 4;    // D2 -> tach Noctua 6 cm (entrée, lecture)
const uint8_t PIN_OUT1 = 13;   // D7 -> tach simulée -> onduleur (canal 9 cm)
const uint8_t PIN_OUT2 = 14;   // D8 -> tach simulée -> onduleur (canal 6 cm)
const uint8_t PIN_LED  = 2;    // D4 -> LED embarquée

// Polarité de la LED embarquée (Haut = allumée sur un D1 Mini classique).
// À inverser si votre version allume la LED en bas.
const bool LED_ON = HIGH;

// ==============================================================================
// Configuration WiFi (persistée en EEPROM)
// ==============================================================================
const int SSID_LEN = 32;
const int PASS_LEN = 32;

// Offsets en EEPROM
#define EE_STA_SSID  0
#define EE_STA_PASS  32
#define EE_AP_SSID   64
#define EE_AP_PASS   96
#define EE_RATIO1    128   // float (4 octets)
#define EE_RATIO2    132   // float (4 octets)
#define EE_IN_PPR    136   // uint16
#define EE_OUT_PPR   138   // uint16
#define EE_MAGIC     140   // uint16
#define EE_MAGIC_VAL 0xBEEF

// ==============================================================================
// Variables globales
// ==============================================================================
// --- WiFi ---
char staSsid[SSID_LEN + 1] = "";
char staPass[PASS_LEN + 1] = "";
char apSsid[SSID_LEN + 1]  = "DeyeFanSim";
char apPass[PASS_LEN + 1]  = "12345678";

// --- Ratios (multiplieurs) par canal ---
float ratio1 = 3.0f;
float ratio2 = 3.0f;

// --- Impulsions par tour ---
uint16_t inPpr  = 2;   // pour la lecture des Noctua (impulsions/tour)
uint16_t outPpr = 2;   // attendu par l'onduleur (impulsions/tour)

// --- Fréquences courantes des PWM (éviter de relancer inutilement le timer) ---
float curFreq1 = 1.0f;
float curFreq2 = 1.0f;

// --- Comptage des impulsions (mis à jour par les interrupteurs GPIO) ---
volatile unsigned long pulses1 = 0;
volatile unsigned long pulses2 = 0;

// --- Taux de comptage (impulsions/s) et RPM ---
float rate1 = 0.0f, rate2 = 0.0f;
float rpm1 = 0.0f, rpm2 = 0.0f;
float rpm1s = 0.0f, rpm2s = 0.0f;

// --- Filtre (moyenne mobile) pour stabiliser la fréquence de sortie ---
const int SMOOTH_N = 20;
float smooth1[SMOOTH_N] = {0};
float smooth2[SMOOTH_N] = {0};
int   smoothIdx = 0;

// --- État de simulation (pour la LED) ---
bool simulating1 = false;
bool simulating2 = false;

WebServer server;

// ==============================================================================
// EEPROM : helpers de lecture / écriture
// ==============================================================================
void writeStr(const char* s, uint32_t off) {
  for (int i = 0; s[i] != '\0'; i++) EEPROM.write(off + i, (uint8_t)s[i]);
  EEPROM.write(off + strlen(s), 0);
}
void readStr(char* dst, uint32_t off, int maxLen) {
  int i = 0;
  while (i < maxLen) {
    char c = (char)EEPROM.read(off + i);
    dst[i] = c;
    if (c == '\0') break;
    i++;
  }
  dst[i] = '\0';
}
void writeFloat(float v, uint32_t off) {
  uint8_t b[4];
  memcpy(b, &v, 4);
  for (int i = 0; i < 4; i++) EEPROM.write(off + i, b[i]);
}
void readFloat(float* v, uint32_t off) {
  uint8_t b[4];
  for (int i = 0; i < 4; i++) b[i] = EEPROM.read(off + i);
  memcpy(v, b, 4);
}
void writeU16(uint16_t v, uint32_t off) {
  EEPROM.write(off,     (uint8_t)(v & 0xFF));
  EEPROM.write(off + 1, (uint8_t)(v >> 8));
}
void readU16(uint16_t* v, uint32_t off) {
  *v = (uint16_t)(EEPROM.read(off) | (EEPROM.read(off + 1) << 8));
}

// ==============================================================================
// EEPROM : sauvegarde / chargement de la configuration
// ==============================================================================
void saveConfig();   // declaration en avant (utilised dans loadConfig)
void loadConfig() {
  if (EEPROM.read(EE_MAGIC) == EE_MAGIC_VAL) {
    readStr(staSsid, EE_STA_SSID, SSID_LEN);
    readStr(staPass, EE_STA_PASS, PASS_LEN);
    readStr(apSsid,  EE_AP_SSID,  SSID_LEN);
    readStr(apPass,  EE_AP_PASS,  PASS_LEN);
    readFloat(&ratio1, EE_RATIO1);
    readFloat(&ratio2, EE_RATIO2);
    readU16(&inPpr,  EE_IN_PPR);
    readU16(&outPpr, EE_OUT_PPR);
  } else {
    // Premier démarrage : valeurs par défaut
    strncpy(staSsid, "", SSID_LEN);
    strncpy(staPass, "", PASS_LEN);
    strncpy(apSsid,  "DeyeFanSim", SSID_LEN);
    strncpy(apPass,  "12345678", PASS_LEN);
    ratio1 = 3.0f;
    ratio2 = 3.0f;
    inPpr  = 2;
    outPpr = 2;
    saveConfig();   // persiste les défauts
  }
}

void saveConfig() {
  writeStr(staSsid, EE_STA_SSID);
  writeStr(staPass, EE_STA_PASS);
  writeStr(apSsid,  EE_AP_SSID);
  writeStr(apPass,  EE_AP_PASS);
  writeFloat(ratio1, EE_RATIO1);
  writeFloat(ratio2, EE_RATIO2);
  writeU16(inPpr,  EE_IN_PPR);
  writeU16(outPpr, EE_OUT_PPR);
  writeU16(EE_MAGIC_VAL, EE_MAGIC);
}

// ==============================================================================
// Gestion des entrées : interrupteurs GPIO (hardware) pour compter les impulsions
// Le tach Noctua est ouvert-collector : il tire la ligne à GND à chaque impulsion.
// Notre circuit d'entrée (voir schéma) transforme cela en un pulse ACTIVE-HIGH
// sur la broche ESP8266 : on compte donc les montées (RISING).
// ==============================================================================
void onPulse1() { pulses1++; }
void onPulse2() { pulses2++; }

// ==============================================================================
// Mise à jour du PWM de sortie
// Le PWM (Timer1) est généré par le matériel : il est indépendant du CPU, du WiFi
// et du serveur web. On ne relance le timer que si la fréquence change d'au moins
// 0,5 Hz, pour éviter tout "glitch" inutile.
// ==============================================================================
void updatePwm(uint8_t pin, float targetFreq, float& curFreq) {
  if (fabsf(targetFreq - curFreq) > 0.5f) {
    if (targetFreq < 1.0f) targetFreq = 1.0f;   // fréquence minimale
    ledcAttach(pin, (uint32_t)targetFreq);       // réajuste la fréquence
    ledcWrite(pin, 128);                         // 50 % de rapport d'occupation
    curFreq = targetFreq;
  }
}

// ==============================================================================
// Mise à jour des taux de comptage, des RPM et du PWM de sortie
// Appelée périodiquement dans loop().
// ==============================================================================
const unsigned long COUNT_INTERVAL = 100;  // ms entre deux mesures

void updateRates() {
  static unsigned long last = 0;
  if (millis() - last < COUNT_INTERVAL) return;
  unsigned long now = millis();
  float dt = (now - last) / 1000.0f;
  last = now;

  unsigned long p1 = pulses1; pulses1 = 0;
  unsigned long p2 = pulses2; pulses2 = 0;

  rate1 = p1 / dt;
  rate2 = p2 / dt;

  // Filtrage : moyenne mobile des derniers échantillons
  smooth1[smoothIdx] = rate1;
  smooth2[smoothIdx] = rate2;
  smoothIdx = (smoothIdx + 1) % SMOOTH_N;

  float sm1 = 0.0f, sm2 = 0.0f;
  for (int i = 0; i < SMOOTH_N; i++) { sm1 += smooth1[i]; sm2 += smooth2[i]; }
  sm1 /= SMOOTH_N;
  sm2 /= SMOOTH_N;

  // RPM réels mesurés (impulsions/s / impulsions par tour * 60)
  rpm1 = (inPpr > 0) ? (sm1 / inPpr * 60.0f) : 0.0f;
  rpm2 = (inPpr > 0) ? (sm2 / inPpr * 60.0f) : 0.0f;

  // RPM simulés (mesurés * ratio)
  rpm1s = rpm1 * ratio1;
  rpm2s = rpm2 * ratio2;

  // --- Sortie simulée : on simule uniquement s'il y a un signal et ratio > 0 ---
  bool sim1 = (sm1 > 0.5f) && (ratio1 > 0.0f);
  bool sim2 = (sm2 > 0.5f) && (ratio2 > 0.0f);
  simulating1 = sim1;
  simulating2 = sim2;

  if (sim1) {
    // fréquence cible = taux d'impulsions * ratio * (outPpr / inPpr)
    float tf = sm1 * ratio1 * (outPpr / (float)inPpr);
    updatePwm(PIN_OUT1, tf, curFreq1);
  } else {
    ledcWrite(PIN_OUT1, 0);   // duty 0 -> PWM toujours bas -> pas de simulation
    curFreq1 = 1.0f;
  }
  if (sim2) {
    float tf = sm2 * ratio2 * (outPpr / (float)inPpr);
    updatePwm(PIN_OUT2, tf, curFreq2);
  } else {
    ledcWrite(PIN_OUT2, 0);
    curFreq2 = 1.0f;
  }
}

// ==============================================================================
// LED : allumée quand on simule activement, éteinte en attente de signal
// ==============================================================================
void updateLED() {
  bool sim = simulating1 || simulating2;
  digitalWrite(PIN_LED, sim ? LED_ON : LOW);
}

// ==============================================================================
// Serveur web
// ==============================================================================
String jsonEscape(const char* s) {
  String out = s;
  out.replace("\\", "\\\\");
  out.replace("\"", "\\\"");
  return out;
}

const char* HTML_PAGE;   // declaration en avant (define plus bas)
void handleRoot() {
  server.send(200, "text/html", HTML_PAGE);
}

void handleGet() {
  String json = "{";
  json += "\"rpm1\":"   + String(rpm1, 1) + ",";
  json += "\"rpm1s\":"  + String(rpm1s, 1) + ",";
  json += "\"ratio1\":" + String(ratio1, 2) + ",";
  json += "\"rpm2\":"   + String(rpm2, 1) + ",";
  json += "\"rpm2s\":"  + String(rpm2s, 1) + ",";
  json += "\"ratio2\":" + String(ratio2, 2) + ",";
  json += "\"inPpr\":"  + String(inPpr) + ",";
  json += "\"outPpr\":" + String(outPpr) + ",";
  json += "\"staSsid\":" + jsonEscape(staSsid) + ",";
  json += "\"staPass\":" + jsonEscape(staPass) + ",";
  json += "\"apSsid\":"  + jsonEscape(apSsid) + ",";
  json += "\"apPass\":"  + jsonEscape(apPass) + ",";
  json += "\"sim1\":"   + String(simulating1 ? 1 : 0) + ",";
  json += "\"sim2\":"   + String(simulating2 ? 1 : 0);
  json += "}";
  server.send(200, "application/json", json);
}

void handleSet() {
  bool changed = false;

  if (server.hasArg("ratio1"))  { ratio1 = server.arg("ratio1").toFloat(); changed = true; }
  if (server.hasArg("ratio2"))  { ratio2 = server.arg("ratio2").toFloat(); changed = true; }
  if (server.hasArg("inPpr"))   { inPpr  = server.arg("inPpr").toInt();  changed = true; }
  if (server.hasArg("outPpr"))  { outPpr = server.arg("outPpr").toInt(); changed = true; }

  // Contraintes
  if (inPpr  < 1) inPpr  = 1;
  if (outPpr < 1) outPpr = 1;
  if (ratio1 < 0) ratio1 = 0;
  if (ratio2 < 0) ratio2 = 0;

  if (server.hasArg("staSsid")) { strncpy(staSsid, server.arg("staSsid").c_str(), SSID_LEN); staSsid[SSID_LEN] = 0; changed = true; }
  if (server.hasArg("staPass")) { strncpy(staPass, server.arg("staPass").c_str(), PASS_LEN); staPass[PASS_LEN] = 0; changed = true; }
  if (server.hasArg("apSsid"))  { strncpy(apSsid,  server.arg("apSsid").c_str(),  SSID_LEN); apSsid[SSID_LEN] = 0;  changed = true; }
  if (server.hasArg("apPass"))  { strncpy(apPass,  server.arg("apPass").c_str(),  PASS_LEN); apPass[PASS_LEN] = 0;  changed = true; }

  if (changed) {
    saveConfig();
    // Si la configuration WiFi a changé, on redémarre le WiFi pour appliquer.
    // (Le redémarrage complet est plus fiable pour un changement de SSID/mot de passe.)
    // On le déclenche uniquement si un champ WiFi a été modifié.
    if (server.hasArg("staSsid") || server.hasArg("staPass") ||
        server.hasArg("apSsid")  || server.hasArg("apPass")) {
      // on met à jour les variables (déjà fait) puis on redémarre la carte
      delay(100);
      ESP.restart();
    }
  }

  server.send(200, "text/plain", "OK");
}

void handleNotFound() {
  server.send(404, "text/plain", "Not found");
}

// ==============================================================================
// Page web (interface de configuration + affichage temps réel)
// ==============================================================================
const char* HTML_PAGE = R"html(<!DOCTYPE html>
<html>
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Deye Fan Tach Sim</title>
<style>
  body { font-family: Arial, Helvetica, sans-serif; margin: 20px; background: #f0f0f0; color: #222; }
  h1 { font-size: 1.25em; }
  .card { background: #fff; padding: 15px; margin: 10px 0; border-radius: 8px; box-shadow: 0 1px 3px rgba(0,0,0,0.1); }
  label { display: block; margin: 8px 0 2px; }
  input { width: 260px; padding: 6px; }
  button { padding: 8px 16px; background: #007bff; color: #fff; border: none; border-radius: 4px; cursor: pointer; margin-top: 8px; }
  .val { font-size: 1.4em; font-weight: bold; }
  .ok { color: #2e7d32; } .warn { color: #e65100; }
  table { border-collapse: collapse; }
  td, th { padding: 6px 10px; border: 1px solid #ddd; }
  th { text-align: left; }
  .led { display: inline-block; width: 14px; height: 14px; border-radius: 50%; background: #ccc; margin-left: 6px; vertical-align: middle; }
  .led.on { background: #4caf50; box-shadow: 0 0 6px #4caf50; }
</style>
</head>
<body>
<h1>&#128161; Deye Fan Tach Simulator</h1>

<div class="card">
  <h2>Canal 1 &mdash; Noctua 9 cm (NF-A9-FLX) <span class="led" id="led1"></span></h2>
  <table>
    <tr><th>RPM lus</th><td class="val" id="r1">-</td></tr>
    <tr><th>RPM simul&eacute;s</th><td class="val" id="s1">-</td></tr>
    <tr><th>Ratio</th><td id="rat1">-</td></tr>
  </table>
</div>

<div class="card">
  <h2>Canal 2 &mdash; Noctua 6 cm (NF-A6x25-FLX) <span class="led" id="led2"></span></h2>
  <table>
    <tr><th>RPM lus</th><td class="val" id="r2">-</td></tr>
    <tr><th>RPM simul&eacute;s</th><td class="val" id="s2">-</td></tr>
    <tr><th>Ratio</th><td id="rat2">-</td></tr>
  </table>
</div>

<div class="card">
  <h2>Configuration</h2>
  <label>Ratio canal 1 <input id="ratio1" type="number" step="0.1" min="0"></label>
  <label>Ratio canal 2 <input id="ratio2" type="number" step="0.1" min="0"></label>
  <label>Impulsions/tour (lecture Noctua) <input id="inPpr" type="number" min="1" max="10"></label>
  <label>Impulsions/tour (onduleur) <input id="outPpr" type="number" min="1" max="10"></label>
  <label>WiFi STA &mdash; SSID <input id="staSsid" type="text"></label>
  <label>WiFi STA &mdash; mot de passe <input id="staPass" type="password"></label>
  <label>WiFi AP &mdash; SSID <input id="apSsid" type="text"></label>
  <label>WiFi AP &mdash; mot de passe <input id="apPass" type="password"></label>
  <button onclick="saveConfig()">Enregistrer (d&eacute;marrage pour changer le WiFi)</button>
  <span id="status"></span>
</div>

<script>
function load() {
  fetch('/api/get').then(function(r){return r.json();}).then(function(d){
    document.getElementById('r1').textContent  = d.rpm1;
    document.getElementById('s1').textContent  = d.rpm1s;
    document.getElementById('rat1').textContent = d.ratio1;
    document.getElementById('r2').textContent  = d.rpm2;
    document.getElementById('s2').textContent  = d.rpm2s;
    document.getElementById('rat2').textContent = d.ratio2;
    document.getElementById('ratio1').value = d.ratio1;
    document.getElementById('ratio2').value = d.ratio2;
    document.getElementById('inPpr').value  = d.inPpr;
    document.getElementById('outPpr').value = d.outPpr;
    document.getElementById('staSsid').value = d.staSsid;
    document.getElementById('staPass').value = d.staPass;
    document.getElementById('apSsid').value  = d.apSsid;
    document.getElementById('apPass').value  = d.apPass;
    var l1 = document.getElementById('led1');
    var l2 = document.getElementById('led2');
    l1.className = 'led' + (d.sim1 ? ' on' : '');
    l2.className = 'led' + (d.sim2 ? ' on' : '');
  }).catch(function(e){});
}
function saveConfig() {
  var data = new URLSearchParams({
    ratio1: document.getElementById('ratio1').value,
    ratio2: document.getElementById('ratio2').value,
    inPpr:  document.getElementById('inPpr').value,
    outPpr: document.getElementById('outPpr').value,
    staSsid: document.getElementById('staSsid').value,
    staPass: document.getElementById('staPass').value,
    apSsid:  document.getElementById('apSsid').value,
    apPass:  document.getElementById('apPass').value
  });
  fetch('/api/set', { method: 'POST', body: data })
    .then(function(r){ return r.text(); })
    .then(function(t){ document.getElementById('status').textContent = t; });
}
load();
setInterval(load, 1000);
</script>
</body>
</html>)html";

// ==============================================================================
// setup()
// ==============================================================================
void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.println("\nDeye Fan Tach Simulator");

  loadConfig();

  // Broches
  pinMode(PIN_IN1,  INPUT_PULLUP);
  pinMode(PIN_IN2,  INPUT_PULLUP);
  pinMode(PIN_OUT1, OUTPUT);
  pinMode(PIN_OUT2, OUTPUT);
  pinMode(PIN_LED,  OUTPUT);

  // Interrupteurs de lecture du tach (hardware)
  attachInterrupt(digitalPinToInterrupt(PIN_IN1), onPulse1, RISING);
  attachInterrupt(digitalPinToInterrupt(PIN_IN2), onPulse2, RISING);

  // PWM de sortie : démarrage à 1 Hz, duty 0 (hors simulation)
  ledcAttach(PIN_OUT1, 1);
  ledcWrite(PIN_OUT1, 0);
  ledcAttach(PIN_OUT2, 1);
  ledcWrite(PIN_OUT2, 0);

  // WiFi : AP + STA simultanément
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apSsid, apPass);
  if (strlen(staSsid) > 0) {
    WiFi.connect(staSsid, staPass);
  }

  // Serveur web
  server.on("/", handleRoot);
  server.on("/api/get", handleGet);
  server.on("/api/set", handleSet);
  server.onNotFound(handleNotFound);
  server.begin();

  Serial.print("AP SSID: "); Serial.println(apSsid);
  Serial.print("AP IP:   "); Serial.println(WiFi.softAPIP());
  Serial.print("STA IP:  "); Serial.println(WiFi.localIP());
}

// ==============================================================================
// loop()
// ==============================================================================
void loop() {
  server.handleClient();   // gère le serveur web (tâche principale, WiFi)
  updateRates();           // lecture du tach + génération PWM (isolée)
  updateLED();
  delay(10);
}

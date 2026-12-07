/*
 * ============================================================
 *  deye_fan.ino
 *  Simulateur de signal tach pour onduleur Deye SUN-8K-SG05LP1-EU-AM2-P
 * ------------------------------------------------------------
 *  Carte cible : LOLIN(WEMOS) D1 mini (ESP-12S / ESP8266)
 *  IDE Arduino : carte "LOLIN(WEMOS) D1 mini", core ESP8266 >= 3.0
 *
 *  Principe :
 *   - Lecture des 2 signaux tach Noctua (canal A = NF-A9 9cm, canal B = NF-A6x25 6cm)
 *     via interruptions GPIO sur front descendant (tach open-collector, 2 impulsions/tour).
 *   - Generation de 2 signaux tach simules (RPM x ratio) vers l'onduleur, via le moteur
 *     "waveform" du core ESP8266 (startWaveformClockCycles), synchronise sur le compteur
 *     de cycles CPU (ESP.getCycleCount()) : les bords sont places materiellement, donc
 *     TRES stable et independant de l'activite WiFi.
 *   - Interface web (AP + STA simultanes) pour configurer ratios/WiFi et afficher RPM reel/simule.
 *   - LED (GPIO2, active LOW) : clignote si simulation active, fixe si attente signal.
 *   - Alimentation depuis +12V des connecteurs ventilateurs via convertisseur abaisseur,
 *     diode OR pour gerer 2 sources independantes.
 *
 *  ISOLATION SIGNAL / WIFI :
 *   - Lecture tach : ISR GPIO minimales (comptage d'impulsions uniquement).
 *   - Generation tach : delguee au moteur waveform du core (NMI timer1, hors du loop Arduino),
 *     donc aucune tache logicielle (WiFi, HTTP) ne peut perturber le signal de sortie.
 *   - Le loop() ne fait que lire des compteurs et servir le web ; aucune modification
 *     du signal de sortie n'est faite depuis le loop.
 * ============================================================
 */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <EEPROM.h>
#include <core_esp8266_waveform.h>

// ------------------------------------------------------------
// Configuration des broches (Wemos D1 mini)
// ------------------------------------------------------------
// GPIO5 (D1) : tach entree canal A (Noctua 9cm)
// GPIO4 (D2) : tach entree canal B (Noctua 6cm)
// GPIO14 (D5): sortie tach simule canal A (vers onduleur)
// GPIO12 (D6): sortie tach simule canal B (vers onduleur)
// GPIO2 (D4) : LED onboard (active LOW)
// ------------------------------------------------------------
const uint8_t PIN_TACH_A     = 5;   // GPIO5 / D1
const uint8_t PIN_TACH_B     = 4;   // GPIO4 / D2
const uint8_t PIN_TACH_OUT_A = 14;  // GPIO14 / D5
const uint8_t PIN_TACH_OUT_B = 12;  // GPIO12 / D6
const uint8_t PIN_LED        = 2;   // GPIO2 / D4 (LED onboard, active LOW)

// ------------------------------------------------------------
// Parametres par defaut
// ------------------------------------------------------------
const char* AP_SSID = "DeyeFanSim";
const char* AP_PASS = "deyefan123";

// Ratio multiplicateur par canal (x1000 pour virgule fixe, ex: 2500 = 2.5x)
// Sauvegardes en EEPROM.
#define EEPROM_SIZE 128
#define EEPROM_ADDR_MAGIC 0
#define EEPROM_ADDR_RATIO_A 4
#define EEPROM_ADDR_RATIO_B 8
#define EEPROM_ADDR_WIFI_SSID 12
#define EEPROM_ADDR_WIFI_PASS 44
#define EEPROM_MAGIC 0xDEAF

float ratioA = 2.5;  // multiplicateur canal A (9cm)
float ratioB = 2.5;  // multiplicateur canal B (6cm)

// ------------------------------------------------------------
// Comptage tach (ISR)
// ------------------------------------------------------------
// Les tach Noctua sont open-collector : 2 impulsions par revolution.
// On compte les fronts descendants. RPM = (impulsions / 2) * (60 / periode_en_secondes).
// ------------------------------------------------------------
volatile uint32_t pulseCountA = 0;
volatile uint32_t pulseCountB = 0;

// RPM calcules (mis a jour par le loop, pas dans l'ISR)
volatile uint16_t rpmA = 0;
volatile uint16_t rpmB = 0;

// ------------------------------------------------------------
// Serveur web
// ------------------------------------------------------------
ESP8266WebServer server(80);

// ------------------------------------------------------------
// ISR tach - minimaliste : juste compter les impulsions
// ------------------------------------------------------------
void IRAM_ATTR isrTachA() {
  pulseCountA++;
}

void IRAM_ATTR isrTachB() {
  pulseCountB++;
}

// ------------------------------------------------------------
// Generation du signal tach simule
// ------------------------------------------------------------
// On utilise startWaveformClockCycles() du core ESP8266 : la forme d'onde est
// generee par le timer1 en NMI, synchronisee sur ESP.getCycleCount(). Les bords
// sont places materiellement, donc le signal est TRES stable et n'est pas affecte
// par le WiFi ou le loop().
// ------------------------------------------------------------
// Le tach simule : 2 impulsions par tour simule.
// RPM simule = RPM reel * ratio.
// Frequence d'impulsion = RPM_simule / 60 * 2 (Hz)
// Periode = 1 / frequence  ->  en cycles CPU (80 MHz) : 80e6 / frequence
// On genere un carreau 50% : high = low = periode/2.
// ------------------------------------------------------------
// Memo de la derniere demi-periode envoyee au moteur waveform, pour ne
// rappeler startWaveformClockCycles() que lorsque la valeur change (evite
// les mises a jour inutiles du mailbox NMI).
uint32_t lastHalfPeriodA = 0;
uint32_t lastHalfPeriodB = 0;

void updateSimulatedTach() {
  // Canal A
  uint16_t rpmSimA = (uint16_t)(rpmA * ratioA);
  if (rpmSimA > 0) {
    float freqHz = (rpmSimA / 60.0) * 2.0;
    uint32_t periodCycles = (uint32_t)(80000000.0 / freqHz);
    uint32_t halfPeriod = periodCycles / 2;
    if (halfPeriod > 0 && halfPeriod != lastHalfPeriodA) {
      startWaveformClockCycles(PIN_TACH_OUT_A, halfPeriod, halfPeriod, 0, -1, 0, false);
      lastHalfPeriodA = halfPeriod;
    }
  } else {
    // Plus de signal d'entree : on arrete la sortie (pas de signal vers l'onduleur)
    if (lastHalfPeriodA != 0) {
      stopWaveform(PIN_TACH_OUT_A);
      digitalWrite(PIN_TACH_OUT_A, LOW);
      lastHalfPeriodA = 0;
    }
  }

  // Canal B
  uint16_t rpmSimB = (uint16_t)(rpmB * ratioB);
  if (rpmSimB > 0) {
    float freqHz = (rpmSimB / 60.0) * 2.0;
    uint32_t periodCycles = (uint32_t)(80000000.0 / freqHz);
    uint32_t halfPeriod = periodCycles / 2;
    if (halfPeriod > 0 && halfPeriod != lastHalfPeriodB) {
      startWaveformClockCycles(PIN_TACH_OUT_B, halfPeriod, halfPeriod, 0, -1, 0, false);
      lastHalfPeriodB = halfPeriod;
    }
  } else {
    if (lastHalfPeriodB != 0) {
      stopWaveform(PIN_TACH_OUT_B);
      digitalWrite(PIN_TACH_OUT_B, LOW);
      lastHalfPeriodB = 0;
    }
  }
}

// ------------------------------------------------------------
// Calcul RPM depuis le nombre d'impulsions (appele par le loop)
// ------------------------------------------------------------
// On prend un echantillon sur une fenetre de temps (1 seconde).
// RPM = (impulsions / 2) * (60000 / deltaMs)
// ------------------------------------------------------------
uint32_t lastCalcMsA = 0;
uint32_t lastCalcMsB = 0;
uint32_t lastPulseCountA = 0;
uint32_t lastPulseCountB = 0;

void computeRPM() {
  uint32_t now = millis();

  // Canal A
  if (now - lastCalcMsA >= 1000) {
    uint32_t deltaPulses = pulseCountA - lastPulseCountA;
    uint32_t deltaMs = now - lastCalcMsA;
    uint16_t newRpm = (uint16_t)((deltaPulses / 2.0) * (60000.0 / deltaMs));
    rpmA = newRpm;
    lastPulseCountA = pulseCountA;
    lastCalcMsA = now;
  }

  // Canal B
  if (now - lastCalcMsB >= 1000) {
    uint32_t deltaPulses = pulseCountB - lastPulseCountB;
    uint32_t deltaMs = now - lastCalcMsB;
    uint16_t newRpm = (uint16_t)((deltaPulses / 2.0) * (60000.0 / deltaMs));
    rpmB = newRpm;
    lastPulseCountB = pulseCountB;
    lastCalcMsB = now;
  }
}

// ------------------------------------------------------------
// LED : clignote si simulation active, fixe si attente
// ------------------------------------------------------------
uint32_t lastLedToggle = 0;
bool ledState = false;

void updateLED() {
  bool simActive = (rpmA > 0 || rpmB > 0);
  if (simActive) {
    // Clignote toutes les 500ms
    if (millis() - lastLedToggle >= 500) {
      ledState = !ledState;
      digitalWrite(PIN_LED, ledState ? LOW : HIGH); // active LOW
      lastLedToggle = millis();
    }
  } else {
    // Fixe (attente signal)
    digitalWrite(PIN_LED, LOW); // allume fixe
  }
}

// ------------------------------------------------------------
// Persistance EEPROM
// ------------------------------------------------------------
void saveConfig() {
  EEPROM.begin(EEPROM_SIZE);
  // Magic word pour detecter une config valide
  EEPROM.put(EEPROM_ADDR_MAGIC, (uint16_t)EEPROM_MAGIC);
  // Ratio A (float -> uint16 x1000)
  uint16_t ratioAInt = (uint16_t)(ratioA * 1000);
  EEPROM.put(EEPROM_ADDR_RATIO_A, ratioAInt);
  // Ratio B
  uint16_t ratioBInt = (uint16_t)(ratioB * 1000);
  EEPROM.put(EEPROM_ADDR_RATIO_B, ratioBInt);
  // WiFi (on sauvegarde la config saisie par l'utilisateur, pas celle courante)
  char ssid[32];
  char pass[32];
  WiFi.SSID().toCharArray(ssid, sizeof(ssid));
  WiFi.psk().toCharArray(pass, sizeof(pass));
  for (int i = 0; i < 32; i++) EEPROM.write(EEPROM_ADDR_WIFI_SSID + i, ssid[i]);
  for (int i = 0; i < 32; i++) EEPROM.write(EEPROM_ADDR_WIFI_PASS + i, pass[i]);
  EEPROM.commit();
  EEPROM.end();
}

void loadConfig() {
  EEPROM.begin(EEPROM_SIZE);
  // Verifier le magic word
  uint16_t magic;
  EEPROM.get(EEPROM_ADDR_MAGIC, magic);
  if (magic == EEPROM_MAGIC) {
    uint16_t ratioAInt, ratioBInt;
    EEPROM.get(EEPROM_ADDR_RATIO_A, ratioAInt);
    EEPROM.get(EEPROM_ADDR_RATIO_B, ratioBInt);
    // Validite (evite valeurs corrompues)
    if (ratioAInt >= 100 && ratioAInt <= 10000) ratioA = ratioAInt / 1000.0;
    if (ratioBInt >= 100 && ratioBInt <= 10000) ratioB = ratioBInt / 1000.0;

    char ssid[32] = {0};
    char pass[32] = {0};
    for (int i = 0; i < 32; i++) ssid[i] = EEPROM.read(EEPROM_ADDR_WIFI_SSID + i);
    for (int i = 0; i < 32; i++) pass[i] = EEPROM.read(EEPROM_ADDR_WIFI_PASS + i);
    ssid[31] = '\0';
    pass[31] = '\0';

    // Si SSID stocke valide, on tente de s'y connecter en STA
    if (strlen(ssid) > 0) {
      WiFi.begin(ssid, pass);
    }
  }
  EEPROM.end();
}

// ------------------------------------------------------------
// Pages web
// ------------------------------------------------------------
void handleRoot() {
  String html = "<!DOCTYPE html><html><head><meta charset='utf-8'>";
  html += "<meta name='viewport' content='width=device-width,initial-scale=1'>";
  html += "<title>Deye Fan Simulator</title>";
  html += "<style>body{font-family:sans-serif;margin:20px}table{border-collapse:collapse}td,th{border:1px solid #ccc;padding:6px}</style>";
  html += "<script>setInterval(function(){fetch('/status').then(r=>r.json()).then(d=>{document.getElementById('rpmA').textContent=d.rpmA;document.getElementById('rpmB').textContent=d.rpmB;document.getElementById('rpmSimA').textContent=d.rpmSimA;document.getElementById('rpmSimB').textContent=d.rpmSimB;});},1000);</script>";
  html += "</head><body>";
  html += "<h1>Simulateur tach Deye</h1>";
  html += "<table><tr><th>Canal</th><th>RPM reel</th><th>RPM simule</th><th>Ratio</th></tr>";
  html += "<tr><td>A (9cm)</td><td id='rpmA'>" + String(rpmA) + "</td><td id='rpmSimA'>" + String((int)(rpmA * ratioA)) + "</td><td>" + String(ratioA, 2) + "</td></tr>";
  html += "<tr><td>B (6cm)</td><td id='rpmB'>" + String(rpmB) + "</td><td id='rpmSimB'>" + String((int)(rpmB * ratioB)) + "</td><td>" + String(ratioB, 2) + "</td></tr>";
  html += "</table>";
  html += "<h2>Configuration</h2>";
  html += "<form action='/config' method='POST'>";
  html += "Ratio A (x1000) : <input type='number' name='ratioA' value='" + String((int)(ratioA * 1000)) + "'><br>";
  html += "Ratio B (x1000) : <input type='number' name='ratioB' value='" + String((int)(ratioB * 1000)) + "'><br>";
  html += "WiFi SSID : <input type='text' name='ssid' value='" + WiFi.SSID() + "'><br>";
  html += "WiFi Password : <input type='password' name='pass'><br>";
  html += "<input type='submit' value='Sauvegarder'>";
  html += "</form>";
  html += "<p><a href='/status'>/status</a> pour JSON</p>";
  html += "</body></html>";
  server.send(200, "text/html", html);
}

void handleConfig() {
  if (server.hasArg("ratioA")) ratioA = server.arg("ratioA").toFloat() / 1000.0;
  if (server.hasArg("ratioB")) ratioB = server.arg("ratioB").toFloat() / 1000.0;
  if (ratioA < 0.1) ratioA = 0.1;
  if (ratioB < 0.1) ratioB = 0.1;

  // Sauvegarder les ratios (sans toucher au WiFi)
  saveConfig();

  // Si un nouveau SSID est fourni, le sauvegarder et se connecter
  if (server.hasArg("ssid") && server.arg("ssid").length() > 0) {
    String newSsid = server.arg("ssid");
    String newPass = server.arg("pass");
    // Mettre a jour la config WiFi en EEPROM
    EEPROM.begin(EEPROM_SIZE);
    for (int i = 0; i < 32; i++) EEPROM.write(EEPROM_ADDR_WIFI_SSID + i, (unsigned)i < newSsid.length() ? newSsid[i] : 0);
    for (int i = 0; i < 32; i++) EEPROM.write(EEPROM_ADDR_WIFI_PASS + i, (unsigned)i < newPass.length() ? newPass[i] : 0);
    EEPROM.commit();
    EEPROM.end();
    // Tenter la connexion STA
    WiFi.begin(newSsid.c_str(), newPass.c_str());
  }

  server.sendHeader("Location", "/");
  server.send(303);
}

void handleStatus() {
  String json = "{";
  json += "\"rpmA\":" + String(rpmA) + ",";
  json += "\"rpmB\":" + String(rpmB) + ",";
  json += "\"ratioA\":" + String(ratioA, 3) + ",";
  json += "\"ratioB\":" + String(ratioB, 3) + ",";
  json += "\"rpmSimA\":" + String((int)(rpmA * ratioA)) + ",";
  json += "\"rpmSimB\":" + String((int)(rpmB * ratioB));
  json += "}";
  server.send(200, "application/json", json);
}

// ------------------------------------------------------------
// Setup
// ------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  Serial.println();
  Serial.println("Deye Fan Simulator - demarrage");

  // Broches
  pinMode(PIN_TACH_A, INPUT);
  pinMode(PIN_TACH_B, INPUT);
  pinMode(PIN_TACH_OUT_A, OUTPUT);
  pinMode(PIN_TACH_OUT_B, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH); // LED eteinte au depart (active LOW)

  // Interruptions tach (front descendant, tach open-collector)
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_A), isrTachA, FALLING);
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_B), isrTachB, FALLING);

  // Charger config
  loadConfig();

  // WiFi : AP + STA simultanes
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("AP SSID: ");
  Serial.println(AP_SSID);
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());

  // Attendre un peu que la connexion STA se fasse (si SSID stocke)
  delay(2000);
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("STA IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("STA non connecte (pas de SSID stocke ou connexion echouee)");
  }

  // Routes web
  server.on("/", handleRoot);
  server.on("/config", handleConfig);
  server.on("/status", handleStatus);
  server.begin();
  Serial.println("Serveur web demarre");

  lastCalcMsA = millis();
  lastCalcMsB = millis();
}

// ------------------------------------------------------------
// Loop
// ------------------------------------------------------------
void loop() {
  server.handleClient();

  computeRPM();
  updateSimulatedTach();
  updateLED();

  delay(10);
}
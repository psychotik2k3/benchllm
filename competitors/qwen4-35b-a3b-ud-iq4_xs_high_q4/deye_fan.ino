/*
 * deye_fan.ino
 *
 * Simulateur de signal tach pour onduleur Deye SUN-8K-SG05LP1-EU-AM2-P
 * Remplace les ventilateurs NMB d'origine par des Noctua NF-A6x25-FLX et NF-A9-FLX
 *
 * Carte : LOLIN(WEMOS) D1 mini (ESP-12S / ESP8266)
 * IDE Arduino : carte "LOLIN(WEMOS) D1 mini", flash 4MB, 80MHz
 *
 * Architecture :
 *   - Timer1 hardware (ISR ICACHE_RAM_ATTR, 10 kHz) : generation des sorties
 *     tach simulees par ecriture directe des registres GPIO (GPO/GPOS/GPOC),
 *     sans acces flash ni digitalWrite. Totalement isole du WiFi : meme
 *     pendant un scan ou une requete HTTP intense, l'ISR continue de basculer
 *     les sorties avec une granularite de 100 us.
 *   - Les entrees tach sont lues par interruptions GPIO (attachInterrupt) :
 *     chaque front descendant du signal Noctua (open-collector, 2 impulsions/tr)
 *     est compte et horodate par ESP.getCycleCount() (compteur materiel,
 *     utilisable dans un ISR).
 *   - La frequence de sortie est calculee : f_out = (RPM_lu / 60) * 2 * ratio
 *   - Le ratio est stocke en EEPROM et configurable via l'interface web.
 *   - WiFi AP+STA simultane, serveur web leger, JSON API sans dependance.
 *   - LED D4 (GPIO2) : clignotement rapide = simulation active,
 *     fixe = attente signal.
 *
 * Brochage (Wemos D1 mini) :
 *   D1 (GPIO5)  : entree tach canal 1 (Noctua 9cm) via optocoupleur
 *   D2 (GPIO4)  : entree tach canal 2 (Noctua 6cm) via optocoupleur
 *   D5 (GPIO14) : sortie tach simulee canal 1 (vers Deye, via transistor NPN)
 *   D6 (GPIO12) : sortie tach simulee canal 2 (vers Deye, via transistor NPN)
 *   D4 (GPIO2)  : LED statut (active LOW, LED embarquee)
 *
 * Alimentation :
 *   Le Wemos est alimente depuis les connecteurs ventilateur (+12V) via
 *   deux diodes Schottky en OR-ing (1N5819) : si un seul connecteur est
 *   alimente, le Wemos continue de fonctionner. Un convertisseur DC-DC
 *   abaisseur 12V->5V alimente la pin 5V du Wemos. Voir SCHEMA.md.
 *
 * Entrees tach (Noctua -> ESP8266) :
 *   Le signal tach Noctua est open-collector (2 impulsions/tr).
 *   Une optocoupleur (PC817) assure l'isolation galvanique et accepte une
 *   tension d'attaque quelconque (3.3V/5V/12V) grace a une resistance de
 *   limitation dimensionnee pour 12V. Voir SCHEMA.md.
 *
 * Sorties tach (ESP8266 -> Deye) :
 *   Le Deye applique une tension inconnue sur sa broche tach (3.3V/5V/12V).
 *   La sortie ESP8266 (3.3V) pilote un transistor NPN en open-collector :
 *   le transistor ne peut tirer la broche tach du Deye que vers le bas (GND),
 *   la broche restant liberee par le pull-up interne du Deye. La tension
 *   inconnue du Deye ne peut donc jamais atteindre le ESP8266.
 *   Le transistor inverse le signal : voir SCHEMA.md pour la logique.
 *   Voir SCHEMA.md pour le calcul des resistances.
 *
 * Ce code est fourni en l'etat, sans garantie. Testez avant usage sur
 * l'onduleur.
 */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <ESP8266mDNS.h>
#include <EEPROM.h>
#include <Ticker.h>

// ============================================================================
// Configuration des broches
// ============================================================================
#define PIN_TACH_IN_1    D1   // GPIO5  : entree tach canal 1 (9cm)
#define PIN_TACH_IN_2    D2   // GPIO4  : entree tach canal 2 (6cm)
#define PIN_TACH_OUT_1   D5   // GPIO14 : sortie tach simulee canal 1
#define PIN_TACH_OUT_2   D6   // GPIO12 : sortie tach simulee canal 2
#define PIN_LED          D4   // GPIO2  : LED statut (active LOW)

// ============================================================================
// Configuration EEPROM
// ============================================================================
#define EEPROM_SIZE      512
#define EEPROM_MAGIC     0xDE

// ============================================================================
// Structure de configuration
// ============================================================================
struct Config {
  uint8_t magic;
  float ratio1;          // multiplicateur canal 1 (ex: 2.5)
  float ratio2;          // multiplicateur canal 2
  char wifi_ssid[33];
  char wifi_pass[65];
  uint16_t checksum;
} config;

// ============================================================================
// Variables globales pour le temps reel (ISR-safe)
// ============================================================================
volatile uint32_t pulseCount1 = 0;      // nombre de fronts descendants captes
volatile uint32_t pulseCount2 = 0;
volatile uint32_t lastPulseCycles1 = 0; // horloge cycles du dernier front
volatile uint32_t lastPulseCycles2 = 0;
volatile uint32_t pulseBase1 = 0;       // compteurs a la fin du dernier calcul
volatile uint32_t pulseBase2 = 0;

volatile uint32_t rpm1 = 0;             // RPM calcules canal 1
volatile uint32_t rpm2 = 0;             // RPM calcules canal 2

volatile bool simActive1 = false;       // simulation active canal 1
volatile bool simActive2 = false;       // simulation active canal 2

// ============================================================================
// Timer1 pour la generation des sorties
// ============================================================================
// Timer1 ESP8266 : horloge 80MHz, preScaler DIV16 -> 5MHz, compteur 16 bits.
// ISR a 10 kHz (100 us) : chaque tick decremente un diviseur logiciel par
// canal ; a zero, la sortie bascule et le diviseur est recharge. La frequence
// de sortie est ainsi quantifiee par pas de 100 us, jitter borne a +/-1 tick.
// L'ISR est en RAM (IRAM_ATTR) et n'appelle aucune fonction flash : aucune
// interference possible avec le WiFi, meme sous charge intense.

#define TIMER1_FREQ       10000         // 10 kHz ISR
#define TIMER1_PERIOD_US  (1000000UL / TIMER1_FREQ)  // 100 us

// Comptes de division pour chaque canal (mis a jour par le loop principal)
volatile uint16_t divCount1 = 0;        // nombre de periodes ISR avant toggle
volatile uint16_t divCount2 = 0;
volatile uint16_t divAccum1 = 0;        // valeur rechargee a chaque toggle
volatile uint16_t divAccum2 = 0;
volatile bool outState1 = false;
volatile bool outState2 = false;

// ============================================================================
// Ticker pour le calcul des RPM (toutes les 500 ms)
// ============================================================================
Ticker rpmTicker;
Ticker ledTicker;

// ============================================================================
// Serveur web
// ============================================================================
ESP8266WebServer server(80);

// ============================================================================
// Prototypes
// ============================================================================
void IRAM_ATTR isrTach1();
void IRAM_ATTR isrTach2();
void IRAM_ATTR timer1ISR();
void calculateRPM();
void updateSimulationFrequencies();
void updateLED();
void saveConfig();
void loadConfig();
void handleRoot();
void handleStatus();
void handleConfig();
void handleWiFiScan();
void handleWiFiConnect();
void handleNotFound();
void startWiFi();

// ============================================================================
// Setup
// ============================================================================
void setup() {
  Serial.begin(115200);
  Serial.println("\n\n=== Deye Fan Tach Simulator ===");

  // Initialisation EEPROM
  EEPROM.begin(EEPROM_SIZE);
  loadConfig();

  // Configuration des broches
  pinMode(PIN_TACH_OUT_1, OUTPUT);
  pinMode(PIN_TACH_OUT_2, OUTPUT);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH); // LED eteinte (active LOW)
  // Sorties tach au repos : GPIO bas = transistor NPN coupe = broche tach
  // Deye liberee par son pull-up (etat ouvert, comme un open-collector).
  digitalWrite(PIN_TACH_OUT_1, LOW);
  digitalWrite(PIN_TACH_OUT_2, LOW);

  // Interrupts sur les entrees tach (front descendant)
  // L'optocoupleur de sortie presente un comportement open-collector avec
  // resistance de pull-up externe 10k vers 3.3V (voir SCHEMA.md) :
  // entree en mode simple INPUT, pas de pull-up interne.
  pinMode(PIN_TACH_IN_1, INPUT);
  pinMode(PIN_TACH_IN_2, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_IN_1), isrTach1, FALLING);
  attachInterrupt(digitalPinToInterrupt(PIN_TACH_IN_2), isrTach2, FALLING);

  // Timer1 pour la generation des sorties
  // horloge 80MHz, DIV16 -> 5MHz, compteur 16 bits
  // ISR a 10 kHz : 5MHz / 10kHz = 500 -> valeur de recharge = 500 - 1
  timer1_isr_init();
  timer1_attachInterrupt(timer1ISR);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_LOOP);
  timer1_write(500 - 1);

  // Ticker pour le calcul des RPM (500 ms)
  rpmTicker.attach(0.5, calculateRPM);

  // Ticker pour la LED (100 ms)
  ledTicker.attach(0.1, updateLED);

  // Demarrage WiFi
  startWiFi();

  Serial.println("Initialisation terminee.");
}

// ============================================================================
// Loop principal
// ============================================================================
void loop() {
  server.handleClient();
  MDNS.update();

  // Mise a jour des frequences de simulation (toutes les 100 ms)
  static uint32_t lastUpdate = 0;
  if (millis() - lastUpdate > 100) {
    lastUpdate = millis();
    updateSimulationFrequencies();
  }

  delay(1);
}

// ============================================================================
// ISR : lecture des fronts tach (open-collector, front descendant)
// ESP.getCycleCount() lit un compteur materiel : utilisable dans un ISR,
// sans acces flash (compatible cache desactive pendant le WiFi).
// ============================================================================
void IRAM_ATTR isrTach1() {
  pulseCount1++;
  lastPulseCycles1 = ESP.getCycleCount(); // horloge CPU 80MHz, sans flash
}

void IRAM_ATTR isrTach2() {
  pulseCount2++;
  lastPulseCycles2 = ESP.getCycleCount();
}

// ============================================================================
// ISR : Timer1 - generation des sorties tach
// Ecriture directe des registres GPIO (GPO/GPOS/GPOC) : rapide et sur,
// executee avec le cache flash desactive pendant que le WiFi tourne.
// ============================================================================
static const uint8_t GPIO_BIT_OUT1 = 1 << 14; // D5 = GPIO14
static const uint8_t GPIO_BIT_OUT2 = 1 << 12; // D6 = GPIO12

void IRAM_ATTR timer1ISR() {
  // Canal 1
  if (simActive1 && divCount1 > 0) {
    if (--divCount1 == 0) {
      outState1 = !outState1;
      // Ecriture atomique : GPO = 1 active l'ecriture du bit, GPOS/GPOC
      // definissent le niveau. Une seule ecriture par registre, pas de
      // lecture-modification (securise contre les writes concurrents).
      if (outState1) { GPOS = GPIO_BIT_OUT1; GPOC = 0; }
      else           { GPOC = GPIO_BIT_OUT1; GPOS = 0; }
      divCount1 = (divAccum1 > 0) ? divAccum1 : 1;
    }
  }

  // Canal 2
  if (simActive2 && divCount2 > 0) {
    if (--divCount2 == 0) {
      outState2 = !outState2;
      if (outState2) { GPOS = GPIO_BIT_OUT2; GPOC = 0; }
      else           { GPOC = GPIO_BIT_OUT2; GPOS = 0; }
      divCount2 = (divAccum2 > 0) ? divAccum2 : 1;
    }
  }
}

// ============================================================================
// Calcul des RPM (appele toutes les 500 ms par le Ticker)
// ============================================================================
void calculateRPM() {
  // Lecture atomique des compteurs (32 bits : lecture unique sur ESP8266).
  // Les compteurs ne sont jamais remis a zero : on calcule la difference
  // avec la valeur du calcul precedent, ce qui evite de perdre un front
  // pendant la lecture.
  uint32_t count1 = pulseCount1;
  uint32_t count2 = pulseCount2;
  uint32_t lastCycles1 = lastPulseCycles1;
  uint32_t lastCycles2 = lastPulseCycles2;

  uint32_t delta1 = count1 - pulseBase1;
  uint32_t delta2 = count2 - pulseBase2;
  pulseBase1 = count1;
  pulseBase2 = count2;

  // Calcul des RPM sur la fenetre de 500 ms :
  // 2 impulsions par tour -> RPM = (delta / 2) * (60 / 0.5) = delta * 60
  rpm1 = delta1 * 60;
  rpm2 = delta2 * 60;

  // Detection d'activite : si un front a ete capture dans les 2 dernieres
  // secondes. Horloge en cycles CPU (80 MHz) : 2 s = 160 000 000 cycles.
  // (La frequence CPU peut varier legerement avec le dynamic frequency
  // scaling du ESP8266 : la fenetre est approximative, sans impact.)
  uint32_t now = ESP.getCycleCount();
  simActive1 = (lastCycles1 > 0) && ((now - lastCycles1) < 160000000UL);
  simActive2 = (lastCycles2 > 0) && ((now - lastCycles2) < 160000000UL);

  // Mise a jour des frequences de simulation
  updateSimulationFrequencies();
}

// ============================================================================
// Mise a jour des frequences de simulation
// ============================================================================
void updateSimulationFrequencies() {
  // Frequence de sortie = (RPM / 60) * 2 * ratio
  // Exemple : RPM=1000, ratio=2.5 -> f = (1000/60)*2*2.5 = 83.33 Hz
  // Periode = 1/f, toggle every period/2
  // En ticks Timer1 (100 us) : toggle every (period/2) / 100us
  // Note : lecture des volatiles en une seule fois pour eviter les incoherences

  uint32_t r1 = rpm1;
  uint32_t r2 = rpm2;
  bool a1 = simActive1;
  bool a2 = simActive2;

  // Mise a jour atomique des diviseurs : interruptions desactivees le temps
  // d'ecrire les nouvelles valeurs, pour qu'un ISR ne prenne jamais un
  // diviseur incoherent en plein milieu d'une mise a jour.
  // divCount n'est recharge que si la valeur a change : sinon on laisse
  // l'ISR continuer son cycle en cours (evite d'etirer la demi-periode).
  noInterrupts();

  if (r1 > 0 && a1) {
    float freq = ((float)r1 / 60.0) * 2.0 * config.ratio1;
    if (freq > 0) {
      float halfPeriodUs = 500000.0 / freq; // demi-periode en us
      uint16_t ticks = (uint16_t)(halfPeriodUs / 100.0); // en ticks de 100us
      if (ticks < 1) ticks = 1;
      if (ticks != divAccum1) {
        divAccum1 = ticks;
        divCount1 = ticks;
      }
    }
  } else {
    simActive1 = false;
    // Sortie au repos : GPIO bas = transistor NPN coupe = broche tach Deye
    // liberee par son pull-up interne (etat ouvert, comme un open-collector)
    GPOC = GPIO_BIT_OUT1; GPOS = 0;
  }

  if (r2 > 0 && a2) {
    float freq = ((float)r2 / 60.0) * 2.0 * config.ratio2;
    if (freq > 0) {
      float halfPeriodUs = 500000.0 / freq;
      uint16_t ticks = (uint16_t)(halfPeriodUs / 100.0);
      if (ticks < 1) ticks = 1;
      if (ticks != divAccum2) {
        divAccum2 = ticks;
        divCount2 = ticks;
      }
    }
  } else {
    simActive2 = false;
    GPOC = GPIO_BIT_OUT2; GPOS = 0;
  }

  interrupts();
}

// ============================================================================
// LED de statut
// ============================================================================
void updateLED() {
  // Si simulation active sur au moins un canal : clignotement rapide
  // Si attente signal : fixe
  // Si pas d'alimentation : eteinte (gere par l'alim)

  if (simActive1 || simActive2) {
    // Clignotement rapide (5 Hz) : on toggle toutes les 100 ms
    static bool ledState = false;
    ledState = !ledState;
    digitalWrite(PIN_LED, ledState ? LOW : HIGH);
  } else {
    // Fixe : allumee
    digitalWrite(PIN_LED, LOW);
  }
}

// ============================================================================
// Gestion EEPROM
// ============================================================================
void loadConfig() {
  EEPROM.get(0, config);
  // Verification : magic + somme de controle
  uint16_t sum = 0;
  const uint8_t* p = (const uint8_t*)&config;
  for (size_t i = 0; i < sizeof(Config) - sizeof(uint16_t); i++) {
    sum += p[i];
  }
  if (config.magic != EEPROM_MAGIC || config.checksum != sum) {
    // Premiere initialisation ou EEPROM corrompue
    Serial.println("EEPROM vide ou corrompue, initialisation par defaut.");
    config.magic = EEPROM_MAGIC;
    config.ratio1 = 2.0;
    config.ratio2 = 2.0;
    config.wifi_ssid[0] = 0;
    config.wifi_pass[0] = 0;
    saveConfig();
  }
  Serial.printf("Config chargee : ratio1=%.2f, ratio2=%.2f\n", config.ratio1, config.ratio2);
}

void saveConfig() {
  // Somme de controle : somme des octets de la structure (hors checksum),
  // detecte les EEPROM corrompues ou ecrites en partie (coupure alim).
  uint16_t sum = 0;
  const uint8_t* p = (const uint8_t*)&config;
  for (size_t i = 0; i < sizeof(Config) - sizeof(uint16_t); i++) {
    sum += p[i];
  }
  config.checksum = sum;
  EEPROM.put(0, config);
  EEPROM.commit();
  Serial.println("Config sauvegardee.");
}

// ============================================================================
// WiFi : demarrage AP + STA
// ============================================================================
void startWiFi() {
  WiFi.mode(WIFI_AP_STA);

  // Point d'acces
  WiFi.softAP("DeyeFanSim", "deye1234");
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());

  // Station (si SSID configure)
  if (strlen(config.wifi_ssid) > 0) {
    WiFi.begin(config.wifi_ssid, config.wifi_pass);
    Serial.print("Connexion a ");
    Serial.print(config.wifi_ssid);
    Serial.print("... ");

    uint8_t retries = 0;
    while (WiFi.status() != WL_CONNECTED && retries < 10) {
      delay(500);
      Serial.print(".");
      retries++;
    }
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println();
      Serial.print("STA IP: ");
      Serial.println(WiFi.localIP());
    } else {
      Serial.println("\nEchec connexion STA, AP seul.");
    }
  }

  // mDNS
  if (MDNS.begin("deyefansim")) {
    Serial.println("mDNS: http://deyefansim.local");
  }

  // Routes du serveur web
  server.on("/", handleRoot);
  server.on("/status", handleStatus);
  server.on("/config", handleConfig);
  server.on("/wifiscan", handleWiFiScan);
  server.on("/wificonnect", handleWiFiConnect);
  server.onNotFound(handleNotFound);

  server.begin();
  Serial.println("Serveur web demarre.");
}

// ============================================================================
// Page principale
// ============================================================================
void handleRoot() {
  String html = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Deye Fan Simulator</title>
  <style>
    body { font-family: Arial, sans-serif; margin: 20px; background: #f0f0f0; }
    .card { background: white; padding: 20px; margin: 10px 0; border-radius: 8px; box-shadow: 0 2px 4px rgba(0,0,0,0.1); }
    h1 { color: #333; }
    h2 { color: #666; font-size: 1.2em; }
    .rpm { font-size: 2em; font-weight: bold; color: #007bff; }
    .ratio { font-size: 1.5em; color: #28a745; }
    input[type="number"] { width: 80px; padding: 5px; font-size: 1em; }
    button { padding: 10px 20px; font-size: 1em; background: #007bff; color: white; border: none; border-radius: 4px; cursor: pointer; }
    button:hover { background: #0056b3; }
    .status { display: inline-block; width: 12px; height: 12px; border-radius: 50%; margin-right: 5px; }
    .status.active { background: #28a745; }
    .status.waiting { background: #ffc107; }
    .status.off { background: #dc3545; }
    table { width: 100%; border-collapse: collapse; }
    td, th { padding: 8px; text-align: left; border-bottom: 1px solid #ddd; }
    .wifi-list { max-height: 200px; overflow-y: auto; }
    .wifi-item { padding: 5px; cursor: pointer; border-bottom: 1px solid #eee; }
    .wifi-item:hover { background: #f0f0f0; }
  </style>
</head>
<body>
  <h1>Deye Fan Tach Simulator</h1>

  <div class="card">
    <h2>Canal 1 (Noctua 9cm)</h2>
    <table>
      <tr>
        <td><span class="status" id="status1"></span> RPM lus :</td>
        <td class="rpm" id="rpm1">--</td>
      </tr>
      <tr>
        <td>RPM simules :</td>
        <td class="ratio" id="sim1">--</td>
      </tr>
      <tr>
        <td>Ratio :</td>
        <td><input type="number" id="ratio1" step="0.1" min="1" max="10" value="2.0"> <button onclick="saveRatio()">Sauver</button></td>
      </tr>
    </table>
  </div>

  <div class="card">
    <h2>Canal 2 (Noctua 6cm)</h2>
    <table>
      <tr>
        <td><span class="status" id="status2"></span> RPM lus :</td>
        <td class="rpm" id="rpm2">--</td>
      </tr>
      <tr>
        <td>RPM simules :</td>
        <td class="ratio" id="sim2">--</td>
      </tr>
      <tr>
        <td>Ratio :</td>
        <td><input type="number" id="ratio2" step="0.1" min="1" max="10" value="2.0"> <button onclick="saveRatio()">Sauver</button></td>
      </tr>
    </table>
  </div>

  <div class="card">
    <h2>WiFi</h2>
    <p>AP : <strong>DeyeFanSim</strong> / deye1234</p>
    <button onclick="scanWiFi()">Scanner les reseaux</button>
    <div class="wifi-list" id="wifiList"></div>
    <hr>
    <input type="text" id="ssid" placeholder="SSID">
    <input type="password" id="pass" placeholder="Mot de passe">
    <button onclick="connectWiFi()">Connecter</button>
  </div>

  <script>
    function updateStatus() {
      fetch('/status')
        .then(r => r.json())
        .then(data => {
          document.getElementById('rpm1').textContent = data.rpm1;
          document.getElementById('rpm2').textContent = data.rpm2;
          document.getElementById('sim1').textContent = data.sim1;
          document.getElementById('sim2').textContent = data.sim2;
          document.getElementById('ratio1').value = data.ratio1;
          document.getElementById('ratio2').value = data.ratio2;

          var s1 = document.getElementById('status1');
          var s2 = document.getElementById('status2');
          s1.className = 'status ' + (data.active1 ? 'active' : 'waiting');
          s2.className = 'status ' + (data.active2 ? 'active' : 'waiting');
        })
        .catch(e => console.error(e));
    }

    function saveRatio() {
      var r1 = document.getElementById('ratio1').value;
      var r2 = document.getElementById('ratio2').value;
      fetch('/config?ratio1=' + r1 + '&ratio2=' + r2)
        .then(r => r.text())
        .then(t => alert(t))
        .catch(e => alert('Erreur: ' + e));
    }

    function scanWiFi() {
      fetch('/wifiscan')
        .then(r => r.json())
        .then(networks => {
          var list = document.getElementById('wifiList');
          list.innerHTML = '';
          networks.forEach(n => {
            var div = document.createElement('div');
            div.className = 'wifi-item';
            div.textContent = n.ssid + ' (' + n.rssi + ' dBm)';
            div.onclick = () => {
              document.getElementById('ssid').value = n.ssid;
            };
            list.appendChild(div);
          });
        })
        .catch(e => alert('Erreur scan: ' + e));
    }

    function connectWiFi() {
      var ssid = document.getElementById('ssid').value;
      var pass = document.getElementById('pass').value;
      fetch('/wificonnect?ssid=' + encodeURIComponent(ssid) + '&pass=' + encodeURIComponent(pass))
        .then(r => r.text())
        .then(t => alert(t))
        .catch(e => alert('Erreur: ' + e));
    }

    setInterval(updateStatus, 1000);
    updateStatus();
  </script>
</body>
</html>
  )rawliteral";

  server.send(200, "text/html", html);
}

// ============================================================================
// API : statut temps reel (JSON construit a la main, pas de dependance)
// ============================================================================
void handleStatus() {
  String response;
  response.reserve(220);
  response += "{\"rpm1\":";
  response += rpm1;
  response += ",\"rpm2\":";
  response += rpm2;
  response += ",\"sim1\":";
  response += (uint32_t)(rpm1 * config.ratio1);
  response += ",\"sim2\":";
  response += (uint32_t)(rpm2 * config.ratio2);
  response += ",\"ratio1\":";
  response += String(config.ratio1, 2);
  response += ",\"ratio2\":";
  response += String(config.ratio2, 2);
  response += ",\"active1\":";
  response += simActive1 ? "true" : "false";
  response += ",\"active2\":";
  response += simActive2 ? "true" : "false";
  response += "}";
  server.send(200, "application/json", response);
}

// ============================================================================
// API : configuration des ratios
// ============================================================================
void handleConfig() {
  bool ok = true;
  if (server.hasArg("ratio1")) {
    float r = server.arg("ratio1").toFloat();
    if (r >= 1.0 && r <= 10.0) config.ratio1 = r;
    else ok = false;
  }
  if (server.hasArg("ratio2")) {
    float r = server.arg("ratio2").toFloat();
    if (r >= 1.0 && r <= 10.0) config.ratio2 = r;
    else ok = false;
  }
  if (!ok) {
    server.send(400, "text/plain", "Ratio hors limites (1.0 a 10.0)");
    return;
  }
  saveConfig();
  server.send(200, "text/plain", "OK");
}

// ============================================================================
// API : scan WiFi (JSON construit a la main)
// ============================================================================
void handleWiFiScan() {
  int n = WiFi.scanNetworks();
  String response = "[";
  for (int i = 0; i < n; i++) {
    if (i > 0) response += ",";
    response += "{\"ssid\":\"";
    // Echappement des caracteres speciaux JSON dans le SSID
    String ssid = WiFi.SSID(i);
    ssid.replace("\\", "\\\\");
    ssid.replace("\"", "\\\"");
    ssid.replace("\n", "\\n");
    ssid.replace("\r", "\\r");
    ssid.replace("\t", "\\t");
    response += ssid;
    response += "\",\"rssi\":";
    response += WiFi.RSSI(i);
    response += "}";
  }
  response += "]";
  WiFi.scanDelete();
  server.send(200, "application/json", response);
}

// ============================================================================
// API : connexion WiFi
// ============================================================================
void handleWiFiConnect() {
  if (!server.hasArg("ssid")) {
    server.send(400, "text/plain", "SSID manquant");
    return;
  }

  String ssid = server.arg("ssid");
  String pass = server.hasArg("pass") ? server.arg("pass") : "";

  if (ssid.length() > 32 || pass.length() > 64) {
    server.send(400, "text/plain", "SSID ou mot de passe trop long");
    return;
  }

  ssid.toCharArray(config.wifi_ssid, sizeof(config.wifi_ssid));
  pass.toCharArray(config.wifi_pass, sizeof(config.wifi_pass));
  saveConfig();

  // Reponse envoyee avant de lancer la connexion : le scan/scan reseau
  // bloque le CPU, on evite un timeout cote client.
  server.send(200, "text/plain", "Connexion en cours...");

  WiFi.begin(ssid.c_str(), pass.c_str());
}

// ============================================================================
// 404
// ============================================================================
void handleNotFound() {
  server.send(404, "text/plain", "Not found");
}
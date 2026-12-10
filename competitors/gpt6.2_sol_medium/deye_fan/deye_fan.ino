/*
 * Deye / deux tachymètres Noctua — LOLIN(WEMOS) D1 mini, ESP8266 core 3.1.2.
 * D1/GPIO5 : entrée 9 cm       D5/GPIO14 : base NPN de la sortie 9 cm
 * D2/GPIO4 : entrée 6 cm       D6/GPIO12 : base NPN de la sortie 6 cm
 * D4/GPIO2 : LED embarquée active à l'état bas.
 * Lire SCHEMA.md avant le raccordement. Timer1 est réservé à ce sketch.
 * Les ISR en IRAM évitent la dépendance à loop(), sans garantir la latence
 * d'interruption face au SDK Wi-Fi et aux écritures flash.
 */
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <LittleFS.h>
#include <stddef.h>
#include "tach_engine.h"

constexpr uint8_t IN9 = D1, IN6 = D2, OUT9 = D5, OUT6 = D6;
constexpr uint32_t MASK9 = 1UL << OUT9, MASK6 = 1UL << OUT6;
constexpr uint32_t LED_MASK = 1UL << D4;
static volatile tach::Channel channels[2]{};

static void IRAM_ATTR capture9() { tach::capture(channels[0], micros()); }
static void IRAM_ATTR capture6() { tach::capture(channels[1], micros()); }

static void IRAM_ATTR scheduleTach() {
  const uint32_t now = micros();
  const bool old9 = channels[0].sink, old6 = channels[1].sink;
  const uint32_t wait9 = tach::step(channels[0], now);
  const uint32_t wait6 = tach::step(channels[1], now);
  const bool new9 = channels[0].sink, new6 = channels[1].sink;
  // Registres W1TS/W1TC : pas de lecture-modification-écriture des GPIO.
  const uint32_t set = (new9 && !old9 ? MASK9 : 0) | (new6 && !old6 ? MASK6 : 0);
  const uint32_t clear = (old9 && !new9 ? MASK9 : 0) | (old6 && !new6 ? MASK6 : 0);
  if (set) GPOS = set;
  if (clear) GPOC = clear;
  if (channels[0].running || channels[1].running) GPOC = LED_MASK;
  else GPOS = LED_MASK;

  // ARMEMENT one-shot vers le prochain front ou vers l'expiration du tach.
  // Soustraire le temps écoulé dans l'ISR; limiter à 10 us en cas de retard.
  const uint32_t wait = wait9 < wait6 ? wait9 : wait6;
  const uint32_t cost = micros() - now;
  timer1_write((wait > cost + 10 ? wait - cost : 10) * 5);
}

constexpr uint32_t CONFIG_VERSION = 0x44590101;
static const char CONFIG_FILE[] = "/deye.cfg";
static const char TEMP_FILE[] = "/deye.tmp";
static const char REALM[] = "Deye tach";
struct Config {
  uint32_t version;
  uint16_t ratio[2];
  char apSsid[33], apKey[64], staSsid[33], staKey[65], adminKey[25];
  uint32_t crc;
};
// Déclarations explicites : le préprocesseur Arduino ne doit pas générer
// ces prototypes avant la définition de Config.
static uint32_t configCrc(const Config& value);
static bool readConfig(const char* path, Config& value);
static bool saveConfig(Config& value);

static Config config{};
static ESP8266WebServer web(80);
static bool fsReady = false, changeAP = false, changeSTA = false;
static bool apOK = false;
static uint32_t applyAfter = 0;

static uint32_t configCrc(const Config& value) {
  const uint8_t* bytes = reinterpret_cast<const uint8_t*>(&value);
  uint32_t crc = 0xffffffff;
  for (size_t i = 0; i < offsetof(Config, crc); ++i) {
    crc ^= bytes[i];
    for (uint8_t bit = 0; bit < 8; ++bit)
      crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320UL : 0);
  }
  return ~crc;
}

static bool readConfig(const char* path, Config& value) {
  File f = LittleFS.open(path, "r");
  if (!f || f.size() != sizeof(value) ||
      f.read(reinterpret_cast<uint8_t*>(&value), sizeof(value)) != int(sizeof(value)))
    return false;
  if (value.version != CONFIG_VERSION || value.crc != configCrc(value)) return false;
  return value.ratio[0] >= tach::MIN_RATIO && value.ratio[0] <= tach::MAX_RATIO &&
         value.ratio[1] >= tach::MIN_RATIO && value.ratio[1] <= tach::MAX_RATIO &&
         value.apSsid[0] && !value.apSsid[32] &&
         !value.apKey[63] && strlen(value.apKey) >= 8 &&
         !value.staSsid[32] && !value.staKey[64] &&
         !value.adminKey[24] && strlen(value.adminKey) == 24;
}

static bool saveConfig(Config& value) {
  if (!fsReady) return false;
  value.crc = configCrc(value);
  File f = LittleFS.open(TEMP_FILE, "w");
  if (!f) return false;
  const bool written = f.write(reinterpret_cast<const uint8_t*>(&value), sizeof(value)) ==
                       sizeof(value);
  f.close();
  Config checked{};
  // Renommage par LittleFS sans effacer au préalable le fichier engagé.
  return written && readConfig(TEMP_FILE, checked) && checked.crc == value.crc &&
         LittleFS.rename(TEMP_FILE, CONFIG_FILE);
}

static void randomKey(char* key) {
  uint8_t randomBytes[12];
  ESP.random(randomBytes, sizeof(randomBytes));
  for (size_t i = 0; i < sizeof(randomBytes); ++i)
    snprintf(key + i * 2, 3, "%02x", unsigned(randomBytes[i]));
}

static void loadConfig() {
  // Sur flash vierge, LittleFS initialise sa partition au premier démarrage.
  fsReady = LittleFS.begin();
  if (fsReady && readConfig(CONFIG_FILE, config)) return;
  memset(&config, 0, sizeof(config));
  config.version = CONFIG_VERSION;
  config.ratio[0] = config.ratio[1] = 100;
  snprintf(config.apSsid, sizeof(config.apSsid), "Deye-Tach-%06lx",
           (unsigned long)ESP.getChipId());
  randomKey(config.apKey);
  randomKey(config.adminKey);
  if (!saveConfig(config))
    Serial.println(F("Configuration non persistante : verifier la partition LittleFS."));
}

static void applyRatios() {
  const uint16_t nine = tach::ratioScale(config.ratio[0]);
  const uint16_t six = tach::ratioScale(config.ratio[1]);
  noInterrupts();
  channels[0].scale = nine;
  channels[1].scale = six;
  interrupts();
}

static void applyWiFi(bool ap, bool sta) {
  if (ap) {
    apOK = WiFi.softAP(config.apSsid, config.apKey);
    if (!apOK) Serial.println(F("Impossible de demarrer le point d'acces."));
    else Serial.printf("AP %s (%s)\n", config.apSsid, WiFi.softAPIP().toString().c_str());
  }
  if (sta) {
    WiFi.disconnect(false);
    if (config.staSsid[0])
      WiFi.begin(config.staSsid, config.staKey[0] ? config.staKey : nullptr);
  }
}

static const char PAGE[] PROGMEM = R"HTML(<!doctype html>
<html lang="fr"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>Deye – tachymètres</title>
<style>
body{font:1rem system-ui;max-width:45rem;margin:2rem auto;padding:0 1rem}
fieldset{margin:1rem 0} label{display:block;margin:.5rem 0}
input{max-width:100%;box-sizing:border-box} pre{white-space:pre-wrap}
</style>
<h1>Tachymètres Deye</h1>
<pre id="live" aria-live="off">Chargement…</pre>
<form id="form">
<fieldset><legend>Ratios</legend>
<label>9 cm <input name="r9" type="number" min=".5" max="8" step=".01" required></label>
<label>6 cm <input name="r6" type="number" min=".5" max="8" step=".01" required></label>
</fieldset>
<fieldset><legend>Wi-Fi local</legend>
<label>Nom du point d’accès <input name="ap" maxlength="32" required></label>
<label>Nouveau mot de passe AP <input name="apk" type="password" maxlength="63" placeholder="Vide = conserver"></label>
<label>Réseau Wi-Fi (STA) <input name="sta" maxlength="32" placeholder="Vide = désactivé"></label>
<label>Mot de passe STA <input name="stak" type="password" maxlength="64" placeholder="Vide = conserver si même SSID"></label>
<label><input name="open" type="checkbox" value="1"> Réseau STA ouvert (effacer sa clé)</label>
</fieldset>
<button id="save" disabled>Enregistrer</button>
<p id="msg" role="status"></p>
</form>
<script>
const $ = id => document.getElementById(id);
const form = $('form'), field = name => form.elements.namedItem(name);
async function get(path) {
  const response = await fetch(path, {cache:'no-store'});
  if (!response.ok) throw Error(response.status);
  return response.json();
}
async function load() {
  const c = await get('/config');
  for (const k of ['r9','r6','ap','sta']) field(k).value = c[k];
  $('save').disabled = false;
}
let saving = false;
form.addEventListener('submit', async e => {
  e.preventDefault(); if (saving) return;
  saving = $('save').disabled = true;
  try {
    const r = await fetch('/config', {method:'POST',
      headers:{'X-Deye-Config':'1'}, body:new URLSearchParams(new FormData(form))});
    $('msg').textContent = await r.text();
    if (r.ok) {
      field('apk').value = field('stak').value = '';
      field('open').checked = false;
    }
  } catch(e) { $('msg').textContent = 'Connexion perdue : vérifiez la configuration après reconnexion.'; }
  finally { saving = $('save').disabled = false; }
});
async function poll() {
  try {
    if (!saving) {
      const m = await get('/metrics');
      $('live').textContent = m.channels.map((c,i) =>
        (i ? '6 cm' : '9 cm') + ' : ' + c.input + ' tr/min lus · ' +
        (c.active && !c.output ? 'démarrage' : c.output + ' tr/min simulés') +
        ' · ' + (c.active ? 'actif' : 'attente') + ' · recalages : ' + c.resyncs
      ).join('\n') + '\nAP : ' + m.ap + ' · STA : ' + m.sta;
    }
  } catch(e) { $('live').textContent = 'Mesures indisponibles : reconnexion en cours.'; }
  finally { setTimeout(poll, 750); }
}
load().catch(() => { $('msg').textContent = 'Configuration indisponible : rechargez la page.'; });
poll();
</script></html>)HTML";

static bool authorized() {
  web.sendHeader("Cache-Control", "no-store");
  if (web.authenticate("admin", config.adminKey)) return true;
  web.requestAuthentication(DIGEST_AUTH, REALM, "Authentification requise");
  return false;
}

static String quoteJson(const char* s) {
  String out = "\"";
  while (*s) {
    const uint8_t c = *s++;
    if (c == '"' || c == '\\') out += '\\';
    if (c < 32) {
      char escaped[7];
      snprintf(escaped, sizeof(escaped), "\\u%04x", unsigned(c));
      out += escaped;
    } else out += char(c);
  }
  out += '"';
  return out;
}

static void getConfig() {
  if (!authorized()) return;
  String json = F("{\"r9\":");
  json += String(config.ratio[0] / 100.0, 2);
  json += F(",\"r6\":");
  json += String(config.ratio[1] / 100.0, 2);
  json += F(",\"ap\":");
  json += quoteJson(config.apSsid);
  json += F(",\"sta\":");
  json += quoteJson(config.staSsid);
  json += '}';
  web.send(200, "application/json", json);
}

static uint32_t rpm(uint32_t period) {
  return period ? (30000000UL + period / 2) / period : 0;
}

static void getMetrics() {
  if (!authorized()) return;
  uint32_t input[2], output[2], resyncs[2];
  bool active[2];
  noInterrupts();
  for (uint8_t i = 0; i < 2; ++i) {
    input[i] = channels[i].samples == 2 ? channels[i].estimate : 0;
    active[i] = channels[i].running;
    output[i] = active[i] ? channels[i].outputPeriod : 0;
    resyncs[i] = channels[i].resyncs;
  }
  interrupts();
  const String ap = apOK ? WiFi.softAPIP().toString() : String("indisponible");
  const String sta = WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() :
                     String(config.staSsid[0] ? "hors ligne" : "désactivée");
  char json[360];
  snprintf(json, sizeof(json),
           "{\"channels\":[{\"input\":%lu,\"output\":%lu,\"active\":%s,\"resyncs\":%lu},"
           "{\"input\":%lu,\"output\":%lu,\"active\":%s,\"resyncs\":%lu}],"
           "\"ap\":\"%s\",\"sta\":\"%s\"}",
           (unsigned long)rpm(input[0]), (unsigned long)rpm(output[0]),
           active[0] ? "true" : "false", (unsigned long)resyncs[0],
           (unsigned long)rpm(input[1]), (unsigned long)rpm(output[1]),
           active[1] ? "true" : "false", (unsigned long)resyncs[1], ap.c_str(), sta.c_str());
  web.send(200, "application/json", json);
}

static bool parseRatio(const String& s, uint16_t& ratio) {
  uint16_t whole = 0, fractional = 0;
  unsigned int i = 0;
  while (i < s.length() && s[i] >= '0' && s[i] <= '9') {
    whole = whole * 10 + (s[i++] - '0');
    if (whole > 8) return false;
  }
  const bool haveWhole = i != 0;
  if (i < s.length() && s[i] == '.') {
    ++i;
    if (i >= s.length() || s[i] < '0' || s[i] > '9') return false;
    fractional = (s[i++] - '0') * 10;
    if (i < s.length() && s[i] >= '0' && s[i] <= '9') fractional += s[i++] - '0';
  } else if (!haveWhole) return false;
  ratio = whole * 100 + fractional;
  return i == s.length() && ratio >= tach::MIN_RATIO && ratio <= tach::MAX_RATIO;
}

static bool validText(const String& s, size_t maxBytes, bool ascii) {
  if (s.length() > maxBytes) return false;
  for (size_t i = 0; i < s.length(); ++i) {
    const uint8_t c = s[i];
    if (c < 32 || c == 127 || (ascii && c > 126)) return false;
  }
  return true;
}

static bool hexPSK(const String& s) {
  if (s.length() != 64) return false;
  for (unsigned int i = 0; i < s.length(); ++i) {
    const char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
          (c >= 'A' && c <= 'F'))) return false;
  }
  return true;
}

static void postConfig() {
  if (!authorized()) return;
  // Un formulaire intersite ne peut pas envoyer cet en-tête; pas de CORS.
  if (web.header("X-Deye-Config") != "1") {
    web.send(403, "text/plain", "En-tête de configuration manquant.");
    return;
  }
  if (changeAP || changeSTA) {
    web.send(409, "text/plain", "Changement Wi-Fi en cours.");
    return;
  }
  Config next = config;
  const String& ap = web.arg("ap");
  const String& apk = web.arg("apk");
  const String& sta = web.arg("sta");
  const String& stak = web.arg("stak");
  const bool openSTA = web.arg("open") == "1";
  if (!web.hasArg("ap") || !web.hasArg("sta") ||
      !parseRatio(web.arg("r9"), next.ratio[0]) || !parseRatio(web.arg("r6"), next.ratio[1]) ||
      !ap.length() || !validText(ap, 32, false) || !validText(apk, 63, true) ||
      (apk.length() && apk.length() < 8) || !validText(sta, 32, false) ||
      !validText(stak, 64, true) ||
      (stak.length() && (stak.length() < 8 || (stak.length() == 64 && !hexPSK(stak)))) ||
      (stak.length() && (openSTA || !sta.length())) ||
      (sta.length() && sta != config.staSsid && !stak.length() && !openSTA)) {
    web.send(400, "text/plain; charset=utf-8",
             "Valeurs invalides : ratios 0,50–8,00, SSID 32 octets maximum. "
             "Pour un nouveau STA, saisissez sa clé ou cochez « réseau ouvert ».");
    return;
  }
  ap.toCharArray(next.apSsid, sizeof(next.apSsid));
  if (apk.length()) apk.toCharArray(next.apKey, sizeof(next.apKey));
  sta.toCharArray(next.staSsid, sizeof(next.staSsid));
  if (openSTA || !sta.length()) memset(next.staKey, 0, sizeof(next.staKey));
  else if (stak.length()) stak.toCharArray(next.staKey, sizeof(next.staKey));

  const bool apChanged = strcmp(next.apSsid, config.apSsid) || strcmp(next.apKey, config.apKey);
  const bool staChanged = strcmp(next.staSsid, config.staSsid) || strcmp(next.staKey, config.staKey);
  const bool ratioChanged = next.ratio[0] != config.ratio[0] || next.ratio[1] != config.ratio[1];
  if ((apChanged || staChanged || ratioChanged) && !saveConfig(next)) {
    web.send(500, "text/plain; charset=utf-8", "Échec LittleFS : réglages non appliqués.");
    return;
  }
  config = next;
  if (ratioChanged) applyRatios();
  web.send(200, "text/plain; charset=utf-8", apChanged || staChanged ?
           "Enregistré. Reconnectez-vous si le point d’accès change de nom, de clé ou de canal." :
           "Réglages enregistrés.");
  changeAP = apChanged;
  changeSTA = staChanged;
  applyAfter = millis() + 800;
}

void setup() {
  // L'état bas coupe le NPN. Les résistances externes le maintiennent
  // coupé pendant le reset, avant même que les GPIO deviennent sorties.
  digitalWrite(OUT9, LOW);
  digitalWrite(OUT6, LOW);
  pinMode(OUT9, OUTPUT);
  pinMode(OUT6, OUTPUT);
  digitalWrite(D4, HIGH);
  pinMode(D4, OUTPUT);
  pinMode(IN9, INPUT);
  pinMode(IN6, INPUT);
  Serial.begin(115200);

  WiFi.persistent(false);  // une seule source de configuration : LittleFS
  WiFi.mode(WIFI_AP_STA);
  loadConfig();
  applyRatios();
  attachInterrupt(digitalPinToInterrupt(IN9), capture9, FALLING);
  attachInterrupt(digitalPinToInterrupt(IN6), capture6, FALLING);
  timer1_attachInterrupt(scheduleTach);
  timer1_enable(TIM_DIV16, TIM_EDGE, TIM_SINGLE); // 80 MHz / 16 = 5 ticks/us
  timer1_write(50);

  WiFi.setAutoReconnect(true);
  applyWiFi(true, true);
  Serial.printf("Cle AP : %s\nHTTP admin / %s (conserver ces cles hors ligne)\n",
                config.apKey, config.adminKey);
  web.collectHeaders("X-Deye-Config");
  web.on("/", HTTP_GET, [] {
    if (authorized()) web.send_P(200, PSTR("text/html; charset=utf-8"), PAGE);
  });
  web.on("/config", HTTP_GET, getConfig);
  web.on("/config", HTTP_POST, postConfig);
  web.on("/metrics", HTTP_GET, getMetrics);
  web.onNotFound([] { web.send(404, "text/plain", "Page inconnue."); });
  web.begin();
}

void loop() {
  web.handleClient();
  if ((changeAP || changeSTA) && int32_t(millis() - applyAfter) >= 0) {
    applyWiFi(changeAP, changeSTA);
    changeAP = changeSTA = false;
  }
}

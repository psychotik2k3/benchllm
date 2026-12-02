# Deye Fan Tach Simulator

Simulation du signal tach (RPM) d'un onduleur solaire **Deye SUN-8K-SG05LP1-EU-AM2-P**
pour compenser le fait que les **Noctua** (NF-A6x25-FLX 6 cm / NF-A9-FLX 9 cm) tournent
nettement plus lentement que les NMB d'origine.

## Principe

- Lecture du tach réel des 2 Noctua (2 canaux indépendants, interrupteurs GPIO hardware).
- Multiplication des RPM par un **ratio configurable par canal** (sans recompiler ni
  recâbler, via l'interface web).
- Réémission vers l'onduleur d'un tach simulé à la fréquence `rate × ratio × (outPpr/inPpr)`.
- Le PWM de sortie est généré par le **matériel (Timer1)** : il est totalement
  indépendant du WiFi, du serveur web et de toute autre tâche.
- Le WiFi fonctionne en **AP + STA simultanément**, avec paramètres persistants (EEPROM).
- La LED embarquée indique : simulation active (allumée) / en attente de signal (éteinte).
- Alimentation du Wemos depuis les connecteurs +12V des ventilateurs (OR des deux
  sources via diodes NPN). Gère le cas où les connecteurs ne sont pas alimentés en
  même temps ni à la même tension.

## Fichiers

| Fichier           | Description                                  |
|-------------------|----------------------------------------------|
| `deye_fan.ino`    | Code Arduino complet, commenté (FR)          |
| `schematics.txt`  | Schéma électronique complet (ASCII) + BOM   |

## Compilation (Arduino IDE)

1. Installez le core **Arduino-ESP8266** (≥ 2.7.0 recommandé pour `ledcAttach`).
   - *Outils → Gérer les cartes ESP8266* → installer.
2. Outils → Plaque : **Lolin Wemos D1 Mini** (ou "ESP8266 Wemos D1 Mini").
3. Outils → Port : sélectionnez votre port USB.
4. Ouvrez `deye_fan.ino` et compilez/upload.

> **Note** : le code suppose un core Arduino-ESP8266 récent (≥ 2.7.0) pour
> `ledcAttach()` / `ledcWrite()` (PWM matériel).

## Utilisation

1. Alimenter le Wemos via les connecteurs +12V (voir `schematics.txt`).
2. Se connecter au WiFi AP **`DeyeFanSim`** (mot de passe `12345678`).
3. Ouvrir le navigateur sur l'IP de l'AP (visible dans le monitor série / Serial Monitor) :
   par défaut `http://192.168.4.1`.
4. Interface web :
   - Affichage en temps réel (RPM lus / simulés) de chaque canal.
   - Configuration des ratios (canal 1 / canal 2), des impulsions/tour
     (`inPpr`, `outPpr`) et des paramètres WiFi (STA + AP).
   - **Enregistrer** persiste en EEPROM. Un changement des paramètres WiFi
     redémarre la carte pour appliquer.

## Attribution des broches

| Broche Wemos | Fonction          | Connexion                        |
|--------------|-------------------|----------------------------------|
| D1 (5)       | Entrée canal 1    | TACH Noctua 9 cm                 |
| D2 (4)       | Entrée canal 2    | TACH Noctua 6 cm                 |
| D7 (13)      | Sortie canal 1    | TACH onduleur 9 cm               |
| D8 (14)      | Sortie canal 2    | TACH onduleur 6 cm               |
| D4 (2)       | LED               | LED embarquée                    |

## Notes / hypothèses

- La broche tach de l'onduleur est supposée en **pull-up interne** (état haut
  fourni par l'onduleur). La sortie est un interrupteur basse (NPN). Si votre
  onduleur attend un signal ouvert-collecteur / pull-down, il faudra inverser
  la sortie (voir `schematics.txt`).
- La tension de la broche tach de l'onduleur (3,3 / 5 / 12 V) est inconnue ; le
  circuit gère les trois cas sans modification matérielle.
- La polarité de la LED embarquée : si votre carte inverse la LED, changez
  `LED_ON` dans le code.

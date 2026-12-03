# Deye Fan Simulator — Noctua NF-A9 / NF-A6x25 sur SUN-8K-SG05LP1-EU-AM2-P

Code : `deye_fan.ino` (carte **LOLIN(WEMOS) D1 mini**, ESP-12S, core ESP8266 Arduino ≥ 3.0, aucune librairie externe).

**Principe** : l'onduleur attend ~4500 RPM (9 cm, NMB 09225VE-12N) et ~7000 RPM
(6 cm, NMB 06025VE-12N). Les Noctua FLX tournent à ~1800 / ~3000 RPM. Le module
mesure le tach réel de chaque Noctua et re-émets vers l'onduleur un signal dont
la fréquence = tach × **ratio réglable** (défauts : ×2.50 et ×2.33), réglé via
l'interface web, persisté en flash, sans recompiler.

## Récapitulatif du matériel

| Élément | Référence / valeur |
|---|---|
| Microcontrôleur | Wemos D1 mini V2.3.0 (ESP-12S) |
| Transistors de sortie | 1 × BC547 / 2N2222 / BC337 / S8050 (NPN, TO-92) |
| Diodes d'ORing alim. | 2 × Schottky SS34 / 1N5819 (chute ~0,4 V) |
| Régulateur | 7805 + dissipateur, **ou** module buck LM2596/MP1584 (recommandé) |
| Résistances | 10 kΩ (×6), 1 kΩ (×3), 100 kΩ (×2, option) |
| Condensateurs | 470 µF/25 V, 100 nF (×4), 100 µF/16 V |
| LED | 1 × LED verte + R 1 kΩ |

## Pinout Wemos D1 mini

| Broche Wemos | GPIO | Fonction | Sens |
|---|---|---|---|
| D5 | 14 | Entrée tach Noctua 9 cm (canal A) | Noctua → ESP |
| D6 | 12 | Entrée tach Noctua 6 cm (canal B) | Noctua → ESP |
| D7 | 13 | Sortie tach simulée canal A | ESP → Deye (collecteur ouvert) |
| D8 | 15 | Sortie tach simulée canal B | ESP → Deye (collecteur ouvert) |
| D4 | 2 | LED de statut | ESP → LED |
| 5V / VIN | — | Alimentation 5 V | alim. → Wemos |
| GND | — | Masse commune | — |

> **Pourquoi D7/D8 ?** D8 (GPIO15) a un pull-down interne : le transistor de
> sortie reste bloqué pendant le boot (ligne tach Deye à son niveau haut =
> « ventilateur OK »). D7 est couvert par la R 10 kΩ base-émetteur (voir sortie).

---

## 1. Alimentation (+12 V de 2 connecteurs non synchronisés)

Chaque connecteur ventilateur du Deye fournit +12 V / GND, mais pas forcément
au même moment ni à la même tension. Deux diodes Schottky en **ORing** évitent
tout reflux d'un connecteur vers l'autre ; les masses sont communes (même PCB
onduleur).

```
 Connecteur Deye 9cm          Connecteur Deye 6cm
   +12V ────►──|──┐             +12V ────►──|──┐        (anode → cathode)
            D1 SS34│                      D2 SS34│
                   ├──── +12V_bus ────┬──────────┘
   GND ────────────┴──────────────────┴── GND commun (masse de référence)

 +12V_bus ── C1 470µF/25V ──┬── IN 7805 ── OUT ── C3 100µF/16V ── +5V → Wemos VIN
                            │                │
                            └─ C2 100nF      └─ C4 100nF
                                         GND → Wemos GND
```

- D1/D2 (Schottky) : si un seul connecteur est sous tension, il alimente seul ;
  si les deux le sont à des tensions légèrement différentes, chacune fournit
  son rail sans se décharger dans l'autre. Perte ~0,4 V : 12 V → ~11,6 V,
  encore très au-dessus du dropout du 7805 (7 V).
- 7805 + petit dissipateur : (11,6 − 5) V × 0,4 A (pic WiFi) ≈ 2,6 W.
  **Alternative recommandée** : module buck LM2596/MP1584 réglé 5 V
  (rendement ~85 %, sans chauffe). Ne pas alimenter par le port USB.
- Masse : le GND du Wemos, des Noctua et des connecteurs Deye est un seul
  plan de masse — la référence des signaux tach l'exige.

---

## 2. Circuits d'entrée — Noctua → ESP8266 (3,3 V)

Le tach Noctua est une **sortie collecteur ouvert** (2 impulsions/tour) : il ne
fournit aucune tension, il tire vers GND ou laisse flotter. Un pull-up 10 kΩ
vers 3,3 V fixe le niveau logique ; le niveau vu par la GPIO est toujours
≤ 3,3 V → aucun diviseur nécessaire, l'ESP est en sécurité quel que soit le
niveau du côté onduleur.

```
 Noctua NF-A9 #1 (blanc tach) ──┬──── D5 / GPIO14 (Wemos)
 Noctua NF-A9 #2 (tach) ────────┘    [tach du 2e ventilateur non raccordé :
                                      seul 1 des 2 Noctua est mesuré]
                                │
                               R1 10kΩ
                                │
                               +3V3 (Wemos)

 Noctua NF-A6x25 #1 (blanc) ───┬──── D6 / GPIO12
 Noctua NF-A6x25 #2 (tach) ────┘
                                │
                               R2 10kΩ
                                │
                               +3V3 (Wemos)
```

- Les pull-up internes 3,3 V du ESP (~40 kΩ) font secours si R1/R2 sont
  oubliées, mais 10 kΩ externes donnent un bord plus net contre les
  parasites du boîtier de l'onduleur.
- **Pas de condensateur sur l'entrée** : il retarderait les fronts et
  introduirait du jitter. L'anti-rebond (5 ms) est purement logiciel (ISR).
- Câblage tach en fil torsadé, loin des câbles de puissance DC.

---

## 3. Circuits de sortie — ESP8266 → Deye (niveau inconnu : 3,3/5/12 V)

Sortie en **collecteur ouvert** : l'ESP ne fait que tirer la ligne tach du
Deye à GND (état bas) ou la libérer (état haut = niveau défini par le
pull-up interne du Deye, qu'il soit de 3,3, 5 ou 12 V). Aucune adaptation
de tension n'est nécessaire, quel que soit le niveau de la broche onduleur.

```
 D7 / GPIO13 (3,3V) ── R3 1kΩ ──┬── B  Q1 (BC547 / 2N2222 / BC337 / S8050)
                                 │
                                R5 10kΩ   (base-émetteur : blocage garanti
                                 │          au boot et GPIO flottante)
                                 │
 Broche TACH connecteur ──────── C  Q1   (collecteur ouvert)
   Deye 9cm (fil blanc)          │
                                 E ── GND commun

 D8 / GPIO15 (3,3V) ── R4 1kΩ ──┬── B  Q2 (idem)
                                 │
                                R6 10kΩ
                                 │
 Broche TACH connecteur ──────── C  Q2
   Deye 6cm (fil blanc)         │
                                 E ── GND
```

- R3/R4 = 1 kΩ : 3,3 V → Ib ≈ 2,6 mA → saturation franche avec Ic ≤ ~2 mA
  (pull-up tach Deye ≥ 4,7 kΩ même en 12 V → Ic ≤ 2,6 mA). Vce(sat) < 0,3 V,
  l'onduleur voit un « 0 » valide en 3,3/5/12 V.
- **R5/R6 10 kΩ base-émetteur** : indispensables — à la remise sous tension,
  les GPIO sont flottantes avant `pinMode()` ; sans elles Q1 (D7) pourrait
  conduire de façon aléatoire et faire chuter la ligne tach (fausse alarme).
  Q2 (D8) est déjà protégée par le pull-down interne GPIO15.
- Aucun composant inductif en sortie → pas de diode de roue libre nécessaire.

---

## 4. LED de statut

```
 D4 / GPIO2 ── R7 1kΩ ──|──> LED verte ── GND
```

| Comportement LED | Signification |
|---|---|
| Fixe (allumée) | Les 2 canaux simulent activement les RPM |
| Clignote lentement (~0,4 s) | Au moins 1 canal attend son signal tach Noctua |
| Éteinte | Simulation inactive sur ce canal (dernier RPM connu conservé) |

---

## 5. Câblage complet des ventilateurs

```
 Deye 9cm ── +12V ──► NF-A9 #1 rouge ─┐   NF-A9 #2 rouge ─┐
            GND  ──► NF-A9 #1 noir ───┼─┐ NF-A9 #2 noir ──┼─┐ (masse commune)
            TACH ──► collecteur Q1 (C)│  NF-A9 #1 blanc ──┼─┴─► D5 (R1 10k→3V3)
                                      │  NF-A9 #2 blanc ──┘   (non utilisé)
 Deye 6cm ── +12V ──► NF-A6x25 #1 rouge ─┐  NF-A6x25 #2 rouge ─┐
            GND  ──► NF-A6x25 #1 noir ───┼─┐  #2 noir ─────────┼─┐
            TACH ──► collecteur Q2 (C)   │  #1 blanc ──────────┼─┴─► D6 (R2 10k→3V3)
```

Les 2 Noctua de chaque taille sont en parallèle sur +12V/GND (débit doublé) ;
un seul tach par taille est lu. Le tach non utilisé du second ventilateur
reste simplement déconnecté (sortie collecteur ouvert : inoffensive).

---

## 6. Garantie d'isolation temporelle (logiciel)

| Préoccupation | Mécanisme |
|---|---|
| Jitter HTTP/WiFi sur la sortie | Timer **matériel 1** à 100 µs + ISR `IRAM_ATTR` qui seule pilote D7/D8 (phase Q20, résolution 12,5 ns) ; le `loop()` ne touche jamais ces broches |
| Mesure tach | ISR GPIO `IRAM_ATTR` + compteur libre **timer 2** (80 MHz, inutilisé par le core) : front horodaté à ±12,5 ns ; EMA calculée dans l'ISR |
| WiFi | `WiFi.setSleep(false)` (pas de réveils DTIM), AP+STA (`WIFI_AP_STA`), reconnexion STA bornée à 10 s |
| Persistance | EEPROM (flash) écrite uniquement sur clic utilisateur, jamais en ISR |
| Perte de signal | Le timer 1 continue d'émettre le dernier RPM valide → pas d'alarme « ventilateur arrêté » |

## 7. Utilisation

1. Compiler sous Arduino IDE : carte **LOLIN(WEMOS) D1 mini**, flash 4 MB,
   `deye_fan.ino`, téléverser (D1 mini via micro-USB pendant le branchement).
2. WiFi → réseau **DEYE-FAN-xxxx** (clé `deye12345`) → `http://192.168.4.1`
   (ou l'IP STA affichée si le WiFi client est configuré).
3. Régler ratio A/B (1,00 → 10,00), SSID/cle WiFi ; tout est sauvegardé
   et rechargé à chaque redémarrage de l'onduleur.

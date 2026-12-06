# Schéma électronique — Simulateur tach Noctua pour Deye SUN-8K-SG05LP1-EU-AM2-P

> Fichier associé : `deye_fan.ino`
> Carte : Wemos D1 Mini V2.3.0 (ESP-12S)

---

## 1. Vue d'ensemble

```
Connecteur ventilateur 9 cm (Deye)      Connecteur ventilateur 6 cm (Deye)
  Pin1 GND / Pin2 +12V / Pin3 Tach        Pin1 GND / Pin2 +12V / Pin3 Tach
        │         │                            │         │
        │         └──────┬─────────┬───────────┘         │
        │                │         │                     │
        │             [D1]│      [D2]│  (diodes ORing)   │
        │                └────┬─────┘                    │
        │                     │  +12V combinés          │
        │                     ▼                         │
        │              ┌─────────────┐                  │
        │              │  BUCK 5 V   │  Mini360         │
        │              │ (5V / 0,8A) │                  │
        │              └──────┬──────┘                  │
        │                     │ 5V                     │
        │                ┌────┴─────┐                  │
        │                │  Wemos   │  5V / EN        │
        │                │ D1 mini  │                  │
        │                └──────────┘                  │
        │                                             │
   Noctua NF-A9-FLX                            Noctua NF-A6x25-FLX
   (alimenté +12V, GND commun)                 (alimenté +12V, GND commun)
```

Chaque Noctua est câblé en parallèle sur son connecteur d'origine :
+12V, GND et sa ligne tach sont conservées ; seul le ventilateur est remplacé.
Deux Noctua par canal (y-cable) si besoin de doubler le débit — dans ce cas,
les deux tach sont combinés sur la même entrée (open collector ⇒ OR-wired
naturel, la fréquence vue est celle du ventilateur le plus lent des deux,
ce qui est conservateur pour la simulation).

---

## 2. Alimentation du Wemos depuis les deux connecteurs

Les deux connecteurs ne sont pas forcément alimentés en même temps, et leurs
+12V ne doivent jamais se rétro-alimenter entre eux. Solution : **diodes de
dissipation (ORing)**.

```
Connecteur 9cm +12V ────|>|────┬─────┐
                      D1 SS34  │     │
                              ( )    ├───► VCC 12V BUS ──► Mini360 IN+
Connecteur 6cm +12V ────|>|────┘     │
                      D2 SS34        │
                                     │
GND connecteur 9cm ─────┬────────────┴─────► Mini360 IN-
GND connecteur 6cm ─────┘                 (masse commune unique)
```

### Composants alimentation

| Repère | Composant | Rôle |
|--------|-----------|------|
| D1, D2 | SS34 (ou 1N5819) | Diodes Schottky ORing : un seul connecteur peut alimenter ; empêche tout retour de courant vers un connecteur éteint |
| U1 | Mini360 (MP2307) réglé sur 5,0 V | Buck 12V→5V, rendement ~90 %, bien plus efficace qu'un 7805 |
| C1 | 100 µF / 25 V | Découplage entrée buck |
| C2, C3 | 22 µF / 10 V + 100 nF | Découplage sortie buck |
| C4 | 100 µF | Réservoir local sur le 5V du Wemos (courants RF du WiFi) |

Réglage Mini360 : avant de souder le Wemos, tourner le potentiomètre et mesurer
**5,0 V ± 0,1 V** entre 5V et GND du bornier.

Consommation : Wemos + 2 signaux ≈ 100–250 mA en crête WiFi — le Mini360
(2 A) est largement suffisant. Ne PAS alimenter les ventilateurs via le Wemos.

---

## 3. Entrées : tach Noctua → ESP8266 (×2, identiques)

Le tach Noctua est un **open collector, 2 impulsions/tour**, max 5 mA à 12 V.
La tension de la ligne tach côté Deye est inconnue (3,3 / 5 / 12 V) : le
Noctua ne fait que tirer la ligne à GND, donc on **ne se branche que sur le
côté collecteur du Noctua** et on définit nous-mêmes la tension du pull-up
(3V3). Le Noctua accepte d'abaisser n'importe quelle ligne à GND ; le Deye,
lui, lit le front.

```
                       3V3 (Wemos)
                          │
                         [R1] 10 kΩ          pull-up vers 3V3 uniquement :
                          │                  la ligne tach côté Deye peut être
Connecteur tach ─────┬────┴────► D1 (GPIO5)  à 3,3, 5 ou 12 V sans danger :
Noctua tach          │               │       le Noctua n'abaisse la ligne que
(Collecteur)        [C1] 100 nF      │       via son transistor interne,
                     │               │       isolé de notre pull-up par… 
                    GND              │       RIEN : voir note d'isolation !
                                     │
```

### ⚠ Point critique — coexistence de notre pull-up 3V3 et du tirage du Deye

Si le Deye possède déjà un pull-up interne (vers 3,3 / 5 / 12 V) sur sa broche
tach, notre pull-up 3V3 et le sien sont en parallèle : sans précaution, le
Noctua devrait abaisser un diviseur résistif et la tension basse pourrait
monter, ou du courant pourrait couler en permanence. La solution sûre et
passe-partout est **d'isoler le Noctua du Deye** : le Wemos ne lit PAS la
ligne tach du Deye, il lit la ligne tach **du Noctua** (collecteur du
transistor interne du ventilateur, qui ne voit que GND et sa propre
montée). Les deux lignes restent électriquesquement séparées :

- Ligne « Deye » : broche tach du connecteur, pull-up interne du Deye,
  branchée **uniquement** sur la sortie simulée (section 5).
- Ligne « Noctua » : fil tach du Noctua, pull-up 10 kΩ vers **3V3 du Wemos**,
  branchée **uniquement** sur l'entrée GPIO du Wemos.

Le transistor open collector du Noctua ne commute que GND : quelle que soit
la tension de l'autre ligne, il n'y a aucun échange de courant entre elles.

### Composants par canal d'entrée

| Repère | Valeur | Rôle |
|--------|--------|------|
| R1 | 10 kΩ | Pull-up du tach Noctua vers 3V3 (≈ 0,33 mA quand le Noctua tire à GND, très en-dessous des 5 mA max du Noctua) |
| C1 | 100 nF | Filtre anti-rebond / antiparasitage (τ = 1 ms avec R1, compatible avec les fronts tach > 10 ms) |
| R2 (option) | 1 kΩ | En série entre le nœud RC et la GPIO : limite tout transitoire |

Fréquences typiques : NF-A9-FLX ≈ 2000 RPM → 66 Hz ; NF-A6x25-FLX ≈ 3000 RPM
→ 100 Hz. Demi-période ≈ 5–7,5 ms ≫ τ = 1 ms + ISR rapide : aucun risque de
manquer un front.

---

## 4. Sorties : ESP8266 → broche tach du Deye (×2, identiques)

Le tach d'origine est un open collector piloté par le ventilateur : le Deye
mesure des fronts en **tirant la ligne à GND** (courant limité par son propre
pull-up interne, quelle que soit sa tension : 3,3 / 5 / 12 V). Notre sortie
doit reproduire exactement ce comportement : un **transistor NPN en open
collector** qui ne fait que court-circuiter la ligne vers GND.

```
                 Broche tach du connecteur Deye (tension inconnue : 3,3–12 V)
                          │
                          │  (pull-up interne du Deye)
                          │
              ┌───────────┴───────────┐
              │                       │
             [C]                (aucune autre connexion :
              │                  notre circuit ne fait que
        ┌─────┴─────┐             tirer cette ligne à GND)
        │ Q1  NPN   │
D5 ──[R3]──►│ base  │
  1 kΩ      │       │
GND ────────┤ emitter│
            └─────────┘
             [R4] 100 kΩ entre base et émetteur (tire la base à GND au
              démarrage, tant que la GPIO ESP8266 flotte)
```

### Choix du transistor

N'importe lequel des NPN disponibles convient (courant de collecteur
quelques mA, tension VCEO ≥ 20 V requise) :

| Transistor | VCEO | Verdict |
|------------|------|---------|
| BC547 / BC548 / BC337 / 2N3904 / 2N2222 / 2N5551 | 45–80 V | ✅ idéal |
| S8050 / SS8050 / S9013 / C1815 | 25–60 V | ✅ très bien (S8050 : courant élevé, ideal aussi) |
| S9014 / C945 / S9018 | 40–50 V | ✅ convenable |

Tous bloquent 12 V sans problème. Prendre BC547 ou 2N3904 si disponible.

### Dimensionnement

- R3 = 1 kΩ : avec 3V3 GPIO et hFE ≥ 100, sature pour un courant collecteur
  jusqu'à ≈ 3 mA — largement ce que tire un pull-up de tach d'onduleur
  (typiquement 0,1–1 mA).
- R4 = 100 kΩ : évite tout état flottant pendant le boot de l'ESP8266
  (GPIO14/GPIO12 ne sont pas des broches de boot critiques, mais la ligne
  tach du Deye ne doit jamais être tirée à GND par accident pendant le
  démarrage de l'onduleur).
- Pas de diode de roue libre nécessaire : charge purement résistive.

### Isolation galvanique ?

Non requise ici : le GND du Wemos et le GND de l'onduleur sont communes de
toute façon (les ventilateurs Noctua sont alimentés depuis les connecteurs
de l'onduleur). Le transistor NPN fournit l'adaptation de tension (3V3 →
n'importe quelle tension de pull-up Deye) et la compatibilité de niveaux.

---

## 5. Schéma complet (synthèse)

```
                         ┌────────────────────────────────────────────┐
                         │              WEMOS D1 MINI                 │
                         │                                            │
 +12V conn. 9cm ─|>|─┐   │  5V ─┬─ 5V pin        GND ── GND bus      │
   (SS34)     │  ├─┬─┼───┼──────┘                                 │
 +12V conn. 6cm ─|>|─┘   │                                            │
   (SS34)     │          │   D1 (GPIO5) ◄──┬── TACH Noctua 9cm       │
     │        │          │                 │   (10k pull-up 3V3,     │
     ▼        ▼          │                 │    100nF → GND)         │
 ┌─────────────────┐     │                 │                         │
 │ Mini360 buck    │     │   D2 (GPIO4) ◄──┴── TACH Noctua 6cm       │
 │ 12V → 5,0 V     │     │                       (idem 10k/100nF)    │
 └─────────────────┘     │                                            │
                         │   D5 (GPIO14) ──[1k]──┬── B  Q1 (BC547)   │
                         │                       │      C ──► TACH   │
                         │   D6 (GPIO12) ──[1k]──┼── B  Q2 (BC547)   │
                         │                       │      C ──► TACH   │
                         │                       │        Deye 9cm   │
                         │                       │        Deye 6cm   │
                         │   D4 (GPIO2) LED                           │
                         │   (LED embarquée, active LOW)              │
                         └────────────────────────────────────────────┘

 Q1/Q2 : émetteur → GND bus ; base-émetteur : 100 kΩ (R4)
 Collecteur Q1 → fil tach broche Deye connecteur 9 cm
 Collecteur Q2 → fil tach broche Deye connecteur 6 cm
 Le collecteur NE fait que tirer la ligne Deye à GND (comportement
 open collector identique au tach d'origine), quelle que soit la
 tension de pull-up interne du Deye (3,3 / 5 / 12 V).
```

## 6. Récapitulatif des connexions

| Wemos D1 mini | GPIO | Vers |
|---------------|------|------|
| D1 | GPIO5 | Tach Noctua 9 cm (entrée, via 10k/3V3 + 100n) |
| D2 | GPIO4 | Tach Noctua 6 cm (entrée, via 10k/3V3 + 100n) |
| D5 | GPIO14 | Base Q1 (1 kΩ) → collecteur sur tach Deye 9 cm |
| D6 | GPIO12 | Base Q2 (1 kΩ) → collecteur sur tach Deye 6 cm |
| D4 | GPIO2 | LED embarquée (statut simulation) |
| 5V | — | Sortie Mini360 (ORing des deux +12V par SS34) |
| GND | — | Masse commune : Deye, Mini360, Noctua, Wemos |

## 7. Mise en service

1. Régler le Mini360 sur 5,0 V **à vide**, puis souder le Wemos.
2. Vérifier que chaque ligne tach Noctua donne un front propre sur D1/D2
   (oscilloscope ou simple test : le RPM affiché sur la page web doit
   correspondre au RPM Noctua réel).
3. Connecter les collecteurs Q1/Q2 aux lignes tach du Deye.
4. Se connecter au WiFi ouvert `DeyeFan-Setup`, ouvrir le portail captif
   (ou http://192.168.4.1), régler les ratios et le WiFi maison.
5. Contrôler que le Deye n'affiche plus d'alarme ventilateur et que la LED
   D4 reste fixe (simulation active).
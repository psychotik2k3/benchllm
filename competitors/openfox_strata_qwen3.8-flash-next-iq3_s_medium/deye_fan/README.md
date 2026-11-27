# Simulateur de tachymetre pour Deye SUN-8K-SG05LP1-EU-AM2-P

Remplacement des ventilateurs d'origine (NMB 06025VE-12N-CL 60 mm, NMB 09225VE-12N-CU
92 mm) par des Noctua silencieux (2 x NF-A6x25-FLX + 2 x NF-A9-FLX), avec simulation du
signal tachymetrique pour que l'onduleur voie les RPM d'origine.

Fichiers :
- `deye_fan/deye_fan.ino` — code complet, carte "LOLIN(WEMOS) D1 mini R2 & mini"
- ce fichier — schema electronique complet + nomenclature + mise en service

Donnees constructeur utilisees (verifiees sur les datasheets) :

| Ventilateur | Taille | Alimentation | Vitesse nominale | Tach |
|---|---|---|---|---|
| NMB 06025VE-12N-CL | 60 x 25 mm | 12 V (plage de fonctionnement 7 – 13,2 V) | **7000 tr/min** | 2 imp./tour, collecteur ouvert |
| NMB 09225VE-12N-CU | 92 x 25 mm | 12 V | ~2900–3000 tr/min | 2 imp./tour, collecteur ouvert |
| Noctua NF-A6x25-FLX | 60 x 25 mm | 12 V | 2700 tr/min (2100 / 1600 avec LNA/ULNA) | 2 imp./tour, collecteur ouvert |
| Noctua NF-A9-FLX | 92 x 25 mm | 12 V | 1600 tr/min (1250 / 1050 avec LNA/ULNA) | 2 imp./tour, collecteur ouvert |

Ratios par defaut integres au code : canal 1 (9 cm) x **1,90**, canal 2 (6 cm) x **2,60**.

---

## Principe general

```
 connecteur        ┌─────────────┐ tach (fil blanc)     entree 3,3 V   ┌──────────────┐
 Deye  ── +12V ───┤  Noctua     ├────────┬──────────────┐              │              │
 (ventilo)  GND ──┤  (alim.)    │        │  etage NPN   │── D5/D7 ───► │   Wemos      │
            tach ─┼─────────────┘        │  niveau bas  │   (GPIO14/13)│   D1 mini    │
                  │                      └──────────────┘              │              │
                  │  tach simule ◄──────────────────────────────────── │  D1 / D2     │
                  └────────────── etage NPN collecteur ouvert          │  (GPIO5/4)   │
                                                                       └──────┬───────┘
 +12V des 2 connecteurs ──► redressement "OU" (2 diodes Schottky) ──► abaisseur 5V ──► VU/5V
```

Le Wemos **s'intercale** entre l'onduleur et chaque Noctua :
- il recupere le +12 V et le GND du connecteur Deye pour alimenter le Noctua ;
- il lit le tach du Noctua (niveau adapte a 3,3 V) ;
- il renvoie vers la broche tach du connecteur Deye un signal collecteur ouvert aux
  RPM multipliees. La broche tach du Noctua **non lu** (le 2e ventilateur de chaque
  paire) reste isolee (capuchon d'isolement) — voir section C, sinon deux tach en
  parallele faussent la mesure.

---

## A. Alimentation du Wemos (les 2 connecteurs, pas forcement alimentes pareil)

Probleme a resoudre : les deux connecteurs ventilateurs peuvent etre (1) alimentes a
des instants differents et (2) a des tensions legerement differentes. Deux sources
reunies directement se court-circuitent l'une l'autre par la plus faible.

Solution : **OU-or a diodes Schottky + abaisseur a decoupage**.

```
 Connecteur A                    Connecteur B
 +12V (rouge)                    +12V (rouge)
    │                               │
    │ fuse F1 500 mA (si             │ fuse F2 500 mA (si
    │ un seul fuse, place            │ un seul fuse, place
    │ apres D3)                      │ apres D4)
    ▼                               ▼
   ─►─ D3  SS34 (Schottky 3 A)    ─►─ D4  SS34
    │                               │
    └───────────────┬───────────────┘
                    │  Vin = max(source A, source B) − 0,3 V
                    │  La source la plus haute alimente ; les diodes empechent
                    │  tout reflux vers l'autre connecteur. Si une source
                    │  disparait (connecteur non alimente), l'autre prend le
                    │  relais sans coupure (C1 soutient pendant la bascule).
                    │
                   ┌┴┐ C1 470 µF / 25 V (faible ESR, electrolytique)
                   └┬┘ C2 100 nF ceramique au plus pres du module
                    ├──────────────┬───────────────┐
                    │         U1 Mini360 (MP1584)  │  ou LM2596 / LX365T
                    │  IN+  OUT+  GND  (reglage   │  sortie ajustee a 5,0 V
                    │  trim → sortir 5,00 V)      │  (potentiel de la masse des
                    │                             │   2 connecteurs = GND commun)
                    ├──────────────┴───┬──────────┘
                   ─┴─ C3 100 µF/10 V  │ 5 V
                    │                  ▼
                   GND  ═══════════  VU (broche 5V du Wemos, fil rouge)
```

Justifications :
- **Plage d'entree** : les NMB d'origine fonctionnent de 7 a 13,2 V ; la tension de
  sortie du Deye sur ses connecteurs ventilateurs reste donc dans cet ordre quand le
  connecteur est actif. Le Mini360 (ENTREE 4,5 – 23 V) sort 5 V en regulation jusque
  vers 6 V d'entree — tres au-dessous du plus defavorable des cas. Un LM2596 (jusqu'a
  40 V entree) convient aussi. **Ne pas utiliser de 7805** : (12−5) V x 0,3 A ≈ 2,1 W
  de pertes dans l'etouffement du boitier onduleur.
- **Consommation** : Wemos + WiFi ≈ 300–400 mA en crete a 5 V → un module 2 A a large
  marge.
- **Masse** : les GND des deux connecteurs ventilateurs et du Deye sont communs a
  l'interne ; le GND du convertisseur est relie aux GND (noirs) des deux connecteurs.
- Fuses : 500 mA rapides sur chaque rouge protege le DC-DC du Deye d'un court-circuit
  dans le montage (un seul fuse place apres l'OU suffit aussi).
- L'alimentation du Noctua lui-meme se prend sur le +12 V / GND **en amont** des diodes
  (directement sur le connecteur Deye), pas apres : le ventilateur ne doit pas etre
  alimente par l'autre connecteur.

## B. Entrees tach : Noctua → ESP8266 (tension d'entree inconnue : 3,3 / 5 / 12 V)

Le tach d'un ventilateur 3 fils est un **collecteur ouvert** : le niveau haut depend de
la tension interne du ventilateur (12 V ici) et le courant disponible est faible
(pull-up interne typ. 1 – 10 k). Un simple diviseur resistif ne va pas : le courant de
sortie du tach ne sait pas piloter une charge basse impedance, et la pull-up interne du
ventilateur vers 12 V ne sait pas tirer un diviseur a fort courant → fronts mous.

Un **etage NPN en interrupteur a la base sur resisteur serie** fonctionne quelle que
soit la tension du tach (3,3 V, 5 V ou 12 V), isole galvaniquement leGPIO de la ligne
de 12 V, et remineralise le signal :

```
 canal 1                                        canal 2
 tach Noctua 9 cm                               tach Noctua 6 cm
    │                                              │
    ├─ R1 10 kΩ ──► B Q1 (2N2222A / BC547B /       ├─ R3 10 kΩ ──► B Q3
    │              S9013 / SS8050 : hFE ≥ 200)     │              B Q3 idem
    ├─ R2 100 kΩ (base→emetteur : assure le      ├─ R4 100 kΩ
    │              blocage franc au repos)          │
 Q1 E ── GND (noir des connecteurs)            Q3 E ── GND
 Q1 C ── R5 4,7 kΩ ── +3,3 V (broche 3V3 Wemos) Q3 C ── R7 4,7 kΩ ── +3,3 V
    │                                              │
    └── C1in 10 nF vers GND (anti-parasite)        └── C4in 10 nF vers GND
    │
    └──────► D5 (GPIO14)
                    (C3 C7 100 nF de decouplage 3V3 du Wemos au plus pres)
```

Dimensionnement (le meme pour les deux canaux) :
- Tach a 3,3 V : I_B = (3,3 − 0,7)/10 k = 260 µA → avec hFE ≥ 200, saturation large
  pour piloter la pull-up 4,7 k (I_C ≈ 0,55 mA). Tach a 12 V : I_B = 1,13 mA, Q1
  dissipe < 10 mV×mA — rien. Les 2N2222A/BC547/BC337/C1815 supports tous V_CE ≥ 30 V
  et la tension de base max rencontree (12 V via 10 k + 100 k diviseur → V_BE < 1 V).
- **Le signal est inverse** (tach haut → collecteur bas). Ce n'est pas genant : la
  mesure porte sur la periode entre fronts, insensible a la polarite. Le code est
  ecrit pour lire des fronts descendants (montants cote ventilateur).
- La pull-up interne du GPIO ESP8266 est laissee desactivee (broche en `INPUT` simple) ;
  la pull-up 4,7 k externe fait foi.
- **Ne jamais cabler une entree tach sur D6/GPIO12** (MTDI : niveau haut au boot =
  mode flash 1,8 V = carte morte). D5/D7 sont sans conflit au boot.

## C. Sorties tach : ESP8266 → Deye (tension de la broche tach du Deye inconnue)

Cote onduleur, la broche tach est l'equivalent de ce qu'il attendait du ventilateur
d'origine : **une entree a pull-up interne (vers 3,3, 5 ou 12 V) lue en collecteur
ouvert**. Le montage doit donc se comporter exactement comme le tach d'un NMB : tirer
a la masse quand il faut donner une impulsion, rester coupé sinon. Le niveau haut est
alors fourni par l'onduleur lui-meme → **compatible 3,3 / 5 / 12 V sans rien changer**.

```
 GPIO D1 (canal 1)                              GPIO D2 (canal 2)
    │                                              │
    ├─ R6 4,7 kΩ ──► B Q2 (2N2222A / SS8050 /      ├─ R8 4,7 kΩ ──► B Q4
    │                 BC337 ; V_CEO ≥ 30 V)        │                 idem
    ├─ R9 10 kΩ (base→émetteur, immunité bruit)    ├─ R10 10 kΩ
 Q2 E ── GND (noir connecteur Deye)             Q4 E ── GND
 Q2 C ───────────────────────────────────► fil tach (blanc) du connecteur Deye A
 Q4 C ───────────────────────────────────► fil tach (blanc) du connecteur Deye B
```

Dimensionnement :
- GPIO a 3,3 V : I_B = (3,3 − 0,7)/4,7 k ≈ 550 µA. Memes i la pull-up interne du Deye
  etait tres forte (1 k vers 12 V → I_C ≈ 11 mA), le transistor est largement sature
  (hFE force ≈ 20, V_CE(sat) < 0,2 V). Si jamais le Deye avait une pull-up 470 Ω,
  passer R6/R8 a 2,2 k (I_B ≈ 1,2 mA, toujours < limite GPIO).
- Tension collecteur maximale rencontree = la tension de pull-up du Deye (≤ 12 V) :
  tous les transistors de la liste supportent ≥ 30 V. Le 2N5551 (V_CEO 160 V) convient
  aussi mais n'est pas necessaire.
- Aucun diviseur ni zener sur ces broches : le collecteur ne voit jamais plus que la
  pull-up du Deye.

**Cablage des paires de ventilateurs (point crucial)** : chaque connecteur Deye est
cable ainsi :

| Fil du connecteur Deye | Vers |
|---|---|
| +12 V (rouge) | + de **deux** Noctua en parallele (derivation) + Vin de la section A |
| GND (noir) | − des deux Noctua, GND du convertisseur, E des Q2/Q4 |
| tach (blanc) | **uniquement** C de Q2 (ou Q4) — le tach du Deye, plus rien d'autre |

Sur les Noctua : **un seul des deux tach par paire** part vers l'etage d'entree B
(canal 1 : tach du NF-A9 lu ; canal 2 : tach du NF-A6x25 lu — ou l'inverse, il suffit
d'inverser les valeurs de ratio dans l'interface). Le tach du second ventilateur de
chaque paire est **laisse dans le vide et isole**. Deux collecteurs ouverts en parallele
alterneraient les fronts et produiraient une frequence erronee.

## D. LED de statut

La LED embarquee de la Wemos (D4/GPIO2, active LOW) sert de temoin, aucun composant
supplementaire n'est requis :

| Comportement | Sens |
|---|---|
| clignotement rapide (~120 ms) | au moins un canal simule activement des RPM |
| clignotement lent (~800 ms) | tach present mais simulation arretee (mode relais/coupe) |
| eteinte | aucun tach detecte — le systeme attend un signal |

## E. Nomenclature

| Repere | Valeur / reference | Role |
|---|---|---|
| U1 | Mini360 (MP1584) regle 5,0 V — ou LM2596 | abaisseur 12 V → 5 V |
| C1 | 470 µF / 25 V | reservoir entree abaisseur |
| C2 | 100 nF | decouplage entree abaisseur |
| C3 | 100 µF / 10 V | sortie 5 V |
| C4–C5 | 100 nF x2 | decouplage 3V3 du Wemos |
| C6–C7 | 10 nF x2 | filtrage anti-parasite entrees tach |
| D3, D4 | SS34 / SS54 / MBR360 (Schottky) | OU des deux sources 12 V |
| F1 (F2) | fuse 500 mA rapide + porte-fuse | protection |
| Q1–Q4 | 2N2222A, BC547B, BC337, SS8050, C1815 (hFE ≥ 200 pour Q1/Q3) | mise en forme entrees / etages de sortie |
| R1, R3 | 10 kΩ 1/4 W | base Q1/Q3 (accepte tach 3,3 – 12 V) |
| R2, R4 | 100 kΩ | blocage garanti Q1/Q3 |
| R5, R7 | 4,7 kΩ | pull-up 3V3 des collecteurs Q1/Q3 |
| R6, R8 | 4,7 kΩ (2,2 k si pull-up Deye ≤ 680 Ω) | base Q2/Q4 depuis GPIO |
| R9, R10 | 10 kΩ | immunite bruit base-émetteur Q2/Q4 |
| — | Wemos D1 Mini V2.3.0 | carte |
| — | 2 NF-A9-FLX, 2 NF-A6x25-FLX | ventilateurs (LNA optionnel pour le niveau sonore) |

Total : 4 transistors, 10 resistances, 2 diodes, 2 fuses, 6 capas, 1 module abaisseur.

## F. Mise en service

1. Coder `deye_fan.ino` (Arduino IDE, carte **LOLIN(WEMOS) D1 mini R2 & mini**,
   core ESP8266 3.x), flash USB avant montage definitif.
2. Alimentation autonome (12 V exterieur sur Vin du convertisseur) et tester :
   page web sur l'AP `DEYE-FAN-CFG` / mot de passe `deye12345` →
   `http://192.168.4.1/` ou `http://deye-fan.local`.
3. Configurer le reseau domestique (rubrique WiFi) : AP **et** STA coexistent,
   parametres persistants en EEPROM.
4. Cabler canal par canal, verifier avec le mode **Relais fidele** que le tach de
   sortie reproduit bien le tach d'entree (oscillo/contrat ou lecture Deye stable).
5. Passer en **Mode ratio** : ratio = RPM d'origine / RPM Noctua (defauts : 1,90 et
   2,60). Les reglages sont pris en compte immediatement, sans recompilation.
6. Surveiller l'absence d'alarme ventilateur sur l'onduleur pendant un cycle complet
   (démarrage a froid, plein regime, arret).

## G. Choix d'architecture cote logiciel (resume)

- Acquisition sur front descendant en ISR GPIO placee en RAM (IRAM) — insensible au
  rapport cyclique et au debordement de `micros()`.
- Emission par **echeances absolues** reavancées a la duree exacte : derive moyenne
  rigoureusement nulle ; l'emetteur est resservi par chaque ISR d'entree, donc le
  signal reste cadence meme si la boucle principale est bloque par le web.
- `WiFi.setSleep(false)` : supprime les trous DTIM (100–300 ms), principale source de
  jitter. AP+STA par un seul `WiFi.mode(WIFI_AP_STA)` (le cumul enableAP+enableSTA ne
  fonctionne pas sur ce core).
- Sorties via registres GPIO W1TS/W1TC (set/clear monotomes) : aucune contention entre
  les deux canaux.
- Mode RPM fixes optionnel : frequence rigoureusement constante si l'onduleur se
  contente d'un tach present et plausible ; option « maintien » pour ne pas afficher
  0 tr/min pendant une coupure transitoire d'un connecteur.

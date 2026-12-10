# Deye SUN-8K-SG05LP1-EU-AM2-P — deux canaux tachymétriques

Ce montage ne commande pas les ventilateurs. Il mesure le tach d'un Noctua par
paire et synthétise un autre signal pour le connecteur correspondant. Il ne
détecte ni l'arrêt du deuxième ventilateur d'une paire, ni une obstruction,
ni un débit ou une pression statique insuffisants. Deux débits nominaux en air
libre ne prouvent pas que le refroidissement est équivalent à celui d'origine.
Valider indépendamment les températures en charge et la marge de refroidissement
avant tout essai prolongé. Le tach simulé n'est pas cette validation.

## 1. Conditions électriques à vérifier

Identifier le brochage des connecteurs Deye par mesure et par traçage, sans
déduire l'ordre des broches des couleurs Noctua. Le circuit ci-dessous suppose :

- Retours GND des deux connecteurs déjà réellement communs et fixes, y compris
  quand un canal est coupé. **Ne pas les relier pour créer une masse commune**
  s'ils sont flottants, commutés séparément ou à des potentiels différents.
  Dans ce cas, il faut une autre topologie : DC/DC à entrées isolées par
  connecteur, logique côté fans isolée et sorties optocouplées par canal.
- Sur chacun, `V_FAN` est du continu compatible avec les moteurs 12 V. Lorsqu'un
  connecteur alimente le D1 mini à lui seul, prévoir **au moins 7 V continus à la
  source** pour ce montage (valider 5 V au D1 mini sous charge). Les deux FLX
  spécifient 7 V de tension de démarrage et 13,2 V maximum. Si l'alimentation est
  hachée, si elle passe sous la marge du buck, ou si les deux sources sont
  coupées, le montage ne garantit pas la continuité d'alimentation. Un OR à
  diodes ne transforme pas un rail haché en alimentation continue.
- Chaque entrée tach Deye est bien une **entrée polarisée en interne**, non une
  sortie push-pull. Sa tension haute par rapport à son propre retour peut être
  de 3,3, 5 ou 12 V sans changer le schéma. Avec le 2N3904 et la résistance
  indiquée, valider un courant à l'état bas ≤ 8 mA et une tension basse acceptée
  par le Deye. La tension à vide seule ne suffit pas : mesurer également la
  chute avec une charge résistive connue sans court-circuiter la broche. Une
  entrée dépourvue de rappel, ou une source active à faible impédance, n'est pas
  couverte par ce schéma.

Pour les mesures dans l'onduleur, faire intervenir une personne habilitée et
utiliser des moyens de mesure adaptés à une référence potentiellement flottante.
Ne pas accrocher la masse d'un oscilloscope secteur ou d'un PC aux connecteurs
internes tant que leur référence et leur isolation ne sont pas établies.

## 2. Schéma de raccordement (masse commune vérifiée)

Les indications `9` et `6` désignent des canaux, non des numéros de broches.
Les brochages collecteur/base/émetteur varient selon le boîtier et le fabricant :
consulter la fiche du transistor effectivement utilisé.

### Distribution et alimentation

```text
J9 Deye V_FAN ─┬── rouge NF-A9-FLX #1
               └── rouge NF-A9-FLX #2
J6 Deye V_FAN ─┬── rouge NF-A6x25-FLX #1
               └── rouge NF-A6x25-FLX #2

J9 Deye V_FAN ─── F9 0,5 A ── A D9 K ─┐
                                     ├── VIN_OR ─── VIN U1 (buck 5,0 V)
J6 Deye V_FAN ─── F6 0,5 A ── A D6 K ─┘

J9 GND ─────────┬──── GND commun ── U1 GND ── D1 mini GND
J6 GND ─────────┘         └── 4 fils noirs des ventilateurs

VIN_OR ──┬── C1 47 µF/35 V ── GND
         └── C2 100 nF/50 V ─ GND

U1 VOUT ─┬────────────────── D1 mini broche 5V (pas 3V3)
         ├── C3 47 µF/10 V ── GND
         └── C4 100 nF ────── GND
```

- D9/D6 : Schottky SS34 (3 A, 40 V), **cathodes** (côté bagué) réunies sur
  `VIN_OR`. Chaque diode empêche l'autre canal de réalimenter son `V_FAN`.
  Les deux paires restent sur leur propre rail : **ne jamais raccorder leurs
  fils rouges ensemble en amont des diodes**. Le canal à la tension la plus
  élevée peut fournir tout le courant de l'électronique : vérifier les deux cas.
- U1 : par exemple Pololu D24V10F5 ou buck équivalent, 5 V régulés, 1 A,
  entrée adaptée aux rails et transitoires réellement mesurés. Pour la
  référence Pololu, PG et SHDN non raccordés. Condensateurs près du buck,
  polarités des électrolytiques respectées, fils courts. Vérifier la tension
  au D1 mini pendant une acquisition Wi-Fi et lors du basculement des rails.
  Ne pas brancher simultanément le 5 V du buck et un USB alimenté sans
  dispositif de découplage approprié. Pour flasher, déconnecter le montage
  du Deye et alimenter le D1 mini par USB.
- Courants moteurs maximaux constructeur, hors marge de démarrage :
  2 × 70 mA sur J9 et 2 × 80 mA sur J6. À ajouter sur **chacun** en budget :
  `5 V × I_D1 / (η × (V_FAN − V_D))`. Exemple : 0,4 A côté 5 V,
  85 % de rendement, 12 V et 0,4 V de chute → environ 0,20 A en plus
  côté source. C'est un exemple de dimensionnement, pas une capacité publiée
  des connecteurs Deye. Mesurer aussi l'appel de courant et la chute dans les
  câbles; adapter les protections au câblage et au rail. Les fusibles montrés
  protègent les branches d'alimentation du buck, pas les moteurs.

### Entrée Noctua (à dupliquer)

```text
D1 mini 3V3 ── R1 4,7 kΩ ───┬── R2 1 kΩ ──┬─ D1/GPIO5 (9 cm)
                            │             │  ou D2/GPIO4 (6 cm)
jaune FLX #1 de ce canal ────┘             C5 10 nF
                                          │
GND commun ───────────────────────────────┘
```

Le tach est un collecteur ouvert, rappelé ici à **3,3 V** (~0,7 mA).
Le RC près du D1 mini filtre les parasites brefs; sa constante de temps à la
remontée est d'environ 57 µs. Tach du FLX #2 de chaque paire : **non connecté
et isolé**. Ne jamais réunir deux tachs Noctua ni connecter un tach Deye au
GPIO d'entrée. Sur ces **FLX 3 broches**, noir = GND, rouge = Vcc, jaune = tach.

### Sortie Deye (à dupliquer)

```text
D5/GPIO14 (9 cm) ── R3 1,8 kΩ ──┬── B Q1 (2N3904)
ou D6/GPIO12 (6 cm)              └── R4 47 kΩ ── GND
J9 ou J6 broche TACH ───── A D3 K ─── C Q1     D3 : Schottky BAT46
Retour GND du même connecteur ─────── E Q1
```

Le transistor tire la ligne à la masse quand le GPIO passe haut; le Deye
fixe seul la tension du niveau haut. **Aucun rappel externe sur la sortie**
et aucun chemin direct de la broche tach Deye vers l'ESP8266. Le 2N3904 est
donné pour `VCEO = 40 V`, au-dessus des 12 V nominaux; vérifier transitoires
et niveau bas mesuré. D3, cathode vers le collecteur, bloque une réinjection
par la jonction base-collecteur si le connecteur Deye est hors tension.
Elle ajoute sa chute directe au niveau bas : vérifier ce niveau sur le Deye
pour ses seuils réels. R4 maintient le transistor coupé pendant le reset.
Il ne s'agit pas d'une isolation galvanique. La LED embarquée D4/GPIO2 est
allumée dès qu'au moins un canal génère un signal.

## 3. Arduino IDE et exploitation

1. Installer le cœur **esp8266 by ESP8266 Community 3.1.2** dans le gestionnaire
   de cartes (index : `https://arduino.esp8266.com/stable/package_esp8266com_index.json`).
   Choisir **LOLIN(WEMOS) D1 R2 & mini**, flash 4 Mo avec une partition FS
   (par exemple FS 1 Mo). Ouvrir `deye_fan/deye_fan.ino` avec `tach_engine.h`
   dans le même dossier. Aucune bibliothèque tierce.
2. Au premier démarrage, relever le SSID `Deye-Tach-…`, la clé AP et le mot de
   passe HTTP `admin` sur le port série à 115200 bauds. Se connecter à l'AP
   puis à `http://192.168.4.1/`. Le mode AP+STA est permanent; STA reste
   déconnecté tant qu'aucun réseau n'est configuré. Après association, la
   page est aussi joignable à l'adresse IP STA indiquée sur l'interface.
   L'AP et STA partagent la même radio : l'AP peut changer de canal lors
   de l'association. Préférer un LAN dont le sous-réseau n'est pas
   `192.168.4.0/24`.
3. Ratios de 0,50 à 8,00, au centième, initialement **1,00**. Déterminer
   les ratios à partir de mesures, pas en maximisant les RPM annoncés.
   L'affichage « simulés » mesure le dernier cycle **commandé** au
   transistor, pas la tension réellement présente sur la broche Deye.
   L'échelle utilise 2 impulsions/tour à l'entrée et à la sortie.
   Mesurer aussi impulsions/tour et plage de fréquence des NMB si l'on
   veut interpréter l'affichage comme les RPM vus par l'onduleur.
4. Les réglages et les clés survivent à un redémarrage via LittleFS.
   Une partition vierge est initialisée au premier démarrage; un effacement
   de la partition annule les réglages et génère de nouvelles clés.
   L'interface est en HTTP, pas en HTTPS : configurer les secrets depuis
   l'AP protégé, utiliser uniquement sur un réseau de confiance et ne pas
   exposer le port sur Internet.

## 4. Précision, perte de tach et validation

Les interruptions GPIO capturent les fronts descendants; deux périodes
cohérentes sont nécessaires après démarrage ou perte du signal. Le Timer1
monocoup planifie les deux trains indépendamment. Il n'y a pas de `delay`,
de Wi-Fi, d'allocation ni d'écriture flash dans cette chaîne de conversion.
La perte des fronts coupe le train correspondant au terme de trois périodes
filtrées, bornées entre 120 et 750 ms, **augmentées d'un éventuel retard
d'interruption**. Les sorties ne passent jamais à une vitesse de secours.

**L'isolation temporelle totale n'est pas réalisable sur ce D1 mini seul.**
Les échéances Timer1 sont calculées sur une base d'environ 1 µs, mais les
fronts réels requièrent du temps CPU. Le Wi-Fi peut retarder la capture ou
la sortie et le SDK/flash peut masquer les interruptions. L'IRAM évite les
accès flash du code critique; elle ne rend pas les interruptions non masquables.
Un retard important provoque un recalage, jamais une rafale de rattrapage.
Le compteur de recalages n'est pas une mesure de tout le jitter.

Si « aucun impact mesurable » est impératif, séparer matériellement les
fonctions. Par exemple, un FPGA avec oscillateur propre effectue la capture
et la génération des deux voies en logique synchrone, avec watchdog de fronts
et registres de ratios validés puis appliqués à une frontière de cycle.
L'ESP8266 n'écrit que des consignes et lit une copie de la télémétrie via
une interface synchronisée; son reset, son Wi-Fi ou sa flash ne doivent
pas bloquer l'horloge ni l'ordonnanceur du FPGA. Prévoir un découplage
d'alimentation qui évite que les pointes RF réduisent la marge électrique
de ce moteur. Aucun matériel de conversion indépendant n'est disponible
dans la liste fournie; le sketch ci-joint ne prétend pas réaliser cette variante.

Essais recommandés, d'abord avec un générateur de signaux à collecteur ouvert
et des rappels de banc à 3,3 V, 5 V et 12 V côté sorties (p. ex. 4,7 kΩ) :

- Entrées 9 cm à 53,333 Hz, ratio 3,00 : ≈ 1600 → 4800 tr/min, ~160 Hz.
  Entrées 6 cm à 100 Hz, ratio 2,00 : 3000 → 6000 tr/min, ~200 Hz.
  Vérifier la période, le niveau bas, et l'absence de signal au reset.
- Débrancher un tach à la fois, puis les deux. Vérifier que le canal concerné
  s'arrête (y compris si l'entrée reste basse), que l'autre suit son propre
  signal, et que les sorties repartent à la reprise de fronts cohérents.
- Mesurer les deux sorties simultanément à l'analyseur logique (avec une
  adaptation 12 V appropriée) : moyenne, extrema et percentiles de période
  et de largeur d'impulsion au repos, en charge HTTP, en trafic Wi-Fi,
  pendant une reconnexion STA et pendant une sauvegarde. Comparer aux
  tolérances de l'onduleur; elles ne sont pas connues ici.
- Couper chaque source puis basculer entre des tensions différentes. Vérifier
  absence de réinjection et maintien du 5 V lorsqu'une source valide reste
  présente. Redémarrer et vérifier les paramètres persistants.

Le moteur tachymétrique peut aussi être testé sans carte depuis ce dossier :
`g++ -std=c++17 tests/tach_engine_test.cpp -o tach_engine_test`, puis lancer
l'exécutable. Ces tests vérifient la logique avec une horloge simulée,
pas les délais d'interruption ni les signaux aux connecteurs.

Sources : [NF-A9 FLX](https://noctua.at/en/nf-a9-flx/specification),
[NF-A6x25 FLX](https://noctua.at/en/nf-a6x25-flx/specification),
[tach Noctua](https://www.noctua.at/en/support/faqs/microcontroller-guide-pwm-setup-and-rpm-monitoring),
[Timer1 du cœur Arduino ESP8266](https://github.com/esp8266/Arduino/blob/3.1.2/cores/esp8266/core_esp8266_timer.cpp),
[D24V10F5](https://www.pololu.com/product/2831).

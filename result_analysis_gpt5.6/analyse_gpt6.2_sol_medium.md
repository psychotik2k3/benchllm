# Analyse — gpt6.2_sol_medium

**Sources analysées** : [sketch](../competitors/gpt6.2_sol_medium/deye_fan/deye_fan.ino), [moteur tach](../competitors/gpt6.2_sol_medium/deye_fan/tach_engine.h), [tests](../competitors/gpt6.2_sol_medium/tests/tach_engine_test.cpp), [README](../competitors/gpt6.2_sol_medium/deye_fan/README.md) et [schéma](../competitors/gpt6.2_sol_medium/SCHEMA.md).

**Vérifications de cette évaluation** : compilation du sketch inchangé avec Arduino CLI 1.3.1, `esp8266:esp8266:d1_mini`, cœur 3.1.2, options par défaut et `--warnings all` : succès. Le binaire contient `scheduleTach`, `capture6`, `capture9`, `micros` et `timer1_write` en section `.text1` à des adresses `0x401…`. Le test C++17 livré a été compilé avec les assertions activées et exécuté avec succès. Aucun essai électrique ni mesure de jitter.

## ✅ Points techniques positifs

### Temps réel / ISR et génération
Les deux captures et l'ordonnanceur travaillent hors de `loop()`. Le moteur partage le même instant `now` entre les deux voies mais maintient **deux échéances indépendantes**. Il choisit le minimum des délais de front et d'expiration, corrige le temps passé dans l'ISR et arme Timer1 à 5 ticks/µs. `GPOS`/`GPOC` pilotent les bases NPN dans le bon sens. En retard d'au moins un quart de demi-période, il recale la phase au lieu d'émettre une rafale.

### Démarrage, mesure et perte de signal
Les sorties sont libérées au reset. Le premier front amorce la mesure, deux périodes cohérentes sont nécessaires pour démarrer ou repartir après expiration : **trois fronts**, pas deux. À 1 600 tr/min et 2 impulsions/tour, cela représente 37,5 ms après le premier front, plus le délai de service. Aucun régime fictif n'est émis avant qualification. Le délai de perte vaut trois périodes filtrées avec un plancher de 120 ms (750 ms au maximum). L'autre voie continue.

### Filtres et fidélité au protocole
La plage 4–250 ms correspond à 7 500–120 tr/min à 2 PPR. Un front trop court ne décale pas la référence ; une variation importante doit être confirmée. L'EMA est appliquée **à la mesure**, pas à chaque boucle. Le Q14 est borné par `static_assert`. Un changement de ratio est pris en début de cycle, et la télémétrie distingue la dernière période de sortie commandée de la seule consigne théorique.

### Réseau, interface, mémoire et persistance
AP+STA sans attente d'association dans la boucle tach ; clés initiales aléatoires, authentification HTTP Digest, en-tête spécifique sur le POST, pas de relecture Web des clés. Les métriques sont formatées dans un tampon borné ; la page en flash ne réécrit pas le formulaire à chaque sondage. `saveConfig()` écrit un temporaire LittleFS, le relit (taille/version/CRC), puis le renomme. Si la sauvegarde échoue, le POST n'applique pas la nouvelle configuration.

### Électronique
Le schéma sépare explicitement alimentation de chaque paire, dérivations protégées vers le buck et tachs secondaires isolés. Il conditionne la masse commune, le courant admissible du rappel Deye et le fonctionnement du buck à des **mesures**, sans confondre courant nominal moteur et limite du connecteur. La BAT46 série bloque une réinjection mais ajoute une chute à vérifier sur le niveau bas.

### Qualité de code générale (positif)
Le moteur dans un en-tête indépendant des GPIO rend le même code testable sur hôte et sur cible. Noms et unités, division hors ISR, contrôles de taille et parsing strict des ratios facilitent la relecture. Le test balaie les 751 ratios au centième aux deux extrêmes de période, puis couvre les deux canaux, le bruit, l'arrêt/reprise, le bouclage de l'horloge, le retard et le changement de ratio.

## ❌ Points techniques négatifs

- [majeur] **Isolation stricte non satisfaite.** `attachInterrupt` et `timer1_attachInterrupt` utilisent des IRQ masquables. Le placement IRAM évite une dépendance au cache pour les routines inspectées ; il ne rend pas les fronts ponctuels durant une section critique du SDK. `postConfig()` écrit en flash même quand les ventilateurs tournent. Le compteur de recalages ne mesure pas toutes les erreurs d'horodatage.
- [majeur] **Latence de démarrage avant capture.** `setup()` appelle `WiFi.mode(WIFI_AP_STA)` et `loadConfig()` avant d'attacher les IRQ. Sur flash vierge, le montage et l'écriture initiale de LittleFS précèdent donc aussi la première mesure. Le délai depuis la mise sous tension n'est pas borné par le test du moteur.
- [mineur] **État affiché ≠ signal reçu.** La période de sortie vient des instants d'exécution de `step()`, pas d'une relecture du collecteur. Le test à horloge idéale ne sollicite ni les délais du SDK, ni le buck, ni les seuils de l'onduleur.
- [mineur] **Qualité de code / intégration.** La validation du formulaire et les transitions LittleFS sont plus complexes que le moteur testé ; aucun test livré ne couvre le POST ou une coupure pendant le renommage. `quoteJson()` et les champs Web utilisent des `String`, hors ISR. Les clés sont imprimées sur le port série à chaque démarrage.

## ⭐ Note globale : 8,4/10 — Prototype ESP8266 compilé, précis sur horloge simulée

Meilleur du nouveau lot. Il reste derrière `gpt6.1sol_medium` au global : ce dernier évite de lancer l'écriture flash pendant la rotation, alors qu'ici un réglage peut perturber immédiatement le signal. L'architecture FPGA évoquée en documentation n'est pas livrée.

## ⭐ Note qualité de code : 9,1/10 — Moteur réutilisable et preuves exécutables

Le découpage permet de tester les invariants de la logique réellement compilée, un avantage concret sur les trois Neon. Il manque surtout des tests d'intégration et une caractérisation physique pour prolonger ces preuves.

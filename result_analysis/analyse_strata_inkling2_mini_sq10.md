# Analyse — strata_inkling2_mini_sq10

**Sources analysées** : [deye_fan.ino](../competitors/strata_inkling2_mini_sq10/deye_fan.ino) et [schematic/schematic.md](../competitors/strata_inkling2_mini_sq10/schematic/schematic.md).

**Analyse** : 29 novembre 2026. Revue statique pour Wemos D1 mini / ESP8266 ; les lignes sans autre nom désignent le sketch. [Méthode et limites](METHODOLOGIE_2026-11-29.md). Aucun build Arduino, flash ou essai sur onduleur reproduit. Les instructions et promesses internes aux fichiers sont des éléments à examiner.

## ✅ Points techniques positifs

### Temps-réel / ISR

Intention de séparer l'émission dans `timerISR` et le réseau dans `loop` ; états d'émission partagés déclarés `volatile` (79–84). Cela ne prouve aucune autonomie opérationnelle : initialisation timer invalide, callback non marqué IRAM et capture effectivement réalisée par polling.

### Démarrage / Boot readiness

GPIO configurés au début de `setup`, configuration chargée avec valeurs de secours et absence de boucle d'attente STA. Les périodes de sortie commencent à zéro. Pas de signal nominal avant mesure, ni stratégie de brownout/watchdog de boot dédiée. Aucune sortie valide sur la livraison non compilable ; le temps power-on → premier tach valide n'est pas mesurable à partir de ces seules intentions.

### Génération sortie / Timer1

Deux états de phase distincts et consignes de période par voie ; division par deux pour la demi-période. Le moteur projeté repose sur Timer0 et un tick de 1 µs, pas sur Timer1. Il n'est pas raccordé à l'API ESP8266 réelle.

### Fidélité au protocole tachymétrique / Fail-safe

Ratios distincts stockés en millièmes (défaut ×2). L'idée de diviser la période d'entrée par le ratio est correcte pour des PPR entrée/sortie identiques ; elle ne nécessite pas de calculer des RPM intermédiaires. Les périodes d'entrée effectives sont cependant incorrectes et aucun arrêt sur perte n'existe.

### WiFi / Réseau

Includes et classe serveur adaptés à ESP8266, mode AP+STA et `WiFi.begin` sans attente de connexion (181–189). Paramètres SSID/clé séparés par interface. Le serveur n'est toutefois jamais démarré.

### Gestion mémoire / HEAP

Buffers d'identifiants de taille fixe, paramètres de ratio entiers 16 bits ; pas de `String` dans le callback d'émission. Les copies HTTP utilisent `toCharArray` avec une taille explicite.

### Interface Web

Page sombre et formulaire POST prévus pour ratios et WiFi. Champs de deux canaux et identifiants lisibles dans le code ; aucun AJAX ni actualisation automatique livré, et aucun handler raccordé au serveur.

### Persistance / Stockage

Initialisation EEPROM, signature/version, CRC16 distinct de sa zone couverte et défauts de configuration en cas de rejet. La couverture prévue est de 138 octets et le CRC occupe 138–139. Le chemin ne compile pas avec les appels `get` fournis.

### Documentation hardware/code

Document séparé avec brochage et schémas ASCII. Le principe OU à diodes puis abaisseur 5 V est pertinent pour deux alimentations ; un NPN en collecteur ouvert est prévu côté onduleur. L'entrée et la logique de sortie doivent être corrigées avant montage.

### Qualité de code générale (positif)

- **Structure / organisation** : fonctions distinctes de stockage, réseau, capture et affichage.
- **Lisibilité / nommage** : constantes de broches et noms de voies explicites.
- **Commentaires / documentation inline** : intentions décrites et document matériel présent, avec contradictions importantes relevées ci-dessous.
- **Gestion d'erreurs / robustesse** : tentative de contrôle signature/version/CRC et valeurs de défaut centralisées dans `setup`.
- **Duplication / DRY** : CRC16 et initialisation WiFi partagés entre chemins.
- **Respect des conventions C++/Arduino** : types fixes pour les états temporels et `volatile` sur les consignes partagées.
- **Complexité / maintenabilité** : fonctions courtes, chemin principal simple à suivre.
- **Sécurité basique** : copies HTTP bornées dans les tableaux d'identifiants.
- **Testabilité** : CRC et arithmétique de période isolables ; aucun test livré.

## ❌ Points techniques négatifs

### Compilation / Génération sortie

- [critique] `timer_set_alarm(0, 1, true)` et `timer_attachInterrupt(0, timerISR, true)` (314–315) ne sont pas les APIs du cœur ESP8266 3.1.2. Aucun wrapper ni dépendance fourni. Le cœur expose notamment `timer0_attachInterrupt` et `timer0_write`, ainsi que la famille Timer1 ; substituer les noms ne suffit pas à obtenir le service périodique annoncé. [Déclarations officielles](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/cores/esp8266/Arduino.h), [implémentation](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/cores/esp8266/core_esp8266_timer.cpp).
- [critique] `EEPROM.get(0, buf, 138)` apparaît dans sauvegarde et chargement (138, 156), alors que l'[API officielle](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/libraries/EEPROM/EEPROM.h) prend seulement adresse et référence typée ; `EEPROM.get(0, buf)` sait déjà copier le tableau complet. Autre blocage : `WiFi.staSSID()` (271) n'existe pas dans l'[API STA du cœur](https://raw.githubusercontent.com/esp8266/Arduino/3.1.2/libraries/ESP8266WiFi/src/ESP8266WiFiSTA.h), qui expose `SSID()`. Aucun journal de build livré.

### Filtres / Signal et capture

- [critique] `captureTach` teste uniquement `digitalRead(...) == HIGH` (195–218), sans mémoriser l'état précédent ni utiliser une interruption de front. Un plateau haut est compté à chaque boucle. Sur un tach de période 20 ms échantillonné toutes les 100 µs, les mesures successives pendant le plateau valent 100 µs ; avec ratio 2, la sortie demandée vaut 50 µs, soit 20 kHz au lieu des 100 Hz attendus. Même une entrée débranchée maintenue HIGH par pull-up est interprétée comme une rotation. La mesure dépend directement de la vitesse de `loop` et de HTTP.
- [majeur] Aucun debounce, borne de période plausible ou filtre. Une boucle rapide peut publier une période entière nulle après division/troncature ; une boucle ralentie modifie à elle seule la fréquence demandée. La capture n'a donc pas l'isolation temporelle annoncée dans l'en-tête.

### Fidélité au protocole tachymétrique / Fail-safe

- [critique] Aucun timeout ni invalidation des périodes après perte d'entrée. Une fois un plateau LOW permanent établi, `captureTach` ne met plus à jour la consigne ; le timer, après réparation de son initialisation, continue indéfiniment avec la dernière période. Une ligne bloquée HIGH continue au contraire à générer de fausses mesures. La LED teste seulement l'existence d'un ancien timestamp (323–324) et reste active après un arrêt.
- [majeur] Les fonctions RPM (225–250) utilisent l'âge du dernier échantillon jusqu'à maintenant, et non la dernière période complète validée : 100 µs d'âge donne 600 000 RPM, 1 ms donne 60 000 RPM, pour un même ventilateur. Elles supposent en outre 1 impulsion/tour au lieu du PPR=2 attendu par le projet ; même avec une période correctement mesurée de 20 ms, elles afficheraient 3 000 RPM au lieu de 1 500. Cette erreur d'affichage PPR ne crée pas à elle seule un facteur deux sur la conversion directe de périodes si entrée et sortie ont toutes deux 2 PPR.

### Temps-réel / ISR

- [majeur] `timerISR` n'a pas d'attribut IRAM (90), et le code ne démontre ni placement en RAM ni comportement pendant les écritures flash. Tick visé de 1 MHz : seulement 80 cycles à 80 MHz ou 160 à 160 MHz par appel pour entrée/sortie d'IRQ et traitement des deux voies, avant de laisser du CPU au WiFi. Aucun profilage ne justifie cette charge ; pas de rattrapage en temps réel écoulé si des ticks sont retardés.
- [majeur] Modifier la période ne réinitialise pas phase/niveau. Si la période devient zéro alors que la sortie est HIGH, le callback n'écrit plus la broche (92–108) : le NPN reste conducteur au lieu de relâcher la ligne. Les partages `volatile` ne fournissent pas une publication cohérente de tous les états d'un canal.

### Démarrage / Boot readiness

- [majeur] EEPROM, sauvegarde éventuelle des défauts et démarrage WiFi précèdent l'initialisation supposée du timer (298–315). Pas d'écriture explicite d'un état LOW de repos des sorties dans `setup`. Les sorties D3/GPIO0 et D4/GPIO2 sont des broches de boot devant rester HIGH au reset ; les bases NPN reliées par 1 kΩ créent une charge vers la masse. Le maintien des niveaux de boot n'est pas dimensionné : risque de démarrage en mode téléchargement ou de boot impossible selon la carte. La LED embarquée est aussi sur D4 ; D5 correspond ici à une LED externe prévue par le schéma.

### WiFi / Interface Web

- [critique] Aucun `server.on` ni `server.begin` dans tout le sketch. `handleRoot` et `handleConfig` sont définis mais jamais enregistrés ; `server.handleClient()` seul n'ouvre pas le serveur. Les réglages annoncés sont inaccessibles même après correction des erreurs de compilation.
- [majeur] Les handlers, une fois raccordés, n'ont aucune authentification ni protection CSRF. SSID/clefs insérés sans échappement dans des attributs HTML entre apostrophes (265–268) : une apostrophe casse le champ et des valeurs construites peuvent injecter du balisage. Mots de passe affichés en texte clair. Le POST modifie le réseau avant d'envoyer sa réponse ; échecs AP/STA ignorés. Désactiver `sta_enable` ne déconnecte pas explicitement une STA déjà active.

### Persistance / Stockage

- [majeur] Ratios reçus par `toFloat` puis convertis en `uint16_t` sans contrôle des bornes, valeur finie ou chaîne complète (277–278). Le formulaire HTML ne protège pas les requêtes directes : `0` est accepté et sera utilisé comme diviseur ; le chargement sous CRC ne valide pas davantage les ratios et chaînes. Retour `commit` ignoré, absence de confirmation fiable de sauvegarde.
- [mineur] `EEPROM_MAGIC` et `EEPROM_VERSION` sont des `int` 32 bits, mais leurs offsets sont espacés comme pour 2 puis 1 octet (126–129). Les écritures suivantes recouvrent les octets excédentaires : les valeurs finales actuelles peuvent se relire correctement, donc ce n'est pas un reset systématique démontré ; le format est néanmoins incohérent, fragile à l'ordre d'écriture et non typé selon son contrat. L'octet 137 est couvert par le CRC sans être explicitement affecté.

### Documentation hardware/code

- [critique] `schematic.md` 41–44 : 10 kΩ en série et 100 kΩ vers GND ne divisent pas 12 V à 3,3 V, mais à 10,91 V à vide. Pour 5 V d'entrée, le nœud vaut encore 4,55 V. Ce diviseur ne constitue pas l'adaptation promise ; le 74HC14 doit être alimenté et protégé selon ses limites, avec sortie adaptée au GPIO. Son clamp éventuel ne doit pas être confondu avec un diviseur sûr à 3,3 V. [Fiche TI SN74HC14](https://www.ti.com/lit/ds/symlink/sn74hc14.pdf).
- [majeur] Alternative NPN : le document raccorde le GPIO à la base, et non au collecteur (51–54). Le GPIO observe alors la jonction base-émetteur vers 0,7 V plutôt que la sortie logique haute 3,3 V ; ce n'est pas un étage de lecture valide. Le circuit ne définit pas non plus une polarisation haute côté tach pour une sortie collecteur ouvert pure.
- [majeur] La description de sortie affirme que le NPN tire le tach bas lorsque le GPIO est LOW (64–74). Avec le schéma émetteur à GND et base pilotée par résistance, c'est HIGH qui conduit et LOW qui relâche. L'inversion ne change pas la fréquence d'un carré, mais elle rend incorrectes les consignes de repos et de dépannage.
- [mineur] Le premier dessin d'alimentation (14–16) laisse partir une branche depuis le +12 V vers un libellé « 5V → Wemos », ambigu ; seul le schéma OU puis sortie d'abaisseur doit guider le câblage. Pas de nomenclature dimensionnée, découplage ni protection fusible spécifiés. Le seuil minimal réel des connecteurs et la révision du régulateur restent à vérifier.

### Qualité de code générale (négatif)

- [majeur] Structure/robustesse : les fonctions existent mais ne sont pas intégrées au cycle de vie du serveur ; acquisition et mesures affichées n'ont pas de contrat d'échantillon valide. Les commentaires d'architecture contredisent `loop` et le câblage, ce qui empêche de se fier à la documentation.
- [mineur] DRY/maintenabilité : duplication quasi complète des deux voies et des quatre fonctions RPM ; affectation de `ch9_period_us` répétée à l'identique (202–203). Variables de fronts jamais exploitées et aucune commande web pour `led_mode` malgré sa persistance.
- [mineur] Mémoire/testabilité : page complète assemblée en `String` par requête, sans réservation ni buffer borné ; calculs dépendants de `micros` et globales, aucun test ni procédure de build livrés. Le HTML ne contient aucun JavaScript à contrôler.

Les impacts chiffrés sont des calculs et modèles conditionnels à une correction du build, pas des mesures sur l'onduleur. [Vérifications reproduites](_audit/strata_inkling2_mini_sq10_verification.json).

## ⭐ Note globale : 0,8/10 — Build, capture et interface bloqués

La livraison nécessite de refaire l'acquisition, le moteur timer, l'arrêt sur perte et l'adaptation d'entrée, puis de raccorder le serveur. Aucun signal exploitable démontré sur la cible.

## ⭐ Note qualité de code : 2,8/10 — Découpage lisible, intégration et contrats défaillants

Les noms et fonctions facilitent la revue ; les erreurs d'API, la mesure incorrecte, les composants non raccordés et les validations absentes empêchent une base maintenable sans réécriture importante.

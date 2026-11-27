# Analyse — bonsai_2.5

**Sources analysées** : [deye_fan.ino](../competitors/bonsai_2.5/deye_fan.ino), [README.md](../competitors/bonsai_2.5/README.md), [schematics.txt](../competitors/bonsai_2.5/schematics.txt).

**Analyse** : 27 novembre 2026. Revue statique pour Wemos D1 mini / ESP8266. Les lignes citées concernent le sketch. [Méthode et limites](METHODOLOGIE_2026-11-27.md). Aucun build Arduino ni essai physique reproduit.

## ✅ Points techniques positifs

### Temps-réel / ISR

Deux compteurs `volatile`, un par entrée, alimentés par des handlers courts sur front montant (204–205). Cette simplicité ne résout pas les défauts IRAM et de concurrence détaillés ci-dessous.

### Démarrage / Boot readiness

L'intention est de laisser la sortie inactive avant une mesure et de ne pas attendre la connexion STA. La version livrée ne peut pas produire de signal sur la cible ; après correction du build, le délai explicite de deux secondes demeure. Aucun secours nominal, watchdog de boot ou traitement brownout dédié.

### Génération sortie / Timer1

Le calcul sépare fréquence demandée et fréquence mémorisée pour éviter les reconfigurations inutiles. Aucun moteur Timer1 ESP8266 n'est réellement implémenté ; le code appelle LEDC.

### Fidélité au protocole tachymétrique / Fail-safe

La formule `fréquence entrée × ratio × outPpr / inPpr` est cohérente avec les RPM, et les PPR valent 2 par défaut. Ratio nul demande un arrêt. À entrée perdue, la moyenne finit par s'annuler, sans maintien volontaire illimité.

### Filtres / Signal

Fenêtres de comptage espacées d'au moins 100 ms, divisées par leur durée réelle ; moyenne de vingt fréquences par canal (228–252).

### WiFi / Réseau

Intention AP+STA simultanés, avec identifiants configurables et serveur de paramètres. Le raccordement STA utilise toutefois une API incorrecte.

### Gestion mémoire / HEAP

Tableaux de filtrage et buffers d'identifiants de taille fixe. Les copies HTTP bornent les buffers RAM et ajoutent leur terminaison.

### Interface Web

Deux canaux, ratios/PPR, champs de mots de passe masqués et polling à une seconde. Le script est syntaxiquement valide ; son alimentation JSON est incorrecte.

### Persistance / Stockage

Offsets nommés et helpers distincts pour chaînes, flottants et entiers 16 bits. Il s'agit d'une intention de persistance, inopérante telle que livrée.

### Documentation hardware/code

README, schémas ASCII, nomenclature et dimensionnement des bases de sortie NPN. L'interface de sortie en collecteur ouvert est pertinente ; la partie alimentation ne doit pas être reproduite.

### Qualité de code générale (positif)

- **Structure / organisation** : fonctions séparées pour mesure, PWM, stockage et HTTP.
- **Lisibilité / nommage** : noms compréhensibles et sections identifiables.
- **Commentaires / documentation inline** : description des intentions et câblage complet ; exactitude limitée par les erreurs relevées.
- **Gestion d'erreurs / robustesse** : PPR nul ramené à 1 et ratios négatifs à zéro à réception HTTP.
- **Duplication / DRY** : helpers de sérialisation et `updatePwm` réutilisés.
- **Respect des conventions C++/Arduino** : constantes de broches et compteurs partagés déclarés `volatile`.
- **Complexité / maintenabilité** : fonctions courtes à moyennes, chaîne de traitement lisible.
- **Sécurité basique** : copies HTTP bornées avec terminaison explicite en RAM.
- **Testabilité** : formules RPM et filtrage isolables dans un modèle ; aucun test livré.

## ❌ Points techniques négatifs

### Documentation hardware/code

- [critique] `schematics.txt`, section 1 et précautions : le nœud issu des 12 V est envoyé directement au prétendu VIN du D1 mini, sans abaisseur 5 V. Les propres calculs du document donnent 8,8–9,8 V à 300–500 mA et environ 11,3 V à faible charge. Ce n'est pas une alimentation 5 V régulée pour cette carte : risque matériel, indépendamment des bugs du sketch. Voir les [schémas officiels Wemos](https://www.wemos.cc/en/latest/d1/d1_mini.html) et vérifier la révision exacte.
- [critique] Le OU d'alimentation utilise les jonctions base-émetteur des S8050, collecteurs reliés aux bases. Avec une source à 12 V et l'autre à 0 V, la branche inactive subit environ 9–11 V en inverse ; la [fiche onsemi SS8050](https://www.onsemi.com/pdf/datasheet/ss8050-d.pdf) limite VEBO à 6 V. L'absence de reflux affirmée n'est donc pas garantie ; le courant collecteur admissible ne justifie pas un courant base-émetteur de 500 mA.
- [majeur] GPIO14 est appelé D8 dans code, README et schéma ; sur D1 mini c'est D5, D8 étant GPIO15. Câbler selon le nom D8 rend la seconde sortie absente au point attendu. Le schéma affirme aussi HIGH=LED allumée alors que la LED usuelle est active LOW. [Brochage du cœur](https://github.com/esp8266/Arduino/blob/3.1.2/variants/d1_mini/pins_arduino.h).

### Génération sortie / Timer1

- [critique] Includes `WiFi.h`/`WebServer.h`, type `WebServer`, appels `ledcAttach`/`ledcWrite` (46–48, 121, 216–217, 490–493) : APIs ESP32 incompatibles avec le cœur ESP8266 demandé. Même l'[API LEDC ESP32](https://docs.espressif.com/projects/arduino-esp32/en/latest/api/ledc.html) exige une résolution comme troisième argument de `ledcAttach`. Aucun Timer1 ESP8266 autonome n'existe dans cette livraison. Remplacer uniquement les includes ne suffit pas.
- [majeur] Après arrêt, `curFreq=1` et duty=0 ; `updatePwm` ne réactive le duty que si l'écart dépasse 0,5 Hz. Une reprise demandée à 1,2 Hz reste donc inactive. La conversion entière tronque aussi la fréquence : 10,9 Hz devient 10 Hz, tandis que l'interface affiche la consigne non tronquée. Constats logiques conditionnels à une future correction des APIs.

### Temps-réel / ISR

- [majeur] `onPulse1/2` ne sont pas marquées IRAM (204–205), contrairement aux exigences des handlers ESP8266. Aucune preuve de placement en RAM n'est fournie.
- [majeur] Lecture puis remise à zéro sans section atomique (235–236). Si une ISR incrémente entre les deux, son front est perdu : compteur lu à 10, incrémenté à 11, puis effacé à 0 ; les résultats ne représentent que dix fronts.

### Démarrage / Boot readiness

- [majeur] `delay(2000)` précède GPIO, capture et tentative d'émission (472–493). Même après réparation, aucune sortie valide avant ces deux secondes, l'initialisation réseau et une mesure. Le filtre démarre avec vingt zéros : montée progressive sur environ deux secondes supplémentaires en régime de boucle non bloquée. Le temps power-on exact et le seuil Deye ne sont pas mesurés.

### Filtres / Signal et fidélité

- [majeur] Aucun rejet de glitch ni borne RPM plausible. La moyenne de vingt fenêtres retarde l'arrêt jusqu'à environ deux secondes à cadence normale, davantage si HTTP ralentit `loop`. Une marche de 50 Hz n'est estimée qu'à 2,5 Hz après la première fenêtre puis 50 Hz après vingt fenêtres. Les fenêtres de durées variables sont moyennées avec le même poids.

### Persistance / Stockage

- [critique] Aucun `EEPROM.begin` ni `EEPROM.commit`. De plus, `EEPROM.read(EE_MAGIC)` retourne un octet comparé à `0xBEEF` (163), valeur impossible pour cet octet. Même en réparant l'initialisation et la sauvegarde, le chargement retomberait toujours sur les défauts. [API EEPROM ESP8266](https://github.com/esp8266/Arduino/blob/3.1.2/libraries/EEPROM/EEPROM.h).
- [mineur] Slots de chaînes espacés de 32 octets, mais jusqu'à 32 caractères plus NUL écrits : le terminateur occupe le début du slot suivant. Les lectures sont bornées à 32 et restent terminées en RAM, ce qui limite l'effet immédiat ; le format reste incohérent et doit être redimensionné. Pas de CRC/version ni contrôle d'échec.

### Interface Web / Réseau

- [majeur] `handleGet` concatène les valeurs de chaînes sans guillemets JSON (315–318). Avec les défauts, on obtient notamment `"staSsid":,` : la réponse ne se parse pas, `catch` masque l'erreur et l'interface ne se remplit pas.
- [majeur] Polling réécrivant tous les champs chaque seconde sans protection du focus (428–439) ; la saisie serait écrasée après réparation du JSON. Le formulaire transmet toujours les quatre champs WiFi et déclenche donc toujours la branche de redémarrage, même pour un ratio ; `ESP.restart` précède l'envoi de la réponse (352–357).
- [majeur] Paramètres sans authentification, secrets renvoyés par l'API ; aucune protection des mutations. `WiFi.connect(ssid, pass)` (499) ne remplace pas `WiFi.begin` dans le cœur cible.

### Qualité de code générale (négatif)

- [critique] `const char* HTML_PAGE;` (300) est une définition globale, puis la variable est redéfinie avec initialiseur (367). Il faut une déclaration `extern` ou déplacer la définition : erreur C++ indépendante de la carte.
- [majeur] Robustesse/conventions : conversions permissives `toFloat`/`toInt`, aucune borne supérieure ni validation de fin de chaîne/valeur finie ; un PPR négatif converti en `uint16_t` peut devenir 65535. Les contrôles HTML ne protègent pas les appels HTTP directs.
- [majeur] Commentaires et README affirment une génération Timer1 matérielle et une persistance qui n'existent pas sur la cible. Cela induit en erreur pour le diagnostic et la mise en service.
- [mineur] DRY/maintenabilité : duplication de la mesure et des états des deux voies, buffers JSON `String` successifs et fort couplage aux globales. Aucun test ni compilation reproductible livré.

Les impacts chiffrés sont des calculs et modèles, pas des mesures électriques. [Vérifications reproduites](_audit/new_competitors_2026_11_27_verification.json).

## ⭐ Note globale : 1,0/10 — Build bloqué et alimentation inadaptée

Les erreurs indépendantes de compilation, stockage et JSON s'ajoutent à un schéma d'alimentation à refaire. Quelques formules et intentions UI sont récupérables.

## ⭐ Note qualité de code : 3,0/10 — Structure lisible, contrats fondamentaux incorrects

Le découpage facilite la lecture, mais ne compense pas les erreurs C++, les formats incohérents, la concurrence et l'absence de gestion d'échecs.

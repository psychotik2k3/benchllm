# Analyse — openfox_strata_qwen3.8-flash-next-iq3_s_medium

**Sources analysées** : [deye_fan/deye_fan.ino](../competitors/openfox_strata_qwen3.8-flash-next-iq3_s_medium/deye_fan/deye_fan.ino), [deye_fan/README.md](../competitors/openfox_strata_qwen3.8-flash-next-iq3_s_medium/deye_fan/README.md).

**Analyse** : 27 novembre 2026. Revue statique ESP8266 ; lignes relatives au sketch. [Méthode et limites](METHODOLOGIE_2026-11-27.md). Aucun build ni essai sur carte/onduleur reproduit.

## ✅ Points techniques positifs

### Temps-réel / ISR

`isrEntree1/2` et `emetteur` en IRAM, différences d'horodatages non signées et accès GPIO directs lorsque les macros sont disponibles. Compteurs de fronts et de resynchronisations pour le diagnostic. La présence d'IRAM ne rend pas ce moteur autonome.

### Démarrage / Boot readiness

GPIO de sortie initialisés LOW dès le début de `setup`, donc transistors de sortie relâchés ; capture armée avant le démarrage WiFi. Aucun signal nominal n'est volontairement envoyé avant la mesure en mode ratio par défaut. La première consigne est cependant calculée seulement dans `loop`. Aucun mécanisme brownout dédié.

### Génération sortie / Timer1

Deux états `Emission`, échéances absolues et budget de huit bascules par appel. Le grand retard est compté et resynchronisé, évitant une boucle de rattrapage illimitée. Aucun Timer1 n'est configuré.

### Fidélité au protocole tachymétrique / Fail-safe

PPR entrée/sortie à 2 ; modes coupé, relais régénéré, ratio et fixe. Timeout d'entrée de 1,5 s, indication visible de l'état maintien. La formule de conversion RPM en demi-période est correcte avant écrêtage.

### Filtres / Signal

Bornes sur la période utilisée dans le calcul RPM et lissage entier 7/8, sans flottants dans les ISR. Les détails d'échantillonnage réduisent toutefois fortement l'intérêt du filtre.

### WiFi / Réseau

AP+STA, sommeil WiFi désactivé, DNS captif et mDNS ; aucune attente longue de connexion STA. Redémarrage WiFi différé deux secondes pour laisser partir la réponse HTTP.

### Gestion mémoire / HEAP

En-tête HTML en PROGMEM, `reserve(5200)` pour la page ; status formaté dans un buffer de 620 octets par `snprintf`. Pas d'allocation dans les handlers d'entrée eux-mêmes.

### Interface Web

Thème sombre, mesures et diagnostics mis à jour chaque seconde sans réécrire les champs du formulaire. États signal/maintien distincts et formulaire par responsabilité. JavaScript extrait des chaînes C++ syntaxiquement valide.

### Persistance / Stockage

Configuration structurée, signature/version et CRC16 calculé jusqu'à `offsetof(Config, crc)` ; le CRC n'inclut pas son propre champ. Sauvegarde déclenchée par action utilisateur, et copies HTTP terminées via `copierChaine`.

### Documentation hardware/code

Schéma OU Schottky + abaisseur 5 V, condensateurs, fusibles, étages NPN d'entrée/sortie et nomenclature. Un seul tach lu par paire, le second explicitement isolé : pas de somme incorrecte de deux collecteurs ouverts. Procédure de mise en service progressive.

### Qualité de code générale (positif)

- **Structure / organisation** : structures distinctes pour acquisition, émission et configuration, fonctions par responsabilité.
- **Lisibilité / nommage** : noms français cohérents et constantes temporelles nommées.
- **Commentaires / documentation inline** : intentions, CRC et câblage expliqués, malgré des promesses temporelles erronées.
- **Gestion d'erreurs / robustesse** : défauts sur CRC invalide, modes et RPM fixes bornés, rattrapage limité.
- **Duplication / DRY** : tableaux à deux voies, boucles et conversions partagées.
- **Respect des conventions C++/Arduino** : types fixes, `static`, références et `offsetof` employés à bon escient dans plusieurs fonctions.
- **Complexité / maintenabilité** : responsabilités identifiables dans un sketch unique ; modes centralisés.
- **Sécurité basique** : `snprintf` et copies bornées avec NUL pour les paramètres HTTP.
- **Testabilité** : conversions et CRC isolables ; diagnostics utiles, mais aucun test livré.

## ❌ Points techniques négatifs

### Génération sortie / Timer1 et temps-réel

- [critique] `emetteur` (236–266) n'est appelé que dans les ISR d'entrée et dans `loop` (276–289, 749). Ni Timer1 ni autre service autonome. À 50 Hz d'entrée, un seul canal fournit un service toutes les 20 ms, alors qu'une sortie ×2,6 nécessite une bascule toutes les 3,85 ms. Si HTTP bloque la boucle, les ISR ne peuvent pas fournir les fronts aux échéances requises ; elles les regroupent après coup.
- [majeur] Exemple du modèle : demi-période 2 ms, échéance 2 ms, prochain appel à 20 ms ; dix fronts sont dus, huit sont basculés dans un seul appel. Avancer l'échéance ne reconstitue pas les impulsions physiques manquées. Au-delà de 120 ms de retard, le calendrier est abandonné sans générer les fronts perdus. Les affirmations de fréquence rigoureusement constante et d'absence de dérive sous web sont donc excessives.
- [majeur] Les sauvegardes appellent `EEPROM.commit` pendant l'émission, sans moteur indépendant (332–335, 669). Une pause flash bloque ce moteur également. Le timeout et les nouvelles consignes sont calculés exclusivement dans `loop` : même maintien désactivé, la coupure n'a pas une borne indépendante de HTTP.
- [mineur] `ecrireSortie` est `inline` sans attribut IRAM explicite (156–164) ; son placement effectif en cas de non-inlining doit être vérifié dans la map. Les lectures alignées individuelles de période et timestamp ne constituent pas un snapshot cohérent de la paire (392–399).

### Fidélité au protocole tachymétrique / Fail-safe

- [majeur] `HOLD_DEFAUT=1` (121) : après le timeout, le mode ratio conserve indéfiniment `rpmMem` (360–385). Un ventilateur calé reste ainsi annoncé en rotation. Le mode fixe avec maintien peut même émettre sans aucun front préalablement reçu. Option explicitée dans l'UI, mais choix par défaut impropre à la détection de panne.
- [majeur] `HALF_MAX_US=16000` impose un minimum réel de 937,5 RPM à PPR=2 ; une demande de 200 RPM devient donc 937,5 RPM, soit ×4,6875. Cela affecte aussi le mode « relais fidèle » et les ratios bas (345–352). Le status annonce les RPM demandés plutôt que ceux réellement écrêtés.
- [majeur] Au premier front, la période est calculée depuis `tFront=0` : c'est l'uptime, pas un tour valide. Un premier front à 500 ms donne artificiellement 60 RPM avant écrêtage de la sortie. Il manque un état d'amorçage exigeant deux fronts réels.

### Filtres / Signal

- [majeur] Le lissage 7/8 est exécuté à chaque tour de boucle, même sans nouveau front (401–406). À mesure brute identique, dix boucles après une marche de 1 000 à 2 000 RPM amènent déjà environ 1 737 RPM, contre 1 125 après une seule boucle : filtrage dépendant de la charge HTTP, pas de l'échantillonnage.
- [majeur] Les ISR remplacent toujours période et timestamp, même pour un glitch inférieur à 100 µs. Le rejet ultérieur ne préserve pas la dernière paire de fronts valide ; un bruit fréquent peut entretenir la présence tout en laissant les anciens RPM. Borne haute de calcul à 300 000 RPM, peu discriminante pour les Noctua.

### Démarrage / Boot readiness

- [majeur] Délai série de 150 ms puis délais WiFi de 60+150 ms ; première consigne uniquement après la fin de `setup` (698–750). Borne logicielle minimale d'environ 360 ms, plus EEPROM, réseau et logs, avant la première consigne en mode ratio. Les ISR d'entrée appelant un émetteur à consigne zéro ne changent pas cela. Temps power-on réel non mesuré ; seuil Deye inconnu.

### WiFi / Interface Web

- [majeur] Includes ESP8266 mais `<WebServer.h>` et `WebServer` (83, 218) : dans le cœur ESP8266 3.1.2, l'en-tête et le type livrés sont `ESP8266WebServer.h` et `ESP8266WebServer`. Aucun alias ou bibliothèque de compatibilité fourni. Build bloqué avec l'installation standard recommandée. [En-tête officiel](https://github.com/esp8266/Arduino/blob/3.1.2/libraries/ESP8266WebServer/src/ESP8266WebServer.h).
- [majeur] Routes de réglage, WiFi et usine sans authentification ni jeton CSRF. Secrets présentés dans des champs texte ordinaires ; SSID et mots de passe insérés sans échappement dans des attributs HTML entre apostrophes (575–582). Une apostrophe casse le champ ; une chaîne construite peut injecter du balisage/script dans la page de configuration.

### Persistance / Stockage

- [majeur] Retour `EEPROM.commit` ignoré : la réponse indique un enregistrement sans preuve de réussite. Les chaînes relues sous CRC ne sont pas explicitement terminées ; pas de validation des flottants finis. Un CRC assure l'intégrité des octets, pas la validité de tous leurs champs.

### Documentation hardware/code

- [majeur] Entrée NPN : le schéma ne fournit pas de pull-up du côté tach ventilateur et suppose un pull-up interne au Noctua. Pour un tach collecteur ouvert pur, la résistance de collecteur côté GPIO ne polarise pas la base côté fan : sans source haute identifiée, l'entrée ne commute pas. Ajouter une polarisation adaptée et vérifier le modèle exact ; le [document Noctua sur les tach PWM](https://cdn.noctua.at/preview/media/Noctua_PWM_specifications_white_paper.pdf) décrit une sortie ouverte et une résistance externe, mais ne qualifie pas à lui seul ces modèles FLX à trois fils.
- [mineur] README : un étage NPN à masse commune n'est pas une isolation galvanique. L'interdiction de GPIO12 fondée sur une sélection de flash à 1,8 V mélange également les propriétés d'autres ESP avec la cible ESP8266. La référence Mini360/MP1584 est à clarifier selon le module réellement acheté. Ces erreurs n'annulent pas le bon principe OU Schottky + buck.

### Qualité de code générale (négatif)

- [majeur] Robustesse : parsing permissif `toFloat`/`toInt`, modification directe de la configuration en place (647–670), sans validation globale ni fin de chaîne. Les comparaisons de bornes ne rejettent pas NaN avant conversion flottant→entier ; publication et persistance ne sont pas transactionnelles.
- [majeur] Commentaires/contrats : les affirmations « jamais sur le chemin du signal » pour HTTP et « fréquence moyenne ne dérive jamais » sont contredites par le scheduler. Elles compliquent l'identification de la défaillance principale.
- [mineur] Maintenabilité/testabilité : UI et logique matérielle dans un même sketch, allocations `String` pour la page ; aucun test ni map de placement. Comparaison absolue `millis() >= g_redemarrageA` (756) incorrecte autour du wrap : un redémarrage prévu dans deux secondes peut être immédiat.

Les impacts chiffrés sont des calculs et modèles, pas des mesures sur onduleur. [Vérifications reproduites](_audit/new_competitors_2026_11_27_verification.json).

## ⭐ Note globale : 2,0/10 — Build à corriger, génération non autonome

Le câblage de sortie et plusieurs composants logiciels sont récupérables, mais le cœur temporel doit être remplacé et le maintien par défaut revu.

## ⭐ Note qualité de code : 4,8/10 — Organisation utile, robustesse insuffisante

Structures et factorisation correctes ; erreurs d'API, contrats temporels faux, validation et sécurité empêchent une meilleure note.

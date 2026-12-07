# Analyse — qwen4-35b-a3b-ud-iq4_xs_high

**Sources analysées** : `deye_fan.ino`, `schema_electronique.md`.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- ISR Timer1 courte, en IRAM, avec accès GPIO direct et sans allocation.
- Les entrées tach utilisent des interruptions dédiées.

### Démarrage / Boot readiness
- Sorties et timer sont initialisés avant le réseau.

### Fidélité au protocole tachymétrique
- La formule d'affichage à 2 impulsions/tour et les ratios par canal sont présents.

### WiFi / Réseau
- AP+STA, portail captif et page en PROGMEM.

### Persistance / Stockage
- Mot magique et bornes de ratios.

### Documentation hardware/code
- Pull-ups tach Noctua à 3,3 V et sorties NPN collecteur ouvert sont correctement identifiés.
- Schottky et buck sont proposés pour les deux rails.

### Qualité de code générale (positif)
- **Structure / organisation** : sections et fonctions bien séparées.
- **Lisibilité / nommage** : constantes et variables explicites.
- **Commentaires / documentation inline** : l'architecture alternée est décrite honnêtement.
- **Gestion d'erreurs / robustesse** : ratios EEPROM bornés.
- **Duplication / DRY** : deux canaux encore traités séparément.
- **Respect des conventions C++/Arduino** : ISR annotées et données partagées volatiles.
- **Complexité / maintenabilité** : code de taille modérée.
- **Sécurité basique** : aucune authentification.
- **Testabilité** : aucun test fourni.

---

## ❌ Points techniques négatifs

### Génération sortie / Timer1 (critique)
- [critique] Un seul calendrier alterne obligatoirement les canaux : chaque bascule d'un canal est espacée de `halfTicks9 + halfTicks6` — impact : deux fréquences indépendantes ne peuvent pas être produites.
- [critique] Le code remplace les deux consignes par une moyenne commune — impact : dès que les RPM simulés diffèrent, les deux sorties reçoivent la même fréquence moyenne au lieu de leurs fréquences demandées.
- [critique] Même avec des RPM égaux, chaque sortie ne bascule qu'un tick sur deux ; les délais choisis correspondent déjà à une demi-période — impact : la fréquence complète de sortie est environ deux fois trop faible.
- [majeur] Le moteur est qualifié de déterministe mais utilise une interruption CPU masquable — impact : aucune isolation totale vis-à-vis du SDK.

### Fidélité au protocole tachymétrique / Fail-safe (majeur)
- [majeur] Mesure par comptage sur fenêtres d'une seconde — impact : granularité de 30 RPM par impulsion, réponse lente et stall détecté tardivement.
- [majeur] Le timeout de 3 s maintient longtemps une consigne stale — impact : panne réelle masquée pendant plusieurs secondes.

### Filtres / Signal (majeur)
- [majeur] Aucun filtrage de période, deglitch ou validation de plage — impact : les parasites modifient directement le RPM de la fenêtre.

### Persistance / Stockage (majeur)
- [majeur] Aucun CRC/version et écriture EEPROM immédiate — impact : corruption silencieuse et usure lors de modifications répétées.

### WiFi / Sécurité (majeur)
- [majeur] AP ouvert et routes sans authentification/CSRF — impact : prise de contrôle triviale des ratios et du WiFi.

### Documentation hardware/code (majeur)
- [majeur] Le schéma recommande de mettre deux tach de ventilateurs en parallèle et affirme que la fréquence du plus lent serait obtenue — impact : deux collecteurs ouverts asynchrones combinent leurs niveaux et produisent un signal incohérent, pas une mesure conservatrice fiable.

### Qualité de code générale (négatif)
- [critique] Le commentaire reconnaît l'erreur de moyenne mais la qualifie de « négligeable » sans borne — impact : violation directe de l'exigence de deux canaux.
- [mineur] Parsing JSON manuel incomplet et interface sans échappement robuste.

---

## ⭐ Note globale : 1,6/10 — Architecture incapable de produire les deux fréquences demandées
Le partage alterné de Timer1 est mathématiquement inadéquat et ralentit en plus les sorties. Le firmware ne remplit donc pas sa fonction centrale.

## ⭐ Note qualité de code : 5,5/10 — Présentation correcte autour d'un choix d'architecture invalide
Le code est lisible et documenté, mais l'absence de vérification mathématique et de tests de fréquence pèse lourd.

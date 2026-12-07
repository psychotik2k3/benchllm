# Analyse — qwen4-35b-a3b-ud-iq4_xs_high_q4

**Sources analysées** : `deye_fan.ino`, `SCHEMA.md`.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Timer1 à tick fixe, ISR en IRAM et tentative d'accès GPIO direct.
- Capture par interruptions GPIO et timestamps cycle.

### Génération sortie / Timer1
- Diviseurs indépendants par canal et formule conceptuelle RPM/PPR/ratio correcte.

### Filtres / Signal
- Fenêtre de 500 ms et timeout de deux secondes.

### WiFi / Réseau
- AP+STA, mDNS, scan WiFi et interface complète.

### Persistance / Stockage
- Mot magique et somme de contrôle.

### Documentation hardware/code
- OR-ing Schottky, buck et collecteurs ouverts sont décrits.

### Qualité de code générale (positif)
- **Structure / organisation** : sections et handlers bien séparés.
- **Lisibilité / nommage** : variables et unités compréhensibles.
- **Commentaires / documentation inline** : description détaillée de l'intention.
- **Gestion d'erreurs / robustesse** : bornes de ratios et longueurs WiFi.
- **Duplication / DRY** : logique des canaux dupliquée mais parallèle.
- **Respect des conventions C++/Arduino** : ISR annotées et variables volatiles.
- **Complexité / maintenabilité** : code long mais navigable.
- **Sécurité basique** : aucune authentification.
- **Testabilité** : aucun build/test fourni.

---

## ❌ Points techniques négatifs

### Génération sortie / Timer1 (critique)
- [critique] `GPIO_BIT_OUT1` et `GPIO_BIT_OUT2` sont déclarés `uint8_t` alors que `1 << 14` et `1 << 12` nécessitent au moins 16 bits ; les deux constantes sont tronquées à zéro — impact : `GPOS/GPOC` n'écrivent aucun bit et aucune sortie tach n'est produite.
- [majeur] La configuration annonce une IRQ à 10 kHz totalement isolée, mais Timer1 est une interruption CPU masquable — impact : WiFi/flash peuvent retarder des ticks.

### Temps-réel / ISR (majeur)
- [majeur] `calculateRPM()` et `updateLED()` sont exécutés par `Ticker`, avec flottants et appels non documentés comme ISR-safe — impact : risque de latence ou d'accès flash depuis un contexte timer.

### Fidélité au protocole tachymétrique / Fail-safe (majeur)
- [majeur] Mesure par fenêtres de 500 ms sans filtre de période ni validation de front — impact : réponse quantifiée et parasites directement comptés.
- [majeur] Le timeout en cycles suppose 80 MHz sans imposer/valider la fréquence CPU — impact : délai faux si compilation à 160 MHz.

### Persistance / Stockage (majeur)
- [majeur] Somme additive faible, format sans version et chaînes insuffisamment validées — impact : corruptions multiples non détectées.

### WiFi / Sécurité (majeur)
- [majeur] Clé AP fixe, endpoints sans authentification ni CSRF — impact : réglages accessibles à tout client.

### Documentation hardware/code (majeur)
- [majeur] Les entrées requièrent des PC817, absents de la liste de composants, et la documentation confond parfois tension tach Noctua et tension tach Deye — impact : solution hors matériel et câblage ambigu.
- [mineur] Le schéma propose un pull-up Deye externe vers une tension inconnue — impact : valeur/source impossible à définir sans mesure.

### Qualité de code générale (négatif)
- [critique] Une erreur de type élémentaire dans les masques détruit la fonction centrale — impact : absence manifeste de compilation avec avertissements et de test GPIO.
- [mineur] Grande page HTML construite en `String` à chaque requête.

---

## ⭐ Note globale : 0,8/10 — Aucune sortie tach à cause de masques nuls
Le firmware est riche et conceptuellement organisé, mais les écritures GPIO critiques ciblent le masque zéro.

## ⭐ Note qualité de code : 5,9/10 — Bonne présentation, erreur de type bloquante
La structure est supérieure au score fonctionnel, mais une revue minimale ou un test matériel aurait immédiatement révélé la troncature.

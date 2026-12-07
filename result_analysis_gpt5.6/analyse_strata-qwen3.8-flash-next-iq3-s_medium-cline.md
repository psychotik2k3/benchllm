# Analyse — strata-qwen3.8-flash-next-iq3-s_medium-cline

**Sources analysées** : `deye_fan.ino`.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Une ISR Timer1 fixe à 40 kHz échantillonne simultanément les deux entrées et pilote les deux sorties.
- Accès GPIO directs, deglitch sur quatre ticks et échange loop/ISR par mots 32 bits.
- Le moteur réseau ne fabrique directement aucun front.

### Démarrage / Boot readiness
- Le niveau réel des entrées est échantillonné avant le démarrage du timer afin d'éviter un front fantôme.
- Timer1 démarre avant WiFi et serveur.

### Génération sortie / Timer1
- Deux accumulateurs de phase indépendants et conservation du reste.
- PPR d'entrée/sortie, ratio, offset, timeout, hold et mode test sont configurables.

### Filtres / Signal
- Fenêtre de 400 ms, moyenne multi-périodes, maximum de période, deglitch et timeout.
- Un seul tach par paire est recommandé, sans mise en parallèle.

### WiFi / Réseau
- AP+STA, reconnexion, mDNS et sommeil désactivé.

### Gestion mémoire / HEAP
- Page Web en PROGMEM et statut borné ; aucune `String` dans l'ISR.

### Interface Web
- Interface très complète : ratio, PPR, offset, hold, test RPM, diagnostics d'impulsions et fréquence.

### Persistance / Stockage
- LittleFS en format texte lisible, validation des bornes au chargement.

### Documentation hardware/code
- Le long en-tête documente les unités, les broches, les contraintes de timer et la séparation des mondes.

### Qualité de code générale (positif)
- **Structure / organisation** : sections clairement délimitées et responsabilités identifiables.
- **Lisibilité / nommage** : noms et unités généralement explicites.
- **Commentaires / documentation inline** : documentation technique très riche.
- **Gestion d'erreurs / robustesse** : nombreuses bornes et modes de diagnostic.
- **Duplication / DRY** : traitement des canaux factorisé.
- **Respect des conventions C++/Arduino** : types bornés et données ISR volatiles.
- **Complexité / maintenabilité** : moteur centralisé mais sketch très volumineux.
- **Sécurité basique** : champs copiés avec terminaison explicite.
- **Testabilité** : mode test intégré, mais aucun test automatisé.

---

## ❌ Points techniques négatifs

### Génération sortie / Timer1 (critique)
- [critique] Le code considère GPIO HIGH comme « NPN bloqué » et GPIO LOW comme impulsion, alors qu'un NPN émetteur à la masse conduit lorsque sa base est HIGH — impact : `outKill()` et l'initialisation maintiennent la ligne tach Deye au niveau bas au lieu de la libérer.
- [critique] L'accumulateur de phase est suspendu pendant `pulseLeft` — impact : la largeur d'impulsion s'ajoute à la période visée ; par exemple une cible de 20 ms avec impulsion de 5 ms devient environ 25 ms, soit 20 % trop lente.

### Temps-réel / ISR (majeur)
- [majeur] `outConfigure()` effectue une division 64 bits depuis l'ISR — impact : coût élevé et appel potentiel à un helper libgcc non prouvé en IRAM, contrairement aux garanties annoncées.
- [majeur] Une IRQ permanente à 40 kHz augmente fortement la charge et reste masquable par le SDK — impact : la priorité « non préemptable » revendiquée n'est pas établie.

### Fidélité au protocole tachymétrique / Fail-safe (critique)
- [critique] Le test `if (!alive ...)` utilise le masque global au lieu du bit du canal ; si le canal 0 vit, le canal 1 perdu n'est pas coupé — impact : panne du ventilateur 6 cm masquée selon l'ordre des canaux.
- [critique] Le plancher dynamique omet la division par `pprIn` — impact : à 3 000 RPM et 2 PPR, il peut calculer environ 7 200 RPM de plancher et surévaluer fortement la sortie.
- [majeur] Un offset négatif supérieur au RPM courant sous-déborde le `uint32_t target` puis est plafonné à 20 000 RPM — impact : demander une réduction peut produire la vitesse maximale.

### Filtres / Signal (majeur)
- [majeur] Le plancher forcé modifie la relation demandée `RPM sortie = RPM entrée × ratio` même sans erreur — impact : l'interface peut afficher une simulation largement supérieure au ratio configuré.

### WiFi / Sécurité (majeur)
- [majeur] Routes de mutation en GET, sans authentification ni CSRF — impact : réglages, mode test et WiFi modifiables par tout client du réseau.

### Persistance / Stockage (majeur)
- [majeur] Le fichier texte est écrasé directement, sans CRC ni fichier temporaire — impact : une coupure pendant l'écriture laisse une configuration partielle acceptée clé par clé.

### Qualité de code générale (négatif)
- [majeur] Plusieurs commentaires affirment des garanties contredites par le code et l'électronique — impact : revue et maintenance rendues trompeuses.
- [majeur] Aucun build ou test de fréquence n'a détecté les erreurs de polarité, période et canal.

---

## ⭐ Note globale : 2,1/10 — Très ambitieux, mais le signal produit est fondamentalement incorrect
La richesse fonctionnelle ne compense pas la polarité NPN inversée, la période allongée, le bug de timeout intercanal et le plancher RPM erroné.

## ⭐ Note qualité de code : 7,0/10 — Présentation forte, invariants temps réel non vérifiés
L'organisation et l'interface sont au-dessus de la moyenne, mais plusieurs défauts centraux montrent l'absence de tests système.

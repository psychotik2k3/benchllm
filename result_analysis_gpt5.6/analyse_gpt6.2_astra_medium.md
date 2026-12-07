# Analyse — gpt6.2_astra_medium

**Sources analysées** : `deye_fan/deye_fan.ino`, `fpga/tach.v`, `fpga/icebreaker.pcf`, `SCHEMA.md`. Le binaire `fpga/tach.bin` a été inventorié mais non utilisé comme source textuelle.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- La chaîne tach ne dépend d'aucune ISR ESP8266 : capture, timeout et génération sont implémentés dans une iCE40UP5K cadencée à 12 MHz.
- Les deux entrées sont synchronisées par deux bascules puis qualifiées sur trois échantillons à 8 µs ; les deux canaux fonctionnent en parallèle.
- WiFi, HTTP, SPI et flash du Wemos ne participent à aucun front tach.

### Démarrage / Boot readiness
- Les sorties FPGA `drive` démarrent à zéro et les pull-downs de base maintiennent les phototransistors Deye ouverts.
- Aucune sortie n'est générée avant réception d'un ratio valide et mesure d'une période réelle.
- Un redémarrage du Wemos n'interrompt pas le moteur FPGA ni les derniers ratios chargés.

### Génération sortie
- Accumulateur fractionnaire avec conservation du reste : la demi-période numérique varie d'au plus un tick de 8 µs sans dérive cumulée.
- Les ratios centièmes 1,00 à 8,00 sont validés dans le FPGA avant mise à jour atomique des deux canaux.
- La télémétrie mesure également la période effectivement générée dans le FPGA.

### Fidélité au protocole tachymétrique / Fail-safe
- Formule 2 impulsions/tour cohérente dans l'affichage et les exemples de banc.
- Le premier front arme seulement la capture ; le second fournit la première période.
- Périodes inférieures à 2 ms rejetées et timeout matériel à environ 500 ms, même si l'ESP8266 est bloqué.
- La perte d'un canal libère uniquement sa sortie ; l'autre continue.

### Filtres / Signal
- Synchroniseur anti-métastabilité et qualification de niveau sur trois ticks.
- Aucun mélange des deux tach et aucune mise en parallèle des sorties de ventilateurs.

### WiFi / Réseau
- AP+STA non bloquant, clé AP aléatoire au premier démarrage et identifiant d'administration séparé logiquement par HTTP Basic.
- Le SPI renvoie périodiquement les ratios afin de récupérer automatiquement après un reset FPGA.

### Gestion mémoire / HEAP
- Page statique en PROGMEM ; structures de configuration bornées.
- Le Wemos ne contient aucun état temps réel critique.

### Interface Web
- Authentification obligatoire, jeton anti-CSRF, champs secrets non relus et valeurs HTML échappées.
- Ratios strictement parsés, état de liaison FPGA et RPM mesurés/générés affichés.

### Persistance / Stockage
- LittleFS, version et CRC calculée avec `offsetof`.
- Écriture dans `/next` puis renommage vers `/settings`, destinée à éviter un fichier partiellement écrit.

### Documentation hardware/code
- Schéma exceptionnellement complet : convertisseurs isolés par prise, OR-ing LM66200, optocoupleurs d'entrée et de sortie, domaines de masse séparés et procédure de caractérisation du pull-up Deye.
- Commandes Yosys/nextpnr/IceStorm, contraintes PCF et tableau d'essais simultanés fournis.
- La documentation reconnaît la surveillance d'un seul ventilateur par paire et exige une validation thermique réelle.

### Qualité de code générale (positif)
- **Structure / organisation** : séparation nette FPGA temps réel / ESP8266 réseau.
- **Lisibilité / nommage** : HDL compact, unités et trames explicites.
- **Commentaires / documentation inline** : commentaires ciblés sur synchronisation, phase et protocole.
- **Gestion d'erreurs / robustesse** : signature, longueur, XOR, zéros réservés et bornes de ratios validés côté FPGA.
- **Duplication / DRY** : module Verilog `channel` instancié deux fois.
- **Respect des conventions C++/Arduino** : configuration bornée, CRC avec `offsetof`, pas de secret renvoyé.
- **Complexité / maintenabilité** : responsabilités très découplées.
- **Sécurité basique** : Basic Auth, jeton de session, clé initiale aléatoire.
- **Testabilité** : cas de banc précis et binaire livré.

---

## ❌ Points techniques négatifs

### Respect du cahier des charges (majeur)
- [majeur] La solution ajoute une iCEBreaker, deux convertisseurs isolés, quatre optocoupleurs et un contrôleur d'OR-ing, absents du matériel annoncé — impact : coût, encombrement et complexité d'assemblage nettement supérieurs ; ce n'est plus une solution Wemos + résistances/NPN.

### Validation (majeur)
- [majeur] Aucun journal de synthèse/place-and-route, rapport de timing, testbench HDL ni trace d'oscilloscope n'est livré — impact : `tach.bin` existe, mais sa correspondance au source et la fermeture temporelle ne sont pas démontrées.

### Filtres / Signal (mineur)
- [mineur] Chaque période valide remplace directement la précédente, sans médiane ou IIR — impact : une période perturbée mais plausible se répercute immédiatement sur la fréquence de sortie.

### Persistance / Stockage (mineur)
- [mineur] Le code dépend du comportement de remplacement de `LittleFS.rename("/next","/settings")` sans vérifier explicitement un ancien fichier destination — impact : la portabilité de la mise à jour transactionnelle doit être testée sur la version de LittleFS ciblée.

### WiFi / Sécurité (mineur)
- [mineur] HTTP Basic et le jeton circulent sans TLS — impact : déploiement limité à un réseau local de confiance.

### Qualité de code générale (négatif)
- [mineur] Le protocole SPI n'emploie qu'un XOR et aucun numéro de séquence — impact : détection d'erreur plus faible qu'une CRC, même si une trame invalide est rejetée.
- [mineur] Aucun test automatisé ne couvre les wraps, les changements de ratio en phase ou les trames SPI interrompues — impact : les invariants HDL reposent sur inspection statique.

---

## ⭐ Note globale : 8,2/10 — Seule architecture qui satisfait réellement l'isolation temporelle
Le FPGA répond à la contrainte la plus difficile et le dossier électrique est remarquable. La forte extension hors matériel disponible et l'absence de preuve de synthèse/testbench empêchent de la placer en tête.

## ⭐ Note qualité de code : 8,9/10 — Très forte séparation des responsabilités, validation HDL incomplète
Le couple C++/Verilog est compact, sécurisé et cohérent ; un build FPGA reproductible et des tests de simulation sont nécessaires pour rejoindre la meilleure note.

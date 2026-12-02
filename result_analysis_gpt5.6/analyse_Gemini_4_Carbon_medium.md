# Analyse — Gemini_4_Carbon_medium

**Sources analysées** :
- `competitors/Gemini_4_Carbon_medium/deye_fan.ino`
- `competitors/Gemini_4_Carbon_medium/SCHEMA_ELECTRONIQUE.md`
- `competitors/Gemini_4_Carbon_medium/schema_complet.svg`

**Méthode** : analyse statique intégrale des sources actuelles. Les affirmations de précision, de compilation et de tenue électrique ne sont retenues comme prouvées que lorsqu'un artefact reproductible ou un calcul suffisant les étaye.

---

## ✅ Points techniques positifs

### Temps-réel / ISR
- Le pipeline critique est concentré dans une NMI FRC1 : échantillonnage direct de `GPI`, accès `GPOS`/`GPOC`, horodatage CCOUNT et helpers forcés inline en IRAM.
- Les données utilisées par la NMI sont statiques en DRAM; aucun flottant, aucune allocation et aucune division générale ne sont exécutés dans le chemin temps réel.
- La télémétrie multi-champs NMI→Web est publiée par seqlock, tandis que le ratio Web→NMI est converti hors interruption puis publié dans un mot 32 bits aligné.

### Démarrage / Boot readiness
- Les sorties Deye sont relâchées explicitement avant le démarrage du réseau.
- Le moteur tach est initialisé avant le WiFi, le serveur HTTP et les tentatives STA.
- Après un arrêt, le premier front ne sert que de référence; le deuxième intervalle valide est nécessaire pour réactiver la sortie.

### Génération sortie / Timer1
- Les deux canaux partagent un ordonnanceur one-shot qui choisit la plus proche échéance entre le prochain échantillonnage et les fronts de sortie.
- Les dates de sortie sont avancées par `nextOutEdgeCycle += hp`, ce qui évite d'accumuler la latence ISR.
- Le calcul Q16 décomposé reste en arithmétique 32 bits et la resynchronisation évite une rafale de fronts lorsqu'une échéance est dépassée.

### Fidélité au protocole tachymétrique / Fail-safe
- Les formules sont cohérentes avec deux impulsions par tour : un tour mesuré sur deux intervalles produit une demi-période de sortie égale à `revCycles / (4 × ratio)`.
- Le timeout NMI de 1,2 s relâche électriquement la sortie et efface état de synchronisation, période lissée et consigne de sortie.
- Une reprise après stall repart donc bien de `IDLE`, sans réutiliser une fréquence périmée.

### Filtres / Signal
- L'intégrateur exige trois niveaux identiques à 50 µs d'intervalle, soit 150 µs de stabilité, avant de reconnaître une transition.
- Les intervalles inférieurs à 2 ms sont rejetés sans rafraîchir `lastEdgeCycle`.
- La mesure utilise deux intervalles consécutifs pour annuler l'asymétrie des deux impulsions par tour, puis un IIR entier avec adoption rapide des variations supérieures à 25 %.

### WiFi / Réseau
- AP+STA, `WIFI_NONE_SLEEP`, scan asynchrone et reconnexion STA non bloquante sont présents.
- La machine d'états évite de laisser un scan de canaux STA permanent perturber le SoftAP lorsqu'un client y est connecté.
- Aucun mot de passe n'est renvoyé par l'API d'état.

### Gestion mémoire / HEAP
- La page principale est en `PROGMEM` et le JSON de statut est construit dans un tampon borné.
- Le chemin de télémétrie courant n'alloue pas de grand `String`; l'allocation dynamique est limitée au scan WiFi et aux arguments HTTP occasionnels.

### Interface Web
- L'interface différencie clairement RPM mesurés et simulés, fréquences, activité, ratios, état WiFi, mémoire et uptime.
- Le polling n'écrase les champs de configuration qu'à l'initialisation, ce qui préserve la saisie utilisateur.
- Les mots de passe restent masqués et une chaîne vide conserve les secrets existants.

### Persistance / Stockage
- La configuration combine magie, version et CRC32 calculée avec `offsetof(PersistedConfig, crc32)`, sans dépendre du padding final.
- Les tailles des chaînes sont bornées et une terminaison NUL est rétablie après chargement.

### Documentation hardware/code
- Le dossier distingue correctement le tach d'un seul ventilateur par paire et interdit la mise en parallèle de deux sorties tach asynchrones.
- Les entrées Noctua disposent d'un pull-up 3,3 V et d'un tampon NPN; les sorties Deye reproduisent un collecteur ouvert avec pull-down base-émetteur.
- Schéma SVG, BOM, brochages TO-92 et procédure de mise sous tension facilitent l'audit et le montage.

### Qualité de code générale (positif)
- **Structure / organisation** : sections cohérentes et état par canal regroupé dans `TachChannelNmi`.
- **Lisibilité / nommage** : unités et sens des grandeurs sont généralement explicites (`Cycles`, `Us`, `Q16`, `HalfPeriod`).
- **Commentaires / documentation inline** : les invariants de synchronisation, de phase et de protocole sont décrits près du code concerné.
- **Gestion d'erreurs / robustesse** : CRC, valeurs par défaut, bornes de ratio et reprise WiFi non bloquante sont traités.
- **Duplication / DRY** : les deux voies utilisent les mêmes fonctions paramétrées.
- **Respect des conventions C++/Arduino** : types fixes, `constexpr`, `volatile` et portée `static` sont largement utilisés à bon escient.
- **Complexité / maintenabilité** : malgré la taille du sketch, les sous-systèmes sont découpés en fonctions identifiables.
- **Sécurité basique** : copies bornées, échappement JSON et non-divulgation des mots de passe évitent plusieurs défauts fréquents.
- **Testabilité** : les conversions Q16 sont isolées dans de petites fonctions, donc extractibles vers des tests natifs.

---

## ❌ Points techniques négatifs

### Démarrage / Boot readiness
- [majeur] : `loadConfigFromEeprom()` précède Timer1 et peut effectuer un `EEPROM.commit()` sur une EEPROM vierge ou corrompue — impact : la promesse « < 30 ms » n'est pas garantie et le Deye ne reçoit aucun tach pendant cette écriture Flash.
- [majeur] : aucune période provisoire n'est émise avant le deuxième front d'entrée — impact : le Deye voit 0 RPM pendant le boot, la montée en vitesse et l'amorçage de chaque canal.

### Temps-réel / ISR
- [majeur] : la NMI échantillonne en permanence à 20 kHz, même lorsqu'aucun ventilateur ne tourne — impact : charge CPU non mesurée et réduction du temps disponible pour la pile WiFi.
- [majeur] : le choix 80/160 MHz relit dans chaque NMI le registre non documenté `0x3FF00014` — impact : portabilité fragile selon révision silicium et version du core ESP8266.
- [mineur] : aucune map linker ne prouve que toutes les références transitives et macros Timer1 restent accessibles lorsque le cache Flash est indisponible — impact : l'isolation NMI demeure une conclusion statique, pas une preuve de build.

### Fidélité / Filtres
- [majeur] : seule une borne minimale de période d'entrée existe; aucun maximum cohérent avec les Noctua n'est appliqué avant le timeout de 1,2 s — impact : un deuxième front isolé après presque 1,2 s peut activer une sortie artificielle à la fréquence plancher.
- [mineur] : un seul intervalle valide après le front de référence suffit à passer en `RUN` — impact : la sortie démarre avant confirmation par plusieurs périodes cohérentes.
- [majeur] : un seul ventilateur est surveillé dans chaque paire — impact : l'arrêt du second Noctua reste invisible au simulateur.

### Hardware / Alimentation
- [critique] : l'OR-ing utilise les jonctions base-collecteur de S8050 comme diodes de puissance, mais le courant direct continu de cette jonction n'est pas qualifié par la valeur `I_B max` citée — impact : échauffement, partage de courant et durée de vie ne sont pas garantis pour les pointes WiFi.
- [critique] : le régulateur discret ne comporte ni compensation ni capacité de réservoir externe et sa référence dépend directement du `VBE` de Q9 — impact : oscillation, dépassement au démarrage ou chute de tension lors des pointes RF possibles; les condensateurs embarqués du Wemos ne valident pas la boucle externe.
- [majeur] : à 12,5 V et 320 mA, les trois ballasts dissipent transitoirement environ 0,7 à 0,8 W chacun, et non ~215 mW — impact : marge thermique TO-92 faible, surtout en enceinte chaude.
- [majeur] : la documentation annonce une régulation maîtrisée de 0 à 70 °C sans tolérances de gain, dispersion de `VBE`, analyse de stabilité ni mesure — impact : la plage 4,11–5,27 V reste une estimation non démontrée.

### WiFi / Sécurité
- [majeur] : aucune authentification HTTP, protection CSRF/origin ou limitation de requêtes ne protège les routes de ratio, WiFi et reset — impact : tout client AP/LAN peut modifier la simulation ou effacer la configuration.
- [majeur] : `String::toFloat()` transforme une valeur invalide en zéro, ensuite silencieusement ramené à 0,10 — impact : une requête mal formée applique une consigne valide mais inattendue au lieu de renvoyer HTTP 400.
- [mineur] : les échecs EEPROM sur `/api/ratios` sont signalés dans le JSON mais toujours avec HTTP 200 — impact : automatisation cliente susceptible de considérer l'écriture comme réussie.

### Qualité de code générale (négatif)
- [majeur] : firmware, HTML, CSS et JavaScript dépassent 1 200 lignes dans un sketch unique — impact : revue, portage du bas niveau NMI et tests isolés plus difficiles.
- [majeur] : aucun test automatisé, build reproductible, map IRAM ou mesure oscilloscope n'est livré — impact : compilation, jitter, charge NMI, reprise après stall et comportement de l'alimentation ne sont pas reproduisibles.
- [mineur] : plusieurs commentaires promettent « isolation totale », « zéro gigue » ou « continuité absolue » — impact : niveau de certitude supérieur aux preuves fournies.

## ⭐ Note globale : 6,9/10 — Excellent firmware temps réel, alimentation discrète insuffisamment qualifiée

Le moteur NMI et la reprise après stall placent Carbon parmi les meilleurs firmwares du lot. La note globale reste nettement plus basse que sa note de code parce que le montage d'alimentation repose sur des jonctions et une boucle linéaire non qualifiées, sans validation thermique ou dynamique.

## ⭐ Note qualité de code : 8,1/10 — Architecture NMI rigoureuse, monolithe non testé

L'état par canal, les calculs, le seqlock, la persistance et la sérialisation sont soignés. Les API privées, le registre CPU non documenté, l'absence de tests et le fichier monolithique empêchent une note supérieure.

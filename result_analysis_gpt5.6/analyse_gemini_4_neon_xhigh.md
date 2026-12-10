# Analyse — gemini_4_neon_xhigh

**Sources analysées** : [deye_fan.ino](../competitors/gemini_4_neon_xhigh/deye_fan.ino), [schéma Markdown](../competitors/gemini_4_neon_xhigh/schema_electronique.md) et [schéma SVG](../competitors/gemini_4_neon_xhigh/schema_electronique.svg).

**Vérifications** : échec du build du sketch inchangé sous Arduino CLI 1.3.1, `esp8266:esp8266:d1_mini`, cœur 3.1.2. Un essai **distinct sur hôte** a exécuté `sampleChannelInput()` et ses filtres extraits du sketch, avec des registres GPIO simulés, pour distinguer perte du signal et périodes invalides. Le SVG est un XML valide ; ce contrôle ne valide pas ses connexions électriques. Aucun essai physique.

## ✅ Points techniques positifs

### Temps réel / ISR et génération
Contrairement aux variantes medium et high, **la capture aussi** est déplacée dans la NMI. Le même gestionnaire lit `GPI` pour les deux voies toutes les 100 µs, maintient des échéances distinctes pour les deux sorties et privilégie les fronts de sortie. Il travaille en entiers Q24 et écrit directement `GPOS`/`GPOC`. Cette solution supprime la dépendance des entrées à l'IRQ GPIO ordinaire ; elle ne constitue pas un équipement temporel indépendant de l'ESP8266.

### Démarrage, mesure et filtrage
Le moteur démarre après l'EEPROM mais avant le WiFi, à partir du niveau physique initial des broches. Trois échantillons stables qualifient un changement de niveau. Le premier front amorce la mesure et deux périodes valides activent la sortie. Médiane sur trois périodes et IIR entier amortissent les anomalies isolées. Les formules RPM d'entrée et de sortie distinguent période et demi-période à 2 PPR. En **silence complet**, 6 000 échantillons sans front libèrent le collecteur et effacent l'historique de qualification.

### WiFi, interface, mémoire et persistance
AP+STA, mDNS, scan asynchrone, application différée du WiFi, LED à trois états et affichage par canal. CRC32 calculé jusqu'à `offsetof`, champs bornés et mots de passe absents du statut. Page en flash, télémétrie en tampon fixe ; le scan construit, lui, une `String`. Le moteur publie un snapshot numéroté vers la boucle.

### Documentation et qualité de code générale (positif)
Le dossier fournit deux représentations du montage et une nomenclature ; les valeurs de pull-up, de base et de rappel au repos sont justifiées. En logiciel, les états privés NMI, la configuration et la télémétrie sont séparés ; le traitement est factorisé par canal. Les unités APB 80 MHz et cycles CPU sont explicitement converties, plutôt que supposées interchangeables.

## ❌ Points techniques négatifs

- [critique] **Impossible à compiler tel que livré sur 3.1.2.** Le prétraitement Arduino produit des déclarations C++ à partir du JavaScript inclus dans la chaîne HTML (`function`, `asyncfunction` : erreurs aux environs de `updPreview`, `bindSlider`, `fmtUptime`, `poll`). Indépendamment de ce défaut, `ESP8266WebServer` n'a pas de membre `redirect` dans ce cœur (`registerWebRoutes`). Aucun binaire cible obtenu.
- [critique] **Une entrée invalide peut entretenir indéfiniment une sortie crédible.** `sampleTicksSinceEdge` est remis à zéro dès le front filtré, **avant** de vérifier la plage 3–250 ms. Sur une période hors plage, seul `validPeriods` est remis à zéro, pas `outActive`. Essai hôte : 100 ms de signal à période 10 ms pour verrouiller la voie, puis **1,9 s de périodes de 2 ms**. Résultat : `outActive=1`, `validPeriods=0`, période conservée **10 000 µs**. À l'inverse, 610 ms de niveau fixe ont bien arrêté la voie. Le problème est la fraîcheur des mesures, pas l'absence de watchdog.
- [critique] **Le plan d'alimentation ASCII relie la sortie positive à la masse.** Dans le bloc alimentation, une dérivation de `OUT+` **avant D3** rejoint le retour des condensateurs et une autre **après D3** descend au bus `GND COMMUN`. Le SVG sépare bien ces deux rails de la masse : les deux livrables se contredisent. Côté entrées du SVG, le trait 3,3 V à `x=365` traverse aussi la jonction du tach 9 cm en route vers la seconde pull-up ; le dessin ne matérialise pas deux rappels indépendants sans ambiguïté.
- [majeur] **Les bornes de jitter ne sont pas prouvées.** Échantillonner à 10 kHz quantifie la capture à 100 µs ; le budget d'attente active en NMI monte à 16 µs par invocation. Ce ne sont ni une mesure de jitter de sortie, ni une garantie de charge CPU. Pas de trace sous WiFi/flash. Le budget d'alimentation argumenté à partir du courant moyen du Wemos ne couvre pas non plus ses pointes.
- [majeur] **Administration à distance sans authentification applicative**, y compris reset, reboot et ouverture de l'AP. `handleApiReset()` ignore le retour du commit et annonce un succès.
- [mineur] **Qualité de code / tests.** Le grand `.ino` couple moteur, réseau et page Web ; les erreurs de compilation illustrent le coût de ce choix. Le lecteur du seqlock contient aussi un `continue` dans un `do…while` qui évaluerait `s2` avant initialisation si la branche impaire était prise. Sur ce monocœur, la boucle ne s'exécute normalement pas au milieu de l'écriture NMI : ce n'est pas la cause du défaut de timeout.

## ⭐ Note globale : 2,4/10 — Capture NMI intéressante, mais livraison bloquée et arrêt sous bruit incorrect

Le niveau xhigh améliore l'architecture de capture, pas le résultat livré. La compilation et le test de fraîcheur échouent pour deux raisons indépendantes ; le schéma ASCII ne compense pas ces défauts.

## ⭐ Note qualité de code : 7,3/10 — Architecture factorisée, intégration et invariant de panne manqués

Les calculs fixes et la séparation des états sont réutilisables. Ils ne remplacent ni un build du sketch complet ni un test distinguant « front reçu » de « mesure valide ».

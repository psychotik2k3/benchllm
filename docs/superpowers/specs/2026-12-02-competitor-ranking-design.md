# Nouveau compétiteur et classement qualité de code

## Objectif

Intégrer `Gemini_4_Carbon_medium` au benchmark GPT-5.6 et ajouter à la racine un classement dédié aux notes de qualité de code.

## Périmètre

- Lire et évaluer les trois livrables de `competitors/Gemini_4_Carbon_medium/`.
- Créer `result_analysis_gpt5.6/analyse_Gemini_4_Carbon_medium.md` avec la même grille que les 25 rapports existants.
- Mettre à jour les récapitulatifs français et anglais pour 26 compétiteurs.
- Créer `classement_qualite_code_gpt5.6.md` à la racine.
- Ajouter dans `README.md` un lien visible vers ce classement.

## Classement racine

Chaque ligne contiendra :

1. le rang ;
2. le nom exact du compétiteur, lié à son rapport individuel ;
3. sa note de qualité de code ;
4. sa note globale comme contexte ;
5. un verdict court sur le code.

Le tri principal sera la note de code décroissante. Les ex æquo seront départagés par la note globale décroissante, puis par le nom du compétiteur.

## Source de vérité

Les notes et verdicts proviendront des rapports individuels présents dans `result_analysis_gpt5.6/`. Le nouveau rapport Carbon sera établi directement depuis ses sources. Les deux récapitulatifs et le classement racine devront reprendre exactement les mêmes valeurs.

## Vérification

- 26 rapports individuels pour 26 dossiers compétiteurs.
- 26 entrées dans chaque tableau global et dans le classement racine.
- Liens relatifs valides depuis la racine.
- Notes Carbon identiques dans son rapport, les deux récapitulatifs et le classement.
- Aucune ancienne mention de 25 compétiteurs.
- Aucun diagnostic Markdown ni erreur `git diff --check`.

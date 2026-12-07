# Analyse des vidéos de référence (2026-12-02)

Outil : ffmpeg 9.1 (`tools/ffmpeg/`). Référence de **fonctionnement** uniquement : rien de l'apparence n'est repris.

## `docs/preview.mp4` (9 s, capture du plugin LeMaster)
Réglages visibles, qui ressemblent à un résultat d'AUTO sur un morceau :

| Module | Valeur affichée |
|---|---|
| Spectral Amount | 70 % (courbe : plate dans le grave, légère remontée haut-médium, petit creux tout en haut) |
| Glue / Detail | 50 % / 83 % (vumètres L/M/H en réduction, barre « upward » séparée) |
| Color | 46 % (vumètre en segments empilés) |
| Width | 112 % avec LM actif → leur échelle semble être « 100 % = neutre » (le manuel dit 50 % = neutre) |
| Bass / Air | −9 % / +10 % (affichés en %, le manuel parle de ±9 dB) |
| Clip / Limiter | −1,2 / +4,6 (TP coupé) |
| Barre du bas | LUFS S −8,4 à −9,7 · LUFS I −8,8 · PEAK −0,3 · DYNAMICS 8,1 à 9,4 PUNCHY · STEREO OK |

Autres détails de fonctionnement : bouton disquette (sauvegarde) à côté du menu, Comp Out en tout petit bouton.

**Ce qu'on en retient pour Big Master** : un AUTO « commercial » vise environ −9 LUFS court terme, −8,8 LUFS intégré, PSR de 8 à 9 et un plafond à −0,3 dB. C'est cohérent avec la cible prévue dans le brief (−8 à −9 LUFS, PSR de 7 à 8). On garde l'échelle du brief : Width 50 % = neutre, Bass/Air en dB.

## Vidéo de l'utilisateur (`2026-12-02 15-01-19.mkv`, 107 s)
Page « AutoMaster » du site PProd : lecture de 4 extraits (Trap, Rock, Nimbus, Pop) avec bascule SANS / AVEC le plugin.

Mesure sur l'extrait Nimbus (SANS de 13 à 25 s, AVEC de 28 à 37 s) :

| | SANS | AVEC | Écart |
|---|---|---|---|
| Facteur de crête | 11,8 dB | 9,1 dB | −2,7 dB (plus dense) |
| RMS | −27,5 dBFS | −24,3 dBFS | +3,2 dB |
| Grave (31 à 125 Hz, par rapport à 1 kHz) | — | — | −1,5 à −1,8 dB |
| Médium et aigu | — | — | ±0,5 dB (quasi inchangé) |
| Rapport Side/Mid | 0,12 | 0,15 | ≈ +2 dB d'image |
| Corrélation | 0,97 | 0,95 | — |

Limites : le son passe par le navigateur (curseur de volume, sans doute un MP3), il n'y a qu'un exemple propre et les instants de bascule sont estimés à partir des images. Les valeurs absolues ne sont donc pas fiables : seuls les écarts donnent une tendance.

**Tendance pour notre cible AUTO** : densifier d'environ 2 à 3 dB de crête, resserrer un peu un grave trop présent, élargir légèrement, et ne presque pas toucher au médium et à l'aigu quand le mix est déjà équilibré.

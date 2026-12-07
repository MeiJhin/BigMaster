# Big Master — avancement

## Où on en est
**Étape 1 — Squelette : terminée, en attente de validation dans le DAW et de la maquette.**

| Étape | Contenu | État |
|---|---|---|
| 0 | Cadrage | ✅ validé |
| 1 | Squelette + maquette PNG | ✅ en attente OK |
| 2 | CLIP + LIMITER | à faire |
| 3 | ANALOG (2–3 variantes) | à faire |
| 4 | COMP Glue + Detail | à faire |
| 5 | SPECTRAL LL puis HQ | à faire |
| 6 | STEREO, EQ, filtres d'entrée | à faire |
| 7 | Mètres, fenêtre Meters, Monitor | à faire |
| 8 | Match, Auto Input, A/B, Undo/Redo, défaut, presets | à faire |
| 9 | AUTO | à faire |
| 10 | Habillage final | à faire |
| 11 | CI GitHub, installateurs, LISEZMOI, optimisation CPU | à faire |

## Étape 1 — ce qui marche
- Projet CMake + JUCE 9.0.6, formats VST3 + CLAP (AU sur Mac plus tard), 0 warning.
- Tous les paramètres définitifs existent déjà (IDs figés) ; actifs : Input (±12 dB, lissé), Bypass (fondu 30 ms, gain Input conservé, aligné sur la latence), LL/HQ et CL (latence déclarée et réelle, avec des retards provisoires), Monitor (menu seulement), filtres (menu seulement).
- Interface complète aux bonnes proportions, redimensionnable 60–160 %, personnage cliquable (bouche = Bypass).
- Tests : 29/29 OK (44,1 / 48 / 96 / 192 kHz). pluginval niveau 5 : **SUCCESS** sur le VST3.
- CPU : 0,02 % d'un cœur (48 kHz, bloc 128) — normal, aucun module DSP encore.
- Maquette : `docs/maquettes/etape1_maquette.png`.

## Environnement (2026-12-02)
- Windows 11, i7-12700H, Visual Studio 2026, CMake 4.4.4, Git, Python 3.12, Inno Setup 6 et 7. DAW : FL Studio, Ableton, Steinberg.
- `external/` (non versionné) : JUCE 9.0.6, clap-juce-extensions @3837f4a (la 0.26.0 ne compile pas avec JUCE 9).
- `tools/pluginval/` : pluginval 1.0.4 (non versionné).
- `tools/ffmpeg/` : ffmpeg 9.1 (gyan.dev, non versionné). Les vidéos sont analysées dans `docs/analyse_videos.md` (cible AUTO observée : environ −9 LUFS S, PSR 8–9, plafond −0,3 dB).

## Décisions prises
- 2026-12-02 : **option A** — Clip/Analog/Limiter Type 1 à latence strictement nulle (ADAA + suréchantillonnage phase minimale).
- 2026-12-02 : latence par défaut 0 ms (le brief prime sur le manuel LeMaster qui annonce 2,2 ms).
- 2026-12-02 : couleurs des modules choisies par Claude dans la famille néon BigVoix (voir CLAUDE.md).
- 2026-12-02 : CLAP gardé ; installé dans le dossier CLAP utilisateur. Pas de Standalone.
- 2026-12-02 (après analyse des vidéos) : calibrage des modules pensé pour que **des valeurs hautes restent musicales**. Un résultat AUTO type de LeMaster est Spectral 70 %, Glue 50 %, Detail 83 %, Color 46 % pour un son encore naturel. Donc Spectral à 100 % ≈ ±3 à 4 dB de correction maximum, et Detail à 100 % ≈ +4 à 6 dB de remontée maximum sur les passages calmes.
- 2026-12-02 : cible AUTO par défaut ajustée : LUFS S ≈ −9, LUFS I ≈ −9, **PSR ≈ 8** (au lieu de 7–8), plafond −0,3 dB (TP coupé). Tendance spectrale : grave un peu resserré (−1,5 dB sous 125 Hz si le mix en a trop), médium et aigu peu touchés, image légèrement élargie (Width ≈ 55–56 % avec LM).
- 2026-12-02 : **presets ajoutés** (hors brief initial, demandés par l'utilisateur) à l'étape 8. Bouton disquette entre Match et ☰ (déjà placé dans l'interface). Système repris de BigVoix : fichiers XML dans `Documents/Big Master/`, presets d'usine et presets utilisateur, menu Enregistrer / liste / navigation.
- Codes plugin : fabricant `BgAu` (comme BigVoix), plugin `BgMs`, bundle `com.bigaudio.bigmaster`.

## Enseignements tirés de BigVoix
- Repris : palette, knobs, bandeaux bois, personnage, canevas mis à l'échelle, timer 60 Hz, atomiques UI↔audio, workflow macOS, Inno Setup.
- Évités : `/arch:AVX2`, Auto Input écrit depuis le thread audio, version recopiée à 3 endroits, JUCE différent local/CI, chemins en dur dans le `.iss`, deployment target 10.15, absence de tests.

## Questions ouvertes / à faire plus tard
- Valider le CLAP : pluginval ne le gère pas → test dans FL Studio, ou `clap-validator` (téléchargement à demander).
- Taille HQ à 192 kHz : 1024 échantillons fixes pour l'instant, à revoir à l'étape 5.
- Changer HQ/Clean en cours de lecture fait un petit saut (changement de latence) : comportement normal, comme LeMaster.

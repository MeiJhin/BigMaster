# Big Master — contexte projet

Plug-in de mastering / bus master tout-en-un, latence nulle par défaut, CPU léger. Famille **BigAudio** (même style que BigVoix).
L'utilisateur est chef de produit et ne code pas : **répondre en français**, valider chaque étape par l'écoute dans le DAW, demander avant toute installation ou tout téléchargement.

- Avancement, décisions, questions ouvertes : `PROGRESS.md` (à lire en premier).
- Références : `docs/` (manuel LeMaster, transcription du live, vidéo). Fonctionnement seulement : **aucun élément visuel ni nom PProd** (pas de mascotte aux yeux/mains, pas de logo « LeMaster », pas d'étiquettes scotch, pas « LeMeters »).
- Style : `../BigVoix` (lecture seule, ne jamais le modifier). Palette et knobs repris dans `Source/GUI/BigMasterLookAndFeel.h`.
- Usage privé (amis) : pas de licence, de compte ni d'appel réseau.

## Cibles
- Windows 10+ x64, macOS 11+ universel. VST3, AU (Mac), CLAP (`clap-juce-extensions`). Pas d'AAX, pas de Standalone.
- JUCE 9.0.6 + CMake + C++20, pas de Projucer. Versions des dépendances figées dans `scripts/deps.txt`.
- Nom du produit et version : **uniquement** `BM_PRODUCT_NAME` / `BM_VERSION` en tête de `CMakeLists.txt`.

## Contraintes absolues
- `processBlock` : zéro allocation, zéro verrou, zéro appel système ; `ScopedNoDenormals` ; pas de NaN. Blocs découpés à `maxBlock`.
- Tous les paramètres lissés ; activation/désactivation de module en fondu (pas de clic).
- Latence déclarée = latence réelle. Elle ne change qu'avec Spectral HQ (+1024 éch.) ou Limiter Clean (+2 ms), et seulement depuis le thread message (timer du processeur → `updateLatencyNow()`). Le chemin sec du Bypass est retardé de la même latence.
- Étages non linéaires : **latence nulle (option A validée)** → anti-aliasing par antidérivée (ADAA) + suréchantillonnage à phase minimale, aucune latence déclarée.
- UI ↔ audio : `BMTelemetry` (atomiques ; crêtes = max depuis la dernière lecture, l'UI fait `exchange(0)`). FIFO sans verrou pour les gros flux (spectres). AUTO et analyses dans un thread séparé.
- Pas de `/arch:AVX2` (plantait BigVoix sur les vieux CPU).

## Build (Windows, PowerShell, depuis la racine)
```powershell
.\scripts\build.ps1              # dépendances + build Release + tests
.\scripts\build.ps1 -Pluginval   # + pluginval niveau 5 sur le VST3
```
- Générateur : Visual Studio 18 2026, x64, runtime statique.
- Copie après build : VST3 → `C:\Program Files\Common Files\VST3\Big Master.vst3` ; CLAP → `%LOCALAPPDATA%\Programs\Common\CLAP\Big Master.clap` (dossier utilisateur, pas de droits admin).
- pluginval (`tools/pluginval/`, non versionné) est fenêtré : lancer via `Start-Process -Wait`. Il ne teste pas le CLAP.

## Outils
- `build\tests\Release\BigMasterTests.exe` : gain unitaire, latence déclarée = mesurée (44,1–192 kHz), bypass, NaN, état.
- `build\tools\cli\Release\bigmaster-cli.exe in.wav out.wav [id=valeur…]` : traite un WAV (latence compensée), affiche crêtes/RMS.
- `bigmaster-cli.exe --bench [sr] [bloc] [id=valeur…]` : CPU en % d'un cœur.
- `build\tools\mockup\Release\BigMasterMockup.exe sortie.png [échelle]` : maquette PNG dessinée par le vrai éditeur avec des valeurs de démo.

## Fichiers
- `Source/Params.h` : tous les IDs de paramètres (figés), choix (filtres, monitor), layout APVTS.
- `Source/PluginProcessor.*` : chaîne, latence, bypass, mètres, état XML (+ `uiScale`).
- `Source/DSP/` : `DSPUtils.h` (dB, `atomicMax`, `DelayLine`). Un fichier par module à venir.
- `Source/GUI/BigMasterLookAndFeel.h` : palette `BMColors` (+ couleur par module), `BMKnob`, bandeaux, personnage d'en-tête.
- `Source/GUI/Widgets.h` : `LabeledKnob`, `InputMeter`, `BarMeter`, `SpectralDisplay`, `WidthIndicator`, `MetricCell`, `MetersButton`.
- `Source/PluginEditor.*` : canevas fixe 680×920 mis à l'échelle (60–160 %, poignée en bas à droite), timer 60 Hz.

## Couleurs des modules
SPECTRAL cyan `#22D3EE` · COMP violet `#A855F7` · ANALOG orange `#FB923C` · STEREO indigo `#818CF8` · EQ rose `#EC4899` · CLIP or `#FBBF24` · LIMITER rouge rosé `#F43F5E` · AUTO `#FF2E63`. Verdicts : bleu `#38BDF8` / ambre `#F59E0B` / rouge `#F43F5E`.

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
- Identité : suite **« Big Suite »**, faite par **Big Stealth**, entreprise **BigAudio** (copyright, éditeur de l'installateur, menu « Big Suite par Big Stealth (BigAudio) »). Éditeur et catégorie **« Big Suite »** pour tous les plug-ins de l'utilisateur (`COMPANY_NAME`, `VST3_CATEGORIES "Fx" "Big Suite"`, `CLAP_FEATURES`). Ne jamais changer `PLUGIN_MANUFACTURER_CODE` / `PLUGIN_CODE` (projets existants).

## Contraintes absolues
- Texte accentué : toujours `"…"_u` (ou `juce::String::fromUTF8`), jamais `juce::String("é")` qui s'affiche « Ã© ».
- `processBlock` : zéro allocation, zéro verrou, zéro appel système ; `ScopedNoDenormals` ; pas de NaN. Blocs découpés à `maxBlock`.
- Tous les paramètres lissés ; activation/désactivation de module en fondu (pas de clic).
- Latence déclarée = latence réelle. Elle ne change qu'avec Spectral HQ (+1024 éch.) ou Limiter Clean (+2 ms), et seulement depuis le thread message (timer du processeur → `updateLatencyNow()`). Le chemin sec du Bypass est retardé de la même latence.
- Étages non linéaires : **latence nulle (option A validée)** → anti-aliasing par antidérivée (ADAA) + suréchantillonnage à phase minimale, aucune latence déclarée.
- UI ↔ audio : `BMTelemetry` (atomiques ; crêtes = max depuis la dernière lecture, l'UI fait `exchange(0)`). FIFO sans verrou pour les gros flux (spectres). AUTO et analyses dans un thread séparé.
- Pas de `/arch:AVX2` (plantait BigVoix sur les vieux CPU).
- Le code doit aussi compiler avec Clang (macOS) : pas d'argument par défaut `= {}` construisant une structure imbriquée dans sa propre classe, scripts `.sh` en mode exécutable (`git update-index --chmod=+x`).
- Dépôt : https://github.com/MeiJhin/BigMaster (public). Ne pousser qu'avec l'accord de l'utilisateur.

## Build (Windows, PowerShell, depuis la racine)
```powershell
.\scripts\build.ps1              # dépendances + build Release + tests
.\scripts\build.ps1 -Pluginval   # + pluginval niveau 5 sur le VST3
.\scripts\make_installer.ps1     # installateur Inno Setup → installer\Output\
```
- macOS : `scripts/package_mac.sh` (après build universel) → .pkg AU + VST3 + CLAP. CI : `.github/workflows/build.yml` (Windows + macOS, tests, pluginval, auval, installateurs en artifacts).
- Installateurs : `installer/BigMaster.iss.in` (configuré par CMake) et `build/bm_info.sh` lisent `BM_PRODUCT_NAME` / `BM_VERSION`. Ne jamais recopier la version ailleurs.
- Générateur : Visual Studio 18 2026, x64, runtime statique.
- Copie après build : VST3 → `C:\Program Files\Common Files\VST3\Big Master.vst3` ; CLAP → `%LOCALAPPDATA%\Programs\Common\CLAP\Big Master.clap` (dossier utilisateur, pas de droits admin).
- pluginval (`tools/pluginval/`, non versionné) est fenêtré : lancer via `Start-Process -Wait`. Il ne teste pas le CLAP.

## Outils
- `build\tests\Release\BigMasterTests.exe` : gain unitaire, latence déclarée = mesurée (44,1–192 kHz), bypass, NaN, plafonds CLIP/LIMITER/TP, ANALOG (volume, harmoniques, repliement, adaptation), COMP (Glue, Detail), SPECTRAL (résonance, bruit rose, LL = HQ), filtres d'entrée, STEREO (Width, LM, corrélation), EQ (Bass, Air + compression), mètres (LUFS BS.1770, porte, reset, LRA EBU, PEAK/PSR, historique), Monitor (Mono, Smartphone, jamais en rendu hors ligne), Undo/Redo, A/B, presets (fichier temporaire, jamais dans Documents), session, Match, Auto Input, état, AUTO (cible JSON, capture en direct, optimisation, référence, silence, Undo).
- `build\tools\cli\Release\bigmaster-cli.exe in.wav out.wav [id=valeur…]` : traite un WAV (latence compensée), affiche crêtes/RMS.
- `bigmaster-cli.exe --bench [sr] [bloc] [id=valeur…]` : CPU en % d'un cœur (thread épinglé sur le 1er cœur, médiane de 3 × 10 s).
- `bigmaster-cli.exe --auto in.wav [reference.wav|cible.json]` : AUTO sur les 10 s les plus fortes ; `--profile in.wav début durée` : signature (LUFS, PSR, Side/Mid, 31 bandes).
- `build\tools\host\bigmaster-host_artefacts\Release\bigmaster-host.exe --list|--render|--bench plugin.vst3 …` : hôte VST3 minimal pour comparer Big Master à un autre plug-in à armes égales (paramètres par nom, `Nom=@0.5` normalisé). Outil local, jamais distribué.
- `build\tools\mockup\Release\BigMasterMockup.exe sortie.png [échelle] [meters|auto|auto-ready|auto-capture|auto-analyse]` : maquette PNG dessinée par le vrai éditeur avec des valeurs de démo.

## Fichiers
- `Source/Params.h` : tous les IDs de paramètres (figés), choix (filtres, monitor), layout APVTS.
- `Source/PluginProcessor.*` : chaîne, latence, bypass, mètres, Match, Auto Input (machine à états sur le timer), état XML (+ `uiScale` + propriétés `bm*` de la session).
- `Source/Session.*` : `BMSession` (thread message) : Undo/Redo par instantanés stables, A/B, défaut et presets dans `Documents/Big Master/` (`.bmpreset` XML), presets d'usine dans `buildFactory()`. `BigMasterAudioProcessor::loadUserDefaultOnCreate = false` dans les outils.
- `Source/DSP/` : `DSPUtils.h` (dB, `atomicMax`, `DelayLine`, `Biquad` double + formules RBJ), `Filters.h` (Low/High Cut 12 dB/oct Q 0,85, glissement + fondu), `Stereo.h` (M/S, Width, LM LR4 120 Hz), `Eq.h` (Bass low end trick, Air parallèle compressé, `displayDb` pour l'UI), `Meters.h` (`LoudnessMeter` BS.1770/LRA à histogrammes, `ScopeFifo` audio→UI), `Monitor.h` (écoutes simulées, sautées si `isNonRealtime()`), `SoftClipper.h` (courbe + écrêteur ×4 ADAA « résidu »), `ClipLimiter.h` (`ModuleFade`, `ClipModule`, `TruePeakDetector`, `LimiterModule` Type 1 / Clean / TP), `Analog.h` (diode germanium en parallèle, ADAA, ×2/×4, gain auto, caractères WARM / BASS / PUNCH / ADAPT, ADAPT = circuit adaptatif par défaut), `Comp.h` (Glue 3 bandes LR4 opto à seuil auto + Detail upward + Comp Out), `Spectral.h` (24 bandes, décision commune ; LL = cloches en série, HQ = STFT 1024 même amplitude à phase nulle). Un fichier par module.
- `Source/Auto/` : `AutoAnalysis.h` (signature d'un extrait : LUFS, PSR, Side/Mid, 31 bandes 1/3 d'oct. ; `Target` + JSON, cible Commerciale), `AutoEngine.h` (copie cachée du plug-in, simulation, `optimise` itératif, morceau de référence). Capture dans `processChunk` (tampon 10 s alloué dans `prepareToPlay`), thread `std::thread`, application sur le timer.
- `Source/GUI/BigMasterLookAndFeel.h` : palette `BMColors` (+ couleur par module), `BMKnob`, bandeaux, personnage d'en-tête.
- `Source/GUI/MetersPanel.h` : `ScopeAnalyser` (FFT 4096, panoramique par bande, thread UI) + fenêtre Meters (panneau sur les modules).
- `Source/GUI/AutoPanel.h` : écran AUTO (Préparer / Capturer / Analyser / Écouter) qui recouvre les modules ; Avant / Après, Garder, Annuler l'AUTO.
- `Source/GUI/Widgets.h` : `LabeledKnob`, `InputMeter`, `BarMeter`, `SpectralDisplay`, `WidthIndicator`, `MetricCell`, `MetersButton`.
- `Source/PluginEditor.*` : canevas fixe 680×920 mis à l'échelle (60–160 %, poignée en bas à droite), timer 60 Hz.

## Couleurs des modules
SPECTRAL cyan `#22D3EE` · COMP violet `#A855F7` · ANALOG orange `#FB923C` · STEREO indigo `#818CF8` · EQ rose `#EC4899` · CLIP or `#FBBF24` · LIMITER rouge rosé `#F43F5E` · AUTO `#FF2E63`. Verdicts : bleu `#38BDF8` / ambre `#F59E0B` / rouge `#F43F5E`.

# Big Master — avancement

## Où on en est
**Étape 8 — Match, Auto Input, A/B, Undo/Redo, défaut, presets : terminée. Étapes 6, 7 et 8 en attente d'écoute (l'utilisateur, loin de l'ordinateur, a demandé d'enchaîner le 2026-12-15).**

| Étape | Contenu | État |
|---|---|---|
| 0 | Cadrage | ✅ validé |
| 1 | Squelette + maquette PNG | ✅ validé (2026-12-07) |
| 2 | CLIP + LIMITER | ✅ validé (2026-12-07) |
| 3 | ANALOG (4 caractères) | ✅ validé (2026-12-15) |
| 4 | COMP Glue + Detail | ✅ validé (2026-12-15) |
| 5 | SPECTRAL LL puis HQ | ✅ validé (2026-12-15) |
| 6 | STEREO, EQ, filtres d'entrée | ✅ en attente d'écoute |
| 7 | Mètres, fenêtre Meters, Monitor | ✅ en attente d'écoute |
| 8 | Match, Auto Input, A/B, Undo/Redo, défaut, presets | ✅ validé (2026-12-16 ; Undo/Redo et réouverture du projet à confirmer) |
| 9 | AUTO (+ caractères Clean / Punch) | ✅ validé (2026-12-16) |
| 10 | Habillage final (animations, tailles) | ✅ validé (2026-12-16) |
| 11 | CI GitHub, installateurs, LISEZMOI, optimisation CPU | fait, à valider (installateurs à tester) |
| 12 | Écran AUTO dédié (avant la 1.0) | ✅ validé (2026-12-17) : « vraiment propre », V1 OK |

## Étape 1 — ce qui marche
- Projet CMake + JUCE 9.0.6, formats VST3 + CLAP (AU sur Mac plus tard), 0 warning.
- Tous les paramètres définitifs existent déjà (IDs figés) ; actifs : Input (±12 dB, lissé), Bypass (fondu 30 ms, gain Input conservé, aligné sur la latence), LL/HQ et CL (latence déclarée et réelle, avec des retards provisoires), Monitor (menu seulement), filtres (menu seulement).
- Interface complète aux bonnes proportions, redimensionnable 60–160 %, personnage cliquable (bouche = Bypass).
- Tests : 29/29 OK (44,1 / 48 / 96 / 192 kHz). pluginval niveau 5 : **SUCCESS** sur le VST3.
- CPU : 0,02 % d'un cœur (48 kHz, bloc 128) — normal, aucun module DSP encore.
- Maquette : `docs/maquettes/etape1_maquette.png`.

## Étape 2 — ce qui marche (2026-12-07)
- **CLIP** (`Source/DSP/SoftClipper.h`, `ClipLimiter.h`) : écrêteur doux à latence nulle. Approche « résidu » : on ne traite que ce qui dépasse le genou (72 % du plafond), suréchantillonné ×4 (IIR polyphase JUCE) + ADAA ; en dessous du genou, le signal passe **exactement** intact. Plafond −0,1 dBFS.
- **LIMITER Type 1** : latence nulle, attaque 0,4 ms, relâchement adaptatif (35 ms, plus lent si la réduction dure), écrêteur final doux (genou 80 %).
- **LIMITER Clean (CL)** : anticipation 2 ms (latence déclarée), maintien du minimum + moyenne glissante → gain sans clic, écrêteur final quasi inactif (genou 97 %).
- **TP** : plafond −1 dBTP avec détecteur true peak (interpolation ×4, sinc 32 points). Garanti en CL ; en Type 1 (sans anticipation) c'est un meilleur effort : l'écrêteur final vise ~1,5 dB plus bas à 44,1/48 kHz (~0,7 dB à 96 kHz et plus).
- Sans TP : plafond −0,3 dBFS.
- Tests : plafonds CLIP / LIMITER × 4 modes à +12 dB sur une musique synthétique, à 44,1 / 48 / 96 kHz → tous OK (TP mesuré entre −1,04 et −1,33 dBTP). pluginval niveau 5 : **SUCCESS**.
- CPU (48 kHz, bloc 128) : 0,6 % au repos, ~1,0 % CLIP + LIMITER en action, ~1,2 % en CL + TP ; 2,4 % à 96 kHz.

## Étape 3 — ce qui marche (2026-12-07)
- **ANALOG** (`Source/DSP/Analog.h`) : diode germanium asymétrique (courbe exponentielle, pente 1 à l'origine), saturation **en parallèle** (seul le résidu est ajouté), gain automatique lent (1,5 s, ±3 dB) → volume constant (écart mesuré 0,01–0,02 dB à Color 100). Arrondi de l'aigu jusqu'à −1,5 dB à 100 %. Color 0 = strictement transparent.
- Suréchantillonnage ×2 (défaut) / ×4 (menu ☰), IIR phase minimale + ADAA → latence nulle. Repliement à Color 100 sur un sinus 9 kHz −6 dBFS : −79 dB en ×2, −100 dB en ×4.
- Calibrage (sinus 100 Hz −6 dBFS) : Color 10 ≈ 0,3 % de distorsion, Color 100 ≈ 8 %, H2 dominante.
- **4 caractères gardés** (sélecteur 2×2 dans le bandeau ANALOG, paramètre `analogModel`, défaut ADAPT) — WARM = A, BASS = B, PUNCH = C, ADAPT = D :
  - A Germanium : la courbe seule (H2 −23 dB, H3 −29 dB à 100 %).
  - B Grave : graves accentués avant la diode → les basses / 808 saturent davantage (H2 −17 dB).
  - C Dynamique : polarisation qui suit l'enveloppe → chaleur quasi pure en H2 (−16 dB), H3 très bas (−54 dB), plus marquée sur les transitoires.
  - **D Circuit adaptatif** (ajoutée le 2026-12-15 à la demande de l'utilisateur, variante par défaut) : B + C réunis, comme un vrai circuit, dosés par une écoute lente (~4 s, réglages lissés sur 2 s) du morceau. Part de grave du mix → accent grave de 7,5 dB (mix pauvre en grave) à 1,5 dB (mix déjà chargé, ex. trap). Part d'attaques (énergie 20 ms au-dessus de l'énergie 200 ms) → polarisation de 0,2 (son tenu) à 0,8 (percussif). Test : trap → 1,5 dB / 0,63 ; nappe d'accords → 7,5 dB / 0,22 ; volume constant (±0,08 dB).
- Vumètre SAT branché (résidu / signal).
- CPU (48 kHz, bloc 128) : 1,1 % Color 100 en ×2, 1,4 % en ×4 ; variante D 1,2 % (×2) / 1,8 % (×4) ; tout poussé (ANALOG ×4 D + CLIP + LIMITER CL + TP) 2,2 %.
- Tests : tous OK (unité, latence, bypass, NaN, plafonds, ANALOG 3 variantes × 2 suréchantillonnages). pluginval niveau 5 : **SUCCESS**.

## Étape 4 — ce qui marche (2026-12-15)
- **COMP** (`Source/DSP/Comp.h`), latence nulle, placé avant ANALOG.
- **Glue** : 3 bandes Linkwitz-Riley 4e ordre (120 Hz / 6 kHz, grave compensé par un passe-tout → somme plate), détection RMS liée en stéréo, **seuil automatique** relatif au niveau moyen de chaque bande (≈3 s) → marche quel que soit le niveau d'entrée. Glue 0 % → +6 dB / 1,5:1 (inactif, fondu vers le sec) ; 100 % → −4 dB / 4:1, genou 6 dB. Attaques 30 / 12 / 6 ms (grave lent → transitoires préservées), relâchement « opto » 70 ms → 0,5 s selon la durée de la réduction. Bandes liées à 25 %, compensation de gain auto (3 s).
  - Mesures (musique synthétique −6 dBFS) : réduction max 2,3 dB à 50 %, 6,5 dB à 100 % ; volume ±0,5 dB ; attaques préservées (crête/RMS +0,4 à +0,7 dB → plus de punch) ; écart entre sections fortes/faibles (6 dB) réduit de 1,3 dB à 50 %, 3,5 dB à 100 %.
  - 1er réglage du relâchement lent (1,2 s) creusait l'écart entre sections (pompage aux transitions) → ramené à 0,5 s.
- **Detail** (upward, large bande) : niveau 300 ms comparé à une référence « passages forts » (monte en 1 s, descend de 1 dB/s). Remontée = 0,5 × Detail × écart, plafond 6 dB × Detail ; garde-fou crête (une crête remontée ne dépasse jamais les crêtes des passages forts, coupure en 5 ms) ; rien sous −55 dBFS. Mesure : passage calme (−18 dB) remonté de 5,6 dB à 100 %, passage fort inchangé (0,00 dB), bruit à −70 dBFS non remonté.
- **Comp Out** −6…+6 dB lissé. Vumètres L/M/H (réduction) et UP (remontée) branchés.
- CPU (48 kHz, bloc 128) : Glue + Detail 50 % → 1,8 % (total plug-in) ; tout poussé (COMP 100 %, ANALOG ×4, CLIP, LIMITER CL + TP) → 2,7 %. À 96 kHz tout poussé : 5,1 %.
- Tests tous OK, pluginval niveau 5 : **SUCCESS**. Maquette : `docs/maquettes/etape4_maquette.png`.

## Étape 5 — ce qui marche (2026-12-15)
- **SPECTRAL** (`Source/DSP/Spectral.h`), premier module de la chaîne. Un seul moteur de décision pour LL et HQ :
  - 24 bandes de 40 Hz à 16 kHz (≈ 3/8 d'octave), détection par passe-bandes (Q 2,5) sur la somme mono (décision commune L/R), énergie lissée 30 ms.
  - Écart de chaque bande à la moyenne de ses voisines (±4 bandes) → la pente générale du mix est respectée, seules les bosses/creux locaux sont traités.
  - Coupe jusqu'à −4 dB × Amount, remontée jusqu'à +2 dB × Amount (tanh), moitié moins sous 80 Hz. Attaque 15 ms, relâchement 120 ms, décision toutes les 32 éch.
  - Conversion en gains de cloches en tenant compte du recouvrement (Jacobi, 3 itérations).
- **LL** : 24 cloches RBJ (Q 2,2) en série, latence nulle ; transparence exacte quand il n'y a rien à corriger.
- **HQ** : STFT 1024 points, saut 256 (75 %), fenêtres racine de Hann, même réponse en amplitude que LL mais à phase nulle ; latence 1024 éch. constante (même module éteint), mesurée = déclarée à 44,1–192 kHz. Le retard provisoire de l'étape 1 est supprimé.
- Mesures (bruit rose + résonance 1 kHz, Amount 100) : résonance −2,95 dB en LL, −2,94 dB en HQ (écart LL/HQ 0,01 dB) ; bruit rose seul : −0,08 dB (quasi intact).
- Courbe de correction affichée en temps réel (bandes réelles 40 Hz–16 kHz).
- CPU (48 kHz, bloc 128) : SPECTRAL 70 % seul 2,5 % (LL) / 3,0 % (HQ) pour tout le plug-in ; tout poussé 3,7 % (LL) / 4,35 % (HQ). À 96 kHz tout poussé en HQ : 7,85 %.
- Tests tous OK, pluginval niveau 5 : **SUCCESS**. Maquette : `docs/maquettes/etape5_maquette.png`.

- Retour d'écoute (2026-12-15) : aucun clic ni souci en allumant/éteignant ou en passant LL ↔ HQ. L'utilisateur sent que « quelque chose change » sans bien le cerner → normal, l'effet est volontairement discret (il nettoie les zones qui dépassent). Une écoute « différence seule » (ce que le module enlève) pourra aider à l'étape 7 (Monitor).

## Étape 6 — ce qui marche (2026-12-15)
- **Filtres d'entrée** (`Source/DSP/Filters.h`), tout début de chaîne : 2e ordre 12 dB/oct, Q 0,85 (petite bosse ~+0,4 dB façon console). Changement de position : glissement de fréquence 50 ms ; OFF ↔ actif : fondu 20 ms. Un High Cut au-dessus de 0,45 × Fs est ignoré (28 kHz n'agit qu'à 88,2 kHz et plus). Mesures : Low Cut 54 Hz → 27 Hz atténué de > 9 dB ; High Cut 7,5 kHz → 15 kHz > 9 dB ; défauts 18 Hz / 28 kHz : 100 Hz +0,08 dB.
- **STEREO** (`Source/DSP/Stereo.h`), après ANALOG : Mid/Side, latence nulle. Width 0 % = mono strict, 50 % = transparent exact, 100 % = Side ×2 (+6 dB) au-dessus de ~300 Hz, moitié moins dans le grave (+3,6 dB à 60 Hz, étagère du 1er ordre sans creux). **LM** (défaut ON) : Side en passe-haut Linkwitz-Riley 24 dB/oct à 120 Hz (Side 60 Hz −24,6 dB, Mid intact).
- **Indicateur** : largeur = Side / (Mid + Side) et corrélation L/R de la sortie (~300 ms), aussi dans la case STEREO de la barre du bas.
- **EQ** (`Source/DSP/Eq.h`), après STEREO :
  - Bass « low end trick » : étagère 70 Hz (Q 0,8) + en boost, creux à 300 Hz (30 % du boost). +9 dB → 30 Hz +9,0 dB, 300 Hz −2,8 dB ; −9 dB → étagère seule.
  - Air : branche parallèle passe-haut 1er ordre 12 kHz → compresseur rapide (seuil relatif au niveau moyen de la branche, 4:1, 1 ms / 60 ms). +9 dB → 16 kHz +7,3 à +7,9 dB, 1 kHz +0,1 dB ; une rafale aiguë 12 dB au-dessus du fond n'est remontée que de 5,2 dB (« ne siffle pas »). Coupe = miroir exact du boost (−9 → 16 kHz −7,6 à −8,4 dB).
  - Courbe de l'interface = vraie réponse statique du module (`EqModule::displayDb`).
- Tests tous OK (dont 10 nouveaux × 3 fréquences), pluginval niveau 5 : **SUCCESS**. Maquette : `docs/maquettes/etape6_maquette.png`.
- CPU (48 kHz, bloc 128) : réglages par défaut 2,3 % ; filtres + STEREO + EQ ≈ 0,4 % à eux trois ; tout poussé 3,7 % (LL) / 4,8 % (HQ + ×4). À 96 kHz tout poussé en HQ : 9,2 % → optimisation à l'étape 11.

## Étape 7 — ce qui marche (2026-12-15)
- **Mesures** (`Source/DSP/Meters.h`, thread audio, mémoire fixe) sur la sortie, avant le Monitor :
  - LUFS M / S / I selon ITU-R BS.1770-4 : pondération K recalculée pour toute fréquence, blocs 100 ms, porte −70 puis −10 LU. LUFS I sur un histogramme 0,1 dB → durée illimitée. Double-clic sur LUFS I (ou bouton « Reset I / LRA ») : tout repart de zéro.
  - LRA (EBU Tech 3342).
  - PEAK maintenu 3 s, en dBTP (détecteur ×4) si TP est actif. PSR = PEAK − LUFS S.
  - Corrélation lissée 0,5 s.
  - Historique LUFS S : 1 valeur/s sur 20 min.
  - Mesures : sinus 1 kHz −20 dBFS → −19,99 / −20,01 LUFS ; porte −70 OK ; LRA alternance −20/−30 → 10,00 LU (valeur de référence EBU).
- **Fenêtre Meters** (`Source/GUI/MetersPanel.h`), ouverte par le bouton METERS, panneau par-dessus les modules :
  - chiffres M / S / I / LRA / PEAK / PSR ;
  - historique LUFS (zone cible −9 ± 1, ligne LUFS I) ;
  - spectre FFT 4096 (pente +3 dB/oct, bruit rose = plat) ;
  - goniomètre ;
  - analyseur panoramique / fréquence.
  Les analyses tournent dans le thread UI à partir d'une file sans verrou (`ScopeFifo`). Le petit spectre du bouton METERS est maintenant réel.
- **Monitor** (`Source/DSP/Monitor.h`), après les mètres, **jamais appliqué en rendu hors ligne** (`isNonRealtime()`, testé) :
  - None / Mono / Sides ;
  - Laptop, Smartphone, Car, Home Cinema = **approximations** par courbes d'EQ typiques (coupe-bas du HP + résonance, bosses, bande passante, largeur, compensation de niveau).
  Changement de mode avec fondu 15 ms. Le chargement d'IR .wav reste prévu plus tard (il remplacera ces courbes).
- Tests tous OK (+ 7 tests mètres/Monitor × 3 fréquences), pluginval niveau 5 : **SUCCESS**. Maquettes : `docs/maquettes/etape7_maquette.png`, `docs/maquettes/etape7_meters.png`.
- CPU (48 kHz, bloc 128) : défaut 2,1 % ; tout poussé 4,1 % (LL) / 5,0 % (HQ + ×4 + Monitor) ; 96 kHz tout poussé HQ 9,6 % → étape 11.

## Étape 8 — ce qui marche (2026-12-15)
- **Gestion des réglages** (`Source/Session.h/.cpp`, `BMSession`, thread message uniquement). Bypass, Match et Monitor sont des aides d'écoute : jamais dans A/B, Undo, presets ni défaut.
  - **Undo/Redo** : instantané quand les réglages restent stables 0,4 s → un geste = une étape ; 64 étapes.
  - **A/B** : deux mémoires ; B copie A à la 1re visite. **A>B / B>A** copie la mémoire courante dans l'autre.
- **Réglage par défaut** (menu ☰ : enregistrer / charger / supprimer / revenir aux réglages d'usine) : `Documents/Big Master/Default.bmpreset`, chargé à chaque nouvelle instance.
- **Presets** (bouton disquette) :
  - 11 presets d'usine en 6 catégories : Base, Rap / Trap, Pop / Électro, Rock, Doux, Outils.
  - Presets utilisateur en XML dans `Documents/Big Master/Presets/*.bmpreset`, avec enregistrer (confirmation si le nom existe), précédent / suivant et ouverture du dossier.
  - Les presets ne touchent pas au gain d'entrée.
  - Le nom du preset s'affiche sous le logo, avec « * » si les réglages ont été modifiés.
- **Session du DAW** : mémoires A/B, preset en cours et sa référence sauvegardés avec le projet.
- **Match** : RMS sec (après Input) et sortie sur ~3 s (suivi rapide après un changement de réglage, voir plus bas), gain ±24 dB lissé, appliqué après les mètres et avant le Monitor. Le bouton clignote ; **jamais appliqué à l'export** (`isNonRealtime()`). Mesure : +6 dB de traitement → 0,01 dB d'écart.
- **Auto Input** : mesure l'entrée brute (avant gain) seulement quand il y a du signal (> −60 LUFS momentané), jusqu'à 5 s de signal, puis amène Input en 1 s vers −11 LUFS (±12 dB max). Les décisions sont prises sur le thread message (timer), jamais dans l'audio. Le bouton affiche « Écoute 3 s… » puis « Réglage… » ; un nouveau clic annule. Mesure : sortie −10,96 LUFS pour une cible −11.
- **Retour d'écoute (2026-12-16)** : Auto In, A/B et presets OK. **Match ne compensait pas** quand on tournait le Clip (fenêtre de 3 s trop lente : encore +5 dB après 1 s ; et −12 dB butait sur la limite de +12). Corrigé : quand un réglage de traitement change (signature des paramètres lue dans l'audio), Match suit pendant 1,2 s une fenêtre rapide 0,2 s en dB, puis revient à la fenêtre lente 3 s. Plage portée à ±24 dB. Mesures : Clip +12 → 0,10 dB d'écart après 1 s ; Clip −12 → 0,24 dB. Match ne défait pas la dynamique (Glue/Detail 100 % : variation 2,2 dB avec des sections de 2 s, inhérente à la fenêtre de 3 s du brief).
- **2e retour (2026-12-16)** : Match « marche au début, puis plus du tout par moments ». Cause trouvée : Match mesurait la sortie APRÈS le Bypass → pendant un Bypass il dérivait vers 0 dB, et au retour le traité était trop fort/faible pendant ~3 s ; son gain s'appliquait aussi au son bypassé. Corrigé :
  - mesure du son traité AVANT le Bypass, gain appliqué au seul son traité (Bypass = son d'origine intact) ;
  - mesure perceptive (pondération K des LUFS) au lieu de l'énergie brute ;
  - suivi rapide 0,12 s pendant 1 s après tout changement de réglage (allumage de Match compris), gain lissé 60 ms ;
  - aucune mesure quand Match est coupé (CPU nul).
  Mesures : Clip ±12 → < 0,05 dB après 1 s ; retour de Bypass → −0,49 dB d'emblée. Limite honnête : sur un passage où le limiteur travaille beaucoup plus (drop), l'écart traité/sec change vraiment et Match le suit en ~3 s (fenêtre du brief).
- L'utilisateur entend de petits sauts de lecture **même plug-in désactivé** → probablement réglages audio / PC (pilote, taille de buffer). À vérifier en retirant complètement le plug-in du projet.
- Tests tous OK (+ 10 tests), pluginval niveau 5 : **SUCCESS**. Maquette : `docs/maquettes/etape8_maquette.png`. Les tests/CLI/maquette ignorent le réglage par défaut perso (`loadUserDefaultOnCreate = false`).
- CPU (48 kHz, bloc 128) : défaut 2,0 % ; tout poussé + Match 4,0 % (inchangé).

## Étape 9 — AUTO (2026-12-16)
- **Fonctionnement** (comme l'original, d'après le live) : clic sur AUTO → menu → « Lancer AUTO ». Big Master capture **10 s de signal** (entrée brute, avant le gain Input ; les blancs ne comptent pas), puis cherche le réglage **par itérations hors ligne** dans un thread séparé : une copie cachée du plug-in traite l'extrait, on mesure, on corrige, jusqu'à 8 passes (≈ 2–4 s). Le réglage s'applique d'un coup (une seule étape d'Undo). Re-clic sur AUTO pendant la capture ou l'analyse = annuler. La lecture n'est jamais interrompue (thread audio : simple copie dans un tampon alloué d'avance).
- **Ce qu'AUTO règle** : Input (vers −11 LUFS comme Auto In), Spectral (selon la rugosité du spectre, 30–80 %), Glue / Detail (selon la dynamique du passage), Color 40 %, Width (élargit un mix étroit jusqu'à 62 %, ne resserre que si la compatibilité mono est en danger), LM actif, Bass / Air (écart grave 40–100 Hz et air 8–16 kHz avec la cible, zone morte de 1 dB), Clip + Limiter (≈ 40 % / 60 % de la poussée) pour atteindre le volume visé. **Conservés** : filtres d'entrée, Limiter CL/TP, caractère ANALOG (ADAPT s'adapte déjà au morceau), suréchantillonnage, Spectral HQ. Tous les modules sont allumés.
- **Cibles** : « Commerciale » intégrée (−9 LUFS S, Side 14 dB sous le Mid, courbe 1/3 d'octave). Fichiers JSON modifiables dans `Documents/Big Master/Cibles/` (« Ouvrir le dossier des cibles » y crée un exemple). **Morceau de référence** (WAV, AIFF, FLAC, MP3) : on trouve ses 10 s les plus fortes et on en tire volume, image et équilibre ; « Enregistrer la cible actuelle » la garde en JSON. La cible est sauvegardée avec le projet.
- **Calibrage honnête** : l'original compare à une base de données de morceaux qu'on n'a pas. Notre cible Commerciale a été calibrée sur 6 passages masterisés (rap, trap, pop, rock, ceux de la démo) : grave ≈ +12 dB et air ≈ −6 dB par rapport au médium. 1er essai trop sombre (air −12,5) et trop large → l'AUTO coupait l'Air de 6 dB ; corrigé. Sur l'extrait sombre de la démo, AUTO ajoute +7 dB d'Air et ≈ +2,5 dB de grave, comme l'original sur ce même morceau (+7 / +2,7).
- Mesures : 3 extraits réels → −8,8 à −8,9 LUFS S, PSR 8,5–8,6, crête −0,3 dB ; synthétique faible/fort → −9,0 LUFS S. Silence → refus propre. Référence à −17,1 LUFS → −17,1 obtenu.
- Outils : `bigmaster-cli --auto in.wav [reference.wav|cible.json]` (affiche le réglage), `--profile in.wav début durée` (signature d'un passage). Maquette : `docs/maquettes/etape9_maquette.png` (vrai AUTO sur signal synthétique).
- **Correctif transversal** : les textes accentués passés à `juce::String("…")` s'affichaient mal (« Ã© ») dans les infobulles, menus et noms de presets d'usine. Tous passent maintenant par le suffixe `"…"_u` (UTF-8), défini dans `Params.h`.
- Tests tous OK (+ 10 tests AUTO), pluginval niveau 5 : **SUCCESS**. CPU (48 kHz, bloc 128) : défaut 1,9 %, tout poussé 3,9 % (la capture ne coûte rien ; l'analyse tourne hors du thread audio).

- **Retour d'écoute (2026-12-16)** : testé sur la prod trap habituelle avec une référence : « ça tape beaucoup mieux, ça prend une autre dimension », la référence est bien captée. Pas encore testé sur d'autres styles. **Validé.**
- **Ajout oublié du brief (point 6)** : caractère de l'AUTO, menu AUTO → Caractère : **Équilibré** (défaut, Clip ≈ 40 % de la poussée), **Clean** (Clip 15 %, plafonné à +2,5 dB, Glue +5 : le limiteur fait le travail), **Punch** (Clip 70 %, jusqu'à +9 dB, Detail +8 : attaques plus franches). Choisir un caractère lance l'AUTO. Sauvegardé avec le projet. Mesure : même volume final (−9,0 LUFS), Clean Clip 0,3 / Lim 1,5 dB, Punch Clip 1,2 / Lim 0,5 dB. CLI : `--auto in.wav [ref] clean|punch`.

## Étape 10 — Habillage final (2026-12-16)
- Animations légères (thread UI seulement, rien dans l'audio), désactivables dans le menu ☰ → « Animations » (sauvegardé avec le projet) :
  - **logo** : les barres derrière « BIG MASTER » suivent le spectre de sortie (grave à gauche, aigu à droite ; montée rapide, retombée douce) ; halo néon qui respire avec le volume ; immobile en Bypass ;
  - **personnage** : clignement toutes les 3 à 7 s, la bouche s'ouvre sur les coups de grosse caisse, s'énerve avec la réduction Clip/Limiter (déjà là), **regarde le bouton AUTO** pendant la capture et l'analyse, **étoile sur la dent en or** quand l'AUTO a fini.
- Redimensionnement : poignée en bas à droite 60–160 % (proportions gardées) ; menu ☰ → Taille : 60, 70, 80, 90, 100, 110, 125, 140, 160 %.
- Tests OK, pluginval niveau 5 : **SUCCESS**. CPU audio inchangé (tout poussé 4,1 %). Maquette : `docs/maquettes/etape10_maquette.png`.

- **Retour (2026-12-16)** : animations OK (« pas excessives, plutôt cool »). Deux corrections :
  - **1re ouverture à 100 %** (avant 80 %, « tout petit »). Les projets déjà enregistrés gardent leur taille.
  - **Clean et Punch inaudibles** : une fois l'Input réglé, il ne reste que 2–4 dB à répartir entre Clip et Limiter, l'écart était infime (Clip 0,3 contre 1,2 dB). Refait : Clean = Clip 2 dB sous sa part, Glue +10, Detail −10, Color 25 ; Punch = Clip 4 dB au-dessus (60 % de la poussée), Limiter baissé d'autant, Detail +15, Glue −10, Color 50. Sur un vrai extrait : Clean Clip −0,9 / Lim +8,3 ; Punch Clip +7,8 / Lim −1,5 ; même volume (−9,0 / −8,9 LUFS), Punch plus dense (PSR 7,5 contre 8,7).

## Catégorie « Big Suite » (2026-12-17)
Demande : tous les plug-ins de l'utilisateur rangés dans leur propre dossier « Big Suite » dans les DAW.
- `COMPANY_NAME "Big Suite"` (les DAW qui trient par éditeur : Ableton, Reaper, Logic, Bitwig), `VST3_CATEGORIES "Fx" "Big Suite"` (ceux qui trient par catégorie VST3), `CLAP_FEATURES audio-effect "Big Suite" mastering`. Codes fabricant/plug-in inchangés : les projets existants rouvrent normalement (même identifiant VST3 vérifié).
- À faire aussi dans BigVoix et BigTune (dans leur propre session : BigVoix est en lecture seule ici).
- À vérifier dans FL Studio après un nouveau scan des plug-ins.

## Comparatif avec l'original installé (2026-12-17)
Outil `tools/host` (hôte VST3 local) : mêmes signaux, mêmes réglages normalisés, même cœur pour le CPU.
- CPU (bloc 128, % d'un cœur) : défaut 1,85 vs 3,37 (48 kHz) et 2,36 vs 7,05 (96 kHz) ; tout poussé 3,8 vs 9,9 (48 kHz), 5,7 vs 21,9 (96 kHz) ; + HQ : original 13,4 / 29,7.
- Latence : Big Master 0 ; original 202 éch. par défaut à 48 kHz (243 poussé, 1267 en HQ).
- Tout coupé : les deux sont transparents (null parfait). Défaut : Big Master +0,4 dB à 30 Hz (Color 10 %), original plat.
- Limiteur : même volume jusqu'à −8 LUFS ; à +24 dB de poussée l'original sort 0,7 à 1,4 dB plus fort. 3 tons à −5,3 LUFS : distorsion −32 dB (BM) vs −29 dB (original).
- Bass : courbes quasi identiques. Air : l'original monte environ deux fois plus (+9 dB à 16 kHz pour « +6 ») que Big Master (+4,3 dB).
- Glue 100 % : BM −1,3 dB (compensation partielle), original +1,1 à +1,7 dB (gain ajouté). Spectral 100 % : original nettement plus fort dans le grave (−3,3 dB). Detail : quasi rien sur un extrait dense pour les deux (macro-dynamique).

Corrections décidées après le comparatif :
- **Air 1,5 × plus fort** (`kAirScale` dans `Eq.h`, la courbe de l'interface suit) : « +6 » = +6,8 dB à 16 kHz sur bruit rose (avant +4,3, original +9,3). Coupe toujours miroir exact.
- **Glue neutre en volume** : compensation = 115 % de la moyenne lente de la réduction (avant 90 %). Une version « monte vite / descend lentement » a été essayée puis écartée : elle faisait pomper Match (test « Match stable » à 2,8 dB). Il faut environ 3 s à la compensation pour se caler en début de lecture.

- **TP du limiteur à On par défaut** (validé par l'utilisateur le 2026-12-17) : presets d'usine et nouvelles instances protégées ; les projets déjà enregistrés gardent leur réglage.

Décision selon le profil (rap / trap / drill, AUTO beaucoup utilisé, oreille en formation) :
- **Spectral : on garde le nôtre.** Beat trap de synthèse, Spectral 100 % : l'original enlève −3,6 à −3,9 dB entre 31 et 50 Hz (le 808), Big Master −1,0 dB au maximum.
- **Limiteur : rien à changer.** Avec le Clip (comme Punch et l'AUTO) Big Master monte autant ou plus (beat trap : −2,6 contre −3,5 LUFS ; extrait s3 −8,0 contre −8,1 avec la même distorsion, −35,6 contre −35,7 dB). L'écart ne vient que si l'on pousse le limiteur seul.
- **Constat** : en poussant fort, Big Master dépasse plus 0 dBTP (s3 : +1,31 contre +0,12). TP activé : −0,8 à −1,9 dBTP sur musique réelle, pour 0,7 à 1,1 LU de volume en moins. Le beat de synthèse (charleys en bruit blanc dérivé) dépasse encore avec les deux plug-ins : c'est une limite de ce signal de test.

## Étape 12 — Écran AUTO dédié (2026-12-17)
Demande : sur LeMaster, l'AUTO change l'interface (écran dédié) au lieu d'un menu déroulant. Référence étudiée : les vidéos `idle.mp4` / `analyse.mp4` de leur page produit, regardées dans le navigateur (rien téléchargé). Déroulé repris (prêt → capture avec forme d'onde → analyse → résultat avec Appliquer / Annuler) ; **aucun élément visuel repris** (pas de terminal vert, pas de pluie de chiffres, pas leur nom) : style Big Master, accent AUTO `#FF2E63`.
- `Source/GUI/AutoPanel.h` : écran qui recouvre les modules (le bandeau et la mascotte restent visibles), 4 étapes affichées en haut.
  1. **Préparer** : caractère (Équilibré / Clean / Punch) et cible (Commerciale / Morceau de référence / Mes cibles) en grosses cartes, niveau du signal, bouton LANCER LA CAPTURE.
  2. **Capturer** : forme d'onde du passage fort qui se remplit (240 tranches, crêtes écrites par le thread audio en atomiques), compte à rebours, « en attente du signal ».
  3. **Analyser** : balayage de la capture, liste des étapes, « Passe n / 8 » réelle.
  4. **Écouter** : mesures avant / après / cible, courbe tonale 31 bandes (avant, après, cible), 10 réglages « avant → après », boutons **Avant / Après** (écoute comparée), **Annuler l'AUTO**, **Garder ce réglage**.
- Le réglage est appliqué dès la fin de l'analyse (on l'entend tout de suite). L'état `done` reste affiché jusqu'au choix (plus de disparition au bout de 6 s). `keepAuto()`, `revertAuto()`, `setAutoCompareBefore()`, `dismissAuto()`.
- Le bouton AUTO ouvre / ferme l'écran ; pendant la capture il affiche toujours le compte à rebours. Fermer = annuler (capture, analyse) ou garder (résultat). L'ancien menu déroulant AUTO et le bandeau sur le logo sont supprimés.
- Tests : Avant / Après, Garder, Annuler l'AUTO (retour exact aux réglages retouchés à la main), forme d'onde remplie.
- Maquettes : `docs/maquettes/etape12_auto-ready.png`, `etape12_auto-capture.png`, `etape12_auto-analyse.png`, `etape12_auto.png` (`BigMasterMockup sortie.png 1 auto-ready|auto-capture|auto-analyse|auto`).

## Étape 11 — CPU, CI, installateurs, LISEZMOI (2026-12-16)
- **Mesure CPU fiabilisée** : le i7-12700H a des cœurs P et E, la mesure variait du simple au double. `--bench` épingle maintenant le thread sur le 1er cœur (P), priorité haute, médiane de 3 passes de 10 s (±0,1 %).
- **Optimisations** (son identique, tests inchangés) :
  - suréchantillonnage des étages non linéaires visant ≈ 192 kHz : CLIP ×4 / ×2 / ×1 et ANALOG un étage de moins à 88,2–96 kHz, deux à 176–192 kHz. Repliement audible (< 20 kHz) mesuré : ANALOG −81 / −78 / −88 dB, CLIP −104 / −107 / −106 dB à 48 / 96 / 192 kHz (nouveau test) ;
  - COMP : détection par échantillon, décisions (seuil, enveloppes, Detail) au rythme de contrôle ≈ 0,17 ms, gain interpolé → ~8× moins de log/exp. Mesures COMP identiques.
  - Résultat (buffer 128, tout poussé) : 48 kHz 3,9 % (HQ 4,5 %), 96 kHz HQ 7,3 % (avant 10,2 %), 192 kHz HQ 13,3 % (avant 15,3 %), défaut 48 kHz 1,95 %.
  - Reste coûteux et assumé : Spectral HQ garde son moteur FFT même module éteint (latence constante).
- **Installateur Windows** : `installer/BigMaster.iss.in` → CMake génère `build/installer/BigMaster.iss` (nom, version, chemins) ; `.\scripts\make_installer.ps1` (Inno Setup 6 ou 7) → `installer/Output/Big Master 0.1.0 Windows.exe`. VST3 et CLAP dans `Common Files`, LISEZMOI affiché, `Documents/Big Master` jamais supprimé.
- **Paquet macOS** : `scripts/package_mac.sh` (AU + VST3 + CLAP, signature ad hoc, choix des formats, LISEZMOI, macOS 11+, arm64 + x86_64).
- **CI GitHub** : dépôt https://github.com/MeiJhin/BigMaster (public : minutes Actions gratuites ; en privé, 1 min macOS = 10 min du quota). `.github/workflows/build.yml` — Windows (build, tests, pluginval 5 VST3, installateur, ~16 min) et macOS (build universel x86_64 + arm64, tests, `lipo`, auval strict, pluginval 5 VST3 + AU vérifiés par « SUCCESS », .pkg, ~45 min). Tout est vert depuis le run 49870305159. Installateurs : onglet Actions > run > Artifacts (connexion GitHub requise, conservés 90 jours).
  - Pièges rencontrés : image `macos-14` refusée, file d'attente arm64 saturée → runner `macos-15-intel` (le binaire reste universel) ; scripts `.sh` sans bit exécutable ; Clang refuse un argument par défaut `= {}` d'une structure imbriquée dans sa propre classe (MSVC l'accepte) ; téléchargements GitHub parfois en erreur 5xx → 5 essais.
  - Un commit qui ne touche que `*.md` ou `docs/` ne relance pas la CI.
- **LISEZMOI.txt** : installation (Windows SmartScreen, Gatekeeper), prise en main, modules, AUTO, latence/CPU, fichiers, dépannage.
- Leçon BigVoix appliquée : la version était recopiée à la main dans 3 fichiers → ici tout vient de `BM_VERSION`.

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
- 2026-12-15 : l'utilisateur aime les 4 variantes pour des usages différents → **toutes gardées** comme caractères au choix : WARM / BASS / PUNCH / ADAPT (défaut ADAPT), sélecteur dans le bandeau ANALOG, menu de comparaison retiré. Maquette : `docs/maquettes/etape3_maquette.png`.
- 2026-12-15 : question de l'utilisateur « laquelle est la plus proche de l'original et peut-elle s'adapter au style ? » → ajout de la variante D (circuit B + C adaptatif). Honnêteté : impossible de garantir la proximité avec l'original sans l'écouter ; D est la plus proche d'un vrai circuit d'après la description.
- 2026-12-02 : **presets ajoutés** (hors brief initial, demandés par l'utilisateur) à l'étape 8. Bouton disquette entre Match et ☰ (déjà placé dans l'interface). Système repris de BigVoix : fichiers XML dans `Documents/Big Master/`, presets d'usine et presets utilisateur, menu Enregistrer / liste / navigation.
- Codes plugin : fabricant `BgAu` (comme BigVoix), plugin `BgMs`, bundle `com.bigaudio.bigmaster`.

## Enseignements tirés de BigVoix
- Repris : palette, knobs, bandeaux bois, personnage, canevas mis à l'échelle, timer 60 Hz, atomiques UI↔audio, workflow macOS, Inno Setup.
- Évités : `/arch:AVX2`, Auto Input écrit depuis le thread audio, version recopiée à 3 endroits, JUCE différent local/CI, chemins en dur dans le `.iss`, deployment target 10.15, absence de tests.

## Questions ouvertes / à faire plus tard
- Monitor : chargement de réponses impulsionnelles .wav par appareil (prévu, pas encore fait). Écoute « différence seule » d'un module (proposée pour rendre le SPECTRAL audible) : à décider avec l'utilisateur.
- Écoutes en attente : étape 6 (STEREO/EQ/filtres), étape 7 (mètres/Monitor) et étape 8 : Auto In, A/B, presets validés le 2026-12-16 ; Match corrigé 2 fois (le 2e correctif vise le Bypass), à réécouter ; Undo/Redo et réouverture du projet à tester. Les valeurs des presets d'usine sont des points de départ à affiner à l'oreille.
- CPU à optimiser à l'étape 11 : COMP (log/exp par échantillon) et détection SPECTRAL (24 passe-bandes par échantillon → décimation possible). À 96 kHz tout poussé en HQ : 9,6 % après l'étape 7 (objectif 7 % fixé à 48 kHz, où on est à 5,0 %).
- AUTO : garde le caractère ANALOG choisi (ADAPT s'adapte déjà au morceau). Pistes : base de cibles par style, choix du caractère par AUTO.
- TP en Type 1 : meilleur effort seulement (impossible de garantir le true peak sans anticipation). Pour une livraison stricte en −1 dBTP, utiliser CL + TP.
- Valider le CLAP : pluginval ne le gère pas → test dans FL Studio, ou `clap-validator` (téléchargement à demander).
- Taille HQ : 1024 échantillons quelle que soit la fréquence (choix du manuel) ; à 192 kHz la résolution en grave est moindre, mais la réponse reste celle des cloches LL.
- Changer HQ/Clean en cours de lecture fait un petit saut (changement de latence) : comportement normal, comme LeMaster.

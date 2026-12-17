**Big Master** est un plug-in de mastering tout-en-un, pensé pour le bus master : tu le mets en dernier sur ton projet, et il donne au morceau le volume, la cohésion, la largeur et la brillance d'un master fini. Il fonctionne sans latence et consomme très peu de processeur : tu peux le laisser allumé pendant toute la production.

Big Suite, par Big Stealth (BigAudio). Gratuit, pour un usage privé : pas de compte, pas de licence, aucune connexion Internet.

## Installer
| Système | Fichier à télécharger | Formats |
|---|---|---|
| **Windows 10 / 11** (64 bits) | `Big.Master.….Windows.exe` | VST3, CLAP |
| **macOS 11 ou plus récent** (Intel et Apple Silicon) | `Big.Master.….macOS.pkg` | AU, VST3, CLAP |

**Lis d'abord le guide d'installation de ton système** (`INSTALLATION-Mac.txt` ou `INSTALLATION-Windows.txt`, en bas de cette page). Le plug-in n'est pas signé par Apple ni par Microsoft, donc le système affiche un avertissement au premier lancement : le guide explique comment passer outre, en 1 minute.

Une fois installé, Big Master apparaît dans ton logiciel dans le dossier **Big Suite**.

## Le plus simple : le mode AUTO
1. Mets Big Master en dernier sur le bus master et lance la lecture sur le passage le plus fort (refrain, drop).
2. Clique sur **AUTO**, choisis un caractère (**Équilibré**, **Clean** ou **Punch**) et une cible : **Commerciale**, ou un **morceau de référence** dont tu veux le son.
3. Clique sur **LANCER LA CAPTURE** : Big Master écoute 10 secondes, analyse, puis règle tous les modules.
4. Le résultat s'écoute tout de suite. Compare avec **Avant / Après**, puis **Garder ce réglage** ou **Annuler l'AUTO**.

Tu peux ensuite affiner à l'oreille, module par module.

## Ce que fait chaque module (dans l'ordre du son)
- **INPUT** : règle le niveau qui entre dans le plug-in. Les filtres Low Cut / High Cut enlèvent l'extrême grave et l'extrême aigu inutiles. **Auto In** règle ce niveau tout seul.
- **SPECTRAL** : un égaliseur intelligent qui repère les fréquences qui dépassent (résonances, grave qui ronfle, aigu qui siffle) et les calme au moment où elles dépassent. Le mix devient plus propre et plus équilibré, sans toucher à ton 808.
- **COMP**
  - *Glue* « soude » les éléments entre eux : le morceau sonne comme un tout, plus compact.
  - *Detail* remonte les passages calmes et les petits détails.
- **ANALOG** : une saturation douce qui ajoute de la chaleur et de la présence, comme du matériel analogique. Quatre caractères : WARM, BASS, PUNCH, ADAPT (qui s'adapte au morceau).
- **STEREO**
  - *Width* élargit ou resserre l'image stéréo.
  - *LM* met le grave en mono : basses et 808 plus solides, en club comme sur téléphone.
- **EQ**
  - *Bass* donne du poids au grave tout en le gardant net.
  - *Air* ajoute de la brillance dans l'extrême aigu, sans siffler.
- **CLIP** : écrête les crêtes les plus fortes (caisse claire, kick) pour gagner du volume et de l'impact. C'est l'outil pour les masters rap et trap forts.
- **LIMITER** : la dernière étape, qui fixe le volume final sans jamais dépasser 0 dB.
  - *CL* (Clean) donne un son plus propre.
  - *TP* (True Peak, allumé par défaut) évite les craquements après conversion par Spotify, Apple Music ou YouTube.

## Les outils autour
- **METERS** : volume en LUFS (la mesure des plateformes de streaming), dynamique, stéréo et spectre, avec un code couleur bleu / ambre / rouge pour savoir si c'est bon.
- **Match** : remet la sortie au même volume que l'entrée, pour juger le traitement honnêtement. Un son plus fort paraît toujours « mieux ».
- **Monitor** : simule l'écoute sur téléphone, ordinateur portable, voiture ou en mono.
- **Presets** : rap, trap, drill, pop, rock et d'autres. On peut aussi enregistrer les siens, utiliser **A / B** pour comparer deux réglages, et **Annuler / Rétablir**.

Le mode d'emploi complet (`LISEZMOI.txt`) est installé avec le plug-in.

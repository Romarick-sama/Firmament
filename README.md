# Firmament

Application Android de **ciel en réalité augmentée** : pointez le téléphone vers le ciel et voyez
en temps réel les étoiles, les constellations, les planètes, le Soleil et la Lune (avec sa phase
réelle), **de jour comme de nuit**, et même à travers le sol.

| Orion | Mars dans le viseur | Guidage vers Saturne | Cancer sous l'horizon | En plein jour | Lune |
|---|---|---|---|---|---|
| ![](docs/screenshots/orion.png) | ![](docs/screenshots/viseur_mars.png) | ![](docs/screenshots/guidage_saturne.png) | ![](docs/screenshots/cancer_sous_horizon.png) | ![](docs/screenshots/jour_soleil.png) | ![](docs/screenshots/lune.png) |

*(Aperçus en mode « ciel seul » produits par `tools/preview.py` avec le même code C que
l'application. Avec la caméra, le ciel est superposé à l'image réelle.)*

## Fonctionnalités

- **Réalité augmentée** : caméra arrière, capteur d'orientation (gyroscope, accéléromètre et
  boussole) et vrai champ de vision de la caméra.
- **9 096 étoiles** (catalogue Yale BSC5), **88 constellations** avec figures et noms français,
  **Soleil, Lune et 7 planètes**. La Lune est dessinée avec sa phase, côté éclairé vers le Soleil.
- **Ciel profond** : les 110 objets du catalogue de Messier (galaxies, amas, nébuleuses),
  dessinés à leur taille apparente, cherchables (« M31 », « Pléiades », « Orion Nebula ») et
  décrits : type, distance, taille, instrument nécessaire (œil nu, jumelles, télescope).
- **Recherche** en français, latin ou anglais, avec ou sans accents : « Saturne », « Crabe »,
  « betelgeuse », « α CMa ».
- **Flèche de guidage** vers l'objet cherché, même derrière vous ou sous vos pieds. Elle indique
  l'angle restant, fait vibrer le téléphone quand l'objet entre dans le champ et donne l'heure
  de lever s'il est sous l'horizon.
- **Fiche du viseur** : l'objet au centre de l'écran est reconnu en direct (le viseur passe en
  ambre) et une fiche courte s'affiche. Par exemple « Mars · planète tellurique · connue depuis
  l'Antiquité · 2 lunes découvertes en 1877 ». Touchez-la pour la fiche complète.
- **Fiches d'information** : type, découverte, taille, durée de l'année et du jour, lunes,
  distance, type d'étoile (géante rouge, naine jaune…), origine et superficie des
  constellations, lever et coucher, phase de la Lune…
- **Recalage de la boussole** sur un astre connu, mode nuit (rouge), mode sans caméra (pincer
  pour zoomer).
- Fonctionne **hors ligne**, sans Google Play Services, sans publicité ni traceur.

## Architecture : chaque langage là où il est le meilleur

```
┌───────────────────────── core/ : C99 (cœur, portable) ─────────────────────────┐
│ astronomy-engine (C) → positions de 9 096 étoiles, Soleil, Lune, planètes      │
│ lissage de l'orientation, projection, sol, flèche de guidage, phase de la Lune │
│ recherche (accents, alias), fiches et textes en français, recalage             │
│ → produit une liste de commandes de dessin (cercles, lignes, textes…)          │
└──────────────▲────────────────────────────────────────────────────▲────────────┘
               │ JNI (app/src/main/cpp)                             │ ctypes
┌──────────────┴─────────────── Kotlin ──────────┐  ┌──────────────┴── Python ──────────────┐
│ Ce qu'Android impose en Java/Kotlin :          │  │ tools/build_data.py : données, validation │
│ caméra (CameraX), GPS, capteurs, permissions,  │  │ python/tests : tests vs astronomy-engine  │
│ boutons, et peinture des commandes du C        │  │ tools/preview.py : aperçus PNG            │
└────────────────────────────────────────────────┘  └───────────────────────────────────────────┘
```

| Fonctionnalité | Langage | Pourquoi |
|---|---|---|
| Calculs astronomiques, projection, guidage, recherche, textes | **C** | Rapide (une image en moins de 1 ms), portable (iOS, PC, web via WebAssembly), un seul code testé |
| Préparation et validation des données | **Python** | Idéal pour manipuler du texte et du JSON |
| Tests et aperçus d'écran | **Python** | Compare le C au paquet Python officiel d'astronomy-engine, et dessine avec Pillow |
| Caméra, GPS, capteurs, interface | **Kotlin** | Ces API Android n'existent qu'en Java/Kotlin (le C ne fait que les recevoir) |

## Compiler et tester

```bash
# Cœur C + tests Python (sur ordinateur, sans téléphone)
pip install -r python/requirements.txt
cmake -S core -B core/build && cmake --build core/build
pytest python/tests                       # 63 tests
python3 tools/preview.py                  # aperçus dans docs/screenshots/

# Application Android : SDK 36, NDK 28.2.13676358 et CMake 3.31.6 à installer via le SDK Manager.
# Gradle lance son démon sur un JDK 21 installé (gradle/gradle-daemon-jvm.properties).
./gradlew assembleDebug                   # → app/build/outputs/apk/debug/app-debug.apk
adb install app/build/outputs/apk/debug/app-debug.apk
python3 tools/release.py [--install]      # APK release → ../Firmament-<version>.apk

# Test du pont JNI sur ordinateur (appelle chaque fonction native depuis la JVM)
cmake -S app/src/main/cpp -B build/host-jni && cmake --build build/host-jni
./gradlew testDebugUnitTest
```

Sous **Windows**, le cœur se compile avec [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)
(`winget install MartinStorsjo.LLVM-MinGW.UCRT`) et le CMake/Ninja du SDK Android : ajouter
`-G Ninja -DCMAKE_C_COMPILER=clang` aux deux commandes `cmake -S …`. Les bibliothèques s'appellent
alors `firmament.dll`. Les tests règlent le fuseau sur CET (le CRT Windows ignore `Europe/Paris`).

Une **APK prête à l'emploi** est produite à chaque modification par GitHub Actions (onglet
*Actions* → dernier build → artefact `firmament-apk`). Android 8.0 minimum ; le téléphone doit
avoir une boussole.

### Signature des APK release

La clé de release ne quitte jamais le poste ni les secrets GitHub. Sans elle, l'APK release
est signée avec la clé de debug (avertissement dans le journal de Gradle).

- **En local** : dans `local.properties` (ignoré par git) ou en variables d'environnement,
  `FIRMAMENT_KEYSTORE` (chemin du keystore), `FIRMAMENT_KEYSTORE_PASSWORD`,
  `FIRMAMENT_KEY_ALIAS` (par défaut `firmament`).
- **Dans la CI** : secrets `FIRMAMENT_KEYSTORE_BASE64` (keystore encodé en base64),
  `FIRMAMENT_KEYSTORE_PASSWORD`, `FIRMAMENT_KEY_ALIAS`.

## Organisation

```
core/                     Cœur C (aucune dépendance Android)
  include/firmament.h     API publique
  src/engine.c            positions, orientation, cibles, recalage
  src/frame.c             projection et commandes de dessin (sol, flèche, Lune…)
  src/catalog.c           chargement des données, recherche
  src/info.c              fiches, lever/coucher, textes en français
  third_party/astronomy/  astronomy-engine (MIT)
app/                      Application Android
  src/main/cpp/           pont JNI
  src/main/java/          Kotlin : MainActivity, SkyView (peinture), SearchDialog
  src/main/assets/        données générées (étoiles, constellations, noms)
data-src/                 Sources éditables : constellations.json, star_names.txt, facts.json, messier.json
python/                   Liaison ctypes, rendu PNG, tests
tools/                    build_data.py, preview.py
```

## Données et licences

| Élément | Origine | Licence |
|---|---|---|
| Code de l'application | Ce projet | MIT (voir `LICENSE`) |
| Figures des constellations (`data-src/constellations.json`) | **Dessinées pour ce projet** | CC0 (domaine public) |
| Noms d'étoiles (`data-src/star_names.txt`) | Ce projet (noms officiels de l'UAI) | CC0 |
| Fiches de connaissances (`data-src/facts.json`) | Rédigées pour ce projet | CC0 |
| Catalogue de Messier (`data-src/messier.json`) | Catalogue de 1781 (domaine public), saisi et rédigé pour ce projet ; positions vérifiées avec le service Sesame du CDS | CC0 |
| Catalogue d'étoiles | Yale Bright Star Catalogue, 5e éd. (Hoffleit & Warren, 1991) | Domaine public |
| Calculs astronomiques (`core/third_party/astronomy`) | [astronomy-engine](https://github.com/cosinekitty/astronomy), Don Cross | MIT |
| Bibliothèques AndroidX / CameraX | Google | Apache 2.0 |

### Modifier les figures de constellations

Éditez `data-src/constellations.json`. Chaque figure est une liste de polylignes d'étoiles
désignées par leur lettre de Bayer :

```json
{"abbr": "Cnc", "latin": "Cancer", "fr": "Cancer", "aliases": ["Crabe"],
 "lines": [["alp", "del", "gam", "iot"], ["del", "bet"]]}
```

- `"alp"`, `"bet"`, `"gam1"`… : lettre grecque ; sans indice, c'est la composante la plus brillante.
- `"41"` : numéro de Flamsteed ; `"HR1234"` : numéro du catalogue ; `"Tau:bet"` : étoile d'une
  autre constellation.

Lancez ensuite `python3 tools/build_data.py`. Le script vérifie chaque étoile, signale les
segments anormalement longs et régénère les fichiers de `app/src/main/assets/`.

## Pistes d'amélioration

- Voyage dans le temps (curseur date/heure) : il suffit d'appeler `fm_update()` avec une autre date.
- Satellites et ISS (TLE + SGP4, en C).
- Objets du ciel profond (Messier, domaine public).
- Version iOS ou PC réutilisant `core/` tel quel.

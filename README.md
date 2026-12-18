# FRENCH (english under)
# Mini RTS

Un jeu de stratégie en temps réel minimaliste écrit en C++17 avec SDL2. Collectez des ressources, construisez votre base, entraînez des unités et détruisez toutes les structures ennemies.

## Aperçu

- Carte et minimap
- Brouillard de guerre
- Déplacement avec recherche de chemin A*
- Sélection à la souris et glisser-déposer de formations
- Gestion des ressources : nourriture, bois et or
- QG, casernes, dépôts, fermes et mines
- Ouvriers et archers
- Construction, démantèlement et autodestruction des bâtiments
- Ordres de déplacement, rassemblement et combat
- IA adverse qui produit des vagues de plus en plus importantes
- Menus, pause, son, musique, effets sonores et messages de victoire/défaite

## Prérequis

- Windows avec Visual Studio 2022 ou un compilateur C++ compatible CMake
- CMake 3.16 ou supérieur
- Connexion Internet au premier build si SDL2 n'est pas déjà installé

CMake télécharge automatiquement SDL2 2.32.10 lorsqu'il ne trouve pas une installation locale.

## Compilation

Depuis le dossier du projet :

```powershell
cmake -S . -B build
cmake --build build --config Release
```

Pour lancer le jeu :

```powershell
.\build\Release\mini_rts.exe
```

Une solution Visual Studio est également générée dans `build/mini_rts.sln`.

## Démarrer une partie

1. Lancez `mini_rts.exe`.
2. Cliquez sur **COMMENCER** dans le menu principal.
3. Gérez les ouvriers, construisez une base et entraînez une armée.
4. Détruisez toutes les structures appartenant à l'IA pour gagner.
5. La partie est perdue si toutes vos structures sont détruites.

## Contrôles

### Caméra

| Action | Contrôle |
|---|---|
| Déplacer la caméra | `W`, `A`, `S`, `D` ou flèches directionnelles |
| Zoom avant/arrière | Molette, `+`/`-` ou pavé numérique `+`/`-` |
| Réinitialiser le zoom | Pavé numérique `0` |
| Placer le centre sur une zone | Clic gauche sur la minimap |
| Pause / reprise | `Échap` ou bouton **MENU** |
| Activer/désactiver le son | `M` |

### Unités et sélection

| Action | Contrôle |
|---|---|
| Sélectionner une unité ou un bâtiment | Clic gauche |
| Sélectionner plusieurs unités | Maintenir le clic gauche et tracer un rectangle |
| Sélectionner plusieurs unités du même type | Double-clic sur une unité |
| Déplacer les unités sélectionnées | Clic droit sur une destination |
| Formater un déplacement | Maintenir le clic droit glissé |
| Ajouter un ordre à la file | `Maj` + clic |
| Sélectionner le prochain ouvrier inactif | `Tab` |
| Assigner un groupe | `Ctrl` + `1`, `2` ou `3` |
| Sélectionner un groupe | `1`, `2` ou `3` |
| Retirer tous les groupes | `Ctrl` + touche sous `Échap` |

## Construction et entraînement

Sélectionnez un ouvrier pour construire :

- `H` : construire un QG
- `B` : construire une caserne
- `E` : construire un dépôt
- `F` : construire une ferme

Sélectionnez un QG ou une caserne terminée puis appuyez sur `Q` pour ajouter une unité à la file d'entraînement. La file permet jusqu'à cinq unités.

### Ressources

- **Nourriture** : utilisée par les ouvriers, les archers et les fermes
- **Bois** : obtenu sur les arbres
- **Or** : obtenu dans les mines

Les ouvriers peuvent récolter les arbres, les mines et les fermes. Les ressources sont automatiquement rapportées aux bâtiments actifs permettant le dépôt : le QG ou un dépôt.

Une ferme peut accueillir jusqu'à deux ouvriers.

### Bâtiments

| Bâtiment | Utilité |
|---|---|
| QG | Produit des ouvriers, reçoit les ressources et défend les alentours |
| Caserne | Produit des archers |
| Dépôt | Reçoit les ressources récoltées |
| Ferme | Produit de la nourriture pour les ouvriers assignés |

## Combat

Sélectionnez des archers puis appuyez sur `F` pour activer le mode combat-déplacement :

- Clic gauche ou glisser gauche : commander les archers
- Maintenir `Maj` : ajouter l'ordre à la file
- Clic droit : annuler le mode
- `Échap` : annuler le mode

Les unités attaquent automatiquement les ennemis proches lorsqu'elles ne reçoivent pas un autre ordre. Le QG possède également un tir défensif de zone.

## Démantèlement et annulation

- `R` : démanteler une structure sélectionnée
- `Ctrl+D` : lancer l'autodestruction d'une structure sélectionnée
- `X` ou `Suppr` : annuler une construction, annuler un démantèlement ou annuler une autodestruction en cours
- Clic sur un élément de la file : annuler cet entraînement

Le démantèlement rembourse 75 % du coût, tandis qu'une autodestruction ne rembourse aucune ressource.

## Structure du projet

```text
src/
├── main.cpp          Boucle principale SDL
├── core/
│   ├── Balance.h     Statistiques, coûts et paramètres d'équilibre
│   └── Types.h       Types et structures de jeu
├── sim/
│   ├── Game.cpp      Boucle de simulation et cycle de vie
│   ├── Map.cpp       Carte, placement et brouillard
│   ├── Pathfinding.cpp
│   ├── Collision.cpp
│   ├── Economy.cpp
│   ├── Combat.cpp
│   └── AI.cpp
└── ui/
    ├── Input.cpp
    ├── Renderer.cpp
    ├── Font.cpp
    └── Audio.cpp
```

## Informations techniques

- Langage : C++17
- Bibliothèque graphique : SDL2
- Génération : CMake
- Taille de l'écran : 1280 x 720
- Taille de la carte : 64 x 64 tuiles
- Taille d'une tuile : 32 pixels

# ENGLISH
# Mini RTS

A minimalist real-time strategy game written in C++17 with SDL2. Gather resources, build your base, train units, and destroy all enemy structures.

## Overview

- Map and minimap
- Fog of war
- Movement with A* pathfinding
- Mouse selection and drag-and-drop formations
- Resource management: food, wood, and gold
- HQ, barracks, depots, farms, and mines
- Workers and archers
- Building construction, salvage/deconstruction, and self-destruct
- Move, rally, and attack orders
- Enemy AI that spawns increasingly large waves
- Menus, pause, sound, music, sound effects, and victory/defeat messages

## Prerequisites

- Windows with Visual Studio 2022 or a CMake-compatible C++ compiler
- CMake 3.16 or higher
- Internet connection on the first build if SDL2 is not already installed

CMake automatically downloads SDL2 2.32.10 when it does not find a local installation.

## Building

From the project folder:

```powershell
cmake -S . -B build
cmake --build build --config Release
```

To run the game:

```powershell
.\build\Release\mini_rts.exe
```

A Visual Studio solution is also generated at `build/mini_rts.sln`.

## Starting a Match

1. Launch `mini_rts.exe`.
2. Click **COMMENCER** in the main menu.
3. Manage workers, build a base, and train an army.
4. Destroy all structures belonging to the AI to win.
5. You lose if all of your structures are destroyed.

## Controls

### Camera

| Action | Control |
|---|---|
| Move camera | `W`, `A`, `S`, `D` or arrow keys |
| Zoom in/out | Scroll wheel, `+`/`-`, or numpad `+`/`-` |
| Reset zoom | Numpad `0` |
| Center on an area | Left-click on the minimap |
| Pause / resume | `Esc` or **MENU** button |
| Mute/unmute sound | `M` |

### Units and Selection

| Action | Control |
|---|---|
| Select a unit or building | Left-click |
| Select multiple units | Hold left-click and drag a box |
| Select multiple units of the same type | Double-click a unit |
| Move selected units | Right-click on a destination |
| Formation move | Hold and drag right-click |
| Queue an order | `Shift` + click |
| Select next idle worker | `Tab` |
| Assign a control group | `Ctrl` + `1`, `2`, or `3` |
| Select a control group | `1`, `2`, or `3` |
| Clear all control groups | `Ctrl` + key below `Esc` |

## Construction and Training

Select a worker to build:

- `H`: build an HQ
- `B`: build a barracks
- `E`: build a depot
- `F`: build a farm

Select a completed HQ or barracks, then press `Q` to add a unit to the training queue. The queue holds up to five units.

### Resources

- **Food**: used by workers, archers, and farms
- **Wood**: gathered from trees
- **Gold**: gathered from mines

Workers can harvest trees, mines, and farms. Resources are automatically returned to active drop-off buildings: the HQ or a depot.

A farm can accommodate up to two workers.

### Buildings

| Building | Purpose |
|---|---|
| HQ | Produces workers, receives resources, and defends nearby areas |
| Barracks | Produces archers |
| Depot | Receives harvested resources |
| Farm | Produces food for assigned workers |

## Combat

Select archers, then press `F` to enable attack-move mode:

- Left-click or left-drag: command the archers
- Hold `Shift`: queue the order
- Right-click: cancel mode
- `Esc`: cancel mode

Units automatically attack nearby enemies when not given another order. The HQ also has an area-of-effect defensive shot.

## Salvage and Cancellation

- `R`: salvage/deconstruct a selected structure
- `Ctrl+D`: trigger self-destruct on a selected structure
- `X` or `Delete`: cancel construction, deconstruction, or self-destruct in progress
- Click an item in the queue: cancel that training order

Salvaging refunds 75% of the cost, whereas self-destruct refunds no resources.

## Project Structure

```text
src/
├── main.cpp          Main SDL loop
├── core/
│   ├── Balance.h     Stats, costs, and balance parameters
│   └── Types.h       Game types and structs
├── sim/
│   ├── Game.cpp      Simulation loop and lifecycle
│   ├── Map.cpp       Map, placement, and fog of war
│   ├── Pathfinding.cpp
│   ├── Collision.cpp
│   ├── Economy.cpp
│   ├── Combat.cpp
│   └── AI.cpp
└── ui/
    ├── Input.cpp
    ├── Renderer.cpp
    ├── Font.cpp
    └── Audio.cpp
```

## Technical Info

- Language: C++17
- Graphics library: SDL2
- Build system: CMake
- Screen size: 1280 x 720
- Map size: 64 x 64 tiles
- Tile size: 32 pixels
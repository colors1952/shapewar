# Shapewar prototype

Place shapes on your half of the map, get a short code, swap codes with a friend,
and watch both armies fight. Offline, 2D, C + raylib.

## Install tools (Debian / Ubuntu)

    sudo apt update && sudo apt install -y build-essential git pkg-config \
        libgl1-mesa-dev libx11-dev libxrandr-dev libxi-dev libxcursor-dev libxinerama-dev

## Build and run

    make            # first run clones + builds raylib 5.5 into ./third_party (~20 s)
    ./shapewar
    ./shapewar <opponent-code>     # optional: preload an opponent, opens on placement
    make test       # headless sim + army code tests, needs only a C compiler
    make shapewar.exe   # Windows build, cross-compiled (sudo apt install mingw-w64)

(If your distro ships `libraylib-dev` -- Debian testing, Ubuntu 26.10+ -- install it and
`make` will use it instead of building its own copy.)

## Controls

Menu: click a button (greyed-out ones are locked or don't exist yet);
SINGLEPLAYER has the campaign, and the sandbox once the campaign is beaten;
MULTIPLAYER goes to placement, SETTINGS has video (fullscreen, and pixelated or sharp graphics),
interface and gameplay pages (sound is greyed
out; click a setting to change it, saved in shapewar.cfg next to the game;
RESET PROGRESS on the gameplay page starts the campaign over), INFO shows the project
link (click it to open). ESC goes back; on the main menu it asks to quit: ENTER quits, ESC cancels.
Placement: 1-5 pick shape (4 again: darts flank or charge) - LMB place - RMB remove - C clear -
M next map - R random opponent - H type opponent's code by hand (ENTER loads) - Ctrl+C copy yours - Ctrl+V paste theirs -
SPACE fight - ESC menu.
Campaign: click a level to play it. Points buy recruits and upgrades, and some upgrades unlock a unit or let you own
more of it: LMB buy, RMB refund, drag to move the tree, wheel to zoom - ESC back. Saved in shapewar.sav next to the game.
Level: 1-5, LMB, RMB, C and SPACE work as in placement - ESC back.
Sandbox: place on both halves at any cost, up to 31 units a side. 1-5, LMB, RMB, M and SPACE work as in
placement; C clear, R random army, Ctrl+C copy its code and Ctrl+V paste one act on the half under the mouse -
ESC back.
Fight: SPACE pause - UP/DOWN speed - R restart - ESC back.

## Layout

    src/world.[ch]     the static rules: unit stats, maps, armies, and the one
                       definition of a legal army (army_validate)
    src/sim.[ch]       deterministic integer-only battle sim (no libs, no floats)
    src/armycode.[ch]  army <-> base32 text code (version, then map, cost, unit counts and
                       tiles arithmetic-coded, so lines, blocks and mirrored halves cost
                       little; + 1 checksum char); a code from another version is refused
                       by name.
                       army_import() decodes AND validates
    src/lobby.[ch]     pre-fight rules: map, your army and its code, the opponent,
                       who plays red, and what the outcome means for you (lobby_verdict)
    src/campaign.[ch]  the campaign's rules: levels, points, recruits, the upgrade tree,
                       and the save file
    src/campaign_data.c  its content: the LEVELS and UPGRADES tables
    src/settings.[ch]  player preferences and the file that keeps them
    src/rng.h          tiny deterministic RNG for random armies
    src/game.h         the raylib 2D front end's state, and the screens below
    src/main.c         its window and main loop: runs the current mode's screen
    src/menu.c         the menus
    src/place.c        placement and typing a code: input -> Lobby actions, draws Lobby
    src/sandbox.c      the sandbox: placing both armies
    src/home.c         the campaign's home screen: recruits, upgrade tree, levels
    src/levels.c       playing a campaign level
    src/fight.c        the fight: runs and draws Sim, and keeps track of what to animate
    src/anim.[ch]      the animations: attacks, walking, shots, landings, hits, start and victory
    src/board.[ch]     picking and placing units, shared by the placement screens
    src/card.[ch]      the card with a unit's stats, or what an upgrade changes
    src/draw.[ch]      window layout, and drawing the map and units for any screen
    src/test.c         headless tests, incl. a two-PC code swap and the balance table
                       (which unit type beats which, on every map)
    src/test_campaign.c  the campaign's tests; every level is won with an affordable army

## Rules in the prototype

Sides: you always place on the left half. Nobody picks red or blue: when the fight
starts, both PCs order the two armies the same way (army_cmp) and the first one plays
red on the left, the other is mirrored onto the right. Maps are mirror-symmetric and
every tick is simultaneous (all units decide from the same snapshot, then everything is
applied at once), so neither colour has an edge, and both players always see the
identical battle. If both players field the identical army it is a mirror match: both
screens say so and report the winning colour instead of "you win/lose".

Maps: a code carries its map, and both of you must be on the same one. A code for another
map is refused, with the map it needs: press M to get there (units that don't fit are
dropped), then send your code. Before you place anything, loading a code just moves you to
its map, so `./shapewar <code>` works from any map.

Terrain: water blocks walking, forest blocks arrows (boulders fly over it), building blocks everything.
Shapes: Circle (cost 1, melee), Triangle (2, ranged, 8 tiles, arrows hit the first enemy in their path),
Square (3, slow tanky pikeman: its long reach strikes first), Dart (4, fast cavalry). Each
Dart flanks by default: it hunts Triangles and Catapults, whichever is closer, then Darts, then Circles, then Squares, curving around the
others and fighting them only when they almost touch it. A Dart ordered to charge (drawn with a
third spike at the back) attacks whatever is nearest. Catapult (6, takes up 2x2 tiles, very slow)
lobs boulders 11 tiles far that land where the target stood and hurt every enemy around that spot, but can't
shoot at anything within 6 tiles. It is placed by its bottom back tile, and that is all its code names: both
PCs work out the other three tiles and refuse an army where one is taken. Budget 24 in multiplayer (the match sets it, see Rules in
world.h; codes don't carry it). Stats live in the UnitDef table in world.c.

## Path to 3D

The sim already stores positions on a grid (x/FIX, y/FIX in tiles). A 3D view is a new
draw function: Camera3D + DrawCube/DrawSphere per unit at (x, height(terrain), y), tiles as
extruded cubes, UpdateCamera(&cam, CAMERA_FREE) to fly around. The core (world.c, sim.c, armycode.c,
lobby.c) stays untouched.

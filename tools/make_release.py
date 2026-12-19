#!/usr/bin/env python3
"""make_release.py - collect a release candidate into release/<name>/ and release/<name>.zip: the launcher plus what its
Install needs to build the game from the player's own .apks on another PC (the toolchain is downloaded by the Install,
tools/setup_toolchain.ps1). Nothing from the game is included. Development files (RenderDoc scripts, test batch files,
logs, backups) are left out; the launcher's Install builds with --release (no development tools in wzm.exe).

    python tools/make_release.py [name] [--url http://server/wzm/]        (default WZM-RC1)
    python tools/make_release.py --linux [name]                            (Linux release, default WZM-Linux-RC1, in release/linux/)

Also writes version.txt (build number = date and time) into the release and release/update.json for the update server:
copy <name>.zip and update.json into the server folder. --url presets the server in the release (update_url.txt).
"""
import os, re, shutil, subprocess, sys, zipfile, fnmatch, hashlib, json, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CLASSIC_REFS = ('mp_mgl_shipment_iw9', 'mp_mgl_luxury')   # CLASSIC MAPS published with a release (user: Shipment and Luxury only)
# [nktown] PC-only classic maps (2026-12-15): recipes in _side_work/oldver/recipes_pc/ (<ref>.entry.json + pack), kept apart
# from recipes/ because make_android.py publishes every map listed there and these maps need PC runtime code. Nuketown
# (mp_mgl_nuketown, tools: cloud /root/nkrc/nk_recipe.py) is ready; it ships only once its ref is listed here (user's word).
PC_MAP_REFS = ()
FILES = ['WZM Launcher.exe', 'build.py', 'known_entries.txt', 'README.md', 'CONTENT.md', 'WZM-Builder.sh', 'wzm-launcher.sh', 'README-linux.md']
TOOLS = ['builder.py', 'arm64rec.py', 'elfmodel.py', 'gen_lab_lua.py', 'setup_toolchain.ps1', 'cacerts.txt',
         'hooks.txt', 'code_patches.txt', 'hot_functions.txt', 'sl_access_sites.txt', 'make_release.py', 'content_setup.py', 'update.py', 'beta_client.py', 'wzm.profdata', 'slow_files.txt', 'launcher_linux.py', 'linux_check.py']
LAB = ['defaultLua.lua', 'wzmGraphics.lua', 'wzmSurvival.lua', 'wzmShop.lua']   # [survival] the last two: Survival mode
SKIP = ['*.bak*', '*.orig', '*~', '*.o', '__pycache__', '*.txt.bak*']
# [lxsplit] Windows and Linux are separate releases (user 2026-12-13: "seperate the linux and windows build"). The Windows
# zip carries no Linux files and no Linux notes; --linux makes the Linux one (name WZM-Linux-RCn, folder release/linux/ with
# its own update.json; tools/publish.py --linux publishes it as a pre-release and updates the Linux feed that
# tools/launcher_linux.py reads). Classic-map recipes stay with the Windows release; the Linux launcher reads them there.
WIN_ONLY = ('WZM Launcher.exe', 'tools/setup_toolchain.ps1', 'tools/launcher')
LINUX_ONLY = ('WZM-Builder.sh', 'wzm-launcher.sh', 'README-linux.md', 'tools/launcher_linux.py', 'tools/linux_check.py')
LINUX_BULLET = re.compile(r'^- (?:RC\d+\w*:? )?(?:(?:NEW|FIX|CHANGE): )?LINUX\b')
NOTES_LINUX_HEAD = """WZM PC port for Linux - release {name}

Install
1. Unpack this folder (a drive with ~10 GB free; the build needs ~20 GB while it runs).
2. Build tools: clang, llvm, lld and the SDL2 development files ("python3 tools/linux_check.py" prints the command for
   your distribution); the launcher needs python3-tk (python3-pillow optional, for the backdrop).
3. Start the launcher: bash wzm-launcher.sh. On INSTALL choose your Warzone Mobile 3.10 .apks and press Install: the
   game is built on this PC (20-60 min), then its content comes from the game's own servers (about 10 GB + a few GB).
   Without the launcher: bash WZM-Builder.sh your.apks, then output/WZM/start-wzm.sh.
4. Press Play. More (swap, Wayland / X11, MangoHud, sound) in README-linux.md.

Updates: the launcher looks for the next Linux release (WZM-Linux-RC...) at every start; the Windows releases are
separate. Game and mod changes are listed after the Linux ones; they are the same as in the Windows release of that day.
"""

def platform_notes(text, linux):
    """RELEASE-NOTES of one platform from the shared NOTES text: that platform's install part, then "This build" with the
    Linux bullets (Linux: first; Windows: left out) and the shared ones; the text after the bullets is Windows-only."""
    head, sep, rest = text.partition('\nThis build\n')
    if not sep: return text
    items, foot, cur = [], [], None   # items: [is_linux, lines]
    for l in rest.split('\n'):
        if foot: foot.append(l)
        elif l.startswith('- '): cur = [bool(LINUX_BULLET.match(l)), [l]]; items.append(cur)
        elif cur is not None and (l.startswith(' ') or l == ''): cur[1].append(l)
        elif cur is None and l == '': continue
        else: foot.append(l)
    for it in items:   # blank lines belong between bullets, not inside them
        while it[1] and it[1][-1] == '': it[1].pop()
    def lines(sel): return [x for it in items if sel(it) for x in it[1]]
    if not linux:
        head = '\n\n'.join(p for p in head.split('\n\n') if not p.startswith('Linux (new, test build)'))
        return head.rstrip('\n') + '\n\nThis build\n' + '\n'.join(lines(lambda it: not it[0])) + ('\n\n' + '\n'.join(foot) if foot else '\n')
    name = head.split('\n', 1)[0].split()[-1]
    return (NOTES_LINUX_HEAD.format(name=name) + '\nThis build\n' + '\n'.join(lines(lambda it: it[0])) + '\n\nGame and mod\n'
            + '\n'.join(lines(lambda it: not it[0])) + '\n')
NOTES = """WZM PC port - release candidate {name}

Install
1. Copy this folder to the PC (any drive with ~10 GB free).
2. Start "WZM Launcher.exe".
3. Drop your Warzone Mobile 3.10 .apks onto the launcher (or Browse), press Install. Install has three steps:
   1. the compiler (~1 GB, downloaded once),
   2. building the game (20-60 min, depending on the CPU),
   3. the game's content from its own servers: zones of every map plus the streamed texture and model detail
      (English + language-neutral, about 10 GB + a few GB; needs ~16 GB free). It continues where it stopped; if
      it cannot finish (no internet), Install still completes and the Install tab offers "Download game content".
4. Press Play. Once the content is complete the game runs offline with everything.

Linux (new, test build): the same folder builds a native Linux version. Install clang, llvm, lld and the SDL2
development files (tools/linux_check.py prints the command for your distribution), then run "bash wzm-launcher.sh"
(the launcher: Install, settings, Play; needs python3-tk) or "bash WZM-Builder.sh your.apks" (no launcher). The game
is output/WZM/wzm, started by the launcher or output/WZM/start-wzm.sh. More in README-linux.md.

This build
- FIX: THE GAME COULD CRASH RIGHT AT THE START ON A SLOW OR BUSY PC.
- NEW: ONLINE: PING. INTERNET GAMES shows the ping to every listed game (green / yellow / red), and in a match with
  players over the internet "PING .. MS" shows top right (your host's, or your players' when you host). Both sides need
  this update (PC or phone); games on older builds show "PING ...".
- FIX: LINUX: THE BUILD RAN THE PC OUT OF MEMORY AND WAS KILLED (16 GB PCs and less). One generated file (a single
  15.7 MB function) needed over 10 GB to optimise; on PCs with less than 24 GB RAM it is now compiled without
  optimisation (1.7 GB, about a minute). That function was already left unoptimised by the translator, so the game
  runs about the same.
- FIX: ONLINE: YOUR LOBBY NO LONGER FALLS APART AFTER A MATCH. The host keeps hosting after every match and after leaving
  one early: the game stays in the internet game list, ONLINE shows your lobby and START MATCH starts the next match on
  the same lobby. Players who joined no longer leave the lobby by themselves when a match ends: they wait on the match
  summary until the host goes back, then return with the host.
- NEW: LINUX: CLASSIC MAPS (Shipment, Luxury) IN THE LINUX LAUNCHER, like on Windows: the CLASSIC MAPS tab installs
  a map from its recipe (download, build on this PC with the game's own decoder, every file checked) and removes
  it again. Needs curl (or wget), which almost every distribution has.
- FIX: LINUX: OFFLINE, THE GAME COULD STAY ON ITS INSTALL / "CONNECTING" SCREEN FOREVER: it could not fetch the
  content it still needed from the game's servers (the Windows build downloads it once and keeps it). It now
  uses the system's curl (or wget) for that. Please do not start the game while the launcher downloads content.
- NEW: LINUX LAUNCHER IN THE NEW LOOK: THE SAME PAGES AS THE WINDOWS LAUNCHER (PLAY WITH PATCH NOTES, CARDS AND THE
  PLAY BUTTON; INSTALL; GRAPHICS / GAME / CONTROLS / ADVANCED BEHIND THE COG; THE "..." MENU) IN THE GAME'S FONT AND
  COLOURS. Keys can be set in the launcher now, updates are found on GitHub (the Linux launcher had no default
  address before), and the font and menu art come from your own .apks. Optional: python3-pillow for the backdrop.
- FIX: LINUX: the game stopped on "loading assets" right after the main menu appeared (a crash in the menu's error
  recovery took the main thread down). The Linux build now uses the same setjmp / longjmp as Windows; the first
  build after this update recompiles the files that need it by itself.
- CHANGE: PC SETTINGS (F10) HAS A NEW LOOK, LIKE THE LAUNCHER: BIGGER TEXT, FOUR TABS (DISPLAY, GRAPHICS,
  CONTROLS, ADVANCED) WITH SECTIONS, A SHORT EXPLANATION UNDER EVERY SETTING, A VALUE FIELD < VALUE > OR AN ON / OFF
  SWITCH PER ROW. THE LIST SCROLLS (MOUSE WHEEL, DRAG); WITH A CONTROLLER UP / DOWN MOVE ROW BY ROW, LEFT / RIGHT
  CHANGE THE VALUE, LB / RB SWITCH TABS. THE KEYS ARE PART OF CONTROLS NOW.
- CHANGE: ALL MENUS OF THE PORT (MAIN MENU, SELECT MAP / MODE, BOTS, MATCH RULES, LOADOUTS, GUNSMITH, OPERATORS,
  BARRACKS) USE THE SAME LOOK: YELLOW PAGE TITLES AND SECTION HEADINGS AND A YELLOW LINE UNDER THE TOP BAR.
- CHANGE: MATCH RULES AND BOT SETTINGS ARE LAID OUT LIKE PC SETTINGS: ONE LIST WITH SECTIONS, A SHORT EXPLANATION
  UNDER EVERY RULE AND A < VALUE > FIELD INSTEAD OF A ROW OF BUTTONS (GAME = THE MODE'S OWN VALUE).
- FIX: KEYBOARD + MOUSE: MOUSE AIM NOW TURNS THE VIEW ITSELF. Small movements used to be lost and fast flicks in quick
  succession fell behind, because the mouse was steering the controller stick. Now every mouse count goes straight into
  the view angle (no stick, dead zone, turn-speed cap or smoothing): 1.0 sensitivity = 0.1 degrees per count, 0.6x while
  aiming down sights. The game's controller look sensitivity is no longer raised while the mouse aims.
- NEW: KEYBOARD + MOUSE: BUTTON PROMPTS SHOW YOUR KEYS. While you play on keyboard + mouse, the HUD and hints show the
  key you bound ([Q], [E], [LMB], [SPACE] ...) instead of LB / RB / X. Picking up a controller switches them back.
  [input] kbm_prompts=0 keeps the controller buttons.
- FIX: BATTLE ROYALE / REBIRTH: USING A PLUNDER EXTRACTION SITE (THE "BLUE BOX" HELIPAD THAT CALLS IN A HELICOPTER)
  ENDED THE MATCH WITH DEV ERROR 1244: THE HELICOPTER IT CALLS IN DOES NOT EXIST IN THIS GAME VERSION. THE EXTRACTION
  SITES ARE NOW OFF IN BR, LIKE IN THE ONLINE GAME. CASH, BUY STATIONS AND BUYBACKS WORK AS BEFORE.
- NEW: LAUNCHER: "Repair game content" (the "..." menu, Linux: Install tab). For a game that closes at every start with
  DEV ERROR 6036 (seen after earlier crashes): it downloads and checks the content, then resets the game's own content
  list (kept in an old_tables folder) so the next start rebuilds it. The launcher offers it by itself when the last log
  ends with that error.
- FIX: INTEL GRAPHICS (e.g. UHD 730): the game closed with DEV ERROR 12157 right after pressing Play, before the main
  menu. The driver has no picture format the game asks for at start-up (A2R10G10B10_UINT); those images are now made
  in the equivalent format every GPU supports.
- FIX: ONLINE ON THE CLASSIC MAPS (SHIPMENT, LUXURY): a player who joined someone else's game was thrown out with
  DEV ERROR 16 when the match started (the converted maps keep two of the game's network name tables only in the
  host's file). Joined players now load into the match like the host.
- NEW: ONLINE: the host of a lobby can set MAX PLAYERS (2 to 12) and KICK players. While you host, ONLINE shows your lobby
  on the right: < > change the limit, KICK next to a player removes them. If more players are in the lobby than the
  limit allows, the last ones to join are removed (a few seconds after the limit was changed).
- INSTALL: with little free memory at the start (other programs open), the build compiled one file at a time for
  hours and closing programs afterwards did not help. It now uses memory as soon as it becomes free, and the log says
  when little memory is free and that closing other programs speeds it up.
- CHANGE: BATTLE ROYALE DROP: you land where you jump from the plane / helicopter, as in the normal game (before, you
  were put above a random spot). Your squad's bots land next to you, the other squads near the aircraft's flight line.
  If you stay on board until the end of the line and it ends over the sea, you skydive above the nearest part of the map.
- FIX: LEAVE GAME WORKS AGAIN IN EVERY MATCH. After the first match of a session (most often in Battle Royale), the
  pause menu's LEAVE GAME closed the popup and the match just went on. If the match is still running 4 seconds after
  LEAVE GAME, the game's own stop-and-leave is now used and you are back on the main menu a few seconds later.
- NEW: BOTS ACT MORE LIKE PEOPLE (multiplayer and Battle Royale). They sprint between fights, slide into a fight, jump
  and crouch while shooting, and strafe more. Their aim sometimes overshoots a target and settles back, and long
  bursts drift and climb, instead of locking on perfectly. ([game] humanbots=0 turns it off)
- CHANGE: BOTS SHOOT MORE AGGRESSIVELY: they spot and answer you faster, fire longer bursts with shorter pauses, shoot
  from further away and go after whoever killed them. Battle Royale ELITE bots keep their own, sharper settings.
  ([game] humanbots_aggr=0 turns only this part off)
- FIX: THE WARZONE INTRO PLAYS AGAIN. Instead of a black screen with your hands and a white flash before the drop: the
  intro video, your squad inside the aircraft, then the flyover. Verdansk uses the C130 plane, Rebirth the Mi-8
  helicopters. ([game] br_infil = auto / chopper / ac130_v0 / default)
- CHANGE: REALISTIC IS NOW ITS OWN BOT DIFFICULTY IN MULTIPLAYER. Pick it per side on the BOTS page (after
  VETERAN): those bots play at VETERAN with the human-like movement, aim and aggressive shooting above. The other
  difficulties are the game's plain bots again. Battle Royale bots keep the human-like layer at every difficulty.
- FIX: BATTLE ROYALE ARMOR: YOU LANDED WITH 2 OF 3 PLATES AND COULD ONLY INSERT PLATES UP TO 2, ALTHOUGH
  THE VEST SHOWS 3. The armor script reads the vest's plate count from a setting that only the online playlists
  set, with 3 in some places and 2 in others. It is now set to 3 offline, so you land with 3 plates and can fill all
  3 again. (wzm_settings.ini [game] br_vest_plates, default 3)
- NEW: CLASSIC MAPS. SHIPMENT AND LUXURY (HOTEL) FROM AN OLDER VERSION OF THE GAME, FOR MULTIPLAYER. Install them on
  the launcher's new "Classic maps" page (top bar): it downloads the map files from the game's own servers and builds
  them for this version on your PC (a few minutes each; about 35 MB of downloads for Shipment, 160 MB for Luxury).
  An installed map is in the Multiplayer map list from the next start of the game. Remove takes it out again.
- CHANGE: THE SUMMARY SCREEN AFTER A MULTIPLAYER MATCH IS SKIPPED. The game goes straight back to the main menu a
  moment after the match ends.
- LAUNCHER: the settings are one list instead of two columns, and on Windows 11 the window is see-through like other
  Windows 11 apps (Game > Launcher > Window backdrop: acrylic, mica or the picture as before).
- LESS STUTTER AFTER A MAP LOADS (Windows): the first ~40 seconds of a match (Battle Royale pre-match and plane,
  the first seconds of a multiplayer match) stuttered: frames of 40-60 ms about 100 times a minute. Each time a map
  loads, the game prepares about 3,500 letters of its fonts in advance, one per frame on the render thread, and on the
  PC that work is several times slower than on a phone. It is now skipped while a match is up; the few letters the
  match really shows are made the first time they appear. Rebirth, first minute: 94-108 slow frames -> 7-10. The GPU
  wait that protects the map load from a lighting glitch also no longer kicks in during play when textures stream in.
- ONLINE: a player who joined someone else's game played with the default operator, skins and loadouts. Joining
  switched the game to the online profile, which is never loaded without the game's servers, so the joined player's
  own selection was missing in the match and the host's game handed out the defaults. A joined player now stays on
  its own (offline) profile: your operator, skins, custom loadouts and weapon blueprints come with you into the host's
  match (multiplayer and Battle Royale, PC and Android, in both directions).
- INSTALL / BUILD: the compile step now watches how much memory each compile really uses (on Windows too, not only
  on Linux) and builds the largest generated files alone when memory is short. Before, one file that ran out of
  memory could make about ten unrelated files build with less optimisation (slower game code), and that was
  remembered for later builds; those files are optimised fully again. The final link also adapts to free memory.
- LINUX: a build that ran out of memory could stop without an error or close the terminal. It now sizes its
  compiles to the free memory; README-linux.md explains how to add swap on PCs with less than ~24 GB RAM.
- FIX: minimizing the window while the game loaded or during play stopped the game with an error (Windows could not
  make a picture buffer for a window of size 0x0). The game now waits until the window is shown again.
- ONLINE: pressing HOST could start hosting and stop it again right away (the same press also hit STOP HOSTING,
  which appears in the same place). A second press right after the first is now ignored.
- ONLINE > INTERNET GAMES: multiplayer games were also listed on the WARZONE side. Each side now lists only its own
  games.
- LINUX: a native Linux build of the game (SDL2 window, keyboard, mouse, controllers and sound; Vulkan as on Windows),
  a Linux launcher (wzm-launcher.sh) and installer script (WZM-Builder.sh). First test build: see README-linux.md.
- BATTLE ROYALE: a dead bot only left a loot bag you could not open. Its guns now fall to the ground next to it
  and can be picked up like any other weapon.
- FASTER CONTENT DOWNLOAD (Install step 3, "Download game content"): the downloads keep their connections open instead
  of a new one per file (most of the ~400,000 texture and model files are small), the zones come mostly as the CDN's
  ~130 MB content packs instead of 18,000 single pieces, 48 downloads at once by default (new in the launcher: Game >
  Download connections, 16 to 64), and a second run only checks new or changed files instead of all ~10 GB again.
  The toolchain step (Install step 1) downloads and unpacks faster too. Tip: the launcher's ... menu > "Faster loading
  (Defender exclusion)" also speeds up writing the many small files.
- ONLINE BATTLE ROYALE: players who joined could not pick up loot. The host's match start loads the Battle Royale loot
  tables (item definitions, loot zones); a joined player never ran it. Joined players now set the same tables from the
  host's map while they wait in the lobby.
- ONLINE BATTLE ROYALE HOST: a match started with players in your lobby skipped the Battle Royale bot setup: the bots
  had no ELITE difficulty, no starter / upgrade guns from the mod and no drop placement. Online starts now get the same
  bot setup as offline matches, and the match gets the number of bots you picked: the hosted lobby stayed at its
  16-player limit, so only about 14 bots fitted; it now grows to the picked bot count when the match starts.
- ONLINE > INTERNET GAMES: a Battle Royale lobby was listed with the multiplayer mode and the map's code name
  ("TEAM DEATHMATCH  MGL ESCAPE4  2/12" for Rebirth Island). The list now shows the map (REBIRTH ISLAND / VERDANSK),
  the Battle Royale mode (RESURGENCE / BATTLE ROYALE + squad size) and the number of players.
- ONLINE BATTLE ROYALE: players who joined a Resurgence match were thrown out while it loaded (DEV ERROR 6144).
  The game builds the match's network variables from the Battle Royale mode, and a joined player kept the mode of
  its own last match. Joined players now take the host's mode (RESURGENCE or CLASSIC) while they wait in the lobby.
- ONLINE BATTLE ROYALE HOST: hosting with Rebirth Island or Verdansk selected started a multiplayer map instead (and
  could crash while loading). START now starts the selected Battle Royale map with the joined players, and the
  button shows the real phase and map.
- YOUR SIDE: a match you start or host now keeps you on the side you picked (SPECGRU / KORTAC); before, the game could
  balance you onto the other team.
- NAME: the mod is now called the RECOMP MOD everywhere you see it (the Android launcher page, the in-game
  launcher, the settings, the Android patcher, SAVE LOG); on Android, an app patched with the new patcher is called
  WZM RECOMP on the home screen (was WZM3.10 Lab). Nothing else changes.
- LESS STUTTER: two hitches of the port's own work are gone. While textures streamed in (landing, turning, new areas)
  the custom menu picture's texture check read slow graphics memory for every texture, also in matches - 40-600 ms
  hitches; it now runs in the menus only. And the port's helper script was compiled again every 1.5 seconds on the
  game's main thread (85-117 ms each time, more with many saved loadouts); it is now compiled once.
- WARZONE OPERATORS: on the WARZONE side there is no SPECGRU / KORTAC choice any more. OPERATORS shows all 130
  operators in one row (WARZONE OPERATORS) and any of them can be equipped for every Warzone match; the main menu's
  YOUR SIDE card is gone there. Multiplayer keeps its own SpecGru and KorTac operators, untouched by the Warzone pick.
- LOADOUTS FOLLOW THE SIDE: on the WARZONE side only the Warzone (battle royale) loadouts can be edited, on the
  MULTIPLAYER side only the multiplayer ones. The WEAPONS page shows WARZONE LOADOUTS or MULTIPLAYER LOADOUTS (no
  more MULTIPLAYER / BATTLE ROYALE tabs, LT / RT), and the game's own GEAR UP page hides its mode switch.
- START SCREEN: WARZONE or MULTIPLAYER. Like the console game, every start opens a choice between the two (your
  last pick is marked LAST PLAYED). The PLAY page then shows only that side's maps and modes, and the top bar
  (WZM | WARZONE >) switches sides at any time. Lobby lists follow it too: Warzone lobbies (LAN and internet) only
  show up for players on the Warzone side, Multiplayer lobbies only on the Multiplayer side.
- BATTLE ROYALE RESURGENCE: the game's own Resurgence mode is now on by default (PLAY > BATTLE ROYALE > MODE), on
  Rebirth Island and Verdansk. After a death you wait out a timer and skydive back in while a squad mate is alive; a
  wiped squad is out. No gulag. MODE > CLASSIC brings back the gulag rules.
- BATTLE ROYALE SOLOS: a fourth squad size next to DUOS / TRIOS / QUADS - every player is a squad of one, in
  Resurgence and Classic, offline and when you host a LAN or internet game.
- BATTLE ROYALE: REBIRTH ISLAND now takes up to 64 bots (was 47). Verdansk stays at 31: above about 32 players the
  game's own script memory (a fixed engine limit) runs out when the match starts.
- BATTLE ROYALE DIFFICULTY: new ELITE level, the new default for Battle Royale (PLAY > BATTLE ROYALE > DIFFICULTY).
  ELITE bots aim tighter and react faster, turn quicker, fire longer bursts, see wider, hunt the nearest enemy more
  often and from further away, and get their better gun after 20-50 seconds instead of 1-2 minutes.
- FIX: BATTLE ROYALE bots that could not be killed. A downed bot could never be finished off by the other bots (the
  protection that keeps bots from finishing YOU off while you are down also covered downed bots), so it lay there
  for good with full health. The protection now covers human players only.
- BATTLE ROYALE GULAG: after a death you go to the game's gulag again and stay there - win and the game flies you back
  in (RC35 pulled you out of the gulag after 25 seconds).
- BATTLE ROYALE DROP: the plane drop is a skydive - you start high above a spot inside the safe zone and fall /
  parachute down. The bots land on the ground, squads together, spread over the map.
- BATTLE ROYALE BOTS: each squad lands together on the ground, spread over the whole map inside the safe zone
  (before RC34: on rooftops, split up, in a fixed grid). The bots follow the gas (a bot outside the next circle heads
  inside it), go after the nearest enemy now and then, and each gets one better gun 1-2 minutes after landing (bots
  can't pick up loot). [debug] br_director=0 in wzm_settings.ini switches this off (back to the old grid placement).
- MAP DETAIL: Rebirth Island and Verdansk buildings, roads and ground are fully detailed again near you. Up close they
  were drawn as crude, flat low-poly shapes: the port's extra engine workers used a thread slot the
  game needs for its map-detail (visibility) build, so the detailed areas of the map never replaced the coarse ones.
- TOUCH SCROLLING in the port's own menus (touchscreen, and mouse drag): drag a list with your finger and it follows,
  row by row - BLUEPRINTS, CUSTOMIZE camos and categories, attachments, the weapon / equipment / perk / killstreak
  pickers, the OPERATORS row (sideways) and skins, FINISHERS. A drag never counts as a tap any more: no operator,
  blueprint, camo or setting gets picked by accident while you scroll, and the main menu does not start a match.
  Taps work as before; the game's own lists (calling cards, emblems, ...) scroll by touch as they always did.
- RC32: EVERY WEAPON BLUEPRINT unlocked: all 1949 blueprints of the 138 weapons (MW2, MW3 and the Mobile ones), with their own
  look and parts. GUNSMITH has a third tab, BLUEPRINTS (tap it, or LB / RB): the weapon's blueprints with picture and
  name; tap one to see it, tap it again or press A to equip it - the weapon takes the blueprint's look and attachments,
  in the menus and in a match, and it is saved with your loadout. X goes back to the plain weapon (NO BLUEPRINT).
- RC32: OPERATORS page: it no longer closes by itself when you tap or scroll fast (a tap next to the buttons - e.g. on the >
  arrow that goes away at the end of the row - went to the PLAY tab). The mouse wheel now scrolls the operators, skins and
  finishing moves (it used to tap, and equip, the operator under the pointer), and the 3D operator loads once you stop on
  one. The MW3 operator listed as BLUEPRINT with a white card is now Potshot, with its picture. All 130 operators with
  game data are listed (63 SpecGru, 67 KorTac).
- RC32: MOUSE WHEEL in every menu: on the port's own pages (PC SETTINGS, MAP / MODE / BOTS / RULES, ONLINE, LOADOUTS and the
  weapon / equipment pickers, GUNSMITH with its BLUEPRINTS and CUSTOMIZE lists, OPERATORS, FINISHERS, BARRACKS) one notch
  moves one step through the list, like up / down on a controller, and never taps or equips anything; the game's own lists
  (calling cards, emblems, ...) scroll with it as before.
- RC31: START MATCH starts at once and then shows what the game is really doing: the button turns grey with CANCEL on it
  and a line with the step and the time since you pressed it (PREPARING LOBBY 0:01, CREATING MATCH 0:02, LOADING MAP:
  MEAT 0:04). Press it again (or B) to cancel until the map begins to load; then CANCEL is dimmed. In someone else's
  lobby START MATCH is grey and shows WAITING FOR HOST (it does nothing; the host starts the match).
- RC31: LOBBY: in someone else's lobby (home network or internet, PC or phone host) your main menu now shows the HOST'S match
  settings - map, mode, bots per side and difficulty, match rules - marked SET BY THE HOST, and they follow the host's
  changes within a second or two. The MAP / MODE / BOTS / RULES pages open read-only there. Your own settings come back
  when you leave the lobby.
- RC31: LOBBY: DISCONNECTED FROM LOBBY: when the host leaves or closes the lobby, or the connection is lost (also when the host
  quits during a match), you get a dialog with the reason and OK (click, tap, A or B) and are back on your own, instead
  of a game error. A host gets a short note when a player leaves. Leaving on purpose shows nothing.
- RC31: LOBBY: LEAVE LOBBY now really takes you out of the host's lobby (you are back in your own lobby, the host's player list
  drops you and its next match no longer pulls you in), and STOP HOSTING closes your lobby: the other players are told at
  once (DISCONNECTED FROM LOBBY - THE HOST LEFT THE LOBBY) and you can host again. ONLINE shows LEAVE LOBBY while you are in
  someone else's lobby.
- RC31: Fix: laptops with two graphics chips (built-in + NVIDIA or AMD) closed right at the start ("stack protector failure"
  at the end of wzm_log.txt). The game now gets one GPU only, the dedicated one, so it also runs on the faster chip. To
  pick another: [vulkan] gpu = the number from the [vk] GPU list in wzm_log.txt, or part of its name (e.g. nvidia), in
  output\\WZM\\wzm_settings.ini.
- RC30: EVERY CAMO and EVERY FINISHING MOVE unlocked: all camos of every weapon, with the WEAPON MASTERY camos (the weapon's
  own camos and COMPLETIONIST) that were missing for the MW3 weapons and the MW3 camo categories (Poison Frogs,
  Butterfly, Topographic, Retro and more: 37 categories instead of 17), and all finishing moves of every operator.
- RC30: GUNSMITH: a new header with two tabs, ATTACHMENTS and CUSTOMIZE (tap a tab, or LB / RB). CUSTOMIZE lists the
  weapon's camos by category (WEAPON MASTERY first); A / a tap equips the camo and the weapon shows it at once.
  X removes the camo, Y opens the game's page for stickers, charms and gun screens.
- RC30: OPERATORS > FINISHERS (new, Y or the FINISHERS button): the finishing moves of the operator, as a grid; A / tap
  equips one. Finishing moves and camos are saved like the rest of your loadouts.
- RC29: YOUR SIDE, SPECGRU or KORTAC (finished): switch it on the main menu (click / tap it, X on the controller or T on the
  keyboard). The main menu shows the operator you picked for that side, the lobby player list shows each player's side
  and the BOTS page shows on which side you add bots. Matches you host put you on your side.
- RC29: Less GPU memory on PCs with a small graphics card (under 8 GB of GPU memory in all): game textures are now kept
  compressed (BC7, a quarter of the memory). Fixes DEV ERROR 12158 after a match or two on 2 GB cards. Setting: [graphics] texture_compress in
  output\\WZM\\wzm_settings.ini (auto, 1 = always, 0 = never).
- RC29: Fix: bots set to 0 on both sides still spawned (one enemy bot after a restart or a match). The bot counts and
  difficulty per side are now saved, 0 included, also for home network / internet games you host.
- RC29: The MAP, MODE, BOTS, MATCH RULES, SETTINGS and ONLINE pages now cover the whole screen and hide the main menu.
- RC29: TEXTURE DOWNLOAD (new, launcher > Game and PC SETTINGS > DETAIL): Off skips the high-detail textures and models
  (several GB): the content download leaves them out (turning it off during a download stops that part within a few
  seconds) and the game no longer fetches missing ones while you play. Textures and models then show lower detail.
- RC29: Bug reports: output\\WZM\\wzm_log.txt now starts with [device] lines: the port's version, Windows version, PC model,
  CPU, RAM, GPU (with its memory and driver), screens, free disk space and power. Please send the whole log.
- RC28: INTERNET GAMES with phones: phones with the Android Recomp Mod (update 202612031905 or newer) can now list, host
  and join internet games too, so PCs and phones play together over the internet when both have it on. Players with it
  off still can't join a PC that has it on (and the other way round).
- RC28 fix: joining an internet game could fail at once with "THE HOST DID NOT ANSWER", and right after switching
  networks (WiFi to a phone hotspot) the first try sent the old addresses: both fixed.
- RC27: ONLINE > INTERNET GAMES (new, test): a server browser for games over the internet, no IP address or VPN
  needed. Turn it on there (the game restarts its network at the next start), then HOST lists your game and the others
  pick it from the list. Most of the time no port forwarding is needed; if a player gets "CANNOT REACH THE HOST", the
  host forwards UDP 26100 to its PC. While it is on, PCs on the same network find each other by themselves, but phones
  (Android Recomp Mod) can't join that PC yet: turn it off (same page) for crossplay with phones.
- RC27 (preview): the main menu shows YOUR SIDE, SPECGRU or KORTAC (switch with X on the controller or T on the
  keyboard); not finished yet.
- RC26: crossplay with phones: a PC can now join a game hosted on a phone with the Android Recomp Mod (build 202612021845
  or newer), and phones can join a PC's game. Joining no longer hangs at 0 fps right after the host answers, and the
  in-match loadout screen no longer fails on the joining side (it kept rebuilding itself, the player stayed spectating).
- RC26: the game's own menus no longer flash under the PC menus (main menu, LOADOUTS, Gunsmith, attachment list,
  in-match loadouts); they stay hidden from the first frame. The model loading spinners no longer show over the PC
  main menu.
- RC26: a BACK button on every page of the PC menus (mouse / touch); the tabs on top (PLAY, WEAPONS, OPERATORS,
  BARRACKS) stay visible on the WEAPONS, OPERATORS and BARRACKS pages.
- RC26: the launcher looks for updates at github.com/Warzone-Mobile-Recompiled/wzm-releases (the new address).
- RC26 fix: ONLINE > JOIN BY IP often failed ("Unable to connect to host") right after the host had started a new
  lobby: the join now waits for the host's fresh answer.
- RC26 fix: a "LOADING... Loading Assets..." popup could stay over the main menu for good (nothing reacted); it is now
  closed once the game's content is ready.
- RC26 fix: a first start without the downloaded game content could hang on the game's content screen: the game asks
  for each content file in several parts at once, and each part started its own full download of the same file. Now
  one download per file, the other requests wait for it. (Press "Download game content" before the first Play.)
- RC26 fix: if the first build was interrupted (PC off, window closed, disk full), every later build stopped with
  "script-string text accesses not translated". The broken intermediate file is now detected and made again.
- RC24 fix: ONLINE: START MATCH on the host did nothing once another player had joined (the host was taken for a
  guest waiting for the host). The host now starts the match for everyone in its lobby. First real test of a match
  with two machines: please send both logs (output\\WZM\\wzm_log.txt) if a player stays behind in the lobby.
- RC23 fix: with a lower render resolution (ROG Ally) the menu background picture showed through the operator in
  speckles and could vanish completely; the operator now stays clean in front of it at every render scale.
- RC22: the armory background picture now comes with the release and is on by default: the menus show it behind the
  3D operator. PC SETTINGS (F10) > DISPLAY > MAIN MENU BACKGROUND = 3D SCENE brings back the game's room. A picture of
  your own in output\\WZM\\ui\\menu_bg.rgba is used instead of the shipped one.
- RC21: LOADOUTS: every slot now opens our own picker. Weapons: one list on the left (LB / RB or the arrows switch the
  weapon class) and the focused weapon as a 3D model on the right. Tactical, lethal, field upgrade, killstreaks and
  perks: a grid. Perks can be picked freely for each of the 4 slots (base, base, bonus, ultimate) and work in matches.
- RC21: OPERATORS: one row of operators at the bottom that scrolls left / right, the operator in 3D in the middle, the
  operator's name above the row on the left and the skins on the right. LT / RT switch SpecGru / KorTac.
- RC21: main menu: tabs centred in the top bar, your name on the right, SETTINGS and PC SETTINGS at the bottom left.
  LB / RB switch the main tabs (PLAY / WEAPONS / OPERATORS / BARRACKS) on every page; LT / RT switch the sub-tabs
  (MULTIPLAYER / BATTLE ROYALE, SPECGRU / KORTAC).
- RC21: PC SETTINGS in the same black / yellow style as the menus.
- RC21: in-match loadout select: one row of loadout cards at the bottom (with the main weapon's picture) that scrolls
  left / right; the game's preview of the focused loadout stays in the middle. LB / RB = DEFAULT / CUSTOM, A equips.
- RC21: PC SETTINGS > DISPLAY > MAIN MENU BACKGROUND = PICTURE: a picture of your own behind the 3D operator on every
  menu screen, at the picture's own brightness (drawn by the renderer: the operator stays in front). The picture is
  output\\WZM\\ui\\menu_bg.rgba ("WZMBGRA1" + width + height as 32-bit numbers + RGBA pixels); without that file the
  menus keep the game's 3D room.
- RC20: PC-style OPERATORS page (main menu > OPERATORS): SpecGru / KorTac tabs (LB / RB), a grid of every operator with
  its portrait, the selected operator's skins on the right; A equips the operator, then its skin. Saved across restarts.
- RC20: PC-style LOADOUTS page (main menu > WEAPONS): MULTIPLAYER / BATTLE ROYALE tabs, your 10 custom loadouts on the
  left with weapon pictures, the chosen loadout's primary / secondary (with GUNSMITH), tactical, lethal, field upgrade,
  perks and killstreaks on the right; every slot opens the game's own picker. GEAR UP still opens the mobile Gear Up.
- RC20: in-match loadout picker: DEFAULT / CUSTOM tabs and a list at the top; the game's loadout preview follows the
  focused loadout, A equips it.
- RC20: Gunsmith: attachment icons on the slots and in the attachment list; scrolling through the list now shows the
  attachment on the gun and its stat changes in the STATS chart. The slots update right after REMOVE ALL.
- RC20: tactical, lethal, field upgrade, calling card and emblem pickers are no longer empty offline (everything was
  locked); equipping a calling card or emblem no longer crashes to the main menu, and both are saved.
- RC20: BARRACKS (main menu tab): your player card (calling card, emblem, name, level) with CALLING CARD / EMBLEM, and
  a combat record (matches, wins, losses, kills, deaths, K/D, assists, score, score per minute, best match, time
  played) counted from your offline and LAN matches ([stats] in wzm_settings.ini).
- RC20: ONLINE (bottom left, replaces LAN PLAY): HOST, or JOIN BY IP with an on-screen keypad (controller and mouse).
  The host sees its home-network IP; START MATCH starts the match for the whole lobby. Joining by IP also works
  across networks / the internet in principle (the host forwards UDP 3074 and 26016-26025, or everyone uses a VPN
  such as Tailscale), but internet play is still untested.
- RC19: maps in full detail: the port now loads the phones' "base" map content instead of the low-end one, so
  buildings and terrain on Rebirth Island, Verdansk and the multiplayer maps are no longer crude low-poly shapes.
  Settings > EXPERIMENTAL > MAP DETAIL = LOW brings back the old content. Verdansk starts with it too (no restart).
- RC19: 3D textures (colour / lighting tables) are now uploaded in full; before, only their first slice was, which
  turned everything in shade blue / purple (Verdansk) and changed the colours slightly on every map.
- RC19: the main menu starts on the map chosen last time.
- RC18: gear is saved: Gunsmith attachments, loadouts, operators, skins, executions and taunts survive a restart
  (wzm_equipment.json in the game folder, next to wzm_settings.ini; the previous copy is kept as .bak).
- RC18: Battle Royale no longer freezes while loading (Rebirth / Verdansk stopped on the intro: the weapon table was
  capped at 255 offline, now the game's BR size of 511) and no longer freezes when you leave a BR match.
- RC18: BR bots: every bot squad drops from the air over its own part of the map (as on Android), each bot gets a
  random gun 15 s after landing instead of only fists, and bots no longer shoot players who are already downed.
- RC18: BR keeps the mobile BR HUD (the console HUD does not exist for BR in this build).
- RC17: PC-style Gunsmith (Gear Up > the wrench next to a weapon): the attachment slots as a list on the left, each
  with the fitted attachment; A on a slot opens a scrolling list of all attachments for it (EQUIPPED / LOCKED shown),
  A fits one. X removes all, Y shows the stats, RB opens APPEARANCE (camos, stickers), B goes back. Works with the
  controller (no pointer) and the mouse; the 3D weapon and the stats panel are the game's own. MAIN MENU STYLE =
  MOBILE brings back the touch Gunsmith. The top-right icon bar (CP, social, inbox, settings) is gone there.
- RC17: the controller focus frame is now yellow (the START MATCH colour) on every screen.
- RC16: the console (MW2-style) in-match HUD is back: minimap, compass, score and timer, kill feed, perks, weapon and
  ammo with the lethal / tactical prompts, instead of the touch buttons. PC SETTINGS (F10) > DISPLAY > IN-MATCH HUD
  switches between CONSOLE (MW2) and MOBILE (TOUCH) ([game] hud_style; default console).
- RC16: MATCH RULES page (main menu > RULES under BOTS) for Multiplayer modes: time limit, score limit, rounds to win,
  lives, max health, respawn delay, friendly fire, hardcore, headshots only, killstreaks, perks, killcam, radar always
  on. GAME keeps the mode's own value; saved in wzm_settings.ini [rules].
- RC15: controller in the game's own menus (new): Settings, Controls, Audio, Gear Up, the weapon picker and the other
  game screens now work with the controller without the pointer. A focus frame moves between the buttons
  (d-pad / left stick); lists and carousels scroll to the focused item. A presses (on option rows it flips the switch
  or opens the dropdown; an open dropdown keeps the focus until you pick an option or press B), left / right moves a
  slider, LB / RB switch tabs, B goes back. The old pointer: ADVANCED GRAPHICS (F10) > MOUSE > CONTROLLER IN GAME
  MENUS > POINTER ([input] pad_pointer=1). In a match (pause, loadout, map) the controller works as before (hold View
  for the pointer).
- RC15: more multiplayer modes in SELECT MODE (13 in all): Team Deathmatch, Domination, Hardpoint, Kill Confirmed,
  Free-for-All, Search & Destroy, Gun Game, Infected, Gunfight, Capture the Flag, Grind, Headquarters and Control.
  SELECT MODE shows them as three columns of cards.
- RC15 fix: after leaving a match (or any engine error) the main menu, LAN PLAY and PC SETTINGS could stop reacting
  until a restart. They recover now.
- RC15 LAN: START MATCH with players who joined your lobby no longer drops them (the start used to create a new lobby);
  a match with two PCs is still being tested.
- Faster loading: Windows checks every game file for viruses the first time it is opened (36 ms per file on the test PC,
  55-75 ms on a ROG Ally), and the start opens about 16,000 of them. The game now remembers which files its start
  opened (boot_prefetch.txt) and, from the next start on, opens them ahead of time on 16 threads in the background
  ([perf] prefetch_threads, 0 = off). New in the launcher's "..." menu: "Faster loading (Defender exclusion)" adds the
  game folder as a Windows Defender exclusion (asks for administrator rights), which removes those checks completely.
- Fix: matches did not start when wzm_settings.ini had device_spec=1 or 2 (the game waited forever for content of the
  "base" / "high" tier that this content does not have). Those values are now ignored; DEVICE TIER offers GAME and LOW.
- Verdansk lobbies are capped at 32 players for now: with 80 players the match start crashed (DEV ERROR 5225), with 100
  "Memory Error 12200". Rebirth Island stays at 48.
- PC-style main menu (new): a tab bar on top (PLAY, WEAPONS, OPERATORS, LAN PLAY, your player name, SETTINGS), the play
  list on the left (MAP with the map's picture, MODE, BOTS, LAN PLAY, GEAR UP) and a big START MATCH at the bottom left.
  SELECT MAP shows every map as a picture card (Multiplayer and Battle Royale tabs), SELECT MODE has a card per mode,
  BOT SETTINGS sets the bots per team (your team 0-5, enemy team 0-6) and the difficulty per team (Battle Royale: the
  number of bots and their difficulty).
  All buttons open the game's own screens. The old mobile layout: ADVANCED GRAPHICS (F10) > DISPLAY > MAIN MENU STYLE
  > MOBILE ([game] menu_style=mobile), after a restart.
- LAN PLAY (new, test): play with other PCs on your home network. Main menu > LAN PLAY (left, or the LAN PLAY tab; also
  in SELECT MODE next to BATTLE ROYALE and MULTIPLAYER).
  Host: pick map, mode and bots, press HOST LAN LOBBY, wait for the others, then START MATCH. Join: press SEARCH,
  then JOIN next to the host's game. Both PCs need this version (RC14 or later). Joining works; starting a match with
  two players is still being tested.
  RC14: fixed the crash of the joining PC while it loaded the host's lobby (the game's lobby reader read 3 bits more
  than the host sends, so every later field was misread); after joining, no more endless "Signing into online
  platform" screen and no more flickering main menu.
- Lobby list (new): the main menu shows the players in your lobby on the right (host marked, your own name marked).
- Controller in our menus: on the main menu, the MAP / MODE / BOTS pages, LAN PLAY and PC SETTINGS the controller
  moves a focus frame instead of the pointer: d-pad / left stick move, A select, B back, LB / RB tabs, Start = START
  MATCH, Y = PC SETTINGS. Since RC15 the game's own screens work the same way (see above).
  RC13: joining no longer fails with "This content is only available in the full game" (the host refused every joiner
  because of a trial/full-game check; this build has no trial version, so the check is off: WZM_KEEP_FULLGAME_CHECK=1
  restores it). Fixed a crash of the joining PC while it loaded the host's lobby (a broken link in the party's member
  list is repaired first; WZM_PARTY_MAP_FIX=0 turns that off).
  RC12: HOST LAN LOBBY now starts the game's lobby server, so other PCs find the lobby and START MATCH works; the game
  now sees this PC's real network addresses (before, it advertised a wrong address and nobody could connect to it). Offline mode now lets the game reach home-network addresses (192.168.x.x, 10.x.x.x,
  172.16-31.x.x) for this; WZM_LAN=0 turns that off. Windows Firewall may ask once to allow wzm.exe on private networks:
  allow it, or other PCs cannot find your game.
- Fix: "DEV ERROR 11883" (a lobby animation missing from the mobile data) no longer stops the LAN lobby.
- Faster: the recompiled game code got two CPU optimisations (flags are only saved where a function uses them, and
  about 100,000 calls to tiny helper functions are now copied straight into their callers) plus a fresh profile-guided
  optimisation pass on top. Main menu on the test PC: about 423 -> 472 fps (+12 %); matches gain too.
- 6 engine job workers instead of 2: the engine's job system now runs on six worker threads (four extra workers on
  thread slots the port never uses). Verdansk on the test PC: about 107 -> 159 fps (+48 %) with 4 workers; 6 workers
  match 4 there (the main thread is the limit then). Light scenes (menus) lose a little (4: ~6 %, 6: ~13 %).
  [perf] engine_workers = 2..6 in wzm_settings.ini (default 6; PCs with fewer threads keep fewer: threads - 2).
- Faster recompiled code again: more small functions copied into their callers, fewer register write-backs, cross-file
  optimisation (ThinLTO), small functions with calls copied into callers, faster thread-local lookups and a fresh
  profile-guided pass. Main menu on the test PC: about 424 -> 479 fps.
- Fix for "Memory Error: 12202" (a crash seen while Verdansk loaded): the extra job workers now use temp memory of
  their own instead of sharing the engine's small temp stack.
- Less overhead in the port's own code: idle job workers check for new work for a moment before they sleep (fewer
  wake-up system calls), a faster script-string pool and a cache for indirect calls.
- Player name: set your in-game name in the launcher (Game > Player name, up to 24 characters). It replaces
  "androidUser(...)" in matches and squad lists from the next start; empty = the game's default.
- Mouse aim 1:1 (new default): in a match the mouse turns the view like a PC shooter - 1.0 sensitivity = 0.1 degrees
  per mouse count, no acceleration, no dead zone, the same turn for the same hand movement every time. (The game has no
  mouse look of its own: since 2026-12-13 the port adds the mouse movement to the game's view angles directly; before
  that it steered the controller look.) Aiming
  down sights: 0.6x ([input] mouse_ads_scale). The old way is still there: launcher Controls > Mouse aim > Stick emulation,
  or in game ADVANCED GRAPHICS > MOUSE.
- New launcher look (Windows 11 / Fluent style): your background picture fills the window, the title sits in the
  caption, text tabs with a blue underline, a plain settings cog at the top right and the version faintly in the
  corner. The home page is one frosted card with the game's name, its status, a Play button and a "..." menu (updates,
  game content, game folder, log, settings file, background picture, rebuild), with these notes on the right. The window
  can be maximised now. Controller: X opens the "..." menu, B closes it.
- Graphics settings are now the engine's own: anti-aliasing (SMAA 1x / T2x / Filmic), SMAA quality, the engine
  upscaler / sharpener (CAS, FSR 1, FSR 2) and its quality, ambient occlusion (GTAO / MDAO) and its quality, water
  reflections and a colour-blind filter (protanope / deuteranope / tritanope), next to render preset, detail level,
  textures, shadows and cascades. "Game setting" leaves a setting to the game. The game's own Graphics page values
  (FPS target, resolution level, ...) are gone from the menus: the port's frame-rate cap and render resolution replace
  them. In game: ADVANCED GRAPHICS has DISPLAY / IMAGE / DETAIL tabs instead of GAME / ENGINE.
- Settings tidied up: four tabs instead of seven - Graphics (display + quality + detail), Game (general + performance
  overlay), Controls and Advanced (PC port fixes + experimental). Every option is one row with a short explanation, in
  two columns with section headings; pages scroll. Install is its own page next to "Warzone Mobile".
- Handhelds and laptops with built-in graphics (ROG Ally and similar): the game no longer stops at start with
  "DEV ERROR 12160". The game asks for a block of graphics memory that only fits on phones; it now goes to system memory.
- Game content check: Install step 3 (and "Download / Update game content") now checks every downloaded content file
  against its checksum and downloads broken ones again. A damaged file made the game stop with "DEV ERROR 6036".
- Faster first build on slower PCs: five huge generated files are no longer tried with full optimisation first
  (that took up to an hour, the build seemed stuck at 1057 / 1059).
- Device tier: "Game setting", "Low" and "Medium" (High is left out).
- Keyboard + mouse fixed: together with a connected controller (the Ally's built-in one, a Switch Pro, an Xbox pad) keys and
  mouse were ignored in a match, and mouse movement made the HUD flip between the touch and the controller layout. Keyboard,
  mouse and controller now act as one controller: the HUD stays the controller HUD and every input counts.
- Launcher with a controller (or the arrow keys): d-pad / left stick move the highlight, A select, B back, LB / RB switch
  settings tabs, Start play, right stick or triggers scroll, Y check for updates. Left / right change the highlighted setting.
- Release build: no development tools in wzm.exe (no Lua console, flag files, RenderDoc, test controller).
- Graphics options: the launcher's Graphics and Advanced tabs; the same options in game under
  Settings > Graphics > ADVANCED GRAPHICS (PC), or F10.
- Controller: Xbox-style controllers (XInput; the ROG Ally's built-in controls should work in its gamepad mode - not tested yet).
  Menus: left stick moves a pointer, A taps, B goes back, right stick scrolls. Match: the game's own controller layout.
  Hold View for 0.6 s in a match for the pointer in in-match menus.
- Keyboard + mouse: menus = click / tap as before. In a match they act as a controller: WASD move, mouse aims, left / right
  button fire / aim, Space jump, C or Ctrl crouch, Shift sprint, R reload, E / 1 / 2 / wheel switch weapon, Q tactical,
  G lethal, V / F melee, Esc menu, Tab / M map. Hold Alt to free the mouse; in-match menus free it by themselves.
  Every key can be changed: launcher Controls tab, or in game ADVANCED GRAPHICS > KEYS (mouse options under MOUSE).
- Switch Pro Controller (USB or Bluetooth) works like the Xbox pad. Buttons as printed (A = A); [input] switch_layout=position
  for Xbox positions.
- Settings > Graphics in the game opens ADVANCED GRAPHICS (PC) directly. New there: FIELD OF VIEW (GAME tab).
- Fix: "Memory Error 12187" crash in matches once all content is downloaded ([game] memory_mb, default 12000).
- Faster game code: built with a profile of real matches (tools\wzm.profdata, PGO), about +10-20 % fps on the dev PC.
  The first build takes a bit longer because of it.
- Sound: the game's audio through Windows (default output device). [audio] latency_ms (30; raise it if it crackles),
  volume (0-100), enabled.

Updates: the launcher checks GitHub (github.com/Warzone-Mobile-Recompiled/wzm-releases, newest release) at every start. When a newer
release candidate is there the home card shows "<version> is available" (also in the "..." menu) and the Install tab an Update button. Update
downloads it, checks it, replaces the port's files and rebuilds the game from your .apks (settings, content and the
toolchain stay). Another server: one line with its address in update_url.txt next to the launcher.

Other languages: [launcher] content_langs=eng,deu,... in output\\WZM\\wzm_settings.ini, then "Download game content".
Without internet you can also copy output\\WZM\\fs and output\\WZM\\cdn_cache from a PC where it already runs.
"""

# Dev-only work is marked in the sources (#if blocks, tagged lines; see tools/release_strip.py) and removed from the
# package; then the embedded Lua headers are made again from the stripped Lua and the package is searched for anything
# left (the patterns are kept in tools/release_strip.py, which is not shipped).
def strip_package(out):
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    import release_strip
    release_strip.strip_tree(out, log=print)
    r = subprocess.run([sys.executable, os.path.join(out, 'tools', 'gen_lab_lua.py')], capture_output=True, text=True)
    print('  ' + r.stdout.strip().replace('\n', '\n  '))
    if r.returncode: sys.exit('gen_lab_lua.py failed in the package:\n' + r.stderr)
    hits = release_strip.scan_tree(out)
    if hits:
        for h in hits[:100]: print('  LEFT IN THE PACKAGE: ' + h)
        sys.exit('%d dev-only trace(s) left in %s: nothing zipped' % (len(hits), out))
    print('  trace scan of the package: none')

def skip(name): return any(fnmatch.fnmatch(name, p) for p in SKIP)

def git_branch():   # CLAUDE.md (Git): fixes on main (stable releases), everything else on beta (beta channel only)
    try: return subprocess.run(['git', '-C', ROOT, 'rev-parse', '--abbrev-ref', 'HEAD'], capture_output=True, text=True).stdout.strip() or '?'
    except OSError: return '?'

def copytree(src, dst, extra_skip=()):
    os.makedirs(dst, exist_ok=True)
    for n in sorted(os.listdir(src)):
        if skip(n) or any(fnmatch.fnmatch(n, p) for p in extra_skip): continue
        s, d = os.path.join(src, n), os.path.join(dst, n)
        if os.path.isdir(s): copytree(s, d)
        else: shutil.copy2(s, d)

def main():
    args = sys.argv[1:]; url = ''
    if '--url' in args: i = args.index('--url'); url = args[i + 1] if i + 1 < len(args) else ''; del args[i:i + 2]
    linux = '--linux' in args
    if linux: args.remove('--linux')
    relroot = os.path.join(ROOT, 'release', 'linux') if linux else os.path.join(ROOT, 'release')   # [lxsplit] own update.json
    os.makedirs(relroot, exist_ok=True)
    outdir = relroot; nozip = False
    left_out = LINUX_ONLY if not linux else WIN_ONLY
    if '--out' in args: i = args.index('--out'); outdir = args[i + 1]; del args[i:i + 2]   # test: package somewhere else
    if '--no-zip' in args: args.remove('--no-zip'); nozip = True                         # test: folder only, no update.json
    name = args[0] if args else ('WZM-Linux-RC1' if linux else 'WZM-RC1')
    build = int(time.strftime('%Y%m%d%H%M'))
    out = os.path.join(outdir, name)
    br = git_branch()
    if br != 'main': print('WARNING: this tree is on branch %s, not main. Stable releases (publish.py) come from main only;'
                           ' a build from beta goes to the beta channel (tools/publish_beta.py).' % br)
    if os.path.exists(out): sys.exit('%s exists already: choose another name' % out)
    m = re.search(r'(?i).{0,40}\bbeta\b.{0,40}', platform_notes(NOTES.format(name=name), linux))   # Luka 2026-12-16: the beta is hidden
    if m: sys.exit('RELEASE-NOTES mention the beta ("%s"): the patch notes must not say that a beta exists' % m.group(0).strip())
    os.makedirs(out)
    missing = []
    for f in FILES:
        if f in left_out: continue
        p = os.path.join(ROOT, f)
        if os.path.exists(p): shutil.copy2(p, os.path.join(out, f))
        else: missing.append(f)
    os.makedirs(os.path.join(out, 'tools'))
    for f in TOOLS:
        if 'tools/' + f in left_out: continue
        p = os.path.join(ROOT, 'tools', f)
        if os.path.exists(p): shutil.copy2(p, os.path.join(out, 'tools', f))
        else: missing.append('tools/' + f)
    if 'tools/launcher' not in left_out:
        copytree(os.path.join(ROOT, 'tools', 'launcher'), os.path.join(out, 'tools', 'launcher'), ('*.txt',))   # *.txt: old versions of the launcher source
    copytree(os.path.join(ROOT, 'runtime'), os.path.join(out, 'runtime'))
    os.makedirs(os.path.join(out, 'recomp_lab'))
    for f in LAB: shutil.copy2(os.path.join(ROOT, 'recomp_lab', f), os.path.join(out, 'recomp_lab', f))
    # [survival] not released yet (RC26): SELECT MODE without SURVIVAL, as on Android (make_android.py). The mode's code
    # stays in the files but cannot be started.
    p = os.path.join(out, 'recomp_lab', 'defaultLua.lua'); t = open(p, encoding='utf-8').read().split('\n')
    keep = [l for l in t if not (l.lstrip().startswith("{ref='survival'") and '[survival]' in l)]
    if len(keep) != len(t): print('  SURVIVAL mode left out of SELECT MODE')
    open(p, 'w', encoding='utf-8', newline='').write('\n'.join(keep))
    strip_package(out)
    with open(os.path.join(out, 'RELEASE-NOTES.txt'), 'w', newline='\r\n') as fh: fh.write(platform_notes(NOTES.format(name=name), linux))
    with open(os.path.join(out, 'version.txt'), 'w') as fh: fh.write('%d %s\n' % (build, name))
    if url:
        with open(os.path.join(out, 'update_url.txt'), 'w') as fh: fh.write(url + '\n')
    if nozip: print('%s: package folder only (--no-zip)' % out); return
    # CLASSIC MAPS (since WZM-RC46): the recipes go next to update.json on the release server (not into the zip); the
    # launcher's Classic maps page reads oldmaps.json there and downloads the packs. Only the maps in CLASSIC_REFS ship.
    cm_src = os.path.join(ROOT, '_side_work', 'oldver', 'recipes'); cm_out = os.path.join(outdir, name + '-classicmaps')
    if not linux and os.path.exists(os.path.join(cm_src, 'oldmaps.json')):
        idx = json.load(open(os.path.join(cm_src, 'oldmaps.json')))
        idx['maps'] = [m for m in idx['maps'] if m['ref'] in CLASSIC_REFS]
        pc_src = os.path.join(ROOT, '_side_work', 'oldver', 'recipes_pc')   # [nktown] PC-only maps, same release folder
        for ref in PC_MAP_REFS:
            e = json.load(open(os.path.join(pc_src, ref + '.entry.json'))); e['_src'] = pc_src; idx['maps'].append(e)
        if os.path.exists(cm_out): shutil.rmtree(cm_out)
        os.makedirs(cm_out)
        for m in idx['maps']:
            shutil.copy2(os.path.join(m.pop('_src', cm_src), m['pack']), os.path.join(cm_out, m['pack']))
            if hashlib.sha1(open(os.path.join(cm_out, m['pack']), 'rb').read()).hexdigest() != m['packSha1']: print('MISSING: classic map pack %s does not match its sha1' % m['pack']); sys.exit(1)
        with open(os.path.join(cm_out, 'oldmaps.json'), 'w') as fh: json.dump(idx, fh)
        print('  CLASSIC MAPS recipes for the release server: %s (%s)' % (', '.join(m['ref'] for m in idx['maps']), cm_out))
    z = os.path.join(outdir, name + '.zip'); n = 0
    with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as zf:
        for r, _, fs in os.walk(out):
            for f in fs:
                p = os.path.join(r, f); arc = os.path.join(name, os.path.relpath(p, out))
                zi = zipfile.ZipInfo.from_file(p, arc); zi.compress_type = zipfile.ZIP_DEFLATED
                if f.endswith('.sh') or f in ('launcher_linux.py', 'linux_check.py', 'build.py'):
                    zi.external_attr = (0o100755 & 0xFFFF) << 16   # Linux: the scripts unpack executable
                with open(p, 'rb') as fh: zf.writestr(zi, fh.read())
                n += 1
    print('%s: %d files, %s (%.1f MB)' % (out, n, z, os.path.getsize(z) / 1e6))
    d = open(z, 'rb').read()
    man = {'build': build, 'version': name, 'zip': name + '.zip', 'size': len(d), 'sha256': hashlib.sha256(d).hexdigest()}
    with open(os.path.join(relroot, 'update.json'), 'w') as fh: json.dump(man, fh, indent=1)
    print('update server: copy %s and release\\update.json into the server folder (build %d)' % (name + '.zip', build))
    if missing: print('MISSING:', ', '.join(missing)); sys.exit(1)

if __name__ == '__main__':
    main()

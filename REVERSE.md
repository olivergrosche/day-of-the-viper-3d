# Day of the Viper (DOS, Accolade 1989/90) — Reverse Engineering Notes

Ziel: Decomp + nativer Port (C/SDL2, `port/`) als 3D-Shooter mit Gamepad. Siehe CLAUDE.md.

## Binary Identification

| Field | Value |
|-------|-------|
| File | `bin/viper_orig.exe` (unpacked from `orig/game/dayviper/ENEMY.PE` with `tools/decompress.py`) |
| Format | DOS MZ, originally Microsoft EXEPACK (`RB`, "Packed file is corrupt") |
| Platform | MS-DOS, EGA 320x200x16 (INT 10h mode 0Dh per SETUP.SDW), AdLib/CMS/MT-32 music |
| CPU | 8086 real mode (no 186 opcodes seen so far) |
| Compiler | Microsoft C 5.x ("MS Run-Time Library - Copyright (c) 1988"), medium/large model; graphics/loader routines hand-written asm |
| Image size | 136352 B load image (0x214A0), header 0x2630 (2436 relocations) |
| Entry point | `1515:0018` (linear 0x15168), MSC startup (`mov ah,30h; int 21h`) |
| main | `0299:0008` (linear 0x02998), called from startup with argc/argv/envp |
| DGROUP | segment 0x18D4 (linear 0x18D40), initialised data to DS:0x8758, BSS to DS:0xEB30, stack top DS:0xEB2E |

### Packed vs. cracked
- `ENEMY.PE` (eXoDOS) = EXEPACKed exe. It already contains a cracker message at DS:0x7CD7
  ("PLEASE STANDBY NO MORE COPYRIGHT! FROM -PE- (YEAH!)"), so it is itself a cracked release.
- `VIPER.EXE` (eXoDOS) = the same image unpacked, plus 3 more bytes changed:
  img 0x12FBF `7F`->`7D` (jg->jge) and img 0x12FC8 `FF FF`->`00 00`; minalloc 6BE->6BD.
  Probably the code-wheel check ("DIAGNOSTIC SLIDE RULER", DS:0x0042..0x025C). Investigate later.

## Memory Map

| Address Range | Purpose |
|---------------|---------|
| linear 0x00000-0x18D3F | code (64 code segments, see `tools/codemap.py`) |
| linear 0x18D40-0x214A0 | DGROUP initialised data (strings, tables) |
| DS:0x8758-0xEB30 | BSS (zeroed by startup) + stack |
| far heap | pictures loaded via DOS alloc (INT 21h AH=48h) |
| A000:0000 | EGA video memory (mode 0Dh, planar) |

## Data-Range Map

| Start | End | Size | Classification | Notes |
|-------|-----|------|----------------|-------|
| 0x00000 | 0x18D40 | 101696 | code | 77.6% reached by codemap (466 funcs); gaps = asm tables / unreached |
| 0x18D40 | 0x214A0 | 34656 | data (DGROUP) | strings DS:0x0008-0x8700, see bin/strings_ds.txt |

## Key Findings

### Architecture
- Startup (MSC crt0) at 0x15168 -> main 0x02998.
- 0x02A3A: game init: loads PICS\MAINSCRN.SDW, OBJS.SDW, ROOMS.SDW, HALL1.SDW, HALL2.SDW with the
  picture loader `load_sdw` 0x11A18 (args: name, width=320, flag=1). Draws panel buttons etc.
- 0x002A6 references "MAZES\MAZE" (maze loader?), 0x00C96 references "GUARDS\GUARD".

### Data files (orig/game/dayviper)
| File(s) | Content |
|---------|---------|
| MAZES\MAZE0..24.SDW | floor templates, 39x21 cells, big-endian u16 (Amiga byte order). 1=wall 2=floor 3/4=room door/room (pairs). Building = n/5, floor = n%5 (to verify) |
| MAZES\MAZE0.SAV, SAVEGAME.SAV | save state written by the DOS game, little-endian |
| MSGS\MSG0..24 | communicator texts per floor: records [u16 len][text] |
| PICS\*.SDW | 320x200 pictures, RLE (format below) |
| GUARDS\GUARD0..32.SDW | 33 enemy sprite sheets (VERIFIED): u16le npairs, u16le width (=120), npairs x [colour,count], rows bottom-up, 120x34. 5 frames separated by empty columns: tiny (far), small (mid), 3 near frames. Colour 0 = transparent. Loader `load_guard` 0x00C96 (C), drawer 0x12071 (asm) |
| SETUP.SDW | 4 bytes: `0d 00 01 00` = video mode 0Dh, sound 1 (AdLib?) |
| VIPER.MUS, ADLIB.DAT, MT32.DAT, CMS.DRV, ADLIB.COM | music |
| Viper.txt | manual (controls, objects, rooms) |

### SDW picture format (VERIFIED by decode to exactly 320x200)
- Loader `load_sdw` 0x11A18 (asm): open, size via lseek, DOS alloc, read, decode, free.
  Flag bit0 selects decoder: 0 -> 0x11BE7 (pairs [colour,count]); 1 -> 0x11C30 (triplets).
- Triplet stream: `[c1<<4|c2, n1, n2]` = n1 pixels colour c1, then n2 pixels colour c2.
  Horizontal runs, wrap at width 320; count 0 draws nothing.
- Rows are stored **bottom-up** (decoder decrements y in DS:0x7D97).
- Pixel plot dispatches per video mode: `jmp cs:[0x0639 + mode*2]` at 0x11CBE (DS:0x7D8E = mode index).
- Tool: `tools/extract_pics.py` -> gfx/pics/*.png (EGA default palette; the game's real one: see Palette).
- Sheets: MAINSCRN = cockpit; OBJS = item icons (2 sizes) + arrow buttons; ROOMS = room back walls,
  keypad, turbolift/shuttle; HALL1/HALL2 = corridor wall pieces at several depths (pseudo-3D view).

### Palette (VERIFIED, corrected 13.12.2026 after a comparison with a DOS video)
- The game sets its OWN palette: 0x0226E (video setup) calls 0x13252 with DS:0x4E80 for the EGA and VGA settings
  (both use mode 0Dh; Tandy: DS:0x4EA0), which writes the 16 attribute-controller palette registers directly
  (port 0x3C0). Values 00 10 07 03 15 13 11 16 05 01 02 12 06 14 04 17 = in the 200-line mode (bit 4 =
  intensity): 0 black, 1 dark grey, 2 light grey, 3 cyan, 4 light magenta, 5 light cyan, 6 light blue,
  7 yellow, 8 magenta, 9 blue, 10 green, 11 light green, 12 brown, 13 light red, 14 red, 15 white
  (= exactly the Tandy table). Port: palette_from_exe() (assets.c). The earlier "EGA default palette" was
  wrong (green/blue cockpit instead of grey/teal). 0x13FF0 only concerns modes 0x11/0x12 (unused).

### Sheet layouts (top-down coordinates)
- ROOMS: 12 room back walls 64x38 in a 4x3 grid at (1+65*c, 1+39*r); right column x 261-310 = turbolift/
  shuttle pieces; keypad at (0,118).
- OBJS: big icons 22x17 in a 13x7 grid at (1+23*c, 1+18*r); small icons rows y 127-162 (9 px); arrows below.
- HALL1/HALL2 (same layout, different noise pattern): front walls 63x38 at (241,97) plain and (241,20)
  with V (lit doorway); smaller fronts at y=110 (23x12, 18x12); side trapezoids 33x64/34x76 etc.

### Maze cells (VERIFIED by the generator rebuild, see below)
Runtime array `maze_cells` DS:0x8760 = int[39][21] column-major, cell(x,y) = DS:0x8760 + x*0x2A + y*2.
Files: `MAZE<n>.SDW` = template (big-endian words, row-major), `MAZE<n>.WK` = runtime copy written per game
(little endian, 819 cells + 22 state words), `MAZE<n>.SAV` = copy of the .WK made by "save game".
Cell word:
- bits 0-3 type: 0/1 wall, 2 floor, 3 door, 4 room (template only), 5 turbolift (start cell, every script sets it),
  6-12 special rooms (gen picks one random room each for 6,7,8,9,11,12; 10 only via script, e.g. MAZE23),
  13-15 normal rooms (assigned 13,14,15,13,... in scan order). Type 8 holds the building's data disk.
- bits 4-10 content: item code (item_table index 0..0x56; codes > 0x51 in scripts become 0x0B);
  doors: 0x79 + colour (0 blue .. 4 white = access cards 1-5); hazards 0x3B..0x40 (unnamed items, meaning TBD).
- bit 11 (0x800): set in a random 10x10 block by hide_area (script op 3) - probably "not on the plotter".
- bits 12-14: robot = guard slot + 1 (slot -> guard_types[]). Bit 15: only if a script loads an 8th type.
Start direction: 1 N, 2 E, 3 S, 4 W (checked: the start cell is open only in that direction in all 25 mazes).

### Floor generator gen_floor 0x03278 (VERIFIED: 1:1 against the original's MAZE0.SAV)
Runs on the first visit of a floor (change_floor 0x02FF8: no .WK yet -> load template, gen_floor, save .WK).
building b = maze/5+1. Uses random(n) = rand()%n (MSC LCG, seed 15 bit from BIOS ticks, randomize 0x01ED6).
1. scan y 0..20 / x 0..38: floor -> clear bits 12-14; door -> colour random(b) (so building 1 = blue only);
   room (type 4) -> if (x+y)%5==0 item room_item_table[random(maze+2)], type 13/14/15 cycling.
2. run_maze_script (below).
3. special rooms t = 6..12 except 10: random cells (y = random(21) first, then x = random(39)) until a room
   type > 12 is hit; t == 8 also gets item b+5 (= BLUE..WHITE DATA DISK).
4. b+5 hazards: random empty floor cell gets item 0x3B + random(b+1).
5. robots_start = robots_left. 6. every door next to a normal room (13-15; order x+1, y+1, x-1, y-1) gets
   colour random(5). 7. content of the start cell cleared.
new_game 0x02DC8 additionally clears robots at (1,1),(1,2),(1,3) on floor 0.
Proof: port `--findseed MAZE0.SAV 0 40` finds seed 2783 with 8 rand() calls before the generator:
817/819 cells bit-identical (the 2 others = one robot that walked one cell before the save), 22/22 state
words identical, i.e. a new game consumes 8 random numbers between randomize and gen_floor.

### Maze scripts run_maze_script 0x03876, table DS:0x515E (tools/dump_scripts.py)
Record of maze n = after the n-th -1 word (the original counts -1 words, it does not parse). Header: pos(start)
(pos word = y*128 + x*2), dir. Ops until op -1; unknown words are skipped:
0 pos type (set type) | 1 n codes (random floor/room cells without content) | 2 n (random room items into empty
floor slots) | 3 (hide_area) | 4 n (type pos)* (robots at fixed cells; a type is loaded unless found in
guard_types[0..slot-1] - the last slot is not checked; the robot always gets the CURRENT slot) | 5 n type
(load type into a new slot, n robots on random empty floor) | 6 n codes (random floor cells) | 7 n codes (given
items into empty floor slots) | 8 n code pos* (item at fixed cells). Max 7 slots (loads stop at slot 7).
Original data quirks the port keeps: MAZE20 op 1 says 23 items but lists ~49 (rest skipped as unknown ops);
MAZE22 has "8 18 <code>" with only 17 positions, so it runs past its -1 into MAZE23's record.

### Floor state = the 22 words after the cells in .WK
storage_slots[6] DS:0xA2AE, beacon x/y/heading DS:0xA2C2/0xA2E4/0xA092, guard_types[7] DS:0xA3B8, robots_left DS:0xA09C,
robots_start DS:0xA452, robot_bonus_given DS:0xA2A2, start_x DS:0x9DA4, start_y DS:0xA08C, start_dir DS:0xA2AC.

### Item table (far data 1775:07B4, tools/dump_items.py)
87 records x 10 bytes (22x17 icons in OBJS.SDW).
Record of item c: icon rect x0 y0 x1 y1 at 1775:07AC+10c, name at 1775:07B4+10c (the rect comes FIRST;
first read wrongly as rect-after-name). 0 EMPTY, 1-5 access cards, 6-10 data disks, 11-15 energy crystals, 16-20 disruptor pistols, 21 weapon prototype,
22-26 deflector shields, 27 neutron detonator ... 0x3B-0x40 unnamed (hazards), 0x41 transport beacon,
0x42 shield prototype, 0x45-0x51 circuit-board modules (gyroscopic stabilizer ... scanner module), 0x52-0x56 unnamed.
room_item_table far 1775:0004 = word[26], index random(maze+2) - better items appear on later floors.

### Screen (hotspot table VERIFIED against MAINSCRN; port/src/ui.c)
320x200 EGA. Hotspot table far 1775:0572 = 52 records (x0 y0 x1 y1 name; the right-click "identify" texts),
dump: tools/dump_hotspots.py. Main areas: MESSAGE DISPLAY (67,2)-(252,7), CURRENT BUILDING / FLOOR, 10 holding
boxes (4,15).. 32 px apart, LEFT MONITOR (9,44)-(132,113) = PLOTTER DISPLAY (7,42)-(134,115) / disk menu (LOAD,
SAVE, QUIT) / circuit board (13 sockets are left-monitor coordinates), middle column: HEADING (144,38),
FLOOR COORDINATES (144,50), SHORT RANGE SENSOR (144,62), PAUSE (144,95); RIGHT MONITOR (184,41)-(313,116) =
the 3-D camera (the port's raycaster goes here); movement buttons (126..193,111..145), WEAPON/SHIELD/PLOTTER/
SCANNER/DISK MENU/CIRCUIT BOARD buttons, ENERGY (8,159)-(138,163), DAMAGE (181,159)-(311,163), WEAPON
TEMPERATURE (148,160)-(154,192), SHIELD STRENGTH (165,160)-(171,192), HARD DISK (76,171), FLOPPY (181,171).
- Font DS:0x4EC0: '!'..'Z', 5 bytes, bottom row first, 5x5, 6 px pitch. print_at 0x0101E clears
  (x,y-4)-(x+6n-1,y+1) with bg. Pointer shapes DS:0x4FE2 (8x8, bottom row first; 1 arrow, 2 crosshair).
- message 0x0195A(text, colour): 30 chars at (68,7) on black; message_draw lets the text rise in 5 passes.
  Arrival: "SUB-FLOOR n OF BUILDING m" (DS:0x6EB4 + DS:0x6EBF), colour 7.
- Building/floor number: print_at(0x2F / 0x130, 7, n, black, grey 7). Heading: box grey 7, NORTH/SOUTH at x0+1,
  EAST/WEST at x0+4, baseline y0+5, from DS:0xA2AC.
- Gauges (redraw in the function before 0x0A79C): energy clear (8,0x9F)-(0x8A,0xA3), bar (x0,y0)-(x0+E-1,y1)
  colour 0xB, E = DS:0x9D78 (0..131); damage clear (0xB4,0x9E)-(0x138,0xA4), bar colour 0xD, DS:0xA3A0;
  temperature/shield columns cleared (0x94/0xA5, 0xA0)-(0x9A/0xAB, 0xC0); hard disk 5 bars x = 84 + 10i,
  y 178..192, 3 px per unit DS:0xA6BC[i], colours 6, B, 7, D, F.
- TBD: indicator lights (plotter/weapon/shield/pause on-off), floor coordinates text, short range sensor,
  temperature/shield fill colours, plotter layout (0x0ABDC), left monitor disk menu/circuit board/recorder,
  holding boxes + item handling (click/double-click), floppy drive.

### Panels (port/src/ui.c, game.c; checked with `viper3d --paneltest`)
- Left click: click_dispatch 0x07E40 finds the hotspot (0..30, then 48..56) and jumps (54 cases): arrows,
  WEAPON 0x08D42, SHIELD 0x0924E, PLOTTER 0x08986, SCANNER 0x08AA0, DISK MENU 0x08B48, CIRCUIT 0x08C4C,
  LEFT MONITOR 0x09470 (by mode), RIGHT MONITOR 0x094C4, holding boxes 17..26 -> object_click, ENERGY/DAMAGE
  gauges 0x0B876/0x0B8E6, PAUSE 0x0831E, hotspot 53 (237,99)-(258,115) = object of the Viper's cell.
- Extra hotspot records after the 52: 53 floor object, 54 (243,87) small, 55 RECORDER (72,80), 56 B.U.D. LIGHT.
- Indicator lights = OBJS sprites 8 (off) / 9 (on), table 1775:0E34, drawn at top-left (x, y-2): plotter (6,130),
  scanner (59,130), weapon (251,130), shield (304,130), disk menu (6,178), circuit (304,178) - VERIFIED pixel-exact
  (MAINSCRN holds the off lights there). Movement buttons: pressed 3/0/2/1, normal 7/4/6/5 at the hotspot corner.
- Buttons need their circuit chip working (DS:0x9AA0[i] == 1): weapon 11, shield 8 (+ energy >= 14 to switch
  on), plotter 9, scanner 12 (+ plotter shown; plots radius 5, energy -2 px).
- Left monitor modes (stack DS:0x9D72): 1 plotter, 2 disk menu, 3 circuit board, 4 (recorder?). Pictures in an
  offscreen page, built by game_init: disk menu = MAINSCRN left monitor, circuit = MAINSCRN right monitor inside
  (185,42)-(312,115) copied to (7,42) (f_06886), plotter = cleared; mode rects 1775:00E0 + 8*mode.
  The two lamps (0x7D..0x7E / 0x81..0x82, 0x77..0x78) turn magenta when a mode is switched on.
- Circuit board 0x0C0AC: chips drawn per state from 20 sprites at DS:0x2FB8 (bottom-left at socket x0/y1);
  damaged chips use sprite damaged_chip_sprite 0x0C298 = {13,13,13,13,15,18,14,15,16,19,14,17,14}[i].
- Objects (object_click 0x0720C): click selects (cyan 0xB frame on the rect), click on the same = use (double
  click), click on another box / floor / storage slot = move or swap. The floor object is the Viper's own cell, of ANY type (rooms too: the data disks lie in the terminal rooms, type 8);
  it is hidden in DARK cells (bit 0x800, set by hide_area) unless PHOTON EMITTER (ON) 0x22 is in a holding box.
  Room type 9 = storage room: its 6 items are storage_slots DS:0xA2AE (shown at rects 1775:0F56 + 10i).
- use_item 0x0CD78: crystals 0x0B-0x0F energy += random(6)+6 / random(8)+14 / random(20)+26 / random(40)+50 /
  random(40)+120 px (max 131), pods 0x36-0x3A damage -= the same, disruptors 0x10-0x15 weapon level 1..6, shields
  0x16-0x1A / 0x42 shield level 1..6 (old one goes into the slot), circuit modules 0x45-0x51 install (energy -1,
  "CIRCUIT ALREADY INSTALLED" in 0xD if already working). Data disks, bombs, emitter etc. still TBD.
- Disk menu: LOAD/SAVE/QUIT ask YES/NO (ask_yes_no 0x0A0F4: YES in the heading box, NO in the coordinates box);
  messages DS:0x6CD5.. (LOAD A PREVIOUSLY SAVED GAME., GAME SAVED., QUIT ABORTED., ...). The port saves its own
  file (SDL pref path viper3d.sav), not SAVEGAME.SAV.
- Pause: box magenta 0xD with "PAUSE" + "PRESS MOUSE BUTTON TO CONTINUE", green 10 when running.

### Rooms, doors, turbolift (port/src/game.c, render.c, ui.c; `viper3d --roomtest`)
- Room table far 1775:0EB6 + 10t: picture rect in ROOMS.SDW + name: 4 SHUTTLE, 5 TURBOLIFT, 6 POWER, 7 REPAIR,
  8 TERMINAL (floppy disk), 9 STORAGE, 10 COMPUTER, 11 SECURITY, 12 COMMUNICATION, 13-15 VACANT (types 4..15 =
  the 12 pictures in order). Scripts set the turbolift (op 0 ... 5) and shuttles (op 0 ... 4).
- step 0x08532: wall = bump sound; corridor: move (robot there -> 0x0868C); door: colour code 0x79..0x7D needs a
  card >= colour (has_card 0x0B35A, "ACCESS DENIED" colour 0xD) then the Viper moves TWO cells, i.e. into the room
  behind the door; other types cannot be entered directly. Leaving a room also passes the door (card check).
  Energy is spent per step: every 11 steps 1 + shield + DS:0x8DC6 + weapon px, and 1 px damage self repair.
- A room is one cell behind a door; inside, the original shows the room picture in its own size, 64x38 at (217,60), between
  the side walls (0x052BC; an early note said "doubled", that was wrong). The 3D view stands close to it. The port keeps
  free movement: doors pass with the card, rooms only via their door, robots stay on corridor cells; inside a
  room the camera stands 0.75 cells before the back wall, so the picture fills the monitor at twice its size.
- Room functions need the Viper to face the back wall (facing_back_wall 0x04E58: door behind). Turbolift: USE
  TURBOLIFT? (YES/NO) -> floor panel (ROOMS (72,118)-(95,177) on cyan) -> floor button -> "ASCENDING/DESCENDING
  TO FLOOR# n" -> change_floor; the Viper arrives where it was last on that floor (WK words 19-21 = cell +
  heading), on a new floor at the script start (the turbolift). Shuttle: floor 1 <-> previous building's floor
  5, floor 5 <-> next building's floor 1, else SHUTTLE OUT OF ORDER. Power/repair/security need their item.
- Dark cells (bit 0x800): the port draws walls/robots there black unless PHOTON EMITTER (ON) is in a box.

### Storage rooms, combinations, recorder
- Storage room (type 9, 0x0F692): locked until the floor's combination is typed on the keypad (ROOMS (0,118)-(71,188)
  at (208,44), keys 1775:0128: 0..9 + Enter); FORCE FIELD DEACTIVATED. sets the flag at DS:0xA2F0+7*maze+6. Open:
  the 6 cubicles on the room picture (1775:0F56, small 10x8 icons 1775:0B1C, drawn with every view once the store is open,
  end of 0x03F1E) holding storage_slots; the port puts them into the picture itself (`ui_store_picture`), until 1.1.4 they
  lay beside the openings. Computer room in state >= 2: five bars (242 + 3i, 69..83) in 6 B 7 D F (0x052BC, DOS). Objects
  move between holding boxes and cubicles like everywhere (object_click with slots 1..6).
- COMBINATION item (0x0E576): the n-th note used creates combination n (= storage room of maze n): building digit
  n/5+1, floor digit n%5+1, three random(10) digits; "NOTE SHOWS: 11552", recorder opens with that note.
- Recorder = left monitor mode 4 (disk menu RECORDER, or a note): up to 50 notes of two lines; line 2
  "BLD:b FLR:f xx/yy". With the recorder open, identifying a room or the floor object in the right monitor
  records it (0x094C4 -> 0x09C58). Buttons (1775:0E84): scroll +5/+1, delete, -1/-5.

### Mission state, disks, sequences
- Data disks 6..10 (0x0D0E0..): need the disk controller chip (else "DISK CONTROLLER NEEDED."); hard disk sector =
  colour (DS:0xA6BC[5], max 5 each), energy -1, "BLUE DATA DISK INSTALLED". Terminal rooms (type 8) hold the
  building's disk (gen_floor puts item b+5 into room type 8).
- DS:0xA662 mission state: +1 when Gar (robot type 8, MAZE24 at (14,19) beside the computer room (13,19)) is
  destroyed (0x0B670), +2 after the upload in the computer room (0x0F992 -> 0x0FB6A: only on maze 24, needs state 1,
  computer interface chip, all 5 sectors full, else "MISSING n DISK(S) FROM BLDG b"). Terminal rooms show texts by
  state (DS:0x1FB8 SYSTEM FAILURE / 0x1FE8 COMPUTER ONLINE / 2 DATA LOADED BUT GAR IS ALIVE / 0x2010 UPLOADING ...)
  and state 3 sets DS:0x9AC4 = 3 -> end sequence.
- Losing (damage 100 % / energy 0): 0x0BC9C sets DS:0x9AC4 = 1 (Gar alive) or 2 (Gar dead); main loop ->
  game_over 0x02516 -> end_sequence 0x10736.
- Intro 0x105CA and end 0x10736: see labels (ACCO, TITLE, PANDW/PANUP with typed texts in light green 0xA on
  black at x 70 baseline 185, THE_END animations from frame tables 1775:04F2/052A, new game question).
  Port: seq.c (`viper3d --seqshots PREFIX` saves frames); the copy protection 0x10A00 is skipped.

### Combat (port/src/game.c › robots and combat; `viper3d --combattest`)
- Robot table far 1775:112A, 32 bytes per type: 0 attack strength, 1 attack/animation pattern, 3 movement pattern
  in front (1/3 fixed x 232, 2 jitter 216+8*random(5), 4 sway 216..248), 4 hit points, 7 hot spot exponent,
  8.. three hot spot rects, 20.. three body rects (x0 y0 x1 y1, relative to the 32x34 near frame k = 0..2).
- Guard sheet frames (1775:0FFA): tiny 8x10 at x 0, small 16x21 at x 8, near 32x34 at x 24/56/88.
- Timer ISR 0x026D8 (18.2 Hz) + main loop 0x0A86C: pursuit every 46 ticks (robots within 5 cells step toward the
  Viper, x first), engaged robot attacks every 21 ticks, weapon cools every weapon-word-2 ticks, shield recharges
  every shield-word-1 ticks (energy -1 every shield-word-2 recharges). RF freezer: DS:0xA2A4.
- Engagement 0x04A4E: a robot in a neighbour cell (facing direction first) is the opponent; its attack 0x0B57E
  takes (random(attack+1)+1) / shield-word-3 from shield strength (0..31), the rest as hull damage.
- Firing 0x08DE8: temperature > 25 = WEAPON MALFUNCTION; only the robot in front can be hit: body rect = weapon
  power (weapon word 1: 5 6 7 8 10 15), hot spot rect = power + power^byte7 (e.g. 5 + 5^3); heat +4, energy -1.
  The port lets the crosshair hit robots up to 3 cells away (shooter view) and keeps hp per robot.
- Warnings: energy < 14 (shield off), 0 = end; damage > 118, 131 = end. Sensor colours 0xD / 7 / 0xB.
- Attack animation 0x06222 (only when the robot is the one in front, DS:0xA450; else laser sound + attack):
  x pattern by byte 3, then near frames by byte 1, each 3 ticks: 0 = 0 1 2 snd 1 0 atk, 1 = 0 1 2 snd 0 atk,
  2 = 0 1 2 1 2 snd 1 2 0 atk. Aborted as soon as the Viper turns away or the engagement ends. At rest frame 0.
- Coordinates box 0x08236: "XX/YY" column/row after every redraw.

### Traps and items (port/src/game.c › trap, game_use_item)
- Traps fire when the Viper enters a cell with content 0x3B..0x40 (main loop 0x04D54 -> 0x0D05E); a working chip
  protects (gyroscope 0, teleport 1, proximity 2, de-plotter 3, proton 4, disruptor 7: "NO DAMAGE SUSTAINED").
  Effects (checked against the code 13.12.): gyroscope 0x0EBE8 = 3..9 visible quarter turns right, then slides
  backward cell by cell while the cell behind is a free corridor, energy 2 / teleport 0x0EC7C = random free
  cell (random(21) row, random(39) column), energy 2 / proximity 0x0ED44 = flash 0xD, damage 2..11 / de-plotter
  0x0ED98 = plotter module damaged, map erased / proton 0x0EE96 = blast sound, random working chip damaged
  ("<name> DAMAGED", names 1775:06D0+10i+8), energy 3..7, damage 2..11 / disruptor 0x0EFBC = flash 7, energy
  4..23. Protected: "NO DAMAGE SUSTAINED" (own copy per trap, same text). Hand grenade: always the explosion.
- Items: see labels 0x0D9AE..0x0E9B4 (detonator, freezer, hemispheres -> Krellian sphere, bola bomb, photon
  emitter, energy storage, map, boxes + key, circuit etcher + fuel, repair kit/module, grenade, starburst, toxic
  waste, transport beacon + activator). Box loot tables 1775:0036 and 1775:006E.
- Manuals: orig Viper.txt = the DOS manual (abandonwaredos copy identical); the Amiga manual adds install notes and
  the slide-rule copy protection (3 rounds, 0x10A00) which the port skips.

### Plotter, doors, robots pushed (port/src/ui.c › draw_plotter, game.c › game_plot, push_robot; `--plottest`)
- The automap only fills while the plotter is shown: after every step the 3x3 square around the Viper is plotted
  (0x0A9EA -> 0x0AA1C radius 1), switching it on does the same, the scanner radius 5, the MAP item radius 20 –
  only lit cells (or with the photon emitter). Symbols 0x0ABDC/0x01C16, see labels.
- Doors are seen as the HALL front piece with the lit triangular doorway (241,20); the port draws closed door
  cells with it and opens them when the Viper is close and has the card.
- Robots never block: stepping onto one pushes it (0x0868C). The original's same-k duplication is not copied.
- Explosion on destruction 0x05EE6: blast sound + 4 BLAST frames; hits themselves are silent apart from the shot.
  BLAST.SDW is NOT a PICS picture: it uses the robot-sheet RLE (loader 0x00F20), 128x34 = 4 frames of 32x34.
  (Decoded as a picture it was stripes with black - in the port a black flash over the view and no explosion.)
- Objects and traps are visible: the view draws the small icon of the cell ahead (0x05A38, rects 1775:0B1C + 8c,
  10x8 px at (243,94)). The port draws every lit object/trap within 7 cells on the floor, at twice that size.
- Gamepad (port), two modes: action (sticks walk/turn, RT fire, A use, B weapon, X scanner,
  Y plotter) and cockpit (LB or D-pad; ui_cockpit_mode/ui_cockpit_sticks): D-pad or left stick step through the
  clickable elements of the current mode (ui_pad_nav: hotspots, YES/NO, keypad, cubicles, lift, recorder) with a
  blinking cyan frame, right stick = free pointer, A click, X name, RT fires at the pointer, B/LB back.
  A pad that disconnects (sleep) is dropped and a reconnected one is opened (it used to stay dead).

### Corridor view of the original vs the 3D view (port/src/render.c, game.c › wall texture)
- 0x03F1E composes the right monitor from HALL pieces (rects 1775:0DAC + 8k, drawn bottom-left anchored by
  0x05250, page HALL1/HALL2 alternating per step = DS:0x9CD4): per heading the cell ahead decides front
  (16 plain wall at (216,97), 15 doorway at (216,116), or open -> depth 2 piece 15-t at (240,97) and the depth-1
  sides 9-t / 12-t), the near sides 3-t at (184,116) and 6-t at (280,116); t = cell type (1 wall, 2 open, 3 door).
- Measured geometry: front wall one cell ahead 64x38 px in the 130x76 monitor, near side wall at the monitor edge
  76 px high -> FOV 2*atan(65/64) = 91 degrees, camera at the rear edge of its cell, wall height 38/64 cell.
  Port: same FOV, camera in the Viper (an offset behind it made the view orbit when turning), robot frames by
  cell distance. Standing at the rear edge of a cell gives the original's composition.
- Wall cells are framed panels: band 9,1,1,9,6,9 (blue, dark grey x2, blue, light blue, blue) around fine 1-px
  noise, side panels with a diagonal strut (from the near end at the top toward the far end). Port: texture built
  from the front piece (bands doubled, noise tiled 1:1, side bands). Struts are fixed to the walls (a view-
  dependent strut flipped while turning): one per panel where a corridor runs along the wall, at 45 degrees and
  alternating left/right from panel to panel (zigzag, see original screenshots); walls that end a corridor stay plain. The original fakes the corridor end as a point; the 3D view shows the real end wall.

### Sound (port/src/sound.c; `viper3d --musicwav OUT`, `--sfxwav OUT`)
- Effects = PC speaker, also with AdLib: tone lists DS:0x6F70 laser x6, 0x6F80 shot x3, 0x6F9C explosion x1,
  0x7008 door x1, 0x7058 shuttle and 0x70A8 turbolift (loop); single tones 40 Hz 4 ticks bump/ACCESS DENIED,
  220 Hz 2 ticks buttons, 100 Hz 1 tick hard disk bar, 600..200 Hz object moved; energy/repair: rising tone
  220 Hz + 22 Hz per 4 px.
- Music only in the intro and the endings (VIPER.MUS, Esc toggles it). Format and AdLib path: labels 0x171EE ff.
  The port emulates SOUND.COM's direct mode and the OPL2 chip itself (simplified model, percussion mode).
- Intro logo 0x10D8E: ACCO dissolves in (0x12B23, LFSR), the magenta light runs through the slit, TITLE dissolves.

### Amiga version (optional style, port/src/amiga.c; tools/adf_extract.py, amiga_gfx.py, amiga_hunks.py)
- Floppy "Viper" (OFS, cracked bootblock): VX2 = game (68000 hunk exe, no symbols, A4-relative globals),
  IX2 intro, EX2/WX2 endings, graphics/*.gfx, sound/VSounds (25 samples), IE.snd, End.SND, text/Comm.txt,
  mazes/*.SDW (same as DOS).
- .gfx: 32 palette words (0x0RGB), then one VDAT chunk per bitplane (5 planes, 320x200): WORD cmdcount+2,
  cmd bytes, data words; cmd 0: n=next word, n literal; 1: n=next word, next word repeated n times; <0: -cmd
  literal; >=2: next word repeated cmd times; words fill 16-px columns top to bottom (Deluxe Paint ST VDAT).
- Panel.gfx = the cockpit, same layout as MAINSCRN (edges match at shift 0,0), without BLDG#/FLOOR labels,
  disk menu or circuit board (those are in Misc.gfx); its palette is the in-game palette. Hall.gfx: walls are
  blue (noise 4/5/7, band 6,7,4,6,5,6 outside in), floor black.
- Sound: VX2 flat image (base 0x10000, hunks relocated): sample offsets (26 words) at 0x23F8C into VSounds;
  52 effect records at 0x23FC0 (10 bytes: volume, period, channel rule, cycles 0=loop, sample); play routine
  0x20174 (D0 = effect) fills an IOAudio (audio.device BeginIO): positive = ADCMD_FINISH on the channel
  first (aborts it), negative = CMD_WRITE only (queued behind the running one). Channel rule (record +4):
  0/8 -> channel 0, 1..3 -> channels 1..3 in turn (0x241E8), 5/6 -> channel 1/2. Cycles 0 = loop;
  0x2026C stops it. Messages (0x2129A, D1 = index from "PRESS BUTTON TO RESUME." at 0x24B90) next to the
  79 calls (tools/amiga_msgs.py, ghidra/scripts/AmigaCtx/AmigaRefs/AmigaList.java) give the events:
  - 0x00 player shot (fire 0x18A8C, "WEAPON MALFUNCTION" when hot), 0x01 explosion: robot destroyed
    (0x1D33A, also "GAR IS DEAD!"), hand grenade, proximity/de-plotter/proton/disrupter traps
    (0x2193E/0x21982/0x21A3A/0x21B54); robot attack per type: table 0x23E54 (33 words) via 0x1DE2C
  - 0x10 bump, 0x11 locked door / wrong combination, 0x12 door (corridor door, shuttle/turbolift doors),
    0x28 repair room door; 0x0C/0x0D(loop)/0x0E turbolift and shuttle (doors, transit, arrival)
  - 0x13 click (monitor buttons, weapon/shield off), 0x17 weapon on, 0x26 shield on, 0x23 area scanned,
    keypad: 0x23 key, 0x31 right (storage hum stopped), 0x11 wrong
  - items: 0x1C crystal / beacon placed, 0x33 repair pod, 0x1D pistol, 0x17 shield, 0x1B data disk,
    0x23+(-0x25) circuit installed, 0x27 neutron detonator / Krellian sphere used / starburst,
    0x1F sphere assembled, 0x1E RF freezer, 0x05 bola, 0x15/0x20 photon on/off, 0x21 map,
    0x22+(-0x23) storage box, 0x22+(-0x25) locked box, 0x1F+(-0x17) etcher, 0x24+(-0x17) repair kit,
    0x0A circuit repair, 0x16 toxic waste / storage device discharged, 0x18 teleport (activator, trap)
  - rooms: 0x15+(-0x16) energy syphon, 0x29 shut down for repair + 0x19 repaired, 0x14+0x2E computer;
    hum while inside a room (0x19C40, table 0x2208A by room type 4..12): 0x2A shuttle, 0x2B turbolift,
    0x2C power, 0x2D repair, 0x2E terminal, 0x2F storage (only with the force field on), 0x2E computer
    (only once Gar is dead, 0x2219A), 0x30 security, 0x2B communication; 0x32 gyroscope trap (loop)
- Port: the ADF in the data folder is read directly; F9 switches DOS/Amiga (remembered in viper3d.cfg,
  --amiga/--dos; pad: left stick click). Stage 1: cockpit, palette (DOS-drawn parts shown in the nearest
  Amiga colours), walls, doorway in Amiga colours. Stage 1b: all sounds (Paula model in sound.c: 4
  channels, queue, loops, PAL clock, ~5 kHz output filter; tables found in VX2 by the sample offset table;
  test --amigawav). Stage 2: items, robots, cockpit parts, rooms, close-ups (below). Stage 3: intro,
  endings, music, explosion, plotter (below; seq_amiga.c, tests --amigaintro/--amigaend/--amigamusic).
- Real Amiga screen (longplay video): "BLDG#"/"FLOOR" black on yellow, the digits yellow, messages white.
- Explosion: Robot3 index 12 (0,140) = 3 fireballs 32x34 (loaded into robot slot 8 by 0x1DEA2).
- Plotter 0x1B63C/0x1B3B4/0x1B4AA (scanner)/0x1B6C0 (map): cells with bit 13 as 3x3 tiles of Misc
  (205, 106+3t) at (12+3x, 47+3y); t (0x1B77A): wall 0, floor 14, object 11, trap 12, Viper 13, door
  2*(code-0x78) minus 1 when the cell above is a wall.
- Intro IX2 (flat image ix2.bin, base 0x10000): timer list 0x10906/0x1092E/0x10958 (32 slots, 50 Hz);
  buffers 0x12BCC Stars->Panel2, 0x12BD0 Word->Ship->Other, 0x12BD4 mask (plane 0 of *Mask.gfx), 0x12BD8
  Main->PanelUp; masked blit 0x10310; palette fade of colours 4/5/6 (0x113AA); font = Word rows 64/72
  plane 0 (0x125F8), char 0x12648 (6 wide), typewriter 0x126EC (x 112, y 182, colour 16, one per tick,
  '|' ends a page, newline scrolls plane 4 of x 112-286 y 70-194 by 7 rows, 0x104CA). Scenes and timing
  in seq_amiga.c (one C function per callback); copy protection (state 3/4, slide rule) skipped.
  Music: audio interrupt 0x123FC plays pieces of IE.snd (offsets 0x1392E) by the sequence 0x1395A at
  period 447 on channels 0+1; a marker entry sets a flag (0x139C7) that the scenes wait for (title after
  the opening phrase at 20.96 s); click: entry 0x26; ship: entry 40 (piece 9 loop); cockpit: entry 42.
- Endings: EX2 (states 1/2) Panel2 + "INCOMING MESSAGE" blinking, the text (0x11C0E: failure / Gar
  destroyed), "PLAY AGAIN ?" with YES/NO from Word, End.snd looping. WX2 (state 3): page 1, medal from
  TheEnd + page 2, Stars + the big ship (TheEnd palette), piece 8 low (period 1588) until its mark, then the
  tune (WX2's own sequence), the ship gets smaller (table 0x11EBE), THE END.
- Loader 0x18900: Hall -> 0x2201C, Misc 0x22028 + MiscMask 0x2202C, Objects 0x22030 + ObjMask 0x22034,
  Closeup, Panel (screen 0x22024). Blit 0x174D4: A0 picture, A2 mask (index 1 = drawn), A1 target,
  D0/D1 source x/y, D2/D3 target, D4/D5 size (51 calls, ghidra/out/amiga_blits.txt). In-game palette =
  Misc/Objects/Hall (Panel's own differs in 4, 6, 7, 27, 29).
- Objects.gfx: item code c -> slot c-1 column-major; big 22x17 at (10+32col, 1+18row), 11 rows;
  small 10x8 at (262+16col, 1+9row), 22 rows. Weapon/shield button icons 0x18F58/0x1FF70, object window
  0x1A224, holding boxes 0x1BB1E.
- Robots (0x1A9B4, 0x1DF9A): type 0-12 Robot1, 13-25 Robot2, 26-32 Robot3; index i: near frames 32x34 at
  ((i%3)*96 + 32k, (i/3)*35), small 24x21 at (24i, 179), tiny 16x10 at (304, 11i); colour 16 clear.
  Same type numbering and hit boxes as DOS (the Amiga table 0x239B0 interleaves hot spot/body per frame).
- Misc.gfx: lights 0x180EC (on 262,160 / off 246,160, 10x19, DOS positions); arrows 0x17FFC/0x17F04
  (x 298 pressed / 266 normal, y 0/17/34/51 = forward/back/left/right, 22x17); big buttons pressed
  (208,103) / normal (208,74) 32x29; left monitor 0x21B9C at (7,42) 128x74: disk menu (0,74), circuit
  board (0,0) + chips 0x21C32 from table 0x256C8 (dst x/y, src x, src y working/damaged, w, h), recorder
  (128,0); shot 0x18CF0 (212,132) 12x9 at three points; building/floor 0x1A292: only the digits (yellow).
- Rooms: graphics/Animations, offsets VX2 0x23F1A (19 words): animations 0-14 = room types 4.., 15/16/17
  = shuttle/turbolift/repair doors; frames [long length][long back length] + records [word offset][word
  n-1][n words XORed down a column] on the 5-plane screen (40 bytes/row, 8000/plane); frame 0 draws the
  64x38 picture at (217,60), the loop runs from frame 1 (0x1ECEC), doors step through 0x1ED80/0x1EEB6.
- Closeup.gfx (0x17778): four close-ups, columns 0..129 drawn at (184,41)-(313,116), the whole monitor (0x177D0: target x 176
  with both blitter shifts at 8, last word masked to 2 px; the port had them 8 px too far left until 1.1.3): 0 keypad, 1 lift
  tunnel, 2 terminal screen, 3 lift with floor buttons (clicks 0x1EF8C x 293-301, y 50+11i; pointer
  and screen coordinates are the same). Keys 0x208C8: x 237+11c, y 62+11r (DOS keys +9, -1); digits at (231,51) colour 14.
  The small letters of the game stand below the pictures, rows 155 and 163 (0x20C2C).
- Text screens: DOS 0x01148 types at (190,112), 20 columns, one letter per delay 0x01DF8(1000) = about one 18.2 Hz tick;
  a finished line moves up 7 px, 9 older lines; after END on with line 10; Space or the right button ends it; message
  display cleared first (0x01B18). Amiga 0x212B6 (communication, colour 11 on 10) and 0x21448 (terminal, 188..309 x 45..110
  painted 9, text 15): top row 104, x 189, 8 older lines, a letter every 3 steps, endless from the first line.
  UPLOADING ... (mission state 3) is typed once, then the end. The thing on the floor is painted over by every such screen.
- Open: in the Amiga style message display, building and floor use the DOS letters, the Amiga has its own (37 of 58 differ).
  The tunnel close-up (1) during a shuttle ride is not shown.

### Data Structures
*(TBD)*

### State Machine
*(TBD)*

---

## Intermediate Output Files

| File | Contents |
|------|----------|
| bin/viper_orig.exe | unpacked original (reference binary) |
| bin/codemap.pkl | cached code map (tools/codemap.py) |
| bin/strings_ds.txt | strings in DGROUP |
| gfx/pics/*.png | decoded PICS sheets |

---

## Verification Checklist

- [ ] Ph3: 3+ functions traced and cross-checked against emulator trace
- [ ] Ph4: 5+ sprites/tiles extracted and visually compared to emulator
- [x] Ph5: maze cells + 22 state words confirmed against the original's MAZE0.SAV (generator rebuild, 817/819 + 22/22)
- [ ] Ph6: full game session played, no major logic gaps found
- [ ] Ph7: port compared against emulator screenshots

---

## Ghidra
- Ghidra 12.1.4 in `~/dev/ghidra/ghidra_12.1.4_PUBLIC` (12.2+ needs Java 25; we have Java 21 in `~/dev/jdk21`).
- `sh ghidra/run_ghidra.sh` = headless import + analysis + full decompile (~2 min):
  - `ghidra/out/viper_decomp.c` (all functions, header `// ==== 0xLLLLL (SSSS:OOOO) name`), `functions.csv`
  - `ghidra/proj/viper.gpr` = Ghidra project for the GUI. Both gitignored (derived from the copyrighted binary).
- `ghidra/scripts/ViperPre.java` (before analysis): DS = DGROUP everywhere; patches every
  `mov ax,N / xor ax,ax + call far _chkstk` to `sub sp,N` / NOPs in the Ghidra DB only (Ghidra cannot model
  _chkstk's SP -= AX; without the patch every stack frame is wrong); creates our codemap functions;
  applies labels.csv and `ghidra/signatures.txt` (prototypes: add one whenever a function is understood).
- `ViperPost.java`: unnamed functions -> `f_LLLLL` (our linear address), decompile all.
- Address mapping: Ghidra segment = ours + 0x1000 (entry 2515:0018 = our 1515:0018);
  `DAT_28d4_XXXX` = `DS:0xXXXX`; `s_TEXT_28d4_XXXX` = string at DS:0xXXXX.
- Known artefacts: in ~49 functions with address-taken local arrays Ghidra keeps the far-call return
  address pushes as stores (`x = 0x2515;`, `'\x15'`, `0x22c5`, small IPs like `0x313`) - ignore those lines.
  Per-video-mode jump tables (`jmp cs:[bx]`) stop parameter detection: give such asm helpers a prototype.
- Decompile fails: 0x07E40 (empty error), 0x10526/0x10550 (timeouts, 16-byte stubs).
- ViperPost sets calling conventions from the RET kind (RETF -> __cdecl16far, RET -> near) and, for bodies
  without RET, from how they are called (CALLF/CALL). That fixed most stack artefacts (49 -> 38 functions).
- Jump tables: `tools/codemap.py --switches` (MSC pattern `cmp ax,N / jbe / jmp default / add ax,ax /
  xchg ax,bx / jmp cs:[bx+tbl]`) -> ViperPre adds COMPUTED_JUMP refs + decompiler JumpTable overrides.
- Far data: `mov es,[DS:0x85xx] / es:[x]` (segment 0x1775, linear 0x17750+x) is shown by Ghidra as a DS access
  (e.g. `s_HAS_ADOPTED..._06b7 + 0xf`). Marking DS:0x8570-0x85DB constant did not help. Read those by hand:
  far_seg_ptrs DS:0x8570.. all hold 0x1775 (except 0x8570/0x8574 = 0x1515, 0x8572 = 0x1B44).

## Reference Resources
- Manual: orig/game/dayviper/Viper.txt
- Internet Archive item msdos_Day_of_the_Viper_1989 (source of the data)

---

## Next Tasks

### RE Investigation

- [x] Ph1: identify binary header and platform
- [x] Ph2: EXEPACK unpack (tools/decompress.py), compare with cracked VIPER.EXE
- [x] Ph3: disassembler, codemap, xref, search, strings tools
- [x] Ph4: SDW picture format
- [x] Ph4: GUARDS\*.SDW sprite format (loader 0x00C96, drawer 0x12071)
- [x] Ph4: real EGA palette (DS:0x7F59 = standard EGA)
- [x] Ph4: map HALL1/HALL2 pieces to view positions (corridor view geometry: FOV, panel texture, struts)
- [x] Ph5: maze loader 0x002A6 = load_maze_wk (MAZE<n>.WK layout, see Runtime maze cells)
- [x] Ph5: floor generator gen_floor 0x03278 + maze scripts 0x03876 (verified 1:1 vs MAZE0.SAV)
- [x] Ph5: cell format, the 22 state words, item table, start direction
- [ ] Ph5: where the 8 rand() calls between randomize and gen_floor come from (title/intro?)
- [x] Ph5: hazards 0x3B-0x40 = the six traps, floor_slots[6] = storage cubicles
- [ ] Ph5: still unnamed: DS:0xA2C2/0xA2E4/0xA092, robot_bonus DS:0xA3B4 (no visible effect found)
- [x] Ph5: room types 4-15 (shuttle, turbolift, power, repair, terminal, storage, computer, security, communication, vacant)
- [x] Ph5: plotter bits (0x0ABDC per cell), robot movement on the grid (cell bits 12-14)
- [x] Ph4/Ph5: original screen layout: hotspot table, font, message display, gauges (see Screen)
- [x] Ph5: click dispatcher, buttons, lights, objects, use_item, circuit board, disk menu (see Panels)
- [x] Ph5: floor coordinates, short range sensor, plotter 0x0ABDC, recorder (mode 4), storage room, rooms
- [x] Ph5: player state (position, heading, energy, damage, inventory, circuit board) – port Game/Player
- [x] Ph5: enemy table 1775:112A + AI (33 types: speed, attack patterns, hit points, hot spot/body rects)
- [x] Ph5: combat: hot-spot damage (power + power^byte7, 0x0921A), weapon/shield levels, temperature
- [x] Ph5: traps, rooms, doors/access cards, turbolift/shuttle, items (OBJS index -> effect)
- [x] Ph5: floor files (MAZE<n>.WK / .SAV, used to verify the generator); the port keeps its own save file
- [x] Ghidra headless pipeline (ghidra/run_ghidra.sh), _chkstk patch, labels + prototypes
- [x] Ghidra: calling conventions from RET/call sites, jump tables from codemap --switches (11 tables)
- [ ] Label MSC runtime functions (fopen/fread/malloc/rand/printf...) + prototypes in ghidra/signatures.txt
- [x] Copy protection (DOS 0x12FBF slide rule, Amiga IX2 states 3/4): skipped by the port

### Port (C/SDL2)

- [x] Data loaders (SDW pictures, mazes, guards) – port/src/assets.c
- [x] Raycaster with HALL/ROOMS textures, GUARDS billboards with original LOD frames – port/src/render.c
- [x] Input: gamepad (SDL_GameController) + mouse/keyboard – port/src/main.c
- [x] Test modes: --shot (offscreen frame), --bench N (headless soak, all floors), --smoke N (hidden window)
- [x] Tables straight from the user's VIPER.EXE/ENEMY.PE (port/src/exe.c, EXEPACK unpacker, build check)
- [x] Floor generator 1:1 (port/src/gen.c), floors kept like .WK files, start in the turbolift, robots from cells
- [x] Checks: --gendump MAZE SEED, --findseed FILE.SAV MAZE SKIP (port/src/gentest.c); VIPER_SEED=n
- [x] GOAL step 1: original MAINSCRN screen (320x200 at 4x) with the 3D view in the RIGHT MONITOR, original
      font/message display/building+floor/heading/energy+damage gauges, plotter in the left monitor,
      original pointer + crosshair, right click = identify, buttons: arrows (hold), plotter, weapon, pause
- [x] Controls: mouse (pointer, right-drag look, WASD/QE), gamepad (sticks, RT fire, LB pointer mode: stick =
      pointer, A click, B identify; Y plotter, X scanner, B weapon, Back disk menu, Start pause)
- [x] GOAL step 2: indicator lights, pressed arrows, weapon/shield icons, holding boxes + object select/move/use,
      floor object, crystals/pods/disruptors/shields/chips, circuit board with chips, disk menu LOAD/SAVE/QUIT
      with YES/NO, pause box, left monitor modes; --paneltest (11 checks)
- [x] Rooms: doors + cards, room view, turbolift panel, shuttle, power/repair/security/communication/vacant
- [x] Storage room keypad + cubicles, COMBINATION notes, recorder (--roomtest 11 checks)
- [x] Data disks + hard disk gauge, terminal + computer room, Gar, mission state, endings
- [x] Intro (ACCO, TITLE, cockpit texts) and end sequences (seq.c)
- [x] GOAL step 3: remaining items, floor coordinates, short range sensor, shield/temperature gauge colours
      (0x0BB48: <=14 grey, <=25 magenta, else yellow), B.U.D. light 0x04D9A (cyan, grey < 50 %, magenta < 25 %)
- [x] Robot pursuit, engagement, attacks, hot spot shooting, heat/cooling, shield recharge, sensor, warnings
- [x] Traps with protecting chips, all items (detonator, freezer, bombs, emitter, storage, map, boxes, etcher,
      repair, beacon, ...)
- [x] Robot front animation patterns (byte 1/3), coordinates box
- [x] Original font + message display (font DS:0x4EC0, message rising in 5 steps)
- [x] Sound/music (VIPER.MUS, AdLib OPL2 model, PC speaker effects)
- [x] Builds: Steam Deck = Windows build under Proton (`port/tools/deploy-deck.sh`), Android = own NativeActivity
      front end (`port/android`, build-apk.sh, README)
- [x] Amiga style (Tab/F9/left stick): graphics, 52 sampled sounds, rooms, close-ups, intro IX2, endings
      EX2/WX2 with their sample music, explosion, plotter (see Amiga version)
- [x] Installed on the tablet (13.12.2026, APK + DOS files + viper.adf); first start by the owner pending
- [x] Installed on the Pixel (1.1.0 + adaptive icon = 1.1.1 content, data pushed into the app folder; runs on PowerVR)
  and the tablet (1.1.0, fresh-user import test passed)
- [ ] Install on the Steam Deck (Windows build under Proton, `port/tools/deploy-deck.sh`)
- [x] Routine by routine comparison of rules, items, rooms and clicks (January 2027): 18 differences (and later the text screens), all removed in 1.1.4, one check each in port/tests/rules.c
- [x] The whole mission played by a test player (`--missiontest`, port/src/mission.c), 26 of 26 games won (1.1.3)
- [ ] A full playthrough on real hardware (all 25 floors, Gar, the endings in play)

### Documentation
- [x] docs/architecture_exe.md
- [x] docs/architecture_port.md

## Release 0.9.0 (public repo prepared 13.12.2026)
- Data import (`port/src/import.c`): finds the DOS game folder below a root (marker files PICS/HALL1.SDW,
  MAINSCRN, OBJS, MAZES, GUARDS + VIPER.EXE or ENEMY.PE; the packed original ENEMY.PE is recognised too),
  also inside ZIPs (stored/deflated; only ADFs whose name contains "viper" are unpacked from ZIPs), and Amiga
  images by size 901120 + volume name "Viper". PC: into `Game` next to the exe (Quiver setupFiles destination),
  automatically on the first start from the exe's folder; `--import`, `--check`. Android: setup screen with own
  5x7 font (`font5x7.h`, `port/tools/gen_font.py`), asks for MANAGE_EXTERNAL_STORAGE via JNI, searches
  Download, Documents, storage root, imports into app external files/data.
- Public repo = this repo minus CLAUDE.md, docs/*.pdf, port/tools/deploy-deck.sh (`tools/export_public.sh`),
  plus `public/` (README, MIT LICENSE, THIRD-PARTY, assets: icon from the title robot, screenshots).
- Quiver setupFiles (suggestion for the catalog entry): folder containing PICS, MAZES, GUARDS -> destination Game.
- 1.1.1: adaptive Android launcher icon (`port/android/res/mipmap-anydpi-v26`, foreground = title robot in the inner
  72 of 108 dp on black). A virtual controller overlay (two sticks, FIRE, USE) and side-bar touch zones were tried
  and rejected by the owner; touch stays: tap the cockpit, swipe/tap in the right monitor (commit e003a0f).
- 1.1.2: a click/tap on the BLDG# box (no function in the original) switches DOS/Amiga (`style_req`, ui.c H_BLDG,
  handled by the front ends); before that touch had no way to do it. Checked by `--paneltest`.

## Classic view (port 1.1, `render.c` › render_classic, `game.c` › classic_move)
- Movement like the arrows of the original: one cell per press (repeat while held, 0.24 s), quarter turns
  (0.28 s), sticks up/down walk and left/right turn (no strafing), mouse drag turns per ~0.6 rad. Walls bump,
  doors need the card, robots block the cell. Position snapped to cell centres, heading to quarters.
- DOS picture (0x03F1E): monitor cleared, then HALL pieces (1775:0DAC + 8k; bottom-left anchored at the given
  point, colour 0 clear; page HALL1/HALL2 = DS:0x9CD4, flips per step). t = cell type (1 wall, 2 open, 3 door):
  ahead open: depth-2 front 15-t at (240,97), depth-1 left 9-t at (216,97), right 12-t at (256,97); ahead door:
  15 at (216,116); else 16 at (216,97); near sides 3-t at (184,116), 6-t at (280,116). Door colour lines 0x04EDE
  (colours 0x0AD64: 6, B, 7, D, F). Inside a room with the door behind: room picture (rects 1775:0EB6 + 10t,
  0x052BC) top-left (217,60). Ahead open: robot 3 ahead (if 2 ahead is open) tiny frame bottom-left (240,87)
  (0x05F78), robot 2 ahead small (240,92) (0x0600E), else the object in the cell ahead small icon (0x05A38, rects
  1775:0B1C, top-left = 1775:078E/0790 = 243,87); robot in the cell ahead near frame at (232+sway, 100) (0x060A4).
  Dark cell without photon emitter: nothing drawn.
- Amiga picture (VX2 0x19DE8 builds 5 words at 0x101A6, 0x17B48 draws): near left t, ahead (4 wall, 5 door, else
  depth-1 left t), depth-2 t, depth-1 right t, near right t; inside a room fixed words by the door side
  (facing the back wall: 1,6,6,6,1 and the room animation; facing the door 1,5,5,5,1; door left 3,4,4,4,2; else
  2,4,4,4,3). Selection table VX2 0x21D48 (bytes = 10 x piece) into the piece table 0x21C94 (source byte offset
  into Hall.gfx, first/last word mask, BLTSIZE, words); destinations 0x67E (near left), 0x97A (ahead / depth-1
  left), 0x97E (depth 2, only < 4), 0x980 (depth-1 right, only < 4), 0x68A (near right), piece 17 always at 0x682;
  blit 0x17AAA ORs planes 0-2 (minterm 0xDFC) into the monitor cleared by 0x17988; page +0 / +18 bytes (0x21D5A,
  swapped per redraw). Door colours (VX2 0x21DA0: 9, 13, 3, 7, 15) as OR-ed pixel runs: near left 0x17C74 (rows
  106-113), near right 0x17CD2, depth-1 left 0x17D30 (rows 87-93), depth-1 right 0x17D86, ahead 0x17DDC (row 97,
  x 233-264), depth 2 0x17E16 (row 84, x 245-252). Robots: small at (240,72) 24x21 (0x1E2DC), tiny (0x1E3B6), same
  places as DOS.
- Toggle: V, right stick click, click on the compass box (H_HEADING); remembered (`classic=` in viper3d.cfg).
  Test: `--classictest OUT.bmp` (steps, turns, wall, robot blocks, aim at the drawn robot); `VIPER_CLASSIC=1`
  for stills; `tools/compose_classic.py` composes DOS views from HALL1 directly.

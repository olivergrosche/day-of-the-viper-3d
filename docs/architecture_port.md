# Day of the Viper 3D – architecture of the port

C11, no game data in the repository: every table, text, picture and sound is read at runtime from the
user's original DOS files (`orig/game/dayviper`, `VIPER.EXE` or `ENEMY.PE`). Goal and rules: `CLAUDE.md`.

## Modules (`port/src`)

| File | Role | Depends on |
|---|---|---|
| `viper.h` | constants (320x200 screen shown at 4x, view rectangle), structs `Game`, `Ui`, `Floor`, `Robot`, `Player`, `Input`, all prototypes | – |
| `exe.c` | loads VIPER.EXE/ENEMY.PE, unpacks EXEPACK, checks the build; `exe_u16`, `exe_str` read the program's tables | stdio |
| `assets.c` | SDW pictures (RLE), guard sheets, mazes, `maze_solid` | exe |
| `gen.c` | floor generator and maze scripts as in 0x0279E/0x0280A, MSC `rand`, item names/icons | exe |
| `game.c` | game state and rules: floors, steps/doors/rooms, traps, items, robots (pursuit, attack animation, push), combat, energy, save/load, plotter marking, sound requests | exe, gen, ui, sound |
| `ui.c` | the original cockpit (MAINSCRN): every panel, gauge, light, monitor mode, message line, pointer; click dispatch like 0x07E40 | game, exe |
| `render.c` | the only new part: raycaster for the right monitor (HALL textures, doors with the doorway piece, room pictures, robot frames, blast frames) | game |
| `seq.c` | intro and end sequences (logo dissolve, typed texts, THE END, new game question) | exe, assets |
| `sound.c` | PC speaker effects from the program's tone lists; music: sequencer 0x171EE + SOUND.COM direct mode + own OPL2 model; output SDL (desktop) or AAudio (Android) | exe, SDL/AAudio |
| `main.c` | desktop front end (SDL2): window, mouse/keyboard/gamepad, intro/end loop, test modes | everything |
| `gentest.c` | `--gendump`, `--findseed` (generator checked against an original MAZE0.SAV) | gen |
| `port/android/src/android_main.c` | Android front end (NativeActivity, EGL/GLES2, touch + gamepad, AAudio) instead of `main.c` | everything except main/gentest |

## Original -> port

| Original | Port |
|---|---|
| step 0x08532, push 0x0868C, traps 0x0D05E, after-step jobs 0x04D54 | `game.c` `move_player`, `player_may_enter`, `push_robot`, `trap`, cell-change block in `game_update` |
| timer ISR 0x026D8 + main loop jobs 0x0A86C | `timer_tick` (18.2 Hz accumulator) |
| attack 0x04D26 / 0x06222 / 0x0B57E | `attack_start`, `attack_step`, `robot_attack` |
| fire 0x08DE8, hit 0x05EAC, destroyed 0x0B670 / 0x05EE6 | `fire` (crosshair on the drawn robot picture, original body/hot-spot rects) |
| click dispatch 0x07E40 and button handlers | `ui_click` |
| items 0x0D68A..0x0E9EC, rooms 0x0F03C.. | `game_use_item`, `game_room_activate`, `game_room_yes` |
| plotter 0x0AA1C / 0x0ABDC | `game_plot`, `draw_plotter` |
| floor generator 0x0279E / scripts | `gen_floor`, `run_maze_script` |
| intro 0x105CA, logo 0x10D8E, end 0x10736 | `seq_start` steps (`S_DISSOLVE`, `S_WIPE`, `S_TYPE`, ...) |
| speaker lists 0x14586, tones 0x1422C, music 0x171EE + INT 65h | `sound.c` |
| corridor pictures from HALL1/2 per step | `render.c` raycaster (deliberate change) |

## Frame loop

```
front end (main.c / android_main.c)
  events -> Input {move, strafe, turn, fire+aim, use, ...} and direct ui_click / ui_answer calls
  game_update(g, &in, dt)
      ui_update (message animation, timers)
      timer_tick at 18.2 Hz (robots, attacks, cooling, shield)
      movement with collision (doors need cards, rooms only through their door)
      cell change -> plot, push robot, trap, door sound, pick up an object, engagement
      fire, end states
  render_frame(g, fb)   = ui cockpit (320x200 indices -> 1280x800) + render_view (3D) + overlay
  present (SDL texture / GLES texture)
sound.c runs in the audio callback (own lock): speaker program + sequencer/OPL2
```

## States

```
start -> intro sequence (seq.c) -> game
game --(damage 131 or energy 0)--> end state 1/2 --> end sequence -> new game question -> game | quit
game --(computer room on the last floor with all data disks, REVERSE.md › Mission state)--> end state 3 --> end sequence -> new game
game --(disk menu QUIT / window closed)--> quit
```

## Deliberate differences from the original

- Right monitor: free 3D movement (raycaster) instead of step pictures; doors open when approached with the card.
- Controls: gamepad and touch in addition to the original mouse interface; centre fire finds the robot's
  height in the aimed column; hits up to the pursuit distance instead of only the cell in front.
- Walking over an object picks it up (port addition); the original click path stays.
- Robots keep their hit points between engagements (the original only tracks the engaged one).
- The robot push of 0x0868C does not duplicate robots; the copy protection is skipped.

## Tests (headless, `VIPER_MUTE=1`)

`--paneltest`, `--roomtest`, `--combattest`, `--plottest`, `--seqshots`, `--bench N`, `--smoke N`,
`--findseed`, `--musicwav`, `--sfxwav` – see `main.c`.

# Day of the Viper 3D

An unofficial reimplementation of **Day of the Viper** (Accolade / ArtisTech, 1989) for **Windows and Android**.
The same game, rebuilt in C from the reverse-engineered DOS program, with two changes:

1. The corridor view in the right monitor is **real-time 3D** (a raycaster that uses the original wall graphics)
   instead of the step-by-step pictures.
2. The **whole game can be played with a gamepad** – walking, aiming, every button and menu of the cockpit.
   Mouse and keyboard work as before, and on Android you can play by touch.

Everything else follows the original: the cockpit screen, the maze generator (it produces the same mazes as the
original from the same random seed), rooms, items, the 33 robot types with their hot spots, traps, plotter,
recorder, intro and endings, AdLib music and PC-speaker sounds. Press **Tab** to switch to the graphics, sounds,
intro and music of the **Amiga version** (needs the Amiga disk image).

**Classic view** (since 1.1): press **V** (gamepad: right stick click, or click the compass box above the
movement arrows) to play like in 1989 – one cell per step, quarter turns, and the right monitor drawn from the
original corridor pictures exactly as the original program composes them (DOS and Amiga pictures).

![Classic view, DOS pictures](assets/screenshots/08-dos-classic.png)

![DOS style](assets/screenshots/01-dos-corridor.png)
![Amiga style](assets/screenshots/02-amiga-corridor.png)

## You need the original game

No game files are included. You need your own copy of the **DOS version** (the folder with `VIPER.EXE` or
`ENEMY.PE`, `PICS`, `MAZES`, `GUARDS`, `MSGS`, `VIPER.MUS`, `ADLIB.DAT`), as a folder or as a ZIP of it.
For the Amiga style, also the **Amiga floppy image** (`.adf`, 880 KB).

**Windows:** unpack the release ZIP. Put your game folder (or its ZIP) and, if you have it, the `.adf` next to
`viper3d.exe` and start the game: it copies the files into the `Game` folder once. `viper3d.exe --check` shows
what was found. If you install it with Quiver, Quiver asks for the game folder and puts it into `Game`.

**Android (arm64, Android 8 or newer):** install the APK. Copy your game folder or ZIP (and the `.adf`) into
`Download` or `Documents`, start the app, tap the screen and allow *All files access*. The app finds the files
and copies them into its own folder once.

## How to play

GAR, a robot gone mad, has taken a base of five buildings with five floors each. You control the combat robot Viper.
Restart the defense computer of the base and you win.

1. **Find the access cards.** Blue, green, yellow, red, white: each opens the doors of its colour and of the ones before.
   The blue card lies on the first floor.
2. **Collect 25 data disks**, one in the terminal room of every floor. Walk in and the Viper takes the disk.
   Load it by using it. This needs the disk controller, which is broken at the start; a new one lies on floor 4 of building 1.
3. **Repair the computer interface** in the same way, or with a circuit repair module.
4. **Shoot GAR** on the last floor of building 5, upload the disks in the computer room next to him, then use a terminal room.

**Good to know**
* **Use a thing:** click its holding box twice. Gamepad: D-pad to the box, press A twice.
* **Switch the shield on!** It is off at the start, and from floor 4 on the robots hit hard. Click the button with the blue globe.
* **Every robot has a hot spot** that takes many times the damage. Aim at it with the mouse; with the trigger, turn until
  it is in the middle of the view.
* **Robots stand in your way.** You have to fight them.
* **Dark floors** need a photon emitter, switched on and in a holding box. The first one lies on floor 1 of building 2.
* **Storage rooms** open with a code. Use a COMBINATION note and it shows the code.
* **Communication rooms** show a message, a different one on every floor. They need the communicator chip, which lies on
  the first floor. The messages tell the story and explain some weapons and traps. You can win without them.
* **Save often:** disk button, then SAVE.

Every new game places rooms, robots and things anew.

## Controls

| | Gamepad | Keyboard / mouse |
|---|---|---|
| walk, strafe | left stick | W A S D |
| turn | right stick | Q / E, arrows, or drag with the right mouse button |
| fire | RT (centre of the view, hits the hot spot when it is there) | Ctrl (centre), or left click on the target with the weapon on |
| use a room | A | Space, or click on the room picture |
| weapon / scanner / plotter | B / X / Y | click the buttons (F weapon, M plotter) |
| disk menu, pause | Back, Start | click the disk button, P |
| cockpit mode (every button and menu) | LB or D-pad, then D-pad / stick to choose, A click, X name, B back; right stick moves the pointer, RT fires at it (hot spots) | left click = press, right click = name |
| DOS / Amiga style | left stick click | Tab or F9, or click / tap the `BLDG#` box (top left) |
| 3D / classic view | right stick click | V, or click / tap the compass box |
| fullscreen | | F11 or Alt+Enter |
| quit (asks first) | | Esc |

Walking over an item picks it up into the first free box. Access cards work by themselves, as in the original.

## Building

* **Windows:** MSYS2 UCRT64 with `mingw-w64-ucrt-x86_64-gcc`, `-sdl2-compat` (SDL2 on SDL3) and `-zlib`, then
  `sh port/build.sh`. Output: `port/build-win/viper3d.exe` with `SDL2.dll`, `SDL3.dll`, `libiconv-2.dll`.
* **Android:** Android SDK with NDK 29.0.14206865, build-tools 35 and platform 35, JDK 17:
  `ANDROID_HOME=... JDK_HOME=... sh port/android/build-apk.sh` (no Gradle).

## Reverse engineering

`REVERSE.md` holds the findings (file formats, generator, palette, combat, rooms, the Amiga version's graphics,
sound and intro), `labels.csv` the named addresses, `docs/` the architecture of the original program and of the
port, `tools/` the Python analysis tools and `ghidra/` the Ghidra scripts used. The port reads the original
program's tables from your copy at runtime; nothing of the game is part of this repository.

## How it was made

Made by Oliver Grosche (olivergrosche) with **Claude (Anthropic) as an AI assistant**: the reverse engineering,
the C code and most of the documentation were written largely by the AI, directed and play-tested by the owner.

## Status

1.1.5: the things in the storage rooms lie in the shelf. 1.1.4: compared with the original routine by routine, 18 differences in the rules removed, room screens like the original. 1.1.3: the game can be won; up to 1.1.2 the 25
data disks could not be taken. Three tests guard this now: a test player that plays the whole mission by the rules
(`viper3d --missiontest SEED[,SEED...] [fight] [3d] [rt] [hints] [save]`), checks for the rules that were wrong (`port/tests/rules.sh`)
and the real program played with an artificial gamepad (`port/tests/padplay.sh`). Bug reports are welcome (issues).

## Legal

This is an unofficial fan project, not affiliated with or endorsed by the rights holders of *Day of the Viper*.
The code of this project is under the MIT license (`LICENSE`); the bundled libraries are listed in
`THIRD-PARTY.md`. The icon and the screenshots show the original game's graphics and are used only to identify
the game.

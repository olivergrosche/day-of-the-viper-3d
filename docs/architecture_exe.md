# Day of the Viper (DOS) – architecture of the original program

Reference binary: `bin/viper_orig.exe` = `ENEMY.PE` unpacked (EXEPACK) by `tools/decompress.py`.
Addresses: linear `0xLLLLL` in the load image (load segment 0), `SSSS:OOOO` as in the relocation table,
`DS:0xXXXX` in DGROUP (DS = 0x18D4, linear 0x18D40). All names in `labels.csv`; the full decompiled code
comes from `sh ghidra/run_ghidra.sh` (`ghidra/out/viper_decomp.c`). Findings and data formats: `REVERSE.md`.

## Binary layout

| Segment | Linear | Contents |
|---|---|---|
| 0000 | 0x00000 | screen and panel drawing, text output (`f_0101E` print, `f_0195A` message, fill/line `f_01D9E`/`f_01B58`), floor loader `0x002A6`, MSGS loader `0x00D6C` |
| 0299 | 0x02990 | `main` 0x02998, `game_init` 0x02A3A (loads MAINSCRN/OBJS/ROOMS/HALL1/HALL2), timer ISR 0x026D8, engagement 0x04A4E / 0x04DFA, step-time jobs 0x04D54, B.U.D. light 0x04D9A |
| 051F | 0x051F0 | right monitor: corridor/room view, robot frames 0x060A4 / 0x06148, attack animation 0x06222, hit blast 0x05EAC, destruction 0x05EE6, left monitor 0x0666A |
| 07E4 | 0x07E40 | click dispatcher 0x07E40 (54 hotspots), buttons (weapon 0x08D42, plotter 0x08986, scanner 0x08AA0, disk menu, circuit, shield 0x0924E, pause 0x0831E), step 0x08532, push robot 0x0868C, coordinates 0x08236, fire 0x08DE8 |
| 0A9E | 0x0A9E0 | plotter 0x0AA1C / 0x0ABDC, main input loop 0x0A86C, robots (pursuit 0x0AEFC, attack 0x0B57E, destroyed 0x0B670), gauges (energy 0x0B7B0, damage 0x0BA32/0x0B956, heat 0x0BB48/0x0BAE6, shield 0x0BC30), sound wrappers 0x0BF86..0x0C094, items 0x0C3A4.. |
| 0CD7 | 0x0CD70 | traps 0x0D05E, item handlers 0x0D68A..0x0E9EC, rooms 0x0F03C.. (shuttle 0x0F0C6, turbolift 0x0F1CE, power, repair 0x0F42A, security 0x0F9FC, computer 0x0FB6A) |
| 0E?? / 0F?? | | floor generator 0x0279E/0x0280A + maze scripts (REVERSE.md › Floor generator) |
| 105C | 0x105C0 | intro 0x105CA, logo 0x10D8E, copy protection 0x10A00, end 0x10736, sequence waits 0x1145C, music start 0x11398 / stop 0x1143A |
| 117E | 0x117E0 | 72.8 Hz timer (INT 8) 0x117F6 / handler 0x11864 |
| 11A1–1422 | | picture loader `load_sdw` 0x11A18, page copy and dissolve (0x12A16, 0x12A98 -> 0x12B23), graphics primitives (style, moveto, blits 0x14DEA), PC speaker tone 0x1422C |
| 144F | 0x144F0 | PC speaker tone lists (INT 61h at 72.8 Hz) 0x144F9 / 0x14586 |
| 1515 | 0x15150 | Microsoft C 5.x runtime: startup 0x15168, stdio, string, `rand`/`srand` (0x1669A/0x16688) |
| 16F3–1762 | 0x16F30 | music driver: device choice 0x16FDE (MT-32 / AdLib SOUND.COM / CMS / Tandy / speaker), timbre files 0x17168, sequencer 0x171EE, AdLib calls 0x17409.. |
| 1775 | 0x17750 | far data: hotspot table (0x077A, 57 records), item table (0x07AC), room table (0x0EB6), robot table (0x112A, 32 bytes x 33), weapon (0x0086) and shield (0x00A8) tables, box loot tables (0x0036, 0x006E), end-sequence frame tables (0x04F2/0x052A) |
| 18D4 | 0x18D40 | DGROUP: strings, font (DS:0x4EC0, 5x5 glyphs), typed texts (DS:0x1E10..), sound lists (DS:0x6F70..), maze cells (DS:0x8760, 39x21 words, column-major), BSS, stack |

## Call graph (entry points)

```
crt0 0x15168 -> main 0x02998
  ├─ game_init 0x02A3A ── load_sdw (MAINSCRN, OBJS, ROOMS, HALL1/2), panels, chips
  ├─ intro 0x105CA ── music_start 0x11398 ── logo 0x10D8E (dissolve 0x12B23, streak) ── TITLE
  │                 ── PANDW/PANUP texts 0x01374 ── copy protection 0x10A00 (skipped by the port)
  ├─ new game: randomize (8 rand calls) ── load_floor 0x002A6 ── gen_floor 0x0279E/0x0280A (first visit)
  └─ main loop 0x0A86C (until quit / end state)
       ├─ timer jobs (counters from ISR 0x026D8, 18.2 Hz):
       │     pursuit 0x0AEFC (46 ticks) · attack 0x04D26 -> 0x06222 / 0x0B57E (21 ticks)
       │     cooling 0x0BAE6 · shield recharge 0x0BC30
       ├─ input: mouse/keys -> click_dispatch 0x07E40 -> button handlers (07E4/0A9E/0CD7)
       │     arrows -> step 0x08532 (bump / door + card / push robot 0x0868C) -> view 0x03F1E
       │     right monitor click with weapon -> fire 0x08DE8 -> blast 0x05EAC / destroyed 0x0B670
       │     holding boxes -> object_click 0x0720C -> item handlers (0x0D68A.., traps 0x0D05E on steps)
       ├─ after a step 0x04D54: traps, plot 0x0A9EA, engagement 0x04A4E, sensor 0x0B39C, energy per step
       └─ end states -> end 0x10736 (texts, THE_END, new game question)
INT 8 (72.8 Hz while music/effects run) 0x11864 -> sequencer 0x171EE + speaker lists 0x14586
```

## One step of the game (the original is turn-based in space, real-time in time)

1. A click on an arrow (or the keyboard equivalent) calls `step 0x08532` with the heading.
2. Wall: bump tone (40 Hz). Door: needs a card of at least its colour (`0x0B35A`), else ACCESS DENIED;
   passing a door moves two cells (into the room). A robot on the target cell is pushed away (`0x0868C`).
3. The Viper's cell changes (DS:0x9DA4 column, DS:0xA08C row); the view is redrawn (`0x03F1E`, coordinates
   box `0x08236`), then `0x04D54`: trap on the cell (`0x0D05E`), plotter (`0x0A9EA`), engagement of a
   neighbouring robot (`0x04A4E`), energy every 11 steps (`0x09F2C`).
4. In the background the timer counters drive robot pursuit and attacks, weapon cooling and shield recharge.

## Data flow

- Files: `MAZES\MAZEn.SDW` (templates) -> per game `MAZEn.WK` (cells + 22 state words) -> `MAZEn.SAV` on save;
  `PICS\*.SDW` (RLE pictures, EGA indices), `GUARDS\GUARDn.SDW` (robot sheets), `MSGS\MSGn` (floor texts),
  `VIPER.MUS` + `ADLIB.DAT` / `MT32.DAT` / `CMS.DRV` (music).
- State: maze cells (DS:0x8760) hold walls/doors/rooms, items, robots (type slot), plotted and dark bits; the
  Viper (position, heading, energy, damage, temperature, shield, inventory, circuit board) in DGROUP
  variables (REVERSE.md › Floor state, Mission state). Only the engaged robot has hit points (DS:0xA44A).
- Randomness: MSC `rand` (seed * 0x343FD + 0x269EC3); the generator, items and combat all draw from it.

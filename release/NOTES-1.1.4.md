After 1.1.3 the whole port was compared with the original program, routine by routine. 18 differences in the rules are gone, and the screens in the rooms look like the original.

**You will notice**
* **The trigger of the gamepad now hits hot spots.** Before, it only ever hit the body, and the test player never got past floor 4 that way. Turn until the hot spot is in the middle of the view.
* **Robots stand in your way in the 3D view**, like in the original and in the classic view. Before, you could walk right through them.
* **Gamepad:** with a thing chosen, the D-pad now also reaches the floor, so you can put things down. When the game asks YES or NO, the pointer starts on YES and A answers at once.
* **A new section "How to play"** in the README: what to do, in which order, and why the shield matters.
* **The messages in the communication and terminal rooms** are typed letter by letter like in the original. Before, the screen stayed empty for some seconds, and a disk on the floor covered the text. A or Space ends the message.
* **Amiga graphics:** message screen, keypad and floor buttons were 8 pixels too far to the left. Now they fill the monitor, with the lettering and colors of the Amiga version.

**Also fixed**
* Things in dark rooms can be taken without a lamp, if you click where they lie.
* Toxic waste in a storage cubicle no longer hurts you when you click it twice. Things in cubicles can only be moved.
* A chosen thing is let go when you walk on. Before, things could fly into a box from far away.
* The keypad of a storage room works in the dark and from any side.
* The key opens a locked box on the floor, and a locked box tells you that it needs a key.
* The bola bomb can finish GAR.
* Krellian sphere and security activator are kept when there is no robot left on the floor.
* A pause ends with any click, and a click during the pause does nothing else.
* A broken shield element switches the shield off.
* A mine inside a room goes off.
* The computer names every building with missing disks, one after the other.
* The beacon activator also works from inside a room.
* Clicking YES twice no longer changes the view.
* The energy and damage gauges tell their number when you click them, and the scanner warns when energy is low.
* Clicks just below the middle of the right monitor were ignored.

**How it was checked**
A test player played the whole mission by the rules, walking freely in 3D with every robot on the floors. It won every game when it aimed at the hot spots. With nothing but the trigger held at the middle of the robots it collected all 25 disks in every game and lost 4 of 8 to GAR himself. In 8 games it also read the messages on all 25 floors. Most fixes have their own automatic check, and the real program was tried with an artificial gamepad. What is still missing is a human who plays it from start to end. Reports are welcome!

Saved games from 1.1.x keep working.

**You need your own copy of the DOS game**, no game files are included (see the README).

* **Windows**: `DayOfTheViper3D-1.1.4-windows-x64.zip`: unpack over the old version or into a new folder.
* **Android** (8+, arm64): `DayOfTheViper3D-1.1.4-android-arm64.apk`: installs over older versions, your data stays.

SHA-256:
    2cc690a1cbc424e0202cef95d8a0ce80a72f609046a34cb706c60cee6856ec6e  DayOfTheViper3D-1.1.4-windows-x64.zip
    ba1b969de5ad69cd284648c26a7b0f7c3373995ff27ddaff305e90d7e4656d74  DayOfTheViper3D-1.1.4-android-arm64.apk

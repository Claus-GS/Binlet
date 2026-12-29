# Binlet

![Six rolled-up bins on the desktop](docs/bins-closed.png)

![An open bin with three icons on the desktop, above rolled-up bins](docs/bins.png)


Groups your desktop icons into bins, on Windows 10/11, at next to no cost when you are not touching them.

## Use
1. Put `Binlet.exe` somewhere permanent (not Downloads or the desktop), then open it.
2. Drag a box on the desktop with the left button. Around icons, it offers to put them in a new bin; on an empty part, it offers an empty bin. Or click the Binlet icon by the clock and choose "New bin...".
3. Drag desktop icons into a bin.

- **Icon by the clock:** New bin, Open (everything in every bin, also from the keyboard), Hide all bins, Undo last move, one-click open, Start with Windows, Put everything back and exit, Exit. Windows 11 may hide the icon behind the `^` arrow; drag it onto the taskbar to keep it in view.
- **Bins:** drag the title to move, an edge or corner to resize; both line up with nearby bins. Double-click the title to roll up, wheel to scroll. Rest the mouse on a rolled-up bin to open it; double-click its title to keep it open. Right-click for Rename, Rolled up, Color, Sort by name, Remove and more.
- **Icons:** double-click to open. Drag within a bin to put them in your own order, out to the desktop, or to another bin. Right-click for the Windows menu, plus "Move back to desktop". Rest the mouse on a cut-off name to read all of it.
- Each arrangement of monitors keeps its own places. Binlet follows Windows contrast themes.
- Menus and boxes close as soon as you click anything else.

## Where things go
Each bin is a real folder in `%USERPROFILE%\Bins`. Desktop icons dropped in are **moved** there;
anything dropped from elsewhere only gets a shortcut. Binlet never deletes or overwrites a file: if a name is taken, the item gets a number.
Icon pictures, icon order and the undo note are in `%LOCALAPPDATA%\Binlet`.

- If OneDrive backs up your desktop, files in bins are no longer in that backup. Binlet says so before the first move.
- Some icons belong to every account on the PC. Moving one takes it off everyone's desktop, and Windows asks for permission first.

To uninstall: choose "Put everything back and exit...", then delete the exe and those two folders.

## Limits
- Recycle Bin, This PC and Store apps dragged from the Start menu can't be put in a bin.
- Hidden files stay on the desktop.
- Windows picks the spot when an icon goes back to the desktop.
- 60 bins at most. Undo covers the last action only.

## Build and test
The app name, the word "bin" and the folder name are defines at the top of `src/binlet.c`.
`src/build.sh` needs mingw-w64. Build `test/t.exe` (`x86_64-w64-mingw32-gcc -municode -O1 -static test/t.c -o test/t.exe -lpsapi -lgdi32`), run `test/box.sh setup.sh` and `test/build-sel.sh` once, then `test/all.sh <suites>` run the suites under Wine on Linux,
sandboxed as a user called `tester`. Never run them outside that sandbox.
`store/pack.sh` makes the Microsoft Store package. Its name and publisher are placeholders.

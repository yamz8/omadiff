# Omadiff

![Two copies of a crowded painting side by side, with a box around each of the five places they differ](screenshot-images.png)

Bruegel's *Children's Games*, and a copy with five small changes.

Show the difference between two files, pictures or text, side by side.

Choose a file for each side, drag files onto the window, paste one with Ctrl+V (a copied file, a picture, or text), or start it with the two paths (`omadiff before.png after.png`). The originals are never modified.

Pictures open on Highlight: a box around each difference, with the rest of the picture dimmed. N zooms in on the next difference in both pictures at once, P goes back, and Escape shows the whole picture again. The mouse does the same by hand: scroll to zoom, drag to move, click a box to go to it.

![Both pictures zoomed in on one difference: a red coat that is green in the copy](screenshot-zoom.png)

B changes the view, and the header names the one you are in. Side by side shows the pictures as they are, Changes only hides everything that matches, and Wipe slides a split with Left and Right. T changes how different a pixel must be to count: the normal setting ignores compression noise, loose ignores small shifts in colour, and exact counts every pixel. Ctrl+S saves both pictures, as marked on screen, as one PNG in your Pictures folder.

PNG, JPEG, GIF, WebP, BMP and TIFF work. An SVG stays text, so the markup is what you compare. A file with more than one frame shows the first, and says so.

![Omadiff showing a line-by-line difference](screenshot.png)

Two text files are compared line by line. Lines that match sit next to each other. A changed word is marked, a removed line is only on the left, and an added line is only on the right. Saving either file in another program updates the difference. B hides the lines that match, so only the changes are left. W ignores changes in spacing, and Ctrl+C copies the change under the cursor as `-` and `+` lines.

A file over 8 MB, a directory, or a file that isn't text is reported in the window rather than shown as garbage.

Omadiff follows the desktop's theme, text size, and language, including right to left.

## Keys

| Key | Action |
| --- | --- |
| 1 | Choose the first file |
| 2 | Choose the second file |
| Space | Choose a file, or the next difference |
| N | Next difference |
| P | Previous difference |
| Escape | Show the whole picture |
| B | Next view |
| Left / Right | Move the wipe |
| Down | Move down a line |
| Up | Move up a line |
| Scroll / Drag | Zoom and move a picture |
| T | How different a pixel must be |
| W | Ignore changes in spacing |
| Ctrl+V | Paste a file, picture or text |
| Ctrl+C | Copy the difference |
| Ctrl+S | Save the marked pictures |
| S | Swap the files |
| R | Reload the files |
| ? | Show or hide the shortcuts |
| Q | Quit |

## With git

`omadiff notes.txt`, with one file, compares it with its last commit. To use Omadiff for `git difftool`:

```sh
git config --global difftool.omadiff.cmd 'omadiff "$LOCAL" "$REMOTE"'
git difftool --tool omadiff
```

## Without a window

`omadiff check` compares two files and prints what it found, for scripts, tests and agents. It exits 0 when they match, 1 when they differ, and 2 when they can't be compared.

```sh
omadiff check before.png after.png
# 17050 pixels differ in 5 places

omadiff check --json --save marked.png before.png after.png
```

`--json` prints the counts and, for pictures, a box around each difference in the picture's own pixels. `--save` writes both pictures with the differences marked. `--tolerance 0` counts every changed pixel (the default is 24, out of 255), and `--ignore-whitespace` does for text what W does in the window.

`omadiff --help` prints usage.

## Install

Omadiff is made for [Omarchy](https://omarchy.org), which already has what it needs: CMake, a C++ compiler, and Qt 6 (`qt6-base`, `qt6-declarative`, `qt6-svg`, and `qt6-imageformats` for WebP and TIFF).

```sh
git clone https://github.com/yamz8/omadiff
cd omadiff
bin/build
cmake --install build --prefix ~/.local
```

It is then in the app launcher (`Super + Space`). `bin/test` runs the tests.

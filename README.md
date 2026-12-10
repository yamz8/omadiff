# Omadiff

![Two copies of a crowded painting side by side, with a box around each of the five places they differ](screenshot-images.png)

Bruegel's *Children's Games*, and a copy with five small changes.

Show the difference between two files, pictures or text, side by side.

Choose a file for each side, drag files onto the window, or start it with the two paths (`omadiff before.png after.png`). The originals are never modified.

Pictures open on Highlight: a box around the difference, and the pixels inside stay readable. Changes only hides everything that matches. Wipe slides a split with Left and Right. B cycles the views, and `?` lists them.

PNG, JPEG, GIF, WebP, BMP and TIFF work. An SVG stays text, so the markup is what you compare. A file with more than one frame shows the first, and says so.

![Omadiff showing a line-by-line difference](screenshot.png)

Two text files are compared line by line. Lines that match sit next to each other. A changed word is marked, a removed line is only on the left, and an added line is only on the right. Saving either file in another program updates the difference. B hides the lines that match, so only the changes are left.

A file over 8 MB, a directory, or a file that isn't text is reported in the window rather than shown as garbage.

Omadiff follows the desktop's theme, text size, and language, including right to left.

## Keys

| Key | Action |
| --- | --- |
| 1 | Choose the first file |
| 2 | Choose the second file |
| Space | Choose a file, switch picture, or the next difference |
| B | Next diff view |
| ? then Up, Down, Return | Choose a diff view |
| Left / Right | Move the wipe |
| N | Next difference |
| P | Previous difference |
| Down | Move down a line |
| Up | Move up a line |
| S | Swap the files |
| R | Reload the files |
| ? | Show or hide the shortcuts |
| Q | Quit |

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

# Omadiff

![Omadiff showing a line-by-line difference](screenshot.png)

Show the difference between two files, side by side.

Choose a file for each side, or start it with the two paths (`omadiff morning.txt evening.txt`). Lines that match sit next to each other. A changed word is marked, a removed line is only on the left, and an added line is only on the right. Saving either file in another program updates the difference. The originals are never modified.

A file over 8 MB, a directory, or a file that isn't text is reported in the window rather than shown as garbage.

Pictures open on Highlight: a box around the difference, and the pixels inside stay readable. The size stays under each picture, and the icons on that line switch the view. Changes only hides everything that matches. Wipe slides a split with Left and Right.

![Two pictures, with the pixels that differ marked](screenshot-images.png)

PNG, JPEG, GIF, WebP, BMP and TIFF work. An SVG stays text, so the markup is what you compare. A file with more than one frame shows the first, and says so.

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

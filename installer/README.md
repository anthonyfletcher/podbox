# The PodBox Installer's lists

The PodBox Installer reads these files from `master` each time it lists
themes or games, so a pushed change reaches every installer within a few
minutes, without a release.

| File | Offered to |
| --- | --- |
| `themes-320x240.ini` | iPod Classic, iPod Video, HiFi Walker H2, AIGO Eros Q, Surfans F20 |
| `themes-220x176.ini` | iPod photo |
| `themes-160x128.ini` | iPod 4G |
| `themes-138x110.ini` | iPod mini |
| `games.ini` | every player with the Arcade: all but the iPod mini and the H2 family |

Keep these addresses as they are: every installer already downloaded reads
them here.

## An entry

```ini
[jive]
name=Jive
author=James Stevenson
version=20261202
size=3141426
archive=https://github.com/anthonyfletcher/podbox-themes/releases/download/latest/jive.zip
image=https://raw.githubusercontent.com/anthonyfletcher/podbox-themes/master/jive/ss_1.png
about=Licensed under CC BY-SA 3.0.
```

- **The section name** (`[jive]`) is the entry's key. Keep it once chosen.
- **`name`** is shown in the list, and is what the player's install log
  records it under, so renaming an entry makes the installer treat it as new.
- **`version`**: raise it whenever the zip changes. The installer marks an
  installed theme or game whose version differs as an update, and ticks it.
  The date it changed is the simplest value.
- **`size`** is the download's size in bytes, shown before the download.
- **`archive`** is a theme's zip, which unpacks onto the root of the player,
  so its files sit under `.rockbox/themes/`, `.rockbox/wps/` and the rest.
  For a game it is the cart itself, `<name>.pbg`, which is copied into
  `Games/` at the player's root.
- **`image`** is the picture shown beside the description, and **`about`**
  the description itself.
- A value containing a comma must be in double quotes, or only the part
  before the comma is read.
- `archive` and `image` may also be paths, which are read under this folder
  (`image=previews/jive.png` is `installer/previews/jive.png`). Keep zips out
  of this repository: publish them as release assets and give the full URL.
- Leave the `[error]` section at the top: the installer refuses a list
  without it.

## Before listing something from a discussion

A listed theme or game is redistributed to everyone who installs it. Before
adding one:

1. Have the author's permission, and a licence that allows redistribution,
   for it and for everything it carries: a theme's fonts above all.
2. Link a tagged release: the author's own, or a copy in a repository of
   yours (a theme in podbox-themes) with its licence text. Never link to the
   discussion's attachment: it can move, and its author can change it under
   the same address.
3. Check it on the screen it is listed for. A theme drawn for 320x240 goes on
   `themes-320x240.ini` only.

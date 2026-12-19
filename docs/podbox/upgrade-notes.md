- Vinyl has moved to a submenu of its own, **Sound Settings > Effects >
  Vinyl**, where its switch is now called **Record Sound**. Your setting is
  kept.
- With **Headphone Correction** on, the player works out its fit of your EQ
  and the correction again once after updating, which takes a few seconds in
  the background.
- The **Playback Report** reads your whole listening history once more the
  first time you open it after updating. Songs of the same name by the same
  artist on different albums are now counted apart.
- Dialogs have a new look: rounded corners, a soft shadow, the heading inside
  the box, and the colours of the built-in screens such as the EQ. **Yes** is
  now the right-hand button and **No** the left, as **OK** and **Cancel**
  already were. A theme that sets its own dialog colours keeps them.
- Choosing a setting's value, a theme option or a button's action now opens
  a small card over the menu, with a dot on the one it was at, instead of a
  screen of its own. **Select** keeps the value you scroll to and **Menu**
  puts the old one back, as before.
- `database_pb.exe` now joins accents to their letters the way the player
  does. If a library built on a computer shows an artist or album twice, the
  same name spelled two ways, run `database_pb.exe --rebuild` once.
- Scrim and iClassic Square now draw the radio's tuner (`Playlists > Radio`).
  Load your theme again from `Settings > Appearance > Load Theme` to have it;
  until then the radio uses its plain built-in tuner.
- The first art cache pass after updating works out every album's colours
  from the pictures already cached, a few minutes in **Background Tasks**.
  After that, dynamic colours change with the track without reading the
  disk.
- This update fixes a fault that could lose changes the player made to its
  disk: a file it deleted, renamed or wrote could keep its old name or size,
  or share space with another file. Thumbnails and the database suffered
  most. Damage from before the update stays until it is repaired: check the
  disk once on a computer (`chkdsk /f` on Windows, First Aid on a Mac), then
  run **Rebuild Art Cache**.
- The **Database Log** no longer lists every file a scan looks at, which
  filled its five files within a minute on a large library. It keeps the
  database's loads, scans and rebuilds, and each file a scan could not read.
- **Edit Main Menu**, **Edit Music Menu** and **Context Menus** are now
  together under **Settings > Appearance > Menus > Edit Menus**, the first two
  as **Main Menu** and **Music**. Rows you
  hid from a context menu stay hidden. Holding **Select** on a row in a
  context menu now offers **Hide** first, then the row's usual choices such
  as **Explain**, and a menu editor's **Reset to Default** puts back the
  menu's own rows rather than showing every one.
- The rows at the top of **Playlists** (Radio, Moods, On Repeat and the rest)
  and of **Books** can now be hidden or moved: hold **Select** on one, or use
  **Edit Menus > Playlists** and **Books**.
- **Music**, **Audiobooks** and **Podcasts** rows can now be moved as well as
  hidden, the same way. Rows you hid in Music stay hidden, and now stay so
  when you change language or edit your own `tagnavi_user.config`.
- **System**, **Moods** and **Journeys** can be reordered and have rows
  hidden too. Music rows you put on the main menu are now remembered by name,
  so editing `tagnavi_user.config` no longer moves them onto other rows.
- **Settings > Search** finds screens of settings by name as well as single
  settings: "menus" finds **Edit Menus**.
- A theme whose conditionals nest more than 16 levels deep no longer loads.
  The themes that ship nest at most 5. A theme author sees the depth on
  **Debug > Skin memory** and as a warning in the Theme IDE.
- The iClassic themes now draw the iPod's scroll bar beside a list too long
  for the screen, and Scrim draws its own when **Settings > Appearance >
  Interface Elements > Scroll Bar** is on. Load your theme again from
  `Settings > Appearance > Load Theme` to have it: loading an iClassic theme
  turns Scroll Bar on, loading Scrim turns it off. With it on, text boxes
  such as **Explain** show their own bar as before.
- A saved playlist now keeps each change as you make it: removing, moving
  or shuffling tracks writes the file at once, and leaving no longer asks
  whether to save. Its menu has a new **Remove Missing Tracks**, which takes
  out every track whose file has been moved, renamed or deleted.
- Names that start with an accented letter now sort with the plain letter:
  **Álvaro** beside **Alvaro** rather than after **Z**, in every list and
  in the letter jumps of Cover Flow. The **Artists**, **Albums** and other
  library lists take the new order once you run **Rebuild Database** (your
  play counts and ratings are kept); until then they keep the old one.

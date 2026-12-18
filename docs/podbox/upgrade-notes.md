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

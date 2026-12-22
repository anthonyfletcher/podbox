- `database_pb.exe` now joins accents to their letters the way the player
  does. If a library built on a computer shows an artist or album twice, the
  same name spelled two ways, run `database_pb.exe --rebuild` once.
- The first art cache pass after updating works out every album's colours
  from the pictures already cached, a few minutes in **Background Tasks**.
  After that, dynamic colours change with the track without reading the
  disk.
- The iClassic themes now draw the iPod's scroll bar beside a list too long
  for the screen, and Scrim draws its own when **Settings > Appearance >
  Interface Elements > Scroll Bar** is on. Load your theme again from
  `Settings > Appearance > Load Theme` to have it: loading an iClassic theme
  turns Scroll Bar on, loading Scrim turns it off. With it on, text boxes
  such as **Explain** show their own bar as before.
- A saved playlist now keeps each change as you make it: removing, moving
  or shuffling tracks writes the file at once, and leaving no longer asks
  whether to save. A playlist longer than **Max Files in Playlist**, or one
  with `#EXTINF` lines such as most `.m3u8` files from a computer, still
  asks, since saving it would cut it short or lose those lines. Its menu has a new **Remove Missing Tracks**, which takes
  out every track whose file has been moved, renamed or deleted.
- Names that start with an accented letter now sort with the plain letter:
  **Álvaro** beside **Alvaro** rather than after **Z**, in every list and
  in the letter jumps of Cover Flow. The **Artists**, **Albums** and other
  library lists take the new order once you run **Rebuild Database** (your
  play counts and ratings are kept); until then they keep the old one.
- **Turn Off After Sleep** no longer has **Auto**: it is now only a time,
  24 hours if it was on Auto. The new **Turn Off After Using**, beside it
  in **Settings > Battery & Power**, switches the player off once
  a sleep has used that much of the battery, 5 % unless you change it;
  whichever comes first wins. The iPod Video, 4G, photo and Classic now
  sleep at a far lower power, so a sleep lasts much longer than before.

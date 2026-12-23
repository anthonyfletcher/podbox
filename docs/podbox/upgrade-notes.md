- Holding Select on the radio now opens a menu for the song on air, with
  **Stations** at the top to reach your presets; between stations it still
  opens them straight away. **Select + Play** now works on the radio too,
  and **Set Song Rating** is a new choice for it. The menu's rows are set
  in **Settings > Appearance > Menus > Edit Menus > Context Menus > Radio
  Menu**.
- The moods **Dark**, **Bright** and **Punchy** choose different music:
  Dark now finds gloomier tracks rather than merely dull ones, Bright
  happier ones, and Punchy energetic ones rather than relaxed. A track's
  key is also worked out differently, so **Sound Properties** may show a
  different key for some tracks, and Dark, Bright, Melancholy and
  Uplifting use major and minor better. Nothing needs rescanning, but
  **Rebuild Sound Analysis** (in **Settings > Library > Maintenance**), or
  `soundscan.exe -r` on a PC, now also listens to the bass, which names the
  key correctly for more tracks. It is optional.
- **Turn Off After Sleep** no longer has **Auto**: it is now only a time,
  24 hours if it was on Auto. The new **Turn Off After Using**, beside it
  in **Settings > Battery & Power**, switches the player off once
  a sleep has used that much of the battery, 5 % unless you change it;
  whichever comes first wins. The iPod Video, 4G, photo and Classic now
  sleep at a far lower power, so a sleep lasts much longer than before.
- The iPod Video and the Classic now play video, and a **Videos** row joins
  the main menu once the first video is found: Movies, TV Shows, Music
  Videos and Video Podcasts, with posters. Videos must be H.264 Baseline; the
  Video guide (`docs/podbox/video-guide.md`) has the conversion. Menu now leaves a video,
  where you left it, instead of opening a menu.
- **Sleep Timer**, **Shut Down** and **Reboot** have moved out of Settings
  to **Power** on the main menu's **System** screen, beside a new **Sleep**. On the Now Playing and radio
  screens, hold Select and choose **Power** for the Sleep Timer, Sleep and
  Shut Down. If you had hidden Sleep Timer from either menu, hide Power
  instead in **Settings > Appearance > Menus > Edit Menus > Context Menus**.
- **Album Covers'** 3D view now moves the way the iPod Classic's own
  Cover Flow does. **Scroll Speed**, **Wheel Glide** and **3D
  Transition Speed** are gone from its settings: the motion is fixed,
  and the flat view keeps the old Scroll Speed default.
- **Spun** builds its listening index again from your play history the
  first time it opens after this update, which takes a moment once.
- A theme's `fms: -` now means the radio's built-in tuner. A theme you
  saved yourself with **Save Theme Settings** may hold that line; delete
  it to use the theme's own radio screen again.
- **Room** and **Vinyl** sound the same whatever the file: Room's
  reflections are a little stronger on MP3, FLAC and ALAC than before,
  and Vinyl's noise is quieter on 16-bit files and much quieter on Ogg
  Vorbis, where it could crackle at full volume.
- **Predictable** and **Weekly** decade and genre mixes choose a new order
  once; from then on each repeats as before.

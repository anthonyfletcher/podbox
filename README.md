<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/podbox/images/logo/podbox-horizontal-on-dark.svg">
    <img src="docs/podbox/images/logo/podbox-horizontal-auto.svg" alt="PodBox" width="300">
  </picture>
</h1>

**PodBox is Rockbox, reworked for the iPod Classic, iPod Video and iPod photo, and for the
greyscale screens of the iPod 4G and iPod mini. It runs on the HiFi Walker H2 too.** Album covers and artist
photos sit beside every list, and the whole interface takes its colours from whatever is
playing.

It goes further than the iPod ever did: build playlists from how your music actually sounds,
tune across your library as radio stations on an FM dial, look back on a year of listening,
read lyrics as they are sung, keep your place in every audiobook, read eBooks, and play games
made for the click wheel - all on the player.

<a href='https://ko-fi.com/P3J3200FZY' target='_blank'><img height='36' style='border:0px;height:36px;' src='docs/podbox/images/support_me_on_kofi_dark.png' border='0' alt='Buy Me a Coffee at ko-fi.com' /></a>

**[Features](#features) · [Install](#installation) · [Library setup](#setting-up-your-library) ·
[First run](#first-run) · [Themes](#installing-themes) · [Connectivity](#connectivity) ·
[Help](#reporting-a-problem)**

# Quick start

1. Check you have an iPod Classic (6th or 7th generation), an iPod Video (5th or 5.5th
   generation), an iPod photo or color, an iPod 4G with a greyscale screen, or a
   first-generation iPod mini, with the Rockbox bootloader installed
2. Coming from Rockbox or RockPod? Read [what changes](#coming-from-rockbox-or-rockpod) first
3. Download your iPod's zip from the
   [latest release](https://github.com/anthonyfletcher/podbox/releases/tag/latest): see the
   [iPod install guide](docs/podbox/ipod-install-guide.md) for which
4. Unzip it into the root of the iPod's disk, so that the `.rockbox` folder sits alongside your
   music, and eject

On a HiFi Walker H2, follow the [H2 guide](docs/podbox/h2-guide.md) instead.

---

# Features

## Appearance

<img src="docs/podbox/images/ss_grid_art_colours.png" alt="Screenshot"/>

The interface re-colours itself from the art of what is playing. PodBox starts on
[Scrim](themes/scrim/README.md), a new original theme built around it, with art filters, translucent
panels and a spectrum visualiser. It comes in two variants with different Now Playing screens.
[iClassic Square](themes/iclassic_square/README.md), styled after the iPod classic, comes too.

> **Want another look?** See [Installing themes](#installing-themes)

Features include: **dynamic colours, menus you arrange yourself, a choice of art and button actions on Now Playing, title trimming, themed dialogs, and multi-row selection**

<details>
<summary>Details</summary>

- Dynamic colours from the album or artist art, applied to every colour the theme uses
  - Theme dependent
  - `Settings > Appearance > Interface Colours > Dynamic Colours`
- Choose whether the album's lighter or darker colour becomes the background
  - `Settings > Appearance > Interface Colours > Dynamic Colours Background`
- Choose whether long text scrolls, or is cut short with "..."
  - `Settings > Appearance > Scrolling > Enabled`, on by default
- Your appearance changes are saved with the theme you made them in, so switch back to a theme
  and your changes come with it, and a theme never picks up changes made in another
  - Reset them with `Settings > Appearance > Forget My Changes`
- Choose what is on the main menu and in what order, including items promoted from the Music menu
  - `Settings > Appearance > Menus > Edit Menus > Main Menu`
- Hide or move the rows of Music, Audiobooks, Podcasts, Playlists, Books, System and every
  context menu
  - `Settings > Appearance > Menus > Edit Menus`, or hold `Select` on a row
- Change a theme's configuration on the player
  - `Settings > Appearance > Theme Options`, when the theme offers them
  - Put an option on a Now Playing button: hold `Select` on it, select `Assign to Button`, then
    set a button to `Theme Toggle`. Each press moves it to its next choice
- Show album art or artist art on the Now Playing screen
  - Theme dependent (the theme must show album art)
  - `Settings > Appearance > Now Playing Screen > Now Playing Artwork`
  - In Auto, the art follows how you got to the track: through `Music > Artist` shows the
    artist, through `Music > Album` shows the album
- Trim noise such as "(feat. ...)", "[Live]" or "- 2021 Remaster" from names on the Now Playing
  screen and in the Playback Report
  - Off by default. `Settings > Appearance > Now Playing Screen > Trim Titles`
  - Add your own patterns in `.rockbox/library/user/trim.txt`, which an update leaves alone
- Choose what Select, Menu, a long press of Play, and Select and Play together do on the Now
  Playing screen: go back to where the music was started, open the queue, the lyrics, Music or
  Album Covers, go to the playing album, add the track to a playlist, stop, and more
  - `Settings > Playback Settings > Now Playing Screen > Select Action`, `Menu Action`,
    `Long Press Play Action` and `Select + Play Action`
  - For Apple's scrubbing, set `Select Action` to `Scrub`: press `Select` and the wheel moves
    through the song
  - `Go to Album Via` chooses whether the album opens on its own or inside Music
  - What Now Playing shows is under `Settings > Appearance > Now Playing Screen`, and what its
    buttons do under `Settings > Playback Settings > Now Playing Screen`
- Start a sleep timer from the Now Playing screen, with your usual length already chosen
  - Hold `Select` and select `Power`, then `Sleep Timer`. `Sleep` and `Shut Down` are there too
- Message, input, confirmation, search, colour, date and time and folder dialogs share one
  themed design: a rounded card over the screen, coloured like the EQ and System Info screens
  - `Settings > Appearance > Dialogs`
  - Choosing a setting's value, a theme option or a button's action opens a card over the menu,
    rather than a screen of its own
- A scroll bar beside a list too long for the screen: the iClassic themes draw the iPod's, and
  Scrim its own
  - `Settings > Appearance > Interface Elements > Scroll Bar`. Loading an iClassic theme turns
    it on, loading Scrim turns it off
- iClassic Square turns the cover on Now Playing towards the song, as the iPod classic does
  - `Tilted Cover` in its Theme Options, on by default
- Slide from screen to screen, as an iPod does: into menus, lists and Now Playing, and back
  - `Settings > Appearance > Interface Elements > Screen Transitions`. Off by default; a theme
    can turn it on, as iClassic Square does, and a change you make is kept with the theme
- Warm the screen at night, or show it in black and white, whatever the theme draws
  - `Settings > Appearance > Screen Colour`: `Night`, `Auto Night` between the times you set,
    or `Black and White`. Not on the iPod 4G or mini, whose screens are grey already
- Hold `Select` on a track, folder or file and select `Select...`
  - Click `Select` to tick or untick a row; hold `Select` and turn the wheel to tick a run of
    rows, and turn back to untick them
  - `Play/Pause` opens a menu for the ticked rows: play them, queue them or add them to a
    playlist; in the Queue, `Move Here` puts them after the selected track and `Remove` takes
    them out; in `Files`, `Cut`, `Copy` and `Delete`
  - `Menu` leaves without doing anything
- `Back` and `Menu` behave the same way in every menu
  - To have `Menu` go back one level, as a stock iPod's does, set
    `Settings > System > Menu Button` to `Back`
- Open the settings menus and Music lists on the row you last left, and the main menu on its
  first row
  - Off by default. `Settings > Appearance > Menus > Remember List Positions` and
    `Menu Returns to Top`

</details>

## Music

<img src="docs/podbox/images/ss_grid_art_rows.png" alt="Screenshot"/>

Rockbox's Database menu is now **Music**, and every view in it can be switched off, reordered
or promoted onto the main menu.

Features include: **art in lists, more ways to sort, albums listed under multiple artists,
random and shuffled albums, playback history, and listening progress**

<details>
<summary>Details</summary>

- Album covers and artist photos beside their rows
  - Theme dependent
  - See [Artwork](#artwork) for setting up your art
  - `Settings > Appearance > Interface Elements > Art Rows > Album Art Rows`/`Artist Art Rows`
  - Show an artist's latest album cover when you have no photo of them
    - Off by default. `Settings > Appearance > Interface Elements > Art Rows > Album Cover If No Photo`
- Show each album's release year before or after its name
  - Off by default. `Settings > Library > Music > Show Year in Album Lists`
- Sort albums by name, by year (oldest or newest first), or by artist and then name or year
  - `Settings > Library > Music > Sort > Albums By`
- Sort artists by name or by most played
  - `Settings > Library > Music > Sort > Artists By`
- Sort artists and albums ignoring a leading "The", "A" or "An"
  - Off by default. `Settings > Library > Music > Sort > Ignore The/A/An`
- List an album under each artist its Album Artist names, separated by ";": "Madonna; Charli
  XCX" appears under both, in Music, Artist Portraits, the charts and Search
  - Off by default. `Settings > Library > Music > Split Album Artists`
  - An artist with no folder of their own, such as a guest named only on someone else's album,
    takes their picture from `Artwork/People`: `Artwork/People/Charli XCX.jpg`. See the
    [Artwork guide](docs/podbox/artwork-guide.md)
- Play a random album
  - `Music > Random Album`
- Shuffle albums rather than tracks: every album in a list, in a random order, each whole and in
  order
  - `[Shuffle Albums]` at the top of any list of two or more albums
- Hide the [All Tracks], [Random] and [Shuffle Albums] rows at the top of the Music lists
  - `Settings > Library > Music > Extra Rows`
  - Hiding [All Tracks] only hides the row: playing an artist or genre from its menu still
    plays every track
- See an album's cover, artist, year, track count and length above its tracks
  - Theme dependent. Scrim shows it, and `Album Header` in its Theme Options turns it off
  - An album on several discs numbers each disc from 1: 1-1, 1-2, then 2-1
- Adding a track to a saved playlist that already holds it asks first; adding an album, folder or
  selection leaves out the tracks already there and says how many
- Names that start with an accented letter sort with the plain letter: "Álvaro" beside "Alvaro",
  not after "Z"
  - A library built before this update takes the new order once you run `Rebuild Database`
- Rate a track, or every track of an album, from 0 to 10
  - Hold `Select` on it and select `Set Song Rating` or `Set Album Rating`
- Choose a track while the queue plays and pick `Play Now`: it plays at once, and the rest of
  the queue, shuffle and all, carries on after it
  - Choosing the track that is already playing goes to Now Playing, without starting it again
- See your most played, most recently played and forgotten albums and artists
  - `Music > Playback History`
- Scrobble to Last.fm: set `Settings > Playback Settings > Logging` to `On + Last.fm`, and it also
  writes a scrobble log a computer can upload
- See how much of an album or artist you have listened to
  - Hold `Select` on the album or artist and select `Listening Progress`
- Add your own views to the Music menu or an artist's groupings above their albums
  - See [`music-menu-guide.md`](docs/podbox/music-menu-guide.md)

</details>

## Search

<img src="docs/podbox/images/ss_grid_fast_search.png" alt="Screenshot"/>

Results appear as you type, across tracks, albums and artists. The grid keyboard is gone,
replaced by a single-line editor driven by the click wheel.

Features include: **results as you type, across tracks, albums and artists, in the order you
choose**

<details>
<summary>Details</summary>

- `Music > Search`
- Choose how results are ordered in `Settings > Library > Search`
- Type without accents: `A` finds "Ä" and `SS` finds "ß". Japanese is typed in romaji, Korean
  in its romanised spelling and Chinese in pinyin, whole or by first letters: `ZJL` and
  `ZHOUJIELUN` both find 周杰伦
- Have the wheel skip any letter that would leave a search finding nothing
  - Off by default. `Settings > Library > Search > Restrict Letters`

</details>

## Audiobooks

<img src="docs/podbox/images/ss_grid_audio_books.png"/>

Audiobooks remember where you stopped, with nothing to save by hand, and live in a menu of
their own.

Features include: **covers and author photos, lists of books in progress
and finished, listening stats, series in order, bookmarks, chapters, a speed and skip length of
their own, a rewind when you resume and a sleep timer that stops at the end of a chapter**

<details>
<summary>Details</summary>

- Give audiobooks their own main menu entry, and keep them out of Music and the carousels
  - `Auto` by default, whenever there are audiobooks. `Settings > Library > Music > Segregate Audiobooks`
  - <a id="spoken-word-genres"></a>A book is a track whose genre contains "audiobook",
    "audio book" or "spoken word", or is "book", "books", "spoken" or "speech", or whose media
    type is Audiobook
  - A book's own genre goes after the mark, as in "Audiobook/Fantasy": `Audiobooks > By Genre`
    lists books by it, and Music's `Genre` leaves the books' genres out. A media type of
    Audiobook is read this way, so a book tagged `Fantasy` with it is listed under
    "Audiobook/Fantasy"
- Book covers and author photos beside their rows
  - Theme dependent
  - `Settings > Appearance > Interface Elements > Art Rows > Audiobook Art Rows` (on by default)/`Audiobook Author Art Rows`
- See which books you have finished, not started or are part-way through
  - `Audiobooks` opens on `In Progress`, with `Search` and `Finished` above it and `Not Started`,
    `By Title`, `By Author`, `By Series`, `By Genre` and `Listening Stats` below. A list with no books in it
    is not shown, and `By Series` only appears once a book has a series
  - Choosing a book plays it, from where you left off if you have started it
  - Hold `Select` on a book and select `Mark as...` to move it between the lists. The mark lasts
    until the book is next played. The same menu has `Listening Stats`, `Book Info` and
    `Show in Files`
- See how long you have listened to a book, how long is left at your speed, when you started and
  finished it, your longest sitting and your best streak of days
  - Hold `Select` on a book or a podcast show and select `Listening Stats`; every book's
    together is at the foot of `Audiobooks`, every show's at the foot of `Podcasts`, and a
    book's chapters not yet heard are listed below its figures
- Books in a series together, in series order
  - `Audiobooks > By Series`. The series is the grouping tag; give each book of a series the
    same one, with no number in it
  - Give each book its number in `SERIES-PART`, or in the movement number some audiobook
    tools write (`MVIN` in MP3, `©mvi` in M4B), with decimals for a novella such as `2.5`. A
    series with no numbers is listed by year, and unnumbered books follow the numbered ones
  - `Book Info` shows the grouping as `Series`, and the composer as `Narrator`
- Bookmark places in a book to come back to
  - While a book plays, hold `Select` and select `More... > Create Bookmark`
  - A book with bookmarks has a `Bookmarks` row in its menu, in Now Playing's `More...` and when
    you hold `Select` on the book. Choosing one plays the book from there; hold `Select` on one to
    delete it
- See the chapters of a book held in a single file
  - On by default for audiobooks and podcasts. `Settings > Playback Settings > Chapter Marks`
  - Reads the chapter marks in `.m4b` and `.m4a` books, the chapter frames in `.mp3` ones and
    the chapter comments in Ogg and Opus ones
  - While a book plays, hold `Select` on the Now Playing screen and choose `Browse Chapters`
- Play audiobooks and podcasts faster or slower without changing the voice, and leave music as it is
  - `Settings > Playback Settings > Spoken Word Speed`, or hold `Select` on the Now Playing screen
- Skip a fixed time in a book rather than a whole track
  - `Settings > Playback Settings > Spoken Word Skip Length`. Follows `Skip Length` until you set it
- Hear a few seconds again when you come back to a book, and leave music where it stopped
  - `Settings > Playback Settings > Fast-Forward/Rewind > Spoken Word Rewind Before Resume` and
    `Spoken Word Rewind on Pause`. Each follows its music setting until you set it
- Fall asleep at the end of a chapter
  - While a book plays, hold `Select` on the Now Playing screen, choose `Power`, `Sleep Timer`
    and then `End of Chapter`

</details>

## Podcasts

<img src="docs/podbox/images/ss_grid_podcasts.png"/>

Each episode keeps its place, and a show opens on its newest episode.

Features include: **lists of episodes in progress and finished, listening stats, and episode notes**

<details>
<summary>Details</summary>

- Give podcasts their own main menu entry, and keep them out of Music and the carousels
  - `Auto` by default, whenever there are podcasts. `Settings > Library > Music > Segregate Podcasts`
  - A podcast is a track with the genre "podcast" or "podcasts"
- Shows listed by name, or the show with the newest episode first
  - `Settings > Library > Music > Sort > Shows By`
- `Podcasts` opens on `In Progress`, with `Search` and `Finished` above it and `Not Started`,
  `All Episodes`, `By Show` and `Listening Stats` below. A list with no episodes in it is not
  shown
- A show opens on its newest episode, with `[Play Unplayed]` above it
- An episode's notes under the list
  - Theme dependent. Scrim shows them, and `Episode Notes` in its Theme Options turns them off
- Hold `Select` on an episode for `Mark as...` (`Finished` or `Not started`) and
  `Mark Older as Finished`, and on a show for `Mark All as Finished`,
  `Delete Finished Episodes` and, when other shows have some too, `Delete All Finished Episodes`
- Show art beside the rows
  - Theme dependent
  - `Settings > Appearance > Interface Elements > Art Rows > Podcast Art Rows` (on by default)
- Choose whether Search lists matching episodes or shows first
  - `Settings > Library > Search > Podcast Order`

</details>

## Album Covers and Artist Portraits

<img src="docs/podbox/images/ss_grid_carousel.png" alt="Screenshot"/>

Two carousels on the main menu, **Album Covers** and **Artist Portraits**, let you flick
through your library by its art. Open a cover to go into that album, or an artist to go into
their albums. Both run much faster than Rockbox's cover browser, particularly on the iPod Video.

Features include: **improved sort and appearance controls, a reflection under the covers, a
random spin and wheel glide, and, on the iPod Video, covers drawn by its graphics chip**

<details>
<summary>Details</summary>

- Choose whether opening an album lists its tracks or starts playing it
  - `Settings > Library > Carousel > On Album Select`
- Show the covers in 3D, or flat and face-on either side of the current one
  - `Settings > Appearance > Carousel > View Mode`
- Change the look of the covers with art filters
  - `Settings > Appearance > Carousel > Artwork Filter`
- Show a reflection under the covers
  - `Settings > Appearance > Carousel > Reflection`: `Off`, `Short` or `Tall` (the default)
- Sort the carousels the same way as Music, or separately
  - Off by default. `Settings > Library > Carousel > Sort > Same as Music`
- Give the carousel a fixed background colour that dynamic colours leave alone
  - `Settings > Appearance > Carousel > Background > Custom`
- Spin to a random album or artist
  - Hold `Play`
  - `Settings > Library > Carousel > Random Spin Length` sets how far it spins
- Spin to the next letter, or the next year when sorted by year
  - Press `Left` or `Right`; hold to keep going
- The 3D view moves the way the iPod Classic's own Cover Flow does: each click eases every cover
  to its place, and a fast wheel carries them on as far as the covers have loaded
  - A cover not loaded yet shows in its own colour once it has been seen
- The 3D view sits the covers where a stock iPod does, so the side covers shrink less toward
  their far edges
- On the iPod Video, the graphics chip draws the covers, so the scroll stays smooth while music
  plays

</details>

## Featured Artists

<img src="docs/podbox/images/ss_grid_featured_in.png"/>

The guests your tags already name - *Song (feat. Somebody)* - become artists you can browse,
even when you have none of their albums.

Features include: **a list of the artists who guest on your tracks, and from any artist, the
tracks they guest on**

<details>
<summary>Details</summary>

- See the artists featured on your tracks, and from any artist, the tracks they guest on
  - Off by default. `Settings > Library > Music > Featured Artists`
  - Then `Music > Featured Artists`
- Show each guest's photo beside their row, from `Artwork/People/<Name>.jpg`
  - Off by default. `Settings > Appearance > Interface Elements > Art Rows > Featured Artist Art Rows`
  - Fetch them with [`fetch_pb art --featured-artists`](tools/fetch/art_fetch.md)
  - See [`featured-artists-guide.md`](docs/podbox/featured-artists-guide.md) for more

</details>

## Lyrics, Liner Notes and Artist Biographies

<img src="docs/podbox/images/ss_grid_notes_lyrics.png"/>

Every artist and album in your library also has a
page, with links between them, like a small wiki of your music. Write your own liner notes and
biographies, or fetch them from Wikipedia and MusicBrainz, and the player fills in the rest from
your library. Lyrics follow the playing song line by line.

Features include: **lyrics in time with the song, notes that open at the playing track, links
to follow and play from, lyrics and pages fetched for your whole library, and track lists and
discographies made from your library**

<details>
<summary>Details</summary>

- See the lyrics of what is playing
  - Press `Select + Play` on the Now Playing screen, by default
  - `Settings > Library > Viewers > Lyrics Viewer` for how they are shown
  - Fetch timed lyrics for your whole library with
    [`fetch_pb lyrics`](tools/fetch/lyric_fetch.md). See [Lyrics](#lyrics)
- Turn on liner notes and biographies
  - Off by default. `Settings > Library > Music > Liner Notes and Biographies > Enabled`
- Read the notes for what is playing, opened at the playing track
  - Hold `Select` on the Now Playing screen and select `Liner Notes`
  - Or set a Now Playing button to `Liner Notes`: `Settings > Playback Settings > Now Playing Screen`
- Open a page from the library
  - Hold `Select` on an album for `Liner Notes`, or on an artist for `Biography` or `Mentions`
- Write your own pages as Markdown files in `/Notes`, or beside the music as `bio.md` and
  `notes.md`
  - A name in square brackets, such as `[Steve Gadd]`, becomes a link, however it is spelt
  - `{{lyrics}}` under a track's heading links to its lyrics, and
    `Settings > Library > Music > Liner Notes and Biographies > Lyrics in Track Lists` adds a
    Lyrics link to every track in an album's track list. `Lyrics Links` chooses whether the
    playing track's link opens the lyrics screen, in time with the song
- Fetch pages for your whole library from Wikipedia and MusicBrainz with
  [`fetch_pb notes`](tools/fetch/notes_fetch.md)
  - It never changes a page you wrote. See [Liner Notes and Biographies](#liner-notes-and-biographies)
- An artist with no page of their own still has one: their albums, and the pages that name
  them. An album's page lists its tracks
- Follow links with the wheel and `Select`, and go back with `|<<`
  - A link to a track plays its album from that track; `Play` on an album's page plays the album
- Lists that fill themselves in: an artist's albums, an album's tracks, the tracks played last,
  the pages that mention this one
  - Write `{{albums}}`, `{{tracks}}`, `{{played}}` or `{{mentions}}` where you want them
- Each page is tinted from its cover or the artist's picture, shown as a banner at the top
  - `Settings > Library > Music > Liner Notes and Biographies > Colours` and `Banners`
- See [`notes-guide.md`](docs/podbox/notes-guide.md) for more

</details>

## Books, Documents and Pictures

<img src="docs/podbox/images/ss_grid_books.png" alt="Screenshot"/>

Books keeps every EPUB, FB2 and Kindle book on the player in one library, with its cover, your
place, your bookmarks and your reading stats. The text viewer also reads txt, pdb, docx, pdf,
md, html, rtf and lrc, and the image viewer shows JPEG (including CMYK), PNG, GIF, WebP and BMP
pictures.

Features include: **a Books library with reading stats and bookmarks, a choice of font, size and
colours, footnotes, pictures in books and reading sideways in one hand**

<details>
<summary>Details</summary>

- `Books` on the main menu lists every EPUB, FB2 and Kindle (MOBI, AZW3) book on the player
  - A MOBI locked to a Kindle account will not open
  - It opens on `In Progress`, as `Audiobooks` does, with `Search` and `Finished` above it and
    `Not Started` below. `In Progress` and `Finished` put the book you read last first
  - `Search` finds books by title or author
  - `By Title`, `By Author`, `By Subject` and `By Series`: a book is listed under every subject
    it names, and a series in its own order
  - Press `>>|` on a book's last page to close it and move it to `Finished`
  - Hold `Select` on a book for `Mark as...` (to move it between the lists), `Browse Chapters`,
    `Bookmarks`, `Book Info`, `Reading Stats` and `Show in Files`
- `Continue Reading` on the main menu reopens your last document where you left off
- Bookmark a page: hold `Menu` while reading and select `Create Bookmark`
  - `Bookmarks`, in the same menu or on the book's menu, lists them by chapter and the page's
    first words. Select one to go back to it; hold `Select` to delete it
- Find text: hold `Menu` while reading and select `Find`
  - It searches from the page you are on to the end of the book and opens the page it finds;
    `Find Next` carries on from there. Any button stops it
- `Reading Stats`, on a book's menu or at the foot of `Books`, for one book or for all of them
  - Time spent reading, pages a day, words a minute and the time left at that speed, when you
    started and finished, your longest sitting and your best streak of days
  - A page flicked past, or read again in the same sitting, does not count
- Choose how documents look: font, text size, margin, line spacing, justification, paragraph
  indent and colours
  - `Settings > Library > Viewers > Text Viewer`
  - `Larger Text` and `Smaller Text` step through the sizes the font comes in
  - The backlight can stay on while you read, at a brightness of its own:
    `Reading Backlight` and `Reading Brightness`
- Footnotes are taken out of the text, and each reference reads as `[1]`. Hold `Select` on a
  page to read the notes it refers to
- A book's cover is its first page, and each of its pictures has a page of its own
  - On by default. `Settings > Library > Viewers > Text Viewer > Pictures`
- Hold `|<<` for the start of the chapter and `>>|` for the next one
- Turn the wheel to move through the book a percent at a time; `Select` goes there, any other
  button stays put
  - Off by default. `Settings > Library > Viewers > Text Viewer > Wheel Scrubs`
- Read holding the player sideways in one hand, turning pages with `Play` and `Menu`
  - `Settings > Library > Viewers > Text Viewer > Reading Orientation`, or double-click
    `Play` on an upright page
  - The button at the top works as `Menu` does upright: click it to leave, hold it for the
    settings. Double-click the button at the bottom to swap hands, and hold it to stand the
    page upright again. Hold the page-turning buttons to move by chapters
- Zoom into a picture and move around it
  - Hold `Menu` in the image viewer and select `Zoom` for a list of zoom levels
  - Hold `Select`, or select `Pan` in the same menu, to switch pan mode on: the wheel moves the
    picture up and down and `|<<` and `>>|` move it sideways. Click `Menu` to switch it off
- List every document and every picture on the player, search them, and sort them by type
  - Hidden by default. Add it with `Settings > Appearance > Menus > Edit Menus > Main Menu`

</details>

## Videos

<img src="docs/podbox/images/ss_grid_videos.png" alt="Screenshot"/>

Videos keeps every video on the player in one library, with its poster: Continue Watching,
Movies, TV Shows by season and episode, Music Videos and Video Podcasts. A video plays where
you left it, with the time and the volume in a bar along the bottom.

Features include: **a Videos library with posters, resume and Continue Watching, TV shows by
season and episode, an on-screen bar with the time and volume, and H.264 and MPEG-4 at up
to 640x480 on both players**

<details>
<summary>Details</summary>

- `Videos` on the main menu, once the first video is found
  - H.264 and MPEG-4 up to 640x480 in `.m4v`, `.mov`, `.mp4`, `.mkv` or `.avi`, with the
    sound in AAC, MP3, AC-3, FLAC, Opus or uncompressed
  - Phone and camera video in `.3gp` (H.263, up to 352x288); AMR sound does not play
  - The picture must be H.264 Baseline, as Apple's own firmware required, or MPEG-4 with
    or without B-frames, as DivX and Xvid write it: most H.264 downloads need converting
    first. The [Video guide](docs/podbox/video-guide.md) has the commands
  - [Setting up your library](#setting-up-your-library) says where to put videos and their posters
- `Search`, at the top of Videos, finds shows by name and videos by title or artist
- Click `Menu` to leave a video; it opens where you left it next time
- Choose and order the rows in Videos: `Settings > Appearance > Menus > Edit Menus > Videos`
- Posters beside the rows: `Settings > Appearance > Interface Elements > Art Rows > Video Art
  Rows`

</details>

## Playback Report

<img src="docs/podbox/images/ss_grid_playback_report.png" alt="Screenshot"/>

Your year in listening, like the summaries streaming services send at the end of the year, worked
out on the player from what it has logged. Based on [Spun](https://github.com/majorsiebe/Stats_for_iPod).

Features include: **minutes and plays, a card for every week, your top artists, songs and
albums, the songs you skip, and earned achievements**

<details>
<summary>Details</summary>

- `Playback Report` on the main menu
  - It reads the log that `Settings > Playback Settings > Logging` writes, on by default, whichever
    logging choice is set
  - It opens on All Time, your whole history from the first entry of the log
- The report is a row of cards in sections. The wheel scrolls along a section, and `Left`/`Right`
  move between sections
  - **In Numbers** - minutes listened, plays, different tracks, plays skipped and your peak hour,
    then charts of what you play in the morning, afternoon, evening and at night, and how often
    you are still listening after midnight
  - **Week by Week** - how many weeks had music, your best day, your longest run of days in a
    row, then a card for every week with its minutes and a chart of its seven days
  - **Top Artists**, **Top Songs** and **Top Albums** - your top ten of each, with their
    artwork, ranked by plays or by minutes
  - **Skips** - the share of plays you skipped, the songs you skip most, and your most-played
    songs that you have never skipped. A play counts as skipped if you stopped it after
    5 seconds but before half the song (or 4 minutes) had played
  - **Year vs Year** - with a year on screen, your minutes, plays and different tracks against
    the year before, both years' top artist, album and song side by side, and the song you
    skipped most in each. While the year is still running, the year before is counted only
    up to the same date. It appears once your history has plays in the year
    before
  - **Achievements** - over 300 badges for milestones in minutes, plays, skips, the number of
    different songs, artists and albums, night listening, streaks and record days. Each shows
    the date you earned it, and the next badge in each series shows how close you are.
    Badges count your whole history, whatever year is on screen
  - **Newly Unlocked** - first in the row, when you have earned badges since you last looked
- `Select` opens a card to show the detail behind it
  - An artist: their minutes, plays, songs and skips, and their top album and song
  - A song: who it is by, the album it is from and its figures
  - A week: its figures, top artist and top song
  - A badge: what it is for, and when you earned it
- `Play` on an artist, album or song plays it: all of an artist's tracks, an album in order, or
  the one song
- Hold `Menu` to choose a year or All Time, and for the settings
  - `Save Top 100 as Playlist` saves the 100 songs you played most in the year on screen as a
    playlist, `Top 100 2026` or `Top 100 All time`, replacing the one saved before

</details>

## Playlists

<img src="docs/podbox/images/ss_grid_playlist_engine.png" alt="Screenshot"/>

PodBox builds the music for you. Its Playlist Engine listens to your library and measures how
each track actually sounds - its tempo, loudness, tonal balance, key and how busy it is - and
that is what makes the Playlists screen work at its best: radio stations by mood, one that
follows the time of day, journeys from one mood to another, and decades and genres in an order
where each track leads into the next.

Radio puts it all on an FM dial. Turn the wheel to tune through the static between stations
drawn from what your library has most of; they never stop, and play on while you are away.

Or build your own from rules - Jazz or Soul, from 1965 to 1979, rated 4 or more - and it keeps
itself up to date as your library grows.

Features include: **Radio, mood stations and Around the Clock, moods and journeys, Decades and
Genres, On Repeat, Build a Playlist, Play Similar, Wind Down, music that keeps going when a list runs out, and
what a track, an album or your whole library sounds like**

<details>
<summary>Details</summary>

- Turn the Playlist Engine on with `Settings > Library > Playlist Engine > Enabled`, which starts
  the analysis. This takes a long time on the player; `soundscan.exe` does it much faster from
  a Windows PC (see [First run](#first-run))
  - Radio, Decades, Genres, On Repeat and Build a Playlist work without it. With it, Radio gains its mood
    stations and Around the Clock, and Decades and Genres an order where each track leads into
    the next; everything else below needs it
- Listen to your library as radio: `Radio` on the Playlists screen
  - Or on the main menu: add it with `Settings > Appearance > Menus > Edit Menus > Main Menu`
  - Twelve stations to start with, chosen from what your library has most of: All Music, your
    biggest decades, genres and - with the Playlist Engine on - moods and Around the Clock, a
    mood that follows the time of day
  - Turn the wheel to tune between them through the static: a station fades in as the needle
    nears it and comes in clear once it locks on. Or hold `Select` to pick one by name;
    `Previous` and `Next` jump from station to station, and `Play` pauses; press it again and
    the station comes back where it would be by now. Hold `Play` to stop the radio
  - Press `Select` and the wheel turns the volume, until you leave it for three seconds; hold
    `Menu` for the quick screen, as on Now Playing
  - Stations never end, and they carry on while you are away: tune back after ten minutes and
    you are ten minutes on
  - Jingles every few songs, if you have some: audio files in a `Stations` folder at the top of
    the player, in `Stations/all` for every station or in a folder named after one, such as
    `Stations/1980s` or `Stations/Calm` (a `/` in a name is written `_`). Put an empty
    `database.ignore` file in `Stations`, or the library lists them as music. Jingles are not
    counted as plays
  - A track that goes silent with half a minute or more still to come, as a CD rip does before
    a hidden track, moves on to the next after ten seconds of quiet
  - While a station is on, playing or paused, Now Playing opens the radio
  - In the list that holding `Select` opens, `Add Station` at the top adds a genre, decade or mood,
    or one of your own playlists, shuffled; holding `Select` on a station removes it, and
    `Reset Stations` puts back the ones chosen for you. Delete a playlist and its station goes
    with it
  - Or hold `Select` on a decade, genre, mood or one of your playlists in Playlists and select
    `Add as Station` or `Remove Station`
  - `Settings > Playback Settings > Playlists > Station Memory` keeps what a station has played off the
    air for a while, a week by default
  - Scrim and iClassic draw their own tuner dial on every player, coloured from the album
    playing (iClassic's Dark and Light keep theirs grey);
    a theme made for a player with an FM tuner draws its radio screen too
- Play a mood - Calm, Energetic, Dark, Warm, Punchy, Hypnotic and ten more
  - `Playlists > Moods`
- Travel from one mood to another
  - `Playlists > Journeys`
- Keep a mood or a journey: hold `Select` on it and select `Save as Playlist`, unless
  `Settings > Library > Playlist Engine > Mood Playlist` is Variable
- Play a decade or a genre: `Decades` and `Genres` on the Playlists screen list each one your
  library has enough music for, by enough artists to keep any one from coming round too often
  - No more than two tracks by one artist where there are artists enough, never two within
    three tracks of each other, and nothing under 90 seconds
  - With the Playlist Engine on, the tracks are put in an order where each leads into the next
  - `Settings > Playback Settings > Playlists > Decades and Genres` picks whether they change every
    time, every week or not at all, and `Decades and Genres Length` how many tracks they hold
  - Hold `Select` on one and select `Save as Playlist` to keep the list it plays as a playlist
    named after it. Not offered when they change every time
- Play what you have had on repeat: your most played tracks of last week, last month or the
  last seven days
  - `On Repeat` on the Playlists screen, once there is something in it
  - `Settings > Playback Settings > Playlists > On Repeat` picks the span, and `On Repeat Length` how many
    tracks it holds, 30 by default
  - It counts the plays `Settings > Playback Settings > Logging` records
- Build a playlist from rules: `Playlists > Build a Playlist`
  - Match by genre, artist, album artist, album, composer, work, decade, year, rating, play
    count, length or when it was added; all the rules or any of them, with groups to mix the
    two. The title counts the songs that match as you change them
  - Limit it in songs or hours, and fill it at random, by most played, least recently played,
    recently added or highest rated. Audiobooks and podcasts are left out unless you choose
  - `Keep Up to Date`, on by default, works it out again after each library update
  - `Save and Add to Radio` puts it on the dial as a station
  - Hold `Select` on it in Playlists and select `Edit Rules` to change it. The
    [Build a Playlist guide](docs/podbox/playlist-builder-guide.md) has every rule and option
- A saved playlist keeps each removal, move or shuffle made in the playlist viewer as you make it
  - Hold `Select` in the playlist viewer and select `More... > Remove Missing Tracks` to take out
    every track whose file has been moved, renamed or deleted
- Play tracks like one you love
  - Hold `Select` on the track and select `Play Similar`
  - On an album or folder, the playlist is built around it as a whole
- Wind down from a track you choose, each track calmer than the last
  - Hold `Select` on the track and select `Wind Down`, then choose how long it runs: 15 minutes
    to two hours, or Default to end with your sleep timer (or at your Playlist Length)
- Keep the music going when anything runs out - an album, a saved playlist or a queue - with more
  of the same
  - `Settings > Library > Playlist Engine > Continue Playing`
- Choose whether Play Similar and Wind Down start with the track you chose
  - `Settings > Library > Playlist Engine > Play Chosen Track First`
- Order a playlist so each track leads into the next
  - Hold `Select` in the playlist viewer and select `More... > Order by Sound`
- See what a track sounds like, in words - its moods, energy, pace, tone, key and more
  - Hold `Select` on the track, select `Show Track Info` and open the `Sound` row
- See what an album or folder sounds like as a whole
  - Hold `Select` on it and select `Album Sound`
- See what the analysis found across your whole library: how many tracks each mood can draw on,
  and the spread of tempos, keys and loudness by decade
  - `Settings > Library > Playlist Engine > Library Sound`

</details>

## Sound

<img src="docs/podbox/images/ss_grid_eq.png" alt="Screenshot"/>

PodBox works on the sound before it leaves the player. On headphones it can put the music on a
pair of speakers in a room in front of you, rather than inside your head, and keep the bass
as you turn the volume down. Each pair of headphones, USB DAC, dock and car can have a sound
setup of its own. See [`sound-guide.md`](docs/podbox/sound-guide.md) for what each effect
does and when to use it.

Features include: **virtual speakers, bass kept at low volume, AutoEq headphone correction, sound
profiles, bit-perfect playback, and an equalizer you shape as a curve while the music plays**

<details>
<summary>Details</summary>

- Hear the music on a pair of speakers in front of you rather than inside your head
  - `Settings > Sound Settings > Effects > Spatial > Crossfeed > Type` on `Virtual Speakers`, and
    `Speaker Angle` for how wide they stand
  - `Settings > Sound Settings > Effects > Spatial > Room` adds the reflections of a small room
    around them, so the music sounds in front and at a distance
- Keep the bass when you turn the volume down: Loudness Compensation lifts it by as much as
  your ears lose below the volume you usually play loud at
  - Off by default. `Settings > Sound Settings > Loudness Compensation` and `Reference Volume`
- Give the music the warmth of a valve amplifier, or the sound of a record with its surface
  noise
  - `Settings > Sound Settings > Effects > Valve Amp` and `Effects > Vinyl`, both off by default
- Sound Profiles save the whole sound setup except the volume, one per pair of headphones, and a
  Now Playing button switches between them
  - `Settings > Sound Settings > Sound Profiles`
- Give a USB DAC, or a dock or car, the same sound as your headphones, a setup of its own, or
  none
  - `Settings > Sound Settings > Outputs > USB DAC Sound` and `Dock and Car Sound`
  - A dock or car gets the music flat by default, so its own EQ is not stacked on yours
- Shape the equalizer as a curve, the sound it really makes, while the music plays: ten bands
  to raise and lower in Simple mode, and each band's frequency, Q and type in Enhanced mode
  - `Settings > Sound Settings > Equalizer > Edit EQ`. The wheel sets a band's gain, `Left`/`Right`
    choose the band, and in Enhanced mode `Select` moves between gain, frequency, Q and type
  - Hold `Play` to hear the music without the EQ, and let go to hear it again; a headphone
    correction stays on, so you hear what your own bands add
  - Hold `Menu` for presets, saving, resetting, Auto Headroom and Enhanced Mode
  - Nine built-in presets - Flat, Neutral, Warm, Vivid, Bright, Bass Boost, Sub Bass, Late
    Night and Spoken Word - each played as you scroll past it, then any you have saved:
    `Settings > Sound Settings > Equalizer > EQ Presets`
  - Boosting does not clip: Auto Headroom (on by default) turns the equalizer down by its
    highest boost, and shows by how much
  - `Fewer Filters` and `Light Rounding`, under `Equalizer`, make a curve cheaper to play
    without changing what you hear. Both off by default
- Correct your headphones with AutoEq: a correction plays under your own EQ, so presets and
  Edit EQ change only your bands, and the two are fitted into ten bands so they cost no more
  than a full EQ curve
  - Download your model's file from autoeq.app (equaliser: Rockbox), or AutoEq's
    `ParametricEQ.txt`, into `.rockbox/eqs/headphones`, then choose it in
    `Settings > Sound Settings > Equalizer > Headphone Correction`
  - A Sound Profile per pair of headphones carries its correction
- Correct for your own ears: a three-minute hearing test plays quiet tones to each ear, and
  Hearing Correction then boosts, ear by ear, what each hears less well
  - `Settings > Sound Settings > Hearing > Take Hearing Test`, then choose Light, Medium or Strong on
    the result. It compares your ears with each other; it is not a medical test
- Pause when headphones, a USB DAC, a dock or a car is unplugged, and carry on when it is
  plugged back in
  - `Settings > Playback Settings > Pause on Unplug`
- The volume bar ends at `Settings > Sound Settings > Maximum Volume Limit`, 0 dB by default, so all of
  it is usable. Raise the limit for headphones that need more power
- Play 16-bit files bit for bit: with `Settings > Sound Settings > Output Quality > Dithering` on
  `Auto` and `Settings > Playback Settings > Replaygain > Replaygain Type` on `Off` (both the default
  on a new install), a 16-bit file reaches the DAC exactly as it is in the file
- Hi-res files at 88.2, 96, 176.4 and 192 kHz are brought down to 44.1 or 48 kHz through a
  proper filter, instead of by dropping samples, which would let ultrasonic noise fold back
  into what you hear
- `System > Signal Path` draws the sound's way from the file to your headphones, dock, car
  or DAC, with a stage for everything that changes it; the line stays in the accent colour
  for as long as the track is still bit for bit. Turn the wheel to travel along it
- On the iPod Video, power the audio chip at 3.0 V as Apple's firmware does, for a little less
  hiss and a little more headroom
  - Off by default. `Settings > Sound Settings > Output Quality > Full Codec Voltage`
- On the iPod Video, `Settings > Sound Settings > Output Quality > Codec Reference` set to `Normal`
  may lower hiss a little; on the iPod Classic, `Settings > Sound Settings > Output Quality > Headphone
  Amp Supply` set to `Full` keeps the headphone amplifier on its high supply, for some
  battery - compare each by ear
- `Output Quality` is hidden until `Settings > Settings Mode` is set to `Everything`

</details>

## Games

<img src="docs/podbox/images/ss_grid_games.png" alt="Screenshot"/>

The main menu's **Arcade** holds the games, each with its logo, and every game's high scores.
Not on the iPod mini, whose screen is smaller than a game's, or the HiFi Walker H2.

> **Find more games in [Discussions](https://github.com/anthonyfletcher/podbox/discussions/categories/games)**,
> where players share the games they make. Download a game's `.pbg` file and copy it anywhere onto
> the iPod; it appears in the Arcade once the iPod is ejected.

**Spike** turns the song you are listening to into a game. It finds the beat of whatever is
playing and builds a level that moves with it: press `Select` on the beat to jump gaps and
creatures, onto platforms and springs.

The **Music Quiz** tests how well you know your library. A clip plays from partway through a
song, and you name the track, artist, album or year from five options before the points drain
away.

**Brick Mania** is a bat-and-ball game for the click wheel: ten levels of bricks, power-ups to
catch, and a combo for every brick broken without touching the paddle.

Features include: **an Arcade library, games that resume where you left them, and high
scores and achievements**

<details>
<summary>Details</summary>

- Play: `Arcade`, then the game
  - Hold `Select` on a game for its high scores, its help, or to delete a saved game
- Press `Menu` to quit. A game you quit is marked `Paused` and starts again where you left it
- Hold `Menu` to pause: the game's settings, its high scores and help, and the music's
  controls. `Menu` there goes back to the game
  - Turn `Game Sound` off in `Settings` to hear only your music
  - On the iPod photo, `Fill Screen` there stretches the game to the screen's width, on by
    default; turn it off for sharp pixels in a smaller picture
- See every game's best scores and achievements in `Arcade > High Scores`
- Remove the Arcade from the main menu with `Settings > Appearance > Menus > Edit Menus > Main Menu`

</details>

### Making your own

Games are written in a subset of JavaScript, with their sprites, maps and sound effects
made alongside the code.

Features include: **an IDE that runs in a browser, a GitHub template that builds your game on
every push, a manual and command-line tools**

<details>
<summary>Details</summary>

- [The Arcade IDE](https://anthonyfletcher.github.io/podbox/ide/) runs in a browser with nothing
  to install: write, draw, run and save a game, and share it as a web page
  - Chrome and Edge edit a game's folder in place; other browsers save a copy
- Keep a game on GitHub by making a repository from the
  [podbox-game](https://github.com/anthonyfletcher/podbox-game) template: every push builds it
  into a `.pbg`
- [The manual](arcade/manual/README.md) teaches it a chapter at a time, and describes every
  function
- The command-line compiler and runners are in [`arcade/sdk`](arcade/sdk/README.md)
- Share what you make in
  [Discussions](https://github.com/anthonyfletcher/podbox/discussions/categories/games)

</details>

## Settings

<img src="docs/podbox/images/ss_grid_settings.png"/>

Settings are regrouped into Sound, Playback, Library, Appearance, Battery & Power and System,
and every one of them can explain itself. See [`settings-guide.md`](docs/podbox/settings-guide.md)
for the full list.

Features include: **searching for a setting, hiding the ones most people never change, a list
of settings you have changed, and an explanation of every setting**

<details>
<summary>Details</summary>

- Find a setting by name or by what it does, or a screen of settings by its name: "menus" finds
  `Edit Menus`
  - `Settings > Search` (scroll up from the top of Settings)
- Hide the settings most people never change
  - `Settings > Settings Mode`: `Standard` or `Everything`
- See every setting you have changed in one list
  - `Settings > Changed Settings`
- Read what a setting does
  - Hold `Select` on it and select `Explain`
- Sleep, shut down or restart from the menu
  - `System > Power & Sleep` on the main menu, or hold `Select` on the Now Playing screen and
    select `Power & Sleep`

</details>

## Language and Voice

Features include: **eleven languages, your own wording for any text, a built-in voice that
reads the menus and your library's names, and documents read aloud**

<details>
<summary>Details</summary>

- Everything PodBox adds is translated into English (US), Deutsch, Français, Español, Italiano,
  Nederlands, Português (Brasil), Polski, Svenska, 日本語 and 简体中文
  - `Settings > System > Language & Text > Language`
  - Other languages show Rockbox's own translations, with PodBox's additions in English
  - Achievement names and descriptions in the Playback Report stay in English
- These translations were made with AI, with little human oversight, and no native speaker has
  checked them yet. Expect some wording that is wrong, awkward or too long for the screen
  - If you find one, please [open an issue](https://github.com/anthonyfletcher/podbox/issues)
    with the language, where the text appears and what it should say
- Replace any on-screen text with your own
  - See [`language-override-guide.md`](docs/podbox/language-override-guide.md)
- Have the player speak, with a synthesised voice built into the firmware: menus, settings and dialogs,
  and the names of your artists, albums, tracks and files - no voice file needed
  - Turn the voice on with `Settings > System > Language & Text > Voice > Speak Aloud`
  - Choose how fast it speaks with `Speech Rate`
- Hear what you are typing: each letter as you choose it, and the whole text when you hold
  `Select`
- What you type is saved in word case, so HALLOWEEN becomes Halloween
  - On by default. Turn it off for names in capitals with
    `Settings > System > Language & Text > Capitalise Words`
- Hear a list's title as you go into it
  - `Settings > System > Language & Text > Voice > Say List Titles`
- Hear each new track's title and artist, over the music or with the music paused
  - `Settings > System > Language & Text > Voice > Announce Track Change`
- Have documents read aloud, a page at a time or straight through, turning the pages as it goes
  - `Settings > Library > Viewers > Text Viewer > Read Aloud`
- Play the Music Quiz by ear: the question and the five answers are read before the clip plays
- The built-in voice reads English. Names in other Latin-alphabet languages are read as English
  would read them; Greek, Cyrillic and Japanese kana are read from their letters; other scripts,
  such as Chinese or Arabic, are named rather than read
- Rockbox voice files are also supported, which sound better but only cover the menu text, not
  your library's names
  - Choose one with `Settings > System > Language & Text > Voice > Voice`: `Voice File for Menus`
    speaks the menus in it and names in the built-in voice, `Voice File Only` uses it alone

</details>

## Performance Improvements

Features include: **faster decoding and sound processing, art cached for speed,
and - on the iPod Video - a second DMA engine for the screen and the second processor for the
music**

<details>
<summary>Details</summary>

- Faster decoding: more of it is in ARM assembly, so it takes less of the CPU, which helps the
  iPod Video most
  - DSD decodes about 3.4 times faster, so DSD64 now plays on the iPod Video
  - Sound Scan decodes faster, an SACD file in about two thirds of the time
- A faster equalizer, Reduce Harshness and Bass Enhancement, for the same reason and with the
  same benefit
- Art is cached at the sizes the screens use, so lists and carousels stay smooth
  - `Settings > Library > Art Cache` for settings
  - `Settings > Library > Maintenance > Update Art Cache`/`Rebuild Art Cache`
  - `System > Background Tasks` to see what it is doing
- The iPod Video's screen is updated by a second DMA engine while music plays, leaving more of
  the CPU to the decoder
- The iPod Video's second processor decodes the music, MP3 included, leaving the main one for
  the equalizer, the screen, the menus and games
- The iPod sleeps instead of switching off: left idle, or with Play held for about 3 seconds,
  the screen goes dark and everything stays in memory, so any button wakes it where it was, with
  no start-up
  - On Now Playing, holding Play does the `Long Press Play Action` instead, and sleeps only
    when that is `Stop`
  - `Settings > Battery & Power > Sleep After` sets how long it waits, and `Turn Off After Sleep`
    how long it may sleep on battery before it switches off. `Auto`, the default, switches off
    once a sleep has used 5% of the battery
  - `Settings > Battery & Power > Deep Sleep`, on by default, means days asleep cost little
    battery. Switch it off if the iPod will not wake from sleep, as with some charging kits
    wired to the battery
- Album and artist lists come straight from the database held in memory, so Album Covers, the
  charts and Random Album open quickly
- The database loads into memory about five times faster at start-up
- Saving a library update takes less time on a large library
- A queue in which nothing can play stops, instead of trying the same tracks for ever under
  Repeat

</details>

---

# Installation

## Does it run on my player?

| Player | Generation | Years | Install guide |
|---|---|---|---|
| **iPod 4G**, greyscale screen | 4th gen | 2004 | [iPod](docs/podbox/ipod-install-guide.md) |
| **iPod mini** | 1st gen | 2004 | [iPod](docs/podbox/ipod-install-guide.md) |
| **iPod photo** / iPod color | 4th gen, colour screen | 2004–2005 | [iPod](docs/podbox/ipod-install-guide.md) |
| **iPod Video** | 5th / 5.5th gen | 2005–2006 | [iPod](docs/podbox/ipod-install-guide.md) |
| **iPod Classic** | 6th / 7th gen | 2007–2014 | [iPod](docs/podbox/ipod-install-guide.md) |
| **HiFi Walker H2** | firmware V1.1 to V2.4 | — | [H2](docs/podbox/h2-guide.md) |
| **AIGO Eros Q, Surfans F20** | firmware V1.8 to V2.2; V2.2 to V3.4 | — | [H2](docs/podbox/h2-guide.md) |

Nothing else - not the Nano, the second-generation mini, the Shuffle or the Touch. If you have one of those,
you want [Rockbox](https://www.rockbox.org) itself, which supports 80+ players.

The iPod 4G, iPod mini and iPod photo each come with themes drawn for their screens:
[the 4G's](themes/README.md#ipod-4g-160x128-greyscale),
[the mini's](themes/README.md#ipod-mini-138x110-greyscale) and
[the photo's](themes/README.md#ipod-photo-220x176). The H2 shares the Classic's screen
size and its themes; [the H2 guide](docs/podbox/h2-guide.md#how-it-differs-from-the-ipods)
lists where it differs.

## Coming from Rockbox or RockPod

- **There are no plugins.** The viewers you need are built in, and PodBox has its own games, in
  the [Arcade](#games); Rockbox's games and other plugins are gone
- **PodBox keeps its own library database** in `.rockbox/library/`, and upgrades the Rockbox
  database it finds the first time it starts. Rockbox's desktop database tool does not write
  it - use `database_pb.exe` (see [First run](#first-run))
- **Any Rockbox theme works**, but without changes it will not show dynamic colours or art in
  lists
- **Settings have moved.** Use `Settings > Search` to find one
- **Rockbox's bookmarks are replaced** by each audiobook's own. The bookmarks you had in
  audiobooks are carried over the first time; those in music are not
- **Last.fm scrobbling** is `Settings > Playback Settings > Logging` set to `On + Last.fm`
- **A player synced by iTunes** keeps the click-wheel games' sounds out of the library, with
  `Settings > Library > Database > Skip iPod Games` (on by default)

## Installing, updating and going back

Each player's guide has the steps, and how to update and go back:
the [iPod install guide](docs/podbox/ipod-install-guide.md) and the
[H2 guide](docs/podbox/h2-guide.md).

To try PodBox before installing it, the
[Simulator release](https://github.com/anthonyfletcher/podbox/releases/tag/Simulator) runs it in
a window on a Windows PC.

# Setting up your library

For best results, your music library should be set up in the following structure:

```text
Artist One
├── Album One
│   ├── 01 Track.flac
│   ├── 01 Track.lrc
│   ├── 02 Track.flac
│   ├── ...
│   └── folder.jpg
├── Album Two
│   └── ...
└── folder.jpg
Artist Two
└── Album One
    └── ...
Artist Three
└── Album One
    └── ...
```

Audiobooks and podcasts follow the same shape, with the author or host in place of the artist
and the book or show in place of the album. Give each book its own folder, whether it is one
file or many, with its cover in it.

```text
Audiobooks
├── Frank Herbert
│   ├── Dune
│   │   ├── 01 Chapter One.mp3
│   │   ├── 02 Chapter Two.mp3
│   │   ├── ...
│   │   └── folder.jpg
│   ├── Dune Messiah
│   │   ├── Dune Messiah.m4b
│   │   └── Dune Messiah.jpg   (optional: replaces the art inside the audio)
│   └── folder.jpg
Podcasts
└── Show Name
    ├── Episode One.mp3
    ├── Episode Two.mp3
    ├── ...
    └── folder.jpg
```

What makes a book or a podcast is its tags, not its folder:

- the genre is one of the [spoken word genres](#spoken-word-genres) for a book, and "podcast"
  or "podcasts" for a podcast, either of them with the book's or show's own genre after a
  slash if you like: "Audiobook/Fantasy", "Podcast/News"
- or the media type says Audiobook or Podcast, as Mp3tag's `MEDIATYPE` and iTunes's media kind
  do; the player then reads the genre with the mark in front of it
- the album is the book's title or the show's name, on every track
- the album artist is the author or the host
- an episode's place in its show comes from its title (`S01E04`, `Episode 12`, `#12` or a
  date), else its full release date or a date in its file name, else its track number if no
  other episode of the show has the same one, else when the file arrived
- a book in one file (`.m4b`, or `.mp3` with chapter frames) shows its chapters, with
  `Settings > Playback Settings > Chapter Marks` on

EPUB, FB2 and MOBI books can be anywhere on the disk, and their title and author come from the book
itself. An image named after a book is its cover, in place of the one inside it:

```text
Books
├── Frank Herbert
│   ├── Dune.epub
│   ├── Dune.jpg    (optional: replaces the cover inside the book)
│   └── Dune Messiah.epub
└── Ursula K. Le Guin
    └── The Dispossessed.epub
```

A video sorts itself by its tags, else by its folders and name. The tags are those of an
`.m4v`, `.mp4` or `.mov` file - media kind, TV show, season and episode - which iTunes, Mp3tag,
Subler and most video taggers write. Laid out like this, nothing needs tagging:

```text
Movies
└── Title (2001)
    ├── Title (2001).m4v
    └── poster.jpg
TV Shows
└── Show Name
    ├── Season 1
    │   ├── Show Name S01E01.m4v
    │   ├── Show Name S01E02.m4v
    │   └── ...
    └── poster.jpg
Music Videos
├── Artist - Title.m4v
└── Artist - Title.jpg   (optional: replaces the art inside the video)
Podcasts
└── Show Name
    └── ...
```

- A TV episode is found from `S01E02`, `1x02` or a `Season 1` folder; a film's year from
  `(2001)` at the end of its name
- A poster is an image named after the video, else a `poster.jpg`, `cover.jpg` or
  `folder.jpg` beside it, else the one inside the file. A show's poster can sit in the show's
  folder or in each season's; a film's beside it only when the folder holds that film alone

The [Video guide](docs/podbox/video-guide.md) says how to convert a video the player will not
play.

## Artwork

Put the art beside your files, as the layouts above show:

- a cover as `folder.jpg` in its album's, book's or show's folder, or embedded in its files
- an artist's or author's picture as `folder.jpg` in their folder

All artwork should be:

- a JPEG (baseline or progressive), PNG, GIF, WebP or BMP file. JPEG is the quickest to process.
- embedded as JPEG or PNG, if embedded at all - the cache reads the art from only one track per
  album, so put the cover in every track.
- a sensible size - the cache stores 300x300px copies, and anything much larger takes longer to
  process.

Artwork is processed quietly in the background while the database is idle, so browsing stays
fast, but it can take a while for art to appear. `System > Background Tasks` shows what the cache
is doing. After adding art, run `Settings > Library > Maintenance > Update Art Cache` to pick it
up.

Art can also be kept in one folder of its own, away from your music, and a library laid out
differently still finds its art: see the [Artwork guide](docs/podbox/artwork-guide.md).

To fill your library with album and artist art, try
[rockbox-library-manager](https://github.com/cyberdeliaAI/rockbox-library-manager), or the
command-line [`fetch_pb art`](tools/fetch/art_fetch.md), from the
[Tools release](https://github.com/anthonyfletcher/podbox/releases/tag/Tools) for Windows and macOS.

## Lyrics

Lyrics are found when they are in a `.lrc`, `.lrc8` or `.snc` file beside the track with the
same name, e.g. `Artist/Album/01 Track.lrc`, or embedded in the file.

To fetch them for your library, run [`fetch_pb lyrics`](tools/fetch/lyric_fetch.md) from the
[Tools release](https://github.com/anthonyfletcher/podbox/releases/tag/Tools) against your mounted
iPod. It saves timed lyrics from LRCLIB beside each track it finds them for.

## Liner Notes and Biographies

The player reads pages written in Markdown from `/Notes`: `Albums/<Artist> - <Album>.md` for an
album, `People/<Name>.md` for an artist or anyone an album credits. Turn them on with
`Settings > Library > Music > Liner Notes and Biographies > Enabled`. The
[Liner Notes guide](docs/podbox/notes-guide.md) says how to write your own.

To fill them for your library, run [`fetch_pb notes`](tools/fetch/notes_fetch.md) from the
[Tools release](https://github.com/anthonyfletcher/podbox/releases/tag/Tools) against your mounted
iPod:

```bash
.\fetch_pb notes E:\ --contact you@example.com    # the first time: Wikipedia asks for a contact
.\fetch_pb notes E:\ --depth 1                    # producers, songwriters and band members too
```

Each album gets the opening of its Wikipedia article and its credits from MusicBrainz, and each
artist a biography; the player adds the track lists, the albums and the links between the pages.
`--tracks` adds a page about each album's songs. It never changes a page you wrote, and keeps
what it fetched in `.rockbox/fetch` on the iPod: leave that folder there, or the next run
cannot tell its pages from yours. A first run over a few hundred albums takes half an hour to an
hour. After it, `Settings > Library > Maintenance > Rebuild File Index` shows the new pages.

# First run

The first time PodBox starts, it builds your music database and art cache in the background,
which slows things down for a while (particularly on the iPod Video). `System > Background Tasks`
shows how far it has got.

All three jobs below run much faster from a Windows PC. Connect the iPod after PodBox has started
at least once, and run the tools from `.rockbox/tools/` in a command prompt, for example:

```bat
E:\.rockbox\tools\database_pb.exe
```

The tools are for Windows only. On a Mac or Linux, leave the player to do the work itself.

1. **`database_pb.exe`** builds the database. It does what
   `Settings > Library > Maintenance > Update Database` does, keeping play counts, ratings and
   positions; `database_pb.exe --rebuild` does what `Rebuild Database` does. When you eject the
   iPod it restarts itself to load the new database. `database_pb.exe --export` does what
   `Export Modifications` does: it writes your play counts and ratings to
   `.rockbox/database_changelog.txt` and changes nothing else.
2. **`artcache_pb.exe`** builds the art cache - run it after `database_pb.exe` if you have added
   music. It does what `Update Art Cache` does, and `artcache_pb.exe --rebuild` what
   `Rebuild Art Cache` does.
3. **`soundscan.exe`** analyses your music for the [Playlist Engine](#playlists), in about
   an hour rather than many on the player. Then turn the engine on with
   `Settings > Library > Playlist Engine > Enabled`.

# Installing themes

PodBox comes with two themes for each player, in the zip you install: Scrim, which it starts on
and which gets the most out of it, and iClassic, which is close to stock. Pick one under
`Settings > Appearance > Load Theme`. Any Rockbox theme works too, but without changes it will not
show dynamic colours or art in lists.

<img src="docs/podbox/images/ss_grid_iclassic.png" alt="iClassic Square: the main menu and Now Playing"/>

| Player | Themes |
|---|---|
| iPod Classic, iPod Video | [Scrim](themes/scrim/README.md), [iClassic Square](themes/iclassic_square/README.md) - classic, dark and light |
| iPod photo | [Scrim 220](themes/scrim220/README.md), [iClassic 220](themes/iclassic220/README.md) - classic, dark and light |
| iPod 4G | [Scrim 160](themes/scrim160/README.md), [iClassic 160](themes/iclassic160/README.md) |
| iPod mini | [Scrim 138](themes/scrim138/README.md), [iClassic 138](themes/iclassic138/README.md) |

They are updated with PodBox itself, so there is nothing extra to download.

### More themes

[PodBox Themes](https://github.com/anthonyfletcher/podbox-themes) has four more, made for
PodBox, for the iPod Classic and iPod Video: Obsede' 2, Bony, Jive and Themify 2. Download one
from its [latest release](https://github.com/anthonyfletcher/podbox-themes/releases/latest), or
`all-themes.zip` for all four, and copy the `.rockbox` folder inside to the iPod.

> **Find more themes in [Discussions](https://github.com/anthonyfletcher/podbox/discussions/categories/themes)**,
> where people share the themes they make.

### Making your own

[The Theme IDE](https://anthonyfletcher.github.io/podbox/theme-ide/) runs in a browser with
nothing to install: open a theme folder, edit its skins, and see each change on PodBox itself,
running beside the editor with a library of music to play. Chrome and Edge save to the folder in
place; other browsers can only read it. The [theme guide](docs/podbox/theme-guide.md) covers
what a theme can do on PodBox that it cannot on stock Rockbox.

---

# Connectivity

Each kind of connection below lists the players it works on. If you would like to help with
testing, please follow [this guide](docs/podbox/connectivity-testing-guide.md).

The USB and accessory settings below are under `Settings > System`, and some are shown only with
`Settings > Settings Mode` set to `Everything`.

What happens when you plug the iPod in is set by `Settings > System > Connections > When Connected`:
- `Automatic`, the default: a car plays from the iPod, and a computer gets `With a Computer`'s choice,
  Disk Mode unless you change it. Set `With a Computer` to `Automatic` and the iPod tries the
  network, then Disk Mode, then a plain USB drive, and keeps whichever the computer uses
- `Ask`: the iPod asks on its screen each time you plug it into USB - Disk Mode, Sound Card,
  Network, USB Drive, Charge Only, `Play from Car or Dock` for a car or a dock, or `DAC` - and
  connects nothing until you answer. Leave it alone for 10 seconds and it takes the highlighted choice, which is
  the one you picked last time. A dock that does not use USB plays without asking
- `Charge Only`: the iPod charges and nothing else connects
- To change your mind without unplugging, use `System > Change Connection`, or hold `Select` in
  Now Playing and choose `Change Connection`

### Web App

<img src="docs/podbox/images/ss_web_app.png" alt="The PodBox web app in a browser: albums in a grid, with Now Playing and Up Next beside them"/>

Plug your iPod into a computer and open [podbox.local](http://podbox.local) in a browser: your
library and what is playing, on the computer's screen, while the iPod carries on playing and
charging.
- `Settings > System > Connections > With a Computer` set to `Network`, or to `Automatic`, which
  tries the network first, then Disk Mode, and keeps whichever the computer uses. Or set
  `When Connected` to `Ask` and choose `Network` on the iPod's screen
- Albums, artists, songs, playlists and search; play anything, or add it to the queue
- Now Playing with the controls, the volume and what is up next, which you can jump to or remove from
- Liner notes and biographies under an album or artist, where you have them
- A mini player that stays on top of other windows, and a pop-up when the track changes
- `Disk Mode` in the corner hands the iPod over as a disk without unplugging it
- Nothing to install, and no internet needed: the computer's own traffic never goes through the
  iPod. Use [192.168.77.1](http://192.168.77.1) where `podbox.local` does not open
- Developers can build their own apps and pages on the [web API](docs/podbox/web-api.md)
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini, HiFi Walker H2

### Sound Card

<img src="docs/podbox/images/conn_sound_card.svg" alt="The iPod as a USB sound card for a laptop or an iPhone"/>

Your iPod can act as a sound card (a USB DAC) - a computer or iPhone plays through the iPod, out of its headphone socket, using the iPod's hardware.
- Tested on Windows, macOS, Ubuntu and iOS
- `Settings > System > Connections > With a Computer` set to `Sound Card`, and the iPod stays in use;
  or `Settings > System > Connections > Computer > Sound Card with Disk Mode` to have it with the disk
- The click wheel sets the iPod's volume while the computer plays through it
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini, HiFi Walker H2

### USB Host

<img src="docs/podbox/images/conn_usb_dac.svg" alt="The iPod sending digital audio to a USB DAC, which is powered by its own supply or by an injector in the cable"/>

Your iPod can output to a USB DAC - the iPod sends its audio digitally over USB to a
headphone amp or DAC, which does the conversion instead of the iPod.
- `Settings > System > Connections > USB DAC Output > Start Automatically` - on by default - or `Turn On`
  for a DAC with its own power supply that doesn't power the iPod
- The iPod supplies no power over USB, so the DAC needs its own supply - or you can use a
  USB splitter with a charger connected
- The HiFi Walker H2 powers the DAC itself: plug it in and choose `Turn On`. With a charger
  through a splitter, `Start Automatically` works as on the iPods. Only the H2's hardware
  revision 4 has been tried
- Most USB audio DACs should work; one that offers neither 44.1 nor 48 kHz will not
- A DAC also works through a USB hub; the iPod uses the first device it finds on the hub
- Where the DAC has its own volume control, the iPod's volume sets it, so the music reaches
  the DAC bit for bit at any volume
- DSD can go to the DAC as DSD, natively or as DSD over PCM (DoP), instead of being converted
  on the iPod: `Settings > System > Connections > USB DAC Output > Send DSD to DAC`, off by default
- Turn the DAC on or off from `System > Change Connection`, or from Now Playing: hold `Select`
  and select `Change Connection`
- A headset's buttons work through a DAC or Bluetooth dongle that passes them on, such as
  Apple's USB-C headphone adapter: play/pause, and on a headset with only that button, two
  clicks for the next track and three for the previous one, as on an earphone remote
- Its volume buttons change the iPod's volume once
  `Settings > System > Connections > USB DAC Output > Headset Volume Keys` is on; off by default
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini, HiFi Walker H2

### Docks and Receivers

<img src="docs/podbox/images/conn_spdif_dock.svg" alt="The iPod on a speaker dock; or plugged into an amplifier's USB socket, the amplifier showing the track playing"/>

Your iPod can send digital audio to a dock that takes it over the USB pins of the dock
connector.
- On by default, through `Settings > System > Connections > Dock > Accessory Protocol`
- Works with `Settings > System > Connections > With a Computer` set to `Disk Mode`, `Charge Only` or `Automatic`
- A dock's remote does what the click wheel would
- If an accessory takes control but plays nothing, try another model under
  `Settings > System > Connections > Car > Identify As` - some judge what a player can do by its model

A receiver or dock that browses an iPod shows what is playing, and lets you browse and play
your library from its own screen and remote:
- Artist, album and title of the playing track
- Playlists (On Repeat among them), Artists, Albums, Genres, Composers and Songs, as far as
  the accessory offers them, sorted the way the Music menu sorts them
- `Settings > System > Connections > Car > Library in Car` sets how many songs a list can hold -
  10,000 by default
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini, and the
  HiFi Walker H2 on a receiver's USB socket

Your iPod can mirror its screen on a TV - through a dock with a video output
- `Settings > System > Connections > Dock > TV Out > Turn On` - always off after a restart
- `Size` - `1x` (sharp, in the middle of the TV) or `2x` (fills most of it)
- `Standard` - PAL or NTSC, iPod Video only
- On an iPod Video, the iPod's own screen goes black while TV out is on
- Compatible with: iPod Classic, iPod Video

### Modern Cars

<img src="docs/podbox/images/conn_car.svg" alt="The iPod plugged into a car's USB socket; the car's screen shows the track playing"/>

A car that takes an iPhone over USB, but no longer an iPod, can now connect to your iPod. The iPod
speaks iAP2, the protocol an iPhone uses, and the car plays it as a USB media source - not CarPlay.
- Plays through the car's speakers, with the car's own buttons and steering-wheel controls for
  play, pause, skip, shuffle and repeat
- Title, artist, album, cover art and a moving progress bar on the car's screen
- Your whole library in the car's own browser - pick an artist, album, playlist or song there and the iPod
  plays it
- `Settings > System > Connections > Car > Support iPhone Accessories` - `Auto` by default. Auto recognises a car,
  and a computer still mounts the iPod as a disk, about a second later than it otherwise would.
  Shown only while `Accessory Protocol` is on
- `Settings > System > Connections > Car > Cover Art in Car` specifies where the cover comes from.
  `Prefer Cache` by default, which appears almost at once. `As Album Art`, `Prefer Embedded` and
  `Prefer Image File` send the original image - sharper, but slower to appear and more work for an iPod Video.
  Only JPEGs under 512 KB are sent as they are. A dock or older car gets the art cache's cover
  whichever is chosen; `Off` sends no cover to anything
- `Settings > System > Connections > In a Car` chooses what the car gets: `Play from Car` by
  default, `USB Drive` for the car's own player to read the files, `Charge Only`, or `Automatic`,
  which tries Play from Car, then USB Drive. `When Connected` set to `Ask` asks on the iPod's
  screen instead
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini,
  HiFi Walker H2

A car stereo that plays music from USB drives, but does not see the iPod, may read it with
`Settings > System > Connections > With a Computer` set to `USB Drive`, or to `Automatic`, which
tries USB Drive after the network and Disk Mode. Docks that play from the iPod over USB do not
work while it is set to `USB Drive`.

### Headphones

<img src="docs/podbox/images/conn_remote.svg" alt="Controlling the iPod from the earphone remote"/>

Some iPod Classic models can be controlled from an earphone remote.
- Works with any headphones that have a remote, not just Apple's EarPods
- Click for play/pause, two clicks for the next track, three for the previous
  one, and the volume buttons
- Always on. The multi-click skips are `Settings > Playback Settings > Remote Track Skip`, on
  by default; turning it off makes play/pause react quicker
- Compatible with: iPod Classic 120GB (Late 2008) and 160GB (Late 2009)

A USB headset's buttons work on every iPod and the H2, through a USB DAC - see [USB Host](#usb-host).

---

# Reporting a problem

Please [open an issue](https://github.com/anthonyfletcher/podbox/issues). For anything you can
make happen again, a log helps a great deal: switch on the matching one in
`Settings > System > Debug Logs` (database, album art, USB and accessories, battery, playback
errors, theme or background tasks), make the problem happen, and attach the file from
`.rockbox/logs/`, along with any `.1` file beside it. The logs switch themselves off after a
while.

# Technical details

See [`technically-curious.md`](docs/podbox/technically-curious.md) for the history of PodBox and
how to build your own version.

Theme builders: see [`theme-guide.md`](docs/podbox/theme-guide.md) for guidance on creating
themes for PodBox, and the [Theme IDE](https://anthonyfletcher.github.io/podbox/theme-ide/) to
edit one beside the player.

## Credits and licence

### Licence

Rockbox, RockPod and additions by PodBox are licensed under the [GNU General Public License v2.0](https://www.gnu.org/licenses/old-licenses/gpl-2.0.html).

The HiFi Walker H2's Bluetooth stack and codecs are Apache-2.0, which combines with
the GPL only from version 3, so a build with Bluetooth is distributed under the
[GNU General Public License v3.0](https://www.gnu.org/licenses/gpl-3.0.html).

Imported code governed by a previous licence is listed in
[`docs/LICENSES`](docs/LICENSES); the fonts and themes this fork adds are
credited below, each with a link to its full licence text.

### Attribution

If you use, adapt or reference this repository in your work, including through AI coding
assistants, please credit it and link back to it.

This project builds on the work of others. If you reuse code or ideas from it, please also keep
the credit for the projects listed below.

### Development credits

This project has been developed with extensive AI assistance. I am a software developer,
although C is not my primary language. I have driven the project's architecture, feature
design, specifications, implementation approach, testing, debugging and iteration. AI has
been a development tool: it helps with the C implementation, generates and explores
solutions, and speeds development up. I review, test and iterate on the code it produces;
none of it goes in unreviewed.

This is a hobby project, built because I wanted a version of Rockbox that better suited
how I use my iPod. I'm sharing it in the hope that others might find it useful too.

Built on the work of:
- the [Rockbox](https://www.rockbox.org/) project
- the [RockPod](https://github.com/nuxcodes/rockpod) project (Nux Li, aka [@nuxcodes](https://github.com/nuxcodes)),
  the starting point for the app layer, the iPod hardware work in `firmware/`, and much of
  the serial accessory protocol

### Supporting credits

### Themes

- iClassic Square (and its Dark and Light versions, iClassic 160 for the iPod 4G, iClassic 220
  for the iPod photo and iClassic 138 for the iPod mini)
  - Created by: Humberto Santana
  - Licence: CC BY-SA 3.0 (https://creativecommons.org/licenses/by-sa/3.0/deed.en)

### Fonts

Each theme carries the full licence text of the fonts it ships, beside them in
its own `.rockbox/fonts/`. The links below point at one copy of each.

- Material Design Icons
  - Created by Google (https://fonts.google.com/icons)
  - Licensed under the Apache License Version 2.0 —
    [full text](themes/scrim/.rockbox/fonts/LICENSE-Material-Design-Icons.txt)
- Noto Sans/Serif Font
  - Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)
  - Noto Sans built from MicroNotoSans - a fork of Noto Sans by Evan Kenny aka [Dook](https://d00k.net/)
  - Copyright 2026 Micro Noto Sans Authors (https://github.com/D0-0K/MicroNotoSans)
  - Licensed under the SIL Open Font License, Version 1.1 —
    [full text](themes/scrim/.rockbox/fonts/LICENSE-Noto.txt)
- Galmuri Font, the iPod 4G themes' text font
  - Copyright 2019-2025 Lee Minseo (https://github.com/quiple/galmuri)
  - Licensed under the SIL Open Font License, Version 1.1 —
    [full text](themes/scrim160/.rockbox/fonts/LICENSE-Galmuri.txt)
- Fusion Pixel Font, the games' text font
  - Copyright 2022 TakWolf (https://github.com/TakWolf/fusion-pixel-font)
  - Drawn with Galmuri (Lee Minseo), Miseki Bitmap (Mark Li), BoutiqueBitmap7x7
    (Luke Liu) and Misaki (Num Kadoma)
  - Licensed under the SIL Open Font License, Version 1.1, and Misaki under its
    own free licence — [full text](arcade/sdk/fonts/LICENSE-world.txt)

### Docks, receivers and remotes (iAP)

Thank you to the following, whose code or findings the dock and remote support is built on.
Which came from where is in [`iap-sources.md`](docs/podbox/iap-sources.md).

- RockPod by Nux Li aka [@nuxcodes](https://github.com/nuxcodes) (https://github.com/nuxcodes/rockpod)
  - The serial accessory protocol overhaul: identification, playback control, notifications,
    volume, chapters, authentication and album art
- Paul Sauro's Rockbox changes 7900, 7906, 7938 and 7940 (https://gerrit.rockbox.org)
  - Digital audio to docks: rate changes, charge-only mode and seeking from a remote
- libiap by mojyack (https://github.com/mojyack/libiap)
  - The USB accessory protocol core
- ipod-gadget and ipod by Andrew Onyshchuk aka [@oandrew](https://github.com/oandrew)
  (https://github.com/oandrew/ipod-gadget)
  - How cars behave, and the identities behind `Identify As`
- RodBox by [@RodrigoM09](https://github.com/RodrigoM09) (https://github.com/RodrigoM09/RodBox)
  - Over USB: telling a car each track's ID and what it can do with it, and telling it of a new
    track before its cover is ready; a rate change acknowledged only by the dock it was sent to

### Modern cars (iAP2)

Thank you to the following sources, which supplied the facts about the protocol - message
numbers, layouts and behaviour - that the iAP2 support is built on. Which fact came from where is in
[`iap2-sources.md`](docs/podbox/iap2-sources.md).

- carplayd by lvalen91 (https://github.com/lvalen91/carplayd)
  - The message table and the order of authentication and identification
- Nocturne by the Nocturne team (https://github.com/usenocturne/nocturne)
  - Now playing, the car's buttons and file transfers
- carplay-wifi-extractor by HaToan (https://github.com/HaToan/carplay-wifi-extractor)
  - The phone's side of the conversation
- JJTech0130's iAP2 gists (`carkit_iap2.py`, the `iap2.lua` Wireshark dissector)
  - The message names, and how to talk iAP2 to a real iPhone
- Adam Bell, "McLarens and CarPlay" (https://blog.adambell.ca)
  - Showed that a device can stand in for an iPhone in a car
- usbmuxd from libimobiledevice (https://github.com/libimobiledevice/usbmuxd)
  - Apple's USB mode requests
- pymobiledevice3 by doronz88 (https://github.com/doronz88/pymobiledevice3)
  - Fetched the iPhone's logs of its conversation with the car

### Speech

- NV Speech Player by NV Access (https://github.com/nvaccess/NVSpeechPlayer), GPL v2
  - The synthesiser and its rules for rhythm, ported to whole-number arithmetic for the iPod;
    based on Dennis Klatt's formant synthesiser
- The CMU Pronouncing Dictionary by Carnegie Mellon University
  (https://github.com/cmusphinx/cmudict), BSD licence, shipped as
  `.rockbox/speech/LICENSE-cmudict.txt`
  - How the words it holds are said
- "Automatic Translation of English Text to Phonetics by Means of Letter-to-Sound Rules", NRL
  Report 7948 (Elovitz, Johnson, McHugh and Shore, 1976), in John A. Wasser's public-domain
  transcription
  - How the words the dictionary lacks are said

### Search

- The Unihan database by the Unicode Consortium (https://www.unicode.org/charts/unihan.html)
  - Copyright Unicode, Inc.
  - Licensed under the Unicode License v3 — [full text](docs/LICENSES)
  - Each Chinese character's pinyin, by which Search finds names written in them

### Video

- ProkBox5g by prokopto-dev (https://github.com/prokbox/prokbox5g), GPL v2 or later
  - The VideoCore image the iPod Video plays video with (`bcmvideo.bin`, built from its
    `bcmfw/` with PodBox's patch, and `bcmvideo-mp4v.bin` from the same tree), the H.264
    decoder the H2 plays video with, and the rules that sort videos into movies, TV shows
    and music videos
  - The base of the VideoCore image the iPod Video draws Cover Flow with
    (`bcmcfb.bin`, its `bcmfw/` with PodBox's carousel), and the warm start that lets
    it take the screen over unseen
- FFmpeg (https://ffmpeg.org)
  - Copyright Fabrice Bellard and Michael Niedermayer
  - Licensed under the GNU Lesser General Public License v2.1 or later — [full text](docs/LICENSES)
  - The MPEG-4 and H.263 decoder's tables and inverse DCT, and the way DivX's packed
    B-frames are split (its `mpeg4_unpack_bframes`)
- The Independent JPEG Group's software, through FFmpeg
  - Copyright Thomas G. Lane
  - Licensed under the IJG licence — [full text](docs/LICENSES)
  - The inverse DCT for pictures decoded at half size. This software is based in part on the
    work of the Independent JPEG Group.

### Bluetooth (HiFi Walker H2)

- rockbox-h2-bluetooth by BlackIsBlack (https://github.com/BlackIsBlack/rockbox-h2-bluetooth),
  GPL v2 or later
  - The Bluetooth stack ported to Rockbox (first offered to Rockbox as Gerrit change 7384),
    the H2's radio start-up, and the Bluetooth app: pairing, A2DP, AVRCP and the headphones'
    battery
- Bluedroid, from Espressif's ESP-IDF (https://github.com/espressif/esp-idf), with its SBC encoder
  - Copyright Espressif Systems, and the Android Open Source Project and Broadcom for Bluedroid
  - Licensed under the Apache License Version 2.0 — [full text](docs/LICENSES)
- LDAC encoder (libldac) from the Android Open Source Project
  - Copyright Sony Corporation
  - Licensed under the Apache License Version 2.0 — [full text](docs/LICENSES)
- aptX and aptX HD encoders from the Android Open Source Project
  - Copyright the Android Open Source Project
  - Licensed under the Apache License Version 2.0 — [full text](docs/LICENSES)
- MicroBCSP (ubcsp), which starts the radio of the H2's hardware revisions 1 to 3, from BlueZ
  (https://github.com/bluez/bluez)
  - Copyright CSR Ltd.
  - Licensed under the MIT License — [full text](docs/LICENSES)

### USB network

- lwIP, the lightweight TCP/IP stack (https://savannah.nongnu.org/projects/lwip/)
  - Copyright Swedish Institute of Computer Science
  - Licensed under the BSD 3-Clause License — [full text](lib/lwip/COPYING)
  - The network stack behind the Network way of connecting, in `lib/lwip/`

### The Arcade IDE and the Theme IDE

The Arcade's game editor, in `arcade/sdk/`, and the Theme IDE, in `tools/theme-ide/`, are
built with these projects. Each carries the licences of all the code it takes in, in full: the
Arcade IDE inside its built file, the Theme IDE in `LICENSES.txt` beside its page and its player.

- [CodeMirror](https://codemirror.net) and [Lezer](https://lezer.codemirror.net),
  the code editor in both
  - Copyright Marijn Haverbeke and others; Lezer's JSON grammar Arun Srinivasan
  - Licensed under the MIT License
- [dockview](https://dockview.dev), the panels in both
  - Copyright mathuo
  - Licensed under the MIT License
- [Lucide](https://lucide.dev), the icons in both
  - Copyright Lucide Contributors, and Cole Bemis for the Feather icons it began from
  - Licensed under the ISC License
- [esbuild](https://esbuild.github.io), which builds both
  - Copyright Evan Wallace
  - Licensed under the MIT License
- [Acorn](https://github.com/acornjs/acorn), which reads a game's code in the Arcade IDE
  - Copyright its contributors
  - Licensed under the MIT License
- [fflate](https://github.com/101arrowz/fflate), compression in the Arcade IDE
  - Copyright Arjun Barrett
  - Licensed under the MIT License
- [vanilla-colorful](https://github.com/web-padawan/vanilla-colorful), the Arcade IDE's
  colour picker
  - Copyright 2020 Serhii Kulykov
  - Licensed under the MIT License
- [sfxr](https://www.drpetter.se/project_sfxr.html), the Arcade IDE's sound generators
  - Copyright 2007 Tomas Pettersson
  - Licensed under the MIT License
- [wasi-libc](https://github.com/WebAssembly/wasi-libc), a few C library routines
  in the engine the Arcade IDE and exported web pages run
  - Copyright the wasi-libc contributors, with parts from musl (Rich Felker, et al.)
    and cloudlibc (Nuxi)
  - Licensed under the MIT License, musl's parts under the MIT License and
    cloudlibc's under the BSD 2-Clause License —
    [full text](arcade/sdk/wasm/LICENSE-libc.txt)
- [Emscripten](https://emscripten.org), which builds the player the Theme IDE runs, and its C
  library
  - Copyright the Emscripten authors, with parts from musl (Rich Felker, et al.)
  - Licensed under the MIT License and the University of Illinois/NCSA Open Source License
- [SDL](https://www.libsdl.org), Emscripten's port, the Theme IDE player's screen and sound
  - Copyright Sam Lantinga
  - Licensed under the zlib License

### The library tools

`fetch_pb`, in `tools/fetch/`, is built with these projects. Its download carries the
licences of everything inside it in full, in `LICENSES.txt`.

- [mutagen](https://github.com/quodlibet/mutagen), which reads the audio files' tags
  - Copyright Joe Wreschnig, Michael Urman, Christoph Reiter and others
  - Licensed under the GNU General Public License v2.0 or later
- [Pillow](https://python-pillow.org), the images
  - Copyright Jeffrey A. Clark and contributors, and Secret Labs AB and Fredrik Lundh for PIL
  - Licensed under the MIT-CMU License
- [Requests](https://requests.readthedocs.io), the web requests
  - Copyright Kenneth Reitz
  - Licensed under the Apache License 2.0
- [PyYAML](https://pyyaml.org), which reads LRCLIB's word timing
  - Copyright Ingy döt Net and Kirill Simonov
  - Licensed under the MIT License
- [truststore](https://github.com/sethmlarson/truststore), the computer's own certificates
  - Copyright Seth Michael Larson, David Glick and Quentin Pradet
  - Licensed under the MIT License
- [PyInstaller](https://pyinstaller.org), which makes the program
  - Copyright the PyInstaller Development Team
  - Licensed under the GNU General Public License v2.0, with an exception for the programs
    it makes

### Other improvements

- Spun by Siebe Majoor aka [@majorsiebe](https://github.com/majorsiebe)
  (https://github.com/majorsiebe/Stats_for_iPod), GPL v2
  - The design of the Playback Report
- ProkBox5g by prokopto-dev (https://github.com/prokbox/prokbox5g), GPL v2 or later
  - The iPod Video's screen updated through the second DMA engine, Full Codec Voltage, ID3
    genres 148 to 191, and library, queue, FLAC, sound and USB fixes
  - The designs of automatic dither and its bit-perfect test, of writing the file table to
    the disk before the folders that point into it, and of a small routine that joins a
    tag's letters and accents, in place of utf8proc
- RockWheel by Sergei Sarkisian aka [@ssarkisy](https://github.com/ssarkisy)
  (https://github.com/ssarkisy/RockWheel), GPL v2 or later
  - Playback, decoding, Opus, HE-AAC, equalizer, carousel, database, memory, damaged-file,
    file system, USB, car iAP and volume fixes
  - Idle sleep, and the deep sleep at a 32 kHz clock on the iPod Video and Classic
  - The iPod Video's video held after a start or a seek until what was sent has reached
    the VideoCore's memory
  - The iPod Classic's USB controller and PHY shut down the way Apple's firmware does it
  - MP3's decoding thread on the iPod Video's second processor, and AAC's spectral
    decoding in ARM assembly
  - The iPod photo's screen written column by column in step with its refresh, and turned
    back on after sleep; the iPod Video 5.5G's panel set up again after each sleep
  - From its iPod Classic port: flash adapters recognised from more of what they report
    about themselves, and plugging in a headset no longer taken for a press of its button
  - The colour values of Screen Colour's Night, from its Night Shift; the routine that joins
    a tag's letters and accents without utf8proc, with its table generator and test; and
    the file system's crash test
  - The designs of decoding on the second processor, screen transitions and Night Shift,
    and of smoothing the covers' edges in Album Covers once they stop
- RodBox by [@RodrigoM09](https://github.com/RodrigoM09)
  (https://github.com/RodrigoM09/RodBox), GPL v2
  - Disk, USB, earphone remote, playlist engine and Analyze Music fixes, and a USB DAC's
    volume kept at or below 0 dB
- AstraPod by [@gfhdhytghd](https://github.com/gfhdhytghd)
  (https://github.com/gfhdhytghd/AstraPod), GPL v2
  - The USB Sound Card's mute, dock fixes, the iPod Classic's USB and file system fixes,
    crash screen and stack fixes, an audio buffer fix, and the earphone remote's volume
    stopping when its button is let go
  - The design of Album Covers' 3D motion, from its reading of the stock firmware's Cover
    Flow, and of smoothing the covers' edges
- Brik, AstraPod for the iPod Video 5.5G, by [@theMeisters](https://github.com/theMeisters)
  (https://github.com/theMeisters/Brik-AstraPod-derived-5.5g-lite-ver), GPL v2
  - A fix for choosing a track far down a long list, which played the one after it, and
    fewer wake-ups with the screen off and while the disk is working
- rockbox-library-manager by cyberdeliaAI (https://github.com/cyberdeliaAI/rockbox-library-manager),
  GPL v2
  - Album covers from Deezer, Apple and Discogs, and matching an album by its title and
    artist
- ipod-liner-notes and ipod-artist-photos by Polytracker (https://github.com/Polytracker/ipod-liner-notes,
  https://github.com/Polytracker/ipod-artist-photos), GPL v2
  - Liner notes from MusicBrainz credits, asking Last.fm again when it turns a request
    away, and taking back the files a tool wrote, the idea that became `--undo`
- PodBox's fork by Polytracker (https://github.com/Polytracker/podbox), GPL v2
  - From its notes-wiki branch: Liner Notes' labelled links, banners from a page's own
    picture, where a page opens and how it follows the playing track, the `Subheadings`,
    `Open At` and `When Playing` settings, and room in the JPEG decoder for all four
    Huffman tables
  - A database that will not load rebuilt once per boot, a deleted file's short name
    cleared before its long name, and the desktop tools reading file times as the player
    does
- PodBox's iPod photo port by Martin Curkovic (https://github.com/martincurkovic/podbox), GPL v2
  - The Arcade's Fill Screen stretch, and the photo's screen turned black while it sleeps
- PodBox's fork by cnoc30003-cmd (https://github.com/cnoc30003-cmd/podbox), GPL v2
  - A selected title in Scrim scrolling on every row
- Spielbox by Zeyphers (https://github.com/Zeyphers/spielbox), a fork of PodBox, GPL v2
  - The Classic's audio chip powered up when a game's sound starts
- PodBox for the FiiO X5 by Nioctris (https://github.com/Nioctris/podbox-fiio-x5), GPL v2
  - The old track silenced as soon as a skip is pressed, and a USB DAC's volume accepted
    when the DAC rounds it
- LZO by Markus F.X.J. Oberhumer (https://www.oberhumer.com/opensource/lzo/), GPL v2 or later
  - The decompressor in `h2_btfile`, which reads the H2's Bluetooth file from its flash
- Rockbox-radio by [@BrankovS](https://github.com/BrankovS)
  (https://github.com/BrankovS/Rockbox-radio), GPL v2 or later
  - The design of Radio: the library as always-on stations on an FM dial, which carry on
    while you are away and are joined part-way into a track

### Album Artwork in Screenshots

- Angine de Poitrine - Vol.II - [Website](https://anginedepoitrine.com/)
  - Artwork: Arielle Corbeau - [Website](https://www.instagram.com/ariellecorbeau)
- Battles - Gloss Drop - [Website](https://battles.warp.net/)
  - Artwork: Lesley Unruh - [Website](http://www.unruhphoto.com)
- Everything Everything - Get To Heaven - [Website](https://everything-everything.co.uk/)
  - Artwork: Andrew Archer - [Website](https://www.andrewarcher.com)
- Kowloon - Come Over - [Website](https://www.kowloonkowloon.com/)
  - Artwork: Ram Han - [Website](https://www.instagram.com/ram__han/)
- POLKADOT STINGRAY - 全知全能 - [Website](https://polkadot-stingray.jp/)
  - Artwork: Shizuku (雫) - [Website](https://www.instagram.com/plkshizuku/)
- Sabrina Carpenter - Man's Best Friend - [Website](https://www.sabrinacarpenter.com/)
  - Artwork: Bryce Anderson - [Website](https://www.instagram.com/brvceanderson)
- Spoon - Hot Thoughts - [Website](http://spoontheband.com/)
  - Artwork: Christine Messersmith
- Vampire Weekend - Contra - [Website](http://vampireweekend.com/)
  - Artwork: Complicated  

(syi-59e807fb6708)
<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/podbox/images/logo/podbox-horizontal-on-dark.svg">
    <img src="docs/podbox/images/logo/podbox-horizontal-auto.svg" alt="PodBox" width="300">
  </picture>
</h1>

**PodBox is a custom version of [Rockbox](https://www.rockbox.org), the open-source music player
firmware. It runs on the iPod Classic, Video, photo, 4G and first-generation mini, and on the
HiFi Walker H2.**

It shows album covers and artist photos in your lists, and matches the interface colours to the
album that's playing. You can also:

- build playlists from songs that sound alike
- listen to your library as radio stations
- follow lyrics in time with the song
- pick up audiobooks and podcasts where you left off
- read ebooks
- see a summary of your year in music
- play games made for the click wheel

<a href='https://ko-fi.com/P3J3200FZY' target='_blank'><img height='36' style='border:0px;height:36px;' src='docs/podbox/images/support_me_on_kofi_dark.png' border='0' alt='Buy Me a Coffee at ko-fi.com' /></a>

**[Features](#features) · [Install](#installation) · [Library setup](#setting-up-your-library) ·
[First run](#first-run) · [Themes](#installing-themes) · [Connectivity](#connectivity) ·
[Help](#reporting-a-problem)**

# Quick start

These steps are for an iPod. For a HiFi Walker H2, follow the [H2 guide](docs/podbox/h2-guide.md)
instead.

1. Check that your iPod is supported: the Classic (6th or 7th generation), Video (5th or 5.5th
   generation), photo or color, 4G with a greyscale screen, or first-generation mini. It needs
   the Rockbox bootloader installed
2. If you're coming from Rockbox or RockPod, read [what changes](#coming-from-rockbox-or-rockpod)
   first
3. Download the zip for your iPod from the
   [latest release](https://github.com/anthonyfletcher/podbox/releases/tag/latest). The
   [iPod install guide](docs/podbox/ipod-install-guide.md) says which one you need
4. Unzip it into the root of the iPod's disk, so that the `.rockbox` folder sits alongside your
   music, then eject

---

# Features

Button names here are the iPod's. Some are different on the HiFi Walker H2, and pressing two buttons
together does nothing there. See [the H2's buttons](docs/podbox/h2-guide.md#the-buttons).

## Appearance

<img src="docs/podbox/images/ss_grid_art_colours.png" alt="Screenshot"/>

The interface changes colour to match the album art. The default theme,
[Scrim](themes/scrim/README.md), is designed around this, with art filters, translucent panels
and a spectrum visualiser. It has two versions, each with a different Now Playing screen.

PodBox also includes [iClassic Square](themes/iclassic_square/README.md), which is styled after
the iPod classic. You can rearrange the menus and choose what the buttons do on the Now Playing
screen.

> **Want another look?** See [Installing themes](#installing-themes)

<details>
<summary>Details</summary>

- Match the theme's colours to the album or artist art
  - Depends on the theme
  - `Settings > Appearance > Interface Colours > Dynamic Colours`
- Choose whether the album's lighter or darker colour is used for the background
  - `Settings > Appearance > Interface Colours > Dynamic Colours Background`
- Choose whether long text scrolls or is cut short with "..."
  - `Settings > Appearance > Scrolling > Enabled`. On by default
- Keep separate appearance changes for each theme. They come back when you switch back to that
  theme
  - To reset them, use `Settings > Appearance > Forget My Changes`
- Choose what's on the main menu and in what order, including items from the Music menu
  - `Settings > Appearance > Menus > Edit Menus > Main Menu`
- Hide or move the rows in Music, Audiobooks, Podcasts, Playlists, Books and System. You can also
  hide rows in any context menu
  - `Settings > Appearance > Menus > Edit Menus`, or hold `Select` on a row
- Change a theme's options on the player
  - `Settings > Appearance > Theme Options`, if the theme has any
  - To change an option from the Now Playing screen, hold `Select` on it and choose
    `Assign to Button`, then set a button to `Theme Toggle`. Each press moves to the next choice
- Show album art or artist art on the Now Playing screen
  - Depends on the theme, which must show album art
  - `Settings > Appearance > Now Playing Screen > Now Playing Artwork`
  - `Auto` shows the artist if you started from `Music > Artist`, and the album if you started
    from `Music > Album`
- Remove extra text such as "(feat. ...)", "[Live]" or "- 2021 Remaster" from names on the Now
  Playing screen and in the Playback Report
  - `Settings > Appearance > Now Playing Screen > Trim Titles`. Off by default
  - Add your own patterns in `.rockbox/library/user/trim.txt`. Updates don't change this file
- Choose what the buttons do on the Now Playing screen. You can set `Select`, `Menu`, a long press
  of `Play`, and `Select` and `Play` together
  - Actions include going back to the list you started from, opening the queue, lyrics, Music or
    Album Covers, going to the playing album, adding the track to a playlist, and stopping
  - `Settings > Playback Settings > Now Playing Screen > Select Action`, `Menu Action`,
    `Long Press Play Action` and `Select + Play Action`
  - To move through a song as Apple's firmware does, set `Select Action` to `Scrub`, press
    `Select` and turn the wheel
  - `Go to Album Via` chooses whether the album opens by itself or inside Music
  - To change what the screen shows, use `Settings > Appearance > Now Playing Screen`
- Start a sleep timer from the Now Playing screen, with your usual length already selected
  - Hold `Select`, then choose `Power & Sleep > Sleep Timer`. `Sleep` and `Shut Down` are there
    too
- Use matching dialogs throughout the player, with rounded corners and colours that follow the
  theme
  - `Settings > Appearance > Dialogs`
  - Setting values, theme options and button actions open in a dialog over the menu, not on a
    separate screen
- Show a scroll bar beside lists that don't fit on the screen
  - `Settings > Appearance > Interface Elements > Scroll Bar`. Loading an iClassic theme turns it
    on, and loading Scrim turns it off
  - The iClassic themes use the iPod's design, and Scrim has a different one
- Tilt the cover on iClassic Square's Now Playing screen, as on the iPod classic
  - `Tilted Cover` in the theme's options. On by default
- Slide between menus, lists and Now Playing, as on an iPod
  - `Settings > Appearance > Interface Elements > Screen Transitions`. Off by default, but a theme
    can turn it on, as iClassic Square does. If you change it, your choice is kept with the theme
  - Not available on the H2
- Use warmer colours at night, or show everything in black and white
  - `Settings > Appearance > Screen Colour`. Choose `Night`, `Black and White`, or `Auto Night` to
    use warmer colours between times you set
  - Not available on the iPod 4G or mini, which have greyscale screens, or on the H2
- Select several tracks, folders or files at once
  - Hold `Select` on one and choose `Select...`
  - Press `Select` to tick or untick a row. To tick several in a row, hold `Select` and turn the
    wheel. Turn it back to untick them
  - Press `Play/Pause` to play the ticked rows, queue them or add them to a playlist
  - In the queue, `Move Here` moves them after the selected track and `Remove` removes them. In
    `Files`, you can also use `Cut`, `Copy` and `Delete`
  - Press `Menu` to cancel
- In any menu, press `Left` to go back one level, or `Menu` to go to the main menu
  - To make `Menu` go back one level, as on a stock iPod, set `Settings > System > Menu Button` to
    `Back`
- Return to the last row you used in the settings menus and Music lists, or always open the main
  menu at the top
  - `Settings > Appearance > Menus > Remember List Positions` and `Menu Returns to Top`. Both are
    off by default

</details>

## Music

<img src="docs/podbox/images/ss_grid_art_rows.png" alt="Screenshot"/>

**Music** replaces Rockbox's Database menu. It can show cover art and artist photos in its lists,
and has more ways to sort, shuffle and explore your library. You can hide or reorder any of its
views, or add them to the main menu.

<details>
<summary>Details</summary>

- Show album covers and artist photos in lists
  - Depends on the theme
  - See [Artwork](#artwork) to set up your art
  - `Settings > Appearance > Interface Elements > Art Rows > Album Art Rows` and
    `Artist Art Rows`
  - To use an artist's latest album cover when there's no photo, turn on
    `Settings > Appearance > Interface Elements > Art Rows > Album Cover If No Photo`. Off by
    default
- Show each album's release year before or after its name
  - `Settings > Library > Music > Show Year in Album Lists`. Off by default
- Sort albums by name, by year (oldest or newest first), or by artist and then name or year
  - `Settings > Library > Music > Sort > Albums By`
- Sort artists by name or by most played
  - `Settings > Library > Music > Sort > Artists By`
- Ignore "The", "A" or "An" at the start of a name when sorting
  - `Settings > Library > Music > Sort > Ignore The/A/An`. Off by default
- List an album under more than one artist. Separate the names with ";" in the Album Artist tag:
  "Madonna; Charli XCX" appears under both artists in Music, Artist Portraits, the charts and
  Search
  - `Settings > Library > Music > Split Album Artists`. Off by default
  - If an artist doesn't have a folder, such as a guest on someone else's album, add their picture
    to `Artwork/People`, for example `Artwork/People/Charli XCX.jpg`. See the
    [Artwork guide](docs/podbox/artwork-guide.md)
- Play a random album
  - `Music > Random Album`
- Shuffle albums but keep each album's tracks in order
  - Choose `[Shuffle Albums]` at the top of any list of two or more albums
- Hide the `[All Tracks]`, `[Random]` and `[Shuffle Albums]` rows at the top of the Music lists
  - `Settings > Library > Music > Extra Rows`
  - You can still play every track by an artist or in a genre from its context menu
- See an album's cover, artist, year, track count and length above its tracks
  - Depends on the theme. Scrim shows it by default, and you can turn off `Album Header` in its
    options
  - If an album has several discs, track numbers include the disc: 1-1, 1-2, then 2-1
- Avoid adding the same track to a saved playlist twice. PodBox asks before adding a duplicate track.
  If you add an album, folder or selection, it skips the duplicates and tells you how many there were
- Sort accented names with unaccented ones, so "Álvaro" is next to "Alvaro" and not after "Z"
  - If you're updating from an older version, run `Rebuild Database` to use the new order
- Rate a track, or every track on an album, from 0 to 10
  - Hold `Select` on it and choose `Set Song Rating` or `Set Album Rating`
- Play a track straight away without losing your queue
  - Choose the track while the queue is playing, then choose `Play Now`. The rest of the queue
    continues afterwards
  - If you choose the track that's already playing, PodBox opens Now Playing and doesn't restart
    it
- See your most played, recently played and forgotten albums and artists
  - `Music > Playback History`
- Send your listening history to Last.fm
  - Set `Settings > Playback Settings > Logging` to `On + Last.fm`. PodBox writes a scrobble log
    that you can upload from a computer
- See how much of an album or artist you've listened to
  - Hold `Select` on the album or artist and choose `Listening Progress`
- Add your own views to the Music menu, or show an artist's groupings above their albums
  - See the [Music menu guide](docs/podbox/music-menu-guide.md)

</details>

## Search

<img src="docs/podbox/images/ss_grid_fast_search.png" alt="Screenshot"/>

Search finds tracks, albums and artists as you type. You enter text on a single line with the
click wheel, which replaces Rockbox's on-screen keyboard grid.

<details>
<summary>Details</summary>

- Search from `Music > Search`
- Choose the order of the results in `Settings > Library > Search`
- Search without typing accents: `A` finds "Ä" and `SS` finds "ß"
- Search for Japanese names in romaji, Korean names in romanised spelling, and Chinese names in
  pinyin. For pinyin you can type the whole name or just the first letters: `ZJL` and
  `ZHOUJIELUN` both find 周杰伦
- Skip letters that wouldn't match anything as you turn the wheel
  - `Settings > Library > Search > Restrict Letters`. Off by default

</details>

## Audiobooks

<img src="docs/podbox/images/ss_grid_audio_books.png"/>

PodBox remembers your place in each audiobook automatically. Books have a separate Audiobooks
menu, so they don't get mixed up with your music. You can also add bookmarks, browse chapters,
change the playback speed and see your listening stats.

<details>
<summary>Details</summary>

- Keep audiobooks in a separate menu, and out of Music and the carousels
  - `Settings > Library > Music > Segregate Audiobooks`. The default, `Auto`, does this whenever
    you have audiobooks
  - <a id="spoken-word-genres"></a>PodBox treats a track as an audiobook if its media type is
    Audiobook, or if its genre:
    - contains "audiobook", "audio book" or "spoken word"
    - is exactly "book", "books", "spoken" or "speech"
  - To include the book's genre, add it after a slash, as in "Audiobook/Fantasy". You can then
    find it in `Audiobooks > By Genre`. Book genres don't appear in Music's `Genre` list
  - If a book's media type is Audiobook and its genre is `Fantasy`, it's listed under
    "Audiobook/Fantasy"
- Show book covers and author photos in lists
  - Depends on the theme
  - `Settings > Appearance > Interface Elements > Art Rows > Audiobook Art Rows` (on by default)
    and `Audiobook Author Art Rows`
- See which books you've finished, started or not started
  - `Audiobooks` opens on `In Progress`. Scroll up for `Search` and `Finished`, or down for
    `Not Started`, `By Title`, `By Author`, `By Series`, `By Genre` and `Listening Stats`. Empty
    lists are hidden, and `By Series` only appears if you have a book in a series
  - Choose a book to play it from where you left off
  - To move a book to another list, hold `Select` on it and choose `Mark as...`. It stays there
    until you next play the book. The same menu has `Listening Stats`, `Book Info` and
    `Show in Files`
- See your listening stats, including time listened, time left at your current speed, start and
  finish dates, longest session and best streak of days
  - Hold `Select` on a book or podcast and choose `Listening Stats`. For a book, this also lists
    the chapters you haven't heard yet
  - For your overall stats, go to the bottom of `Audiobooks` or `Podcasts`
- List the books in a series in order
  - `Audiobooks > By Series`. Give every book in the series the same grouping tag, without a
    number
  - Put each book's number in the `SERIES-PART` tag, or in the movement number tag that some
    audiobook tools use (`MVIN` in MP3, `©mvi` in M4B). You can use decimals, such as `2.5` for a
    novella
  - Books without a number come after the numbered ones. If none are numbered, the series is
    sorted by year
  - `Book Info` shows the grouping as `Series` and the composer as `Narrator`
- Bookmark places in a book
  - While a book plays, hold `Select` and choose `More... > Create Bookmark`
  - To see your bookmarks, hold `Select` on the book and choose `Bookmarks`, or open `More...` from
    Now Playing. Choose a bookmark to play from there, or hold `Select` on it to delete it
- Browse chapters when a book is a single file
  - `Settings > Playback Settings > Chapter Marks`. On by default for audiobooks and podcasts
  - Works with chapter marks in `.m4b`, `.m4a`, `.mp3`, Ogg and Opus files
  - While a book plays, hold `Select` on the Now Playing screen and choose `Browse Chapters`
- Change the playback speed of audiobooks and podcasts without changing the pitch. Music isn't
  affected
  - `Settings > Playback Settings > Spoken Word Speed`, or hold `Select` on the Now Playing screen
- Skip a set time in a book, not a whole track
  - `Settings > Playback Settings > Spoken Word Skip Length`. It uses the same value as
    `Skip Length` until you change it
- Rewind a few seconds when you resume a book, without changing how music resumes
  - `Settings > Playback Settings > Fast-Forward/Rewind > Spoken Word Rewind Before Resume` and
    `Spoken Word Rewind on Pause`. They use the same values as music until you change them
- Stop at the end of a chapter with the sleep timer
  - While a book plays, hold `Select` on the Now Playing screen, then choose
    `Power & Sleep > Sleep Timer > End of Chapter`

</details>

## Podcasts

<img src="docs/podbox/images/ss_grid_podcasts.png"/>

PodBox remembers your place in every episode and shows the newest episodes first. You can see
which episodes you've started or finished, read their notes and check your listening stats.

<details>
<summary>Details</summary>

- Keep podcasts in a separate menu, and out of Music and the carousels
  - `Settings > Library > Music > Segregate Podcasts`. The default, `Auto`, does this whenever you
    have podcasts
  - PodBox treats a track as a podcast if its media type is Podcast or its genre is "podcast" or
    "podcasts"
- Sort shows by name, or by newest episode
  - `Settings > Library > Music > Sort > Shows By`
- Find episodes by status or show
  - `Podcasts` opens on `In Progress`. Scroll up for `Search` and `Finished`, or down for
    `Not Started`, `All Episodes`, `By Show` and `Listening Stats`. Empty lists are hidden
- Play the episodes of a show you haven't heard yet
  - Open the show and choose `[Play Unplayed]`, above the newest episode
- Read an episode's notes under the list
  - Depends on the theme. Scrim shows them by default, and you can turn off `Episode Notes` in its
    options
- Mark episodes as played or delete the ones you've finished
  - Hold `Select` on an episode for `Mark as...` (`Finished` or `Not started`) and
    `Mark Older as Finished`
  - Hold `Select` on a show for `Mark All as Finished` and `Delete Finished Episodes`. If other
    shows have finished episodes too, you'll also see `Delete All Finished Episodes`
- Show podcast art in lists
  - Depends on the theme
  - `Settings > Appearance > Interface Elements > Art Rows > Podcast Art Rows`. On by default
- Choose whether Search lists matching episodes or shows first
  - `Settings > Library > Search > Podcast Order`

</details>

## Album Covers and Artist Portraits

<img src="docs/podbox/images/ss_grid_carousel.png" alt="Screenshot"/>

**Album Covers** and **Artist Portraits** are two carousels on the main menu that let you browse
your library by its art. Choose a cover to open the album, or an artist to see their albums. Both
run much faster than Rockbox's cover browser, especially on the iPod Video.

<details>
<summary>Details</summary>

- Choose whether selecting an album shows its tracks or starts playing it
  - `Settings > Library > Carousel > On Album Select`
- Show the covers in 3D, or flat on either side of the current one
  - `Settings > Appearance > Carousel > View Mode`
- Change the look of the covers with art filters
  - `Settings > Appearance > Carousel > Artwork Filter`
- Show a reflection under the covers
  - `Settings > Appearance > Carousel > Reflection`. Choose `Off`, `Short` or `Tall` (the default)
- Sort the carousels the same way as Music, or separately
  - `Settings > Library > Carousel > Sort > Same as Music`. Off by default
- Choose a fixed background colour that doesn't change with the album art
  - `Settings > Appearance > Carousel > Background > Custom`
- Spin to a random album or artist
  - Hold `Play`
  - `Settings > Library > Carousel > Random Spin Length` sets how far it spins
- Jump to the next letter, or the next year if you sort by year
  - Press `Left` or `Right`, or hold to keep going
- Scroll smoothly in 3D, as in Cover Flow on the iPod Classic
  - If you turn the wheel quickly, the covers keep gliding as far as they've loaded
  - Covers that are still loading appear as a block of their main colour, if you've seen them
    before
  - The covers are positioned as on a stock iPod, so the side covers keep more of their height
- Scroll smoothly on the iPod Video even while music plays, because its graphics chip draws the
  covers

</details>

## Featured Artists

<img src="docs/podbox/images/ss_grid_featured_in.png"/>

PodBox finds guest artists named in your tags, such as *Song (feat. Somebody)*. You can browse
their tracks even if you don't have any of their albums.

<details>
<summary>Details</summary>

- Browse the guest artists on your tracks, and see the tracks any artist appears on as a guest
  - Turn on `Settings > Library > Music > Featured Artists`, then open `Music > Featured Artists`.
    Off by default
- Show a photo beside each guest
  - `Settings > Appearance > Interface Elements > Art Rows > Featured Artist Art Rows`. Off by
    default
  - Save photos as `Artwork/People/<Name>.jpg`, or download them with
    [`fetch_pb art --featured-artists`](tools/fetch/art_fetch.md)
- See the [Featured Artists guide](docs/podbox/featured-artists-guide.md) for more

</details>

## Lyrics, Liner Notes and Artist Biographies

<img src="docs/podbox/images/ss_grid_notes_lyrics.png"/>

Lyrics scroll in time with the song.

Artists and albums can also have pages with biographies and liner notes, linked together like a
small wiki. Write your own, or download them from Wikipedia and MusicBrainz. PodBox adds the track
lists and discographies.

<details>
<summary>Details</summary>

- See the lyrics of the song that's playing
  - Press `Select` and `Play` together on the Now Playing screen. You can change what this does
  - To change how they look, use `Settings > Library > Viewers > Lyrics Viewer`
  - Download timed lyrics for your whole library with
    [`fetch_pb lyrics`](tools/fetch/lyric_fetch.md). See [Lyrics](#lyrics)
- Turn on liner notes and biographies
  - `Settings > Library > Music > Liner Notes and Biographies > Enabled`. Off by default
- Read the notes for the album that's playing, starting at the current track
  - Hold `Select` on the Now Playing screen and choose `Liner Notes`
  - You can also assign `Liner Notes` to a button in
    `Settings > Playback Settings > Now Playing Screen`
- Open a page from your library
  - Hold `Select` on an album for `Liner Notes`, or on an artist for `Biography` or `Mentions`
- Write your own pages
  - Save them as Markdown files in `/Notes`, or beside the music as `bio.md` and `notes.md`
  - To link to another page, put a name in square brackets, such as `[Steve Gadd]`. Capitals,
    accents and punctuation don't matter
  - To link to a track's lyrics, add `{{lyrics}}` under its heading
- Add lyrics links to every album's track list
  - `Settings > Library > Music > Liner Notes and Biographies > Lyrics in Track Lists`
  - `Lyrics Links` chooses whether the link for the song that's playing opens the lyrics screen, in
    time with the music
- Download pages for your whole library from Wikipedia and MusicBrainz with
  [`fetch_pb notes`](tools/fetch/notes_fetch.md)
  - It never changes a page you wrote. See
    [Liner Notes and Biographies](#liner-notes-and-biographies)
- Get basic pages automatically. If you haven't written a page for an artist, PodBox makes one that
  lists their albums and the pages that mention them. Album pages list the tracks
- Follow links with the wheel and `Select`, and go back with `|<<`
  - Choose a link to a track to play the album from there, or press `Play` on an album's page to
    play the whole album
- Add lists that update automatically
  - Write `{{albums}}`, `{{tracks}}`, `{{played}}` (recently played tracks) or `{{mentions}}` (pages
    that mention this one) where you want the list to appear
- Show the album cover or artist picture at the top of the page, with matching page colours
  - `Settings > Library > Music > Liner Notes and Biographies > Banners` and `Colours`
- See the [Liner Notes guide](docs/podbox/notes-guide.md) for more

</details>

## Books, Documents and Pictures

<img src="docs/podbox/images/ss_grid_books.png" alt="Screenshot"/>

**Books** keeps all your EPUB, FB2 and Kindle books in one library, with covers, bookmarks and
reading stats. PodBox remembers your place in each one, and you can choose the font, text size and
colours.

The text viewer also opens txt, pdb, docx, pdf, md, html, rtf and lrc files. The image viewer opens
JPEG (including CMYK), PNG, GIF, WebP and BMP pictures.

<details>
<summary>Details</summary>

- Browse all the EPUB, FB2 and Kindle (MOBI, AZW3) books on the player from `Books` on the main
  menu
  - Kindle books with copy protection won't open
  - `Books` opens on `In Progress`. Scroll up for `Search` and `Finished`, or down for
    `Not Started`. `In Progress` and `Finished` list the books you read most recently first
  - `Search` finds books by title or author
  - You can also browse `By Title`, `By Author`, `By Subject` and `By Series`. A book with several
    subjects is listed under each one
  - Press `>>|` on the last page to close the book and move it to `Finished`
  - Hold `Select` on a book for `Mark as...`, which moves it to another list, and for
    `Browse Chapters`, `Bookmarks`, `Book Info`, `Reading Stats` and `Show in Files`
- Return to the last document you were reading with `Continue Reading` on the main menu
- Bookmark a page
  - Hold `Menu` while reading and choose `Create Bookmark`
  - To see your bookmarks, choose `Bookmarks` from the same menu or the book's menu. Select one to
    open it, or hold `Select` on it to delete it
- Search the text of a book
  - Hold `Menu` while reading and choose `Find`. It searches from the current page to the end of the
    book. Use `Find Next` to keep searching, or press any button to stop
- See your reading stats for one book or all of them
  - Choose `Reading Stats` from a book's menu, or at the bottom of `Books`
  - Stats include time spent reading, pages a day, words a minute, time left, start and finish
    dates, longest session and best streak of days
  - Pages you skip past, or reread in the same session, aren't counted
- Choose the font, text size, margins, line spacing, alignment, paragraph indent and colours
  - `Settings > Library > Viewers > Text Viewer`
  - `Larger Text` and `Smaller Text` move through the sizes available for the font
  - `Reading Backlight` and `Reading Brightness` change the screen only while you're reading
- Read footnotes without losing your place
  - Footnotes are shown as `[1]` in the text. Hold `Select` on a page to read the notes for it
- See a book's cover and pictures, each on a separate page
  - `Settings > Library > Viewers > Text Viewer > Pictures`. On by default
- Move between chapters
  - Hold `|<<` for the start of the chapter, or `>>|` for the next one
- Move quickly through a book with the wheel, one percent at a time
  - `Settings > Library > Viewers > Text Viewer > Wheel Scrubs`. Off by default
  - Press `Select` to go to the new place, or any other button to stay where you are
- Turn the player sideways and read with one hand
  - `Settings > Library > Viewers > Text Viewer > Reading Orientation`, or double-click `Play` on an
    upright page
  - Press `Play` and `Menu` to turn pages, or hold them to move between chapters
  - Click the button at the top to leave, or hold it for the settings
  - Double-click the button at the bottom to swap hands, or hold it to return to an upright page
- Zoom in on a picture and move around it
  - Hold `Menu` in the image viewer and choose `Zoom`
  - To move around, hold `Select`, or choose `Pan` from the same menu. Use the wheel to move up and
    down, and `|<<` and `>>|` to move sideways. Click `Menu` when you've finished
- List all the documents or pictures on the player, and search them or sort them by type
  - These lists are hidden by default. Add them in
    `Settings > Appearance > Menus > Edit Menus > Main Menu`

</details>

## Videos

<img src="docs/podbox/images/ss_grid_videos.png" alt="Screenshot"/>

**Videos** keeps your movies, TV shows, music videos and video podcasts in one library, with
posters. TV shows are sorted by season and episode. Videos resume where you left off, and
Continue Watching lists the ones you haven't finished.

Videos play on the iPod Video, iPod Classic and HiFi Walker H2.

<details>
<summary>Details</summary>

- Open `Videos` from the main menu. It appears once PodBox finds your first video
  - Plays H.264 and MPEG-4 video up to 640x480 in `.m4v`, `.mov`, `.mp4`, `.mkv` or `.avi` files,
    with AAC, MP3, AC-3, FLAC, Opus or uncompressed sound
  - Plays phone and camera video in `.3gp` files (H.263, up to 352x288), but not AMR sound
  - H.264 video must use the Baseline profile, so you'll need to convert most downloads first. The
    [Video guide](docs/podbox/video-guide.md) has the commands
  - MPEG-4 video can include B-frames, as used by DivX and Xvid
  - See [Setting up your library](#setting-up-your-library) for where to put videos and posters
- Find shows by name, and videos by title or artist, with `Search` at the top of `Videos`
- See the time and volume in a bar along the bottom of the screen
- Press `Menu` to leave a video. It resumes from there next time
- Choose which rows appear in `Videos`, and their order
  - `Settings > Appearance > Menus > Edit Menus > Videos`
- Show posters in lists
  - `Settings > Appearance > Interface Elements > Art Rows > Video Art Rows`

</details>

## Playback Report

<img src="docs/podbox/images/ss_grid_playback_report.png" alt="Screenshot"/>

See a summary of your listening, like the year-end reviews from streaming services. PodBox creates
it on the player from your listening history, with your top artists, albums and songs, a card for
every week, and achievements to unlock. It's based on
[Spun](https://github.com/majorsiebe/Stats_for_iPod).

<details>
<summary>Details</summary>

- Open `Playback Report` from the main menu
  - It uses your listening history, which PodBox records unless you turn off
    `Settings > Playback Settings > Logging`
  - It opens on All Time, which covers your whole history
- Browse the report as sections of cards. Turn the wheel to move through a section, and press
  `Left` or `Right` to change section
  - **In Numbers** - minutes listened, plays, different tracks, skips and your peak hour. Charts show
    what you play in the morning, afternoon, evening and at night, and how often you listen after
    midnight
  - **Week by Week** - how many weeks you listened in, your best day and your longest run of days,
    then a card for every week with its minutes and a daily chart
  - **Top Artists**, **Top Songs** and **Top Albums** - your top ten of each, with artwork, ranked
    by plays or minutes
  - **Skips** - how often you skip, the songs you skip most, and your most played songs that you've
    never skipped. A play counts as a skip if you stop it after 5 seconds but before halfway (or
    before 4 minutes, for longer songs)
  - **Year vs Year** - compares your minutes, plays, different tracks, top artist, album and song,
    and most skipped song with the year before. During the current year, it compares the same dates
    in both years. It appears when you choose a year and have plays from the year before
  - **Achievements** - over 300 badges for things like minutes, plays, skips, night listening,
    streaks and record days. Each shows the date you earned it, and the next badge in each series
    shows how close you are. Badges always count your whole history
  - **Newly Unlocked** - badges you've earned since you last looked. It comes first when there are
    any
- Press `Select` on a card for more detail
  - For an artist: minutes, plays, songs, skips, and top album and song
  - For a song: its artist, album and stats
  - For a week: its stats, top artist and top song
  - For a badge: what it's for and when you earned it
- Press `Play` on an artist, album or song to play it
- Hold `Menu` to choose a year or All Time, or to open the settings
  - `Save Top 100 as Playlist` saves your 100 most played songs for that period as a playlist, such
    as `Top 100 2026` or `Top 100 All time`. It replaces the one you saved before

</details>

## Playlists

<img src="docs/podbox/images/ss_grid_playlist_engine.png" alt="Screenshot"/>

PodBox can build playlists for you. The Playlist Engine analyses how each track sounds, including
its tempo, loudness, tone and key. It uses this to:

- group songs by mood
- find songs similar to one you like
- move gradually from one mood to another
- order decade and genre playlists so that each track flows into the next

**Radio** turns your library into a set of stations, based on the decades, genres and moods you
have most of. Turn the wheel to tune between them. As with real radio, the stations carry on while
you're away.

**Build a Playlist** makes a playlist from rules you choose, such as Jazz or Soul, 1965 to 1979,
rated 4 or higher. It updates as you add music.

<details>
<summary>Details</summary>

- Turn on the Playlist Engine with `Settings > Library > Playlist Engine > Enabled`. This starts
  analysing your music
  - The analysis takes a long time on the player, which must be connected to a charger.
    `soundscan.exe` is much faster if you have a Windows PC (see [First run](#first-run))
  - Radio, Decades, Genres, On Repeat and Build a Playlist work without it. Turning it on adds mood
    stations and Around the Clock to Radio, and puts Decades and Genres in an order that flows. The
    other features below need it, apart from editing saved playlists
- Listen to your library as radio stations
  - Choose `Radio` on the Playlists screen. To add it to the main menu, use
    `Settings > Appearance > Menus > Edit Menus > Main Menu`
  - You start with twelve stations: All Music, and your biggest decades and genres. With the Playlist
    Engine on, there are also moods and Around the Clock, which changes mood with the time of day
  - Turn the wheel to tune. You'll hear static between stations, and each one fades in as you get
    close. To choose a station by name, hold `Select`
  - Press `Left` or `Right` to jump between stations
  - Press `Play` to pause. When you press it again, the station will have moved on, as real radio
    does. Hold `Play` to stop
  - Press `Select` to use the wheel for volume. It returns to tuning after three seconds
  - Hold `Menu` for the quick screen, as on Now Playing
  - Stations keep going while you're away. If you come back after ten minutes, the station will be
    ten minutes further on
  - Long silences are skipped. If a track goes quiet for ten seconds with at least 30 seconds left,
    such as before a hidden track, the station plays the next song
  - While you're listening to a station, or have paused it, Now Playing opens the radio
- Choose your radio stations
  - Hold `Select` to open the list of stations, then choose `Add Station` to add a genre, decade,
    mood or one of your playlists. Playlists are shuffled
  - Hold `Select` on a station to remove it. `Reset Stations` brings back the original set
  - You can also hold `Select` on a decade, genre, mood or playlist on the Playlists screen and
    choose `Add as Station` or `Remove Station`
  - If you delete a playlist, its station is removed too
  - `Settings > Playback Settings > Playlists > Station Memory` sets how long a station waits before
    repeating a track. The default is a week
- Add jingles between songs
  - Put audio files in a `Stations` folder at the root of the player. Use `Stations/all` for every
    station, or a folder named after one station, such as `Stations/1980s` or `Stations/Calm`. If
    the station's name contains `/`, use `_` instead
  - Add an empty file called `database.ignore` to `Stations`, so that the jingles don't appear in
    your music library. Jingles don't count as plays
- Use a radio screen that matches your theme
  - Scrim and iClassic include a tuner dial, coloured to match the album. In iClassic's Dark and
    Light versions it stays grey
  - Themes made for players with an FM tuner can use their radio screen too
- Play music by mood, such as Calm, Energetic, Dark, Warm, Punchy or Hypnotic. There are sixteen
  to choose from
  - `Playlists > Moods`
- Move gradually from one mood to another
  - `Playlists > Journeys`
- Save a mood or a journey as a playlist
  - Hold `Select` on it and choose `Save as Playlist`. This isn't available if
    `Settings > Library > Playlist Engine > Mood Playlist` is set to `Variable`
- Play a decade or a genre
  - `Playlists > Decades` and `Playlists > Genres`. Each one appears once you have enough music, by
    enough different artists
  - You'll hear no more than two tracks by one artist if there are enough artists. There are always
    at least three tracks between them, and tracks under 90 seconds are left out
  - With the Playlist Engine on, each track flows into the next
  - `Settings > Playback Settings > Playlists > Decades and Genres` chooses whether the playlists
    change every time, every week or not at all. `Decades and Genres Length` sets how many tracks
    they have
  - To save one, hold `Select` on it and choose `Save as Playlist`. This isn't available if they
    change every time
- Play the songs you've had on repeat
  - `Playlists > On Repeat` plays your most played tracks from last week, last month or the last
    seven days. It appears once you've played enough music
  - `Settings > Playback Settings > Playlists > On Repeat` chooses the period, and
    `On Repeat Length` sets the number of tracks. The default is 30
  - It needs `Settings > Playback Settings > Logging` to be on
- Build a playlist from rules
  - `Playlists > Build a Playlist`
  - Choose by genre, artist, album artist, album, composer, work, decade, year, rating, play count,
    length or date added. Songs can match all the rules or any of them, and you can group rules to
    combine both. The title shows how many songs match
  - Limit the playlist by number of songs or hours. Fill it at random, or by most played, least
    recently played, recently added or highest rated. Audiobooks and podcasts are left out unless
    you include them
  - `Keep Up to Date` updates the playlist after each library update. On by default
  - `Save and Add to Radio` also adds it as a radio station
  - To change the rules later, hold `Select` on the playlist and choose `Edit Rules`. See the
    [Build a Playlist guide](docs/podbox/playlist-builder-guide.md) for every rule and option
- Edit saved playlists. Any tracks you remove, move or shuffle in the playlist viewer are saved
  straight away
  - To remove tracks whose files have been moved, renamed or deleted, hold `Select` in the viewer
    and choose `More... > Remove Missing Tracks`
- Play songs similar to one you like
  - Hold `Select` on the track and choose `Play Similar`
  - You can also do this on an album or folder, to find music that sounds like it as a whole
- Wind down with music that gets calmer with each track
  - Hold `Select` on a track and choose `Wind Down`, then choose a length from 15 minutes to two
    hours. `Default` ends with your sleep timer or, if it's off, at your Playlist Length
- Keep playing similar music when an album, playlist or queue ends
  - `Settings > Library > Playlist Engine > Continue Playing`
- Choose whether Play Similar and Wind Down start with the track you chose
  - `Settings > Library > Playlist Engine > Play Chosen Track First`
- Reorder a playlist so that each track flows into the next
  - Hold `Select` in the playlist viewer and choose `More... > Order by Sound`
- See a track's moods, energy, pace, tone, key and more, described in words
  - Hold `Select` on the track, choose `Show Track Info`, then open `Sound`
- See what an album or folder sounds like as a whole
  - Hold `Select` on it and choose `Album Sound`
- See what the analysis found across your library, including how many tracks fit each mood, and the
  range of tempos, keys and loudness by decade
  - `Settings > Library > Playlist Engine > Library Sound`

</details>

## Sound

<img src="docs/podbox/images/ss_grid_eq.png" alt="Screenshot"/>

PodBox has a full set of sound controls:

- **Virtual Speakers** makes headphones sound more like a pair of speakers in front of you.
- **Loudness Compensation** boosts the bass at low volume, when it's harder to hear.
- **Headphone Correction** evens out the sound of your headphones, using AutoEq measurements.
- **Sound Profiles** let you switch settings when you change headphones.
- **The equalizer** shows your changes as a curve while the music plays.

You can also use separate sound settings for a USB DAC, dock or car. The
[sound guide](docs/podbox/sound-guide.md) explains what each effect does and when to use it.

<details>
<summary>Details</summary>

- Make headphones sound more like speakers
  - Set `Settings > Sound Settings > Effects > Spatial > Crossfeed > Type` to `Virtual Speakers`.
    `Speaker Angle` sets how far apart they are
  - To make the music sound further away, add the reflections of a small room with
    `Settings > Sound Settings > Effects > Spatial > Room`
- Boost the bass at low volume
  - Turn on `Settings > Sound Settings > Loudness Compensation`, and set `Reference Volume` to the
    level you use for loud listening. Off by default
- Add the warmth of a valve amplifier, or make music sound like a record, with surface noise
  - `Settings > Sound Settings > Effects > Valve Amp` and `Effects > Vinyl`. Both are off by default
- Save your sound settings as a profile for each pair of headphones. The volume isn't included
  - `Settings > Sound Settings > Sound Profiles`. You can also set a Now Playing button to switch
    between them
- Choose how a USB DAC, dock or car sounds. Each can use your headphone settings, separate
  settings or none
  - `Settings > Sound Settings > Outputs > USB DAC Sound` and `Dock and Car Sound`
  - Docks and cars get the original sound by default, so that your EQ isn't added to theirs
- Adjust the equalizer on a curve while music plays
  - `Settings > Sound Settings > Equalizer > Edit EQ`
  - Simple mode has ten bands that you can raise or lower. Enhanced mode also lets you set each
    band's frequency, Q (width) and type
  - Turn the wheel to change a band, and press `Left` or `Right` to choose another. In Enhanced
    mode, press `Select` to move between gain, frequency, Q and type
  - Hold `Play` to hear the music without your EQ, and let go to bring it back. Any headphone correction stays on, so you hear
    only the difference your changes make
  - Hold `Menu` to choose presets, save, reset, or change Auto Headroom and Enhanced Mode
- Choose an EQ preset
  - `Settings > Sound Settings > Equalizer > EQ Presets`. You'll hear each one as you scroll
  - There are nine built in: Flat, Neutral, Warm, Vivid, Bright, Bass Boost, Sub Bass, Late Night
    and Spoken Word. Any you've saved are listed after them
- Boost the EQ without distortion
  - Auto Headroom lowers the overall level to make room for your highest boost, and shows by how
    much. On by default
- Use less processing power for the EQ, without changing what you hear
  - `Fewer Filters` and `Light Rounding`, under `Equalizer`. Both are off by default
- Correct the sound of your headphones with AutoEq
  - Download the file for your model from autoeq.app, choosing Rockbox as the equalizer, or use
    AutoEq's `ParametricEQ.txt`. Copy it to `.rockbox/eqs/headphones`, then choose it in
    `Settings > Sound Settings > Equalizer > Headphone Correction`
  - The correction is separate from your EQ, so changing a preset doesn't affect it. PodBox
    combines the two, so they use no more processing power than a full EQ curve
  - Sound Profiles include the correction, so you can save one for each pair of headphones
- Adjust the sound for your hearing
  - `Settings > Sound Settings > Hearing > Take Hearing Test` plays quiet tones to each ear. It takes
    about three minutes
  - Choose `Light`, `Medium` or `Strong` on the results screen. Hearing Correction then boosts the
    sounds that each ear hears less well
  - The test compares your ears with each other. It isn't a medical test
- Pause when you unplug your headphones, USB DAC, dock or car, and resume when you plug it back in
  - `Settings > Playback Settings > Pause on Unplug`
- Set the maximum volume. The volume bar ends at this level, so you can use its full length
  - `Settings > Sound Settings > Maximum Volume Limit`. The default is 0 dB. Raise it if your
    headphones need more power
- Play 16-bit files bit-perfect, which means they reach the DAC unchanged
  - Set `Settings > Sound Settings > Output Quality > Dithering` to `Auto` and
    `Settings > Playback Settings > Replaygain > Replaygain Type` to `Off`. Both are the defaults on
    a new install. Sound effects must also be off
  - To see the `Output Quality` menu, set `Settings > Settings Mode` to `Everything`
- Play hi-res files at 88.2, 96, 176.4 and 192 kHz
  - On an iPod, they're converted to 44.1 or 48 kHz with a proper filter, which avoids adding noise
    you can hear. The H2 plays them at their original rate
- See everything that affects the sound
  - `System > Signal Path` shows every step between the file and your headphones, dock, car or DAC,
    including any effects. Turn the wheel to move along it
  - The line stays in the accent colour while the audio is bit-perfect
- Change how the audio chip runs, on some iPods. Any differences are small, so listen and compare
  - On the iPod Video, `Full Codec Voltage` powers the chip at 3.0 V, as Apple's firmware does, for
    slightly less hiss and more headroom. Off by default
  - On the iPod Video, setting `Codec Reference` to `Normal` may slightly reduce hiss
  - On the iPod Classic, setting `Headphone Amp Supply` to `Full` keeps the headphone amplifier on
    its higher supply, which uses more battery
  - These are in `Settings > Sound Settings > Output Quality` too

</details>

## Games

<img src="docs/podbox/images/ss_grid_games.png" alt="Screenshot"/>

The **Arcade** on the main menu has three games, and keeps your high scores and achievements. You
can stop a game at any time and carry on later.

- **Spike** turns the song you're listening to into a game. It finds the beat and builds a level
  that moves with it. Press `Select` on the beat to jump over gaps and creatures, and onto
  platforms and springs.
- **Music Quiz** tests how well you know your library. It plays a clip from a song, and you choose
  the track, artist, album or year from five options before your points run out.
- **Brick Mania** is a bat-and-ball game for the click wheel, with ten levels, power-ups to catch,
  and a combo for every brick you break without touching the bat.

The Arcade isn't available on the iPod mini, because its screen is too small, or on the HiFi
Walker H2.

> **Find more games in [Discussions](https://github.com/anthonyfletcher/podbox/discussions/categories/games)**,
> where people share the games they make. Download a game's `.pbg` file and copy it anywhere on the
> player. It appears in the Arcade after you eject.

<details>
<summary>Details</summary>

- Open `Arcade` and choose a game to play it
  - Hold `Select` on a game for its high scores and help, or to delete a saved game
- Press `Menu` to quit. The game is marked `Paused`, and carries on from there next time
- Hold `Menu` to pause. From here you can change the game's settings, see its high scores and help,
  and control the music. Press `Menu` to go back to the game
  - To hear only your music, turn off `Game Sound` in `Settings`
  - On the iPod photo, `Fill Screen` stretches the game to the width of the screen. It's on by
    default. Turn it off for a smaller, sharper picture
- See your best scores and achievements for every game in `Arcade > High Scores`
- To remove the Arcade from the main menu, use
  `Settings > Appearance > Menus > Edit Menus > Main Menu`

</details>

### Making your own

You can write games in a subset of JavaScript, and draw the sprites and maps and create the sound
effects alongside the code. There's an editor that runs in your browser, a GitHub template, a
manual and a set of command-line tools.

<details>
<summary>Details</summary>

- Use [the Arcade IDE](https://anthonyfletcher.github.io/podbox/ide/) to write, draw, run and save
  a game in your browser, and share it as a web page. You don't need to install anything
  - In Chrome and Edge you can edit a game's folder directly. Other browsers save a copy
- Keep your game on GitHub with the
  [podbox-game](https://github.com/anthonyfletcher/podbox-game) template. It builds a `.pbg` file
  every time you push
- Learn with [the manual](arcade/manual/README.md). It has a step-by-step tutorial and describes
  every function
- Use the command-line compiler and runners in [`arcade/sdk`](arcade/sdk/README.md)
- Share your games in
  [Discussions](https://github.com/anthonyfletcher/podbox/discussions/categories/games)

</details>

## Settings

<img src="docs/podbox/images/ss_grid_settings.png"/>

Settings are grouped into Sound, Playback, Library, Appearance, Battery & Power and System. You can
search them, hide the ones most people never change, and read an explanation of each one on the
player. The [settings guide](docs/podbox/settings-guide.md) has the full list.

<details>
<summary>Details</summary>

- Search for a setting by its name or what it does, or for a settings screen by its name. For
  example, "menus" finds `Edit Menus`
  - `Settings > Search`. Scroll up from the top of Settings to find it
- Show or hide the settings most people never change
  - `Settings > Settings Mode`. `Standard`, the default, hides them, and `Everything` shows them all.
    If you can't find a setting mentioned here, try `Everything`
- List all the settings you've changed
  - `Settings > Changed Settings`
- Read what a setting does
  - Hold `Select` on it and choose `Explain`
- Sleep, shut down or restart from the menu
  - Choose `System > Power & Sleep` from the main menu, or hold `Select` on the Now Playing screen and
    choose `Power & Sleep`

</details>

## Language and Voice

PodBox is available in eleven languages, and you can change the wording of any text. A built-in
voice can read out the menus, the names in your library, and documents.

<details>
<summary>Details</summary>

- Use PodBox in English (US), Deutsch, Français, Español, Italiano, Nederlands, Português (Brasil),
  Polski, Svenska, 日本語 or 简体中文
  - `Settings > System > Language & Text > Language`
  - Other languages use Rockbox's translations, with PodBox's additions in English
  - Achievements in the Playback Report are always in English
- Help improve the translations. They were made with AI, with little human oversight, and haven't
  been checked by native speakers. Some wording may be wrong, awkward or too long for the screen
  - If you find a mistake, please [open an issue](https://github.com/anthonyfletcher/podbox/issues)
    with the language, where the text appears and what it should say
- Replace any on-screen text with your own
  - See the [language override guide](docs/podbox/language-override-guide.md)
- Hear menus, settings, dialogs, and the names of your artists, albums, tracks and files. The voice
  is built in, so you don't need a voice file
  - Turn on `Settings > System > Language & Text > Voice > Speak Aloud`
  - `Speech Rate` sets how fast it speaks
- Hear each letter as you type. Hold `Select` to hear the whole text
- Save what you type with normal capitals, so HALLOWEEN becomes Halloween
  - `Settings > System > Language & Text > Capitalise Words`. On by default. Turn it off for names in
    capitals
- Hear the title of each list when you open it
  - `Settings > System > Language & Text > Voice > Say List Titles`
- Hear the title and artist of each new track, either over the music or with the music paused
  - `Settings > System > Language & Text > Voice > Announce Track Change`
- Hear documents read aloud, one page at a time or continuously
  - `Settings > Library > Viewers > Text Viewer > Read Aloud`
- Play the Music Quiz by listening. The voice reads the question and the five answers before the clip
  plays
- Check how the built-in voice handles other languages
  - It speaks English, and reads names in other Latin-alphabet languages as if they were English
  - It reads Greek, Cyrillic and Japanese kana from their letters
  - For other scripts, such as Chinese and Arabic, it says the name of the script
- Use a Rockbox voice file for a more natural voice. These only cover the menus, not the names in
  your library
  - `Settings > System > Language & Text > Voice > Voice`. `Voice File for Menus` uses the file for
    menus and the built-in voice for names. `Voice File Only` uses just the file

</details>

## Performance Improvements

PodBox decodes music faster than Rockbox and uses less processing power for sound effects. It also
saves resized copies of your artwork, so that lists and carousels stay smooth. The iPod Video
benefits most, as PodBox uses its second processor for music.

<details>
<summary>Details</summary>

- Faster music decoding, which helps the iPod Video most
  - DSD decodes about 3.4 times faster, so DSD64 now plays on the iPod Video
  - Sound Scan is faster too. An SACD file takes about two thirds of the time
- Faster equalizer, Reduce Harshness and Bass Enhancement effects
- Smoother lists and carousels, using artwork saved at the sizes each screen needs
  - To change how this works, use `Settings > Library > Art Cache`
  - To update the saved artwork, use `Settings > Library > Maintenance > Update Art Cache` or
    `Rebuild Art Cache`
  - To see progress, use `System > Background Tasks`
- Better use of the iPod Video's hardware
  - Its second processor decodes the music, which leaves the main one free for the equalizer,
    screen, menus and games
  - A second DMA engine updates the screen while music plays, which leaves more of the processor for
    decoding
- On an iPod, sleep instead of switching off, so it wakes straight away where you left it
  - The iPod sleeps when left idle, or when you hold `Play` for about 3 seconds. Press any button to
    wake it
  - On Now Playing, holding `Play` does the `Long Press Play Action` instead. To use it for sleep,
    set that action to `Stop`
  - `Settings > Battery & Power > Sleep After` sets how long the iPod waits before it sleeps
  - On battery, the iPod switches off after 24 hours asleep, or sooner if sleeping has used 5% of
    the battery. You can change these with `Turn Off After Sleep` and `Turn Off After Using`
  - `Settings > Battery & Power > Deep Sleep` uses very little battery, even over several days. On by
    default. Turn it off if the iPod won't wake up, which can happen with some charging kits wired
    to the battery
- Album Covers, the charts and Random Album open faster, because the lists come from the database in
  memory
- The database loads about five times faster when the player starts
- Library updates save faster if you have a large library
- If nothing in the queue can be played, playback stops. It no longer retries the same tracks forever
  when Repeat is on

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

Other iPods, including the Nano, Shuffle, Touch and second-generation mini, aren't supported.
[Rockbox](https://www.rockbox.org) supports more than 80 players, so check there for yours.

The iPod 4G, mini and photo come with themes designed for their screens: see the themes for
[the 4G](themes/README.md#ipod-4g-160x128-greyscale),
[the mini](themes/README.md#ipod-mini-138x110-greyscale) and
[the photo](themes/README.md#ipod-photo-220x176). The H2 has the same screen size as the Classic and
uses the same themes. The [H2 guide](docs/podbox/h2-guide.md#how-it-differs-from-the-ipods) explains
what else is different.

## Coming from Rockbox or RockPod

- **There are no plugins.** The viewers you need are built in. Rockbox's games and other plugins have
  been removed, but PodBox has new games in the [Arcade](#games)
- **PodBox uses a different library database**, in `.rockbox/library/`. The first time it starts, it
  upgrades your Rockbox database. Rockbox's desktop database tool won't work with it, so use
  `database_pb.exe` (see [First run](#first-run))
- **Rockbox themes still work**, but they need changes to show dynamic colours or art in lists
- **Settings have moved.** Use `Settings > Search` to find one
- **Bookmarks work differently.** Each audiobook now keeps its own. PodBox imports your Rockbox
  audiobook bookmarks the first time, but not bookmarks in music
- **Last.fm scrobbling** is now in `Settings > Playback Settings > Logging`. Set it to
  `On + Last.fm`
- **iPod games from iTunes:** if you synced your iPod with iTunes, PodBox keeps the sounds from
  click-wheel games out of your library. This is `Settings > Library > Database > Skip iPod Games`,
  on by default

## Installing, updating and going back

For how to install, update and go back to your old firmware, see the
[iPod install guide](docs/podbox/ipod-install-guide.md) or the [H2 guide](docs/podbox/h2-guide.md).

To try PodBox before you install it, download the
[simulator](https://github.com/anthonyfletcher/podbox/releases/tag/Simulator), which runs in a window
on a Windows PC.

# Setting up your library

For the best results, organise your music like this:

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

Audiobooks and podcasts use the same layout. Use the author or host in place of the artist, and the
book or show in place of the album. Give each book a separate folder with its cover inside, even if
the book is a single file.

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

PodBox uses tags, not folders, to recognise audiobooks and podcasts:

- **Genre:** use one of the [spoken word genres](#spoken-word-genres) for a book, or "podcast" or
  "podcasts" for a podcast. You can add another genre after a slash, such as "Audiobook/Fantasy" or
  "Podcast/News"
- **Media type:** you can set this to Audiobook or Podcast instead, using `MEDIATYPE` in Mp3tag or
  the media kind in iTunes
- **Album:** use the book's title or the show's name, the same on every track
- **Album artist:** use the author or host

Podcast episodes are ordered by the number or date in the title, such as `S01E04`, `Episode 12` or
`#12`. If there isn't one, PodBox tries these in turn:

1. the full release date, or a date in the file name
2. the track number, if no other episode of the show has the same one
3. the date the file was added

If a book is a single file, such as an `.m4b` or an `.mp3` with chapters, you can browse its chapters
when `Settings > Playback Settings > Chapter Marks` is on.

You can put EPUB, FB2 and MOBI books anywhere on the disk. PodBox reads the title and author from the
book. To replace a book's cover, add an image with the same name:

```text
Books
├── Frank Herbert
│   ├── Dune.epub
│   ├── Dune.jpg    (optional: replaces the cover inside the book)
│   └── Dune Messiah.epub
└── Ursula K. Le Guin
    └── The Dispossessed.epub
```

PodBox sorts videos by their tags or, if there aren't any, by their folders and names. It reads the
media kind, TV show, season and episode tags in `.m4v`, `.mp4` and `.mov` files. You can add these
with iTunes, Mp3tag, Subler and most other video taggers. If you use this layout, you don't need tags:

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

- For TV episodes, use `S01E02` or `1x02` in the name, or a `Season 1` folder
- For films, put the year at the end of the name, such as `(2001)`
- For posters, use an image with the same name as the video, or `poster.jpg`, `cover.jpg` or
  `folder.jpg` in the same folder. If there isn't one, PodBox uses the image inside the video
  - A TV show's poster can go in the show's folder or in each season's folder
  - A `poster.jpg`, `cover.jpg` or `folder.jpg` is only used for a film if the folder doesn't contain
    other films

If a video won't play, the [Video guide](docs/podbox/video-guide.md) explains how to convert it.

## Artwork

Put artwork beside your files, as shown above:

- For an album, book or show, put `folder.jpg` in its folder, or embed the cover in its files
- For an artist or author, put `folder.jpg` in their folder

For the best results:

- Use JPEG (baseline or progressive), PNG, GIF, WebP or BMP files. JPEG is the fastest
- If you embed covers, use JPEG or PNG and add the cover to every track. PodBox only checks one track
  per album
- Avoid very large images. PodBox saves copies at 300x300 pixels, so bigger images just take longer to
  process

PodBox processes artwork in the background, so it can take a while to appear. To see progress, use
`System > Background Tasks`. After you add new art, run
`Settings > Library > Maintenance > Update Art Cache`.

If you'd like to keep your art in a separate folder, or you organise your library differently, see the
[Artwork guide](docs/podbox/artwork-guide.md).

To download album and artist art for your library, try
[rockbox-library-manager](https://github.com/cyberdeliaAI/rockbox-library-manager), or the command-line
tool [`fetch_pb art`](tools/fetch/art_fetch.md). You can get `fetch_pb` for Windows and macOS from the
[Tools release](https://github.com/anthonyfletcher/podbox/releases/tag/Tools).

## Lyrics

PodBox can read lyrics embedded in a track, or from an `.lrc`, `.lrc8` or `.snc` file beside it with
the same name, such as `Artist/Album/01 Track.lrc`.

To download lyrics for your library, connect the player to your computer and run
[`fetch_pb lyrics`](tools/fetch/lyric_fetch.md) from the
[Tools release](https://github.com/anthonyfletcher/podbox/releases/tag/Tools). It saves timed lyrics
from LRCLIB beside each track, where they're available.

## Liner Notes and Biographies

Save your pages as Markdown files in `/Notes`. Use `Albums/<Artist> - <Album>.md` for an album, and
`People/<Name>.md` for an artist or anyone else credited on an album. Then turn on
`Settings > Library > Music > Liner Notes and Biographies > Enabled`. The
[Liner Notes guide](docs/podbox/notes-guide.md) explains how to write your own.

To download pages for your library, connect the player to your computer and run
[`fetch_pb notes`](tools/fetch/notes_fetch.md) from the
[Tools release](https://github.com/anthonyfletcher/podbox/releases/tag/Tools):

```bash
.\fetch_pb notes E:\ --contact you@example.com    # the first time: Wikipedia asks for a contact
.\fetch_pb notes E:\ --depth 1                    # producers, songwriters and band members too
```

Each album gets the introduction from its Wikipedia article and its credits from MusicBrainz. Each
artist gets a biography. PodBox adds the track lists, albums and links between pages. Use `--tracks` to
add a page about each album's songs.

The first run takes between half an hour and an hour for a few hundred albums. When it's finished, run
`Settings > Library > Maintenance > Rebuild File Index` to see the new pages.

It never changes a page you wrote. Don't delete the `.rockbox/fetch` folder on the player, because the
tool uses it to tell its pages from yours.

# First run

The first time PodBox starts, it builds your music database and art cache in the background. The player
will be slower until this finishes, especially an iPod Video. To see progress, use
`System > Background Tasks`.

If you have a Windows PC, you can do this much faster with the tools below, and analyse your music for
the Playlist Engine too. Start PodBox at least once, then connect the player to the PC. Run the tools
from `.rockbox/tools/` in a command prompt, for example:

```bat
E:\.rockbox\tools\database_pb.exe
```

The tools only work on Windows. On a Mac or Linux, let the player do the work.

1. **`database_pb.exe`** builds the database. It keeps your play counts, ratings and positions. When you
   eject the player, it restarts to load the new database
   - This is the same as `Settings > Library > Maintenance > Update Database`. For a full rebuild, use
     `database_pb.exe --rebuild`
   - To save your play counts and ratings to `.rockbox/database_changelog.txt`, without changing anything
     else, use `database_pb.exe --export`. This is the same as `Export Modifications`
2. **`artcache_pb.exe`** builds the art cache. If you've added music, run `database_pb.exe` first
   - This is the same as `Update Art Cache`. For a full rebuild, use `artcache_pb.exe --rebuild`
3. **`soundscan.exe`** analyses your music for the [Playlist Engine](#playlists). It takes about an hour,
   compared with many hours on the player. When it's finished, turn on
   `Settings > Library > Playlist Engine > Enabled`

# Installing themes

PodBox includes two themes for each player. Scrim is the default and makes the most of PodBox's
features. iClassic looks more like Apple's own software. To switch, use
`Settings > Appearance > Load Theme`.

Other Rockbox themes work too, but they need changes to show dynamic colours or art in lists.

<img src="docs/podbox/images/ss_grid_iclassic.png" alt="iClassic Square: the main menu and Now Playing"/>

| Player | Themes |
|---|---|
| iPod Classic, iPod Video, HiFi Walker H2 | [Scrim](themes/scrim/README.md), [iClassic Square](themes/iclassic_square/README.md) - classic, dark and light |
| iPod photo | [Scrim 220](themes/scrim220/README.md), [iClassic 220](themes/iclassic220/README.md) - classic, dark and light |
| iPod 4G | [Scrim 160](themes/scrim160/README.md), [iClassic 160](themes/iclassic160/README.md) |
| iPod mini | [Scrim 138](themes/scrim138/README.md), [iClassic 138](themes/iclassic138/README.md) |

These themes are updated with PodBox, so you don't need to download them separately.

### More themes

[PodBox Themes](https://github.com/anthonyfletcher/podbox-themes) has four more themes for the iPod
Classic and iPod Video: Obsede' 2, Bony, Jive and Themify 2. Download one from the
[latest release](https://github.com/anthonyfletcher/podbox-themes/releases/latest), or get all four in
`all-themes.zip`. Then copy the `.rockbox` folder inside the zip to your iPod.

> **Find more themes in [Discussions](https://github.com/anthonyfletcher/podbox/discussions/categories/themes)**,
> where people share the themes they make.

### Making your own

You can make a theme in your browser with
[the Theme IDE](https://anthonyfletcher.github.io/podbox/theme-ide/). There's nothing to install. Open a
theme folder, edit its files, and see each change on a working copy of PodBox beside the editor. In
Chrome and Edge, changes are saved directly to the folder. Other browsers can only read it.

The [theme guide](docs/podbox/theme-guide.md) explains what themes can do on PodBox that they can't do on
stock Rockbox.

---

# Connectivity

You can connect your player to a computer, DAC, dock or car. Each section below lists the players it
works on. If you'd like to help with testing, follow the
[connectivity testing guide](docs/podbox/connectivity-testing-guide.md).

The USB and accessory settings are in `Settings > System`. To see all of them, set
`Settings > Settings Mode` to `Everything`.

Use `Settings > System > Connections > When Connected` to choose what happens when you plug in the
player:

- `Automatic` is the default. A car can play music from the player, and a computer sees the player as a
  disk. To change what a computer gets, use `With a Computer`. If you set that to `Automatic` too, the
  player tries the network, then Disk Mode, then a plain USB drive, and uses the first one that works
- `Ask` shows a list each time you connect over USB, with `Disk Mode`, `Sound Card`, `Network`,
  `USB Drive`, `Charge Only`, `Play from Car or Dock` and `DAC`. If you don't choose within 10 seconds, it uses your
  last choice. Docks that don't use USB start playing without asking
- `Charge Only` just charges the player

To change the connection without unplugging, use `System > Change Connection`, or hold `Select` on the
Now Playing screen and choose `Change Connection`.

### Web App

<img src="docs/podbox/images/ss_web_app.png" alt="The PodBox web app in a browser: albums in a grid, with Now Playing and Up Next beside them"/>

Plug your player into a computer and open [podbox.local](http://podbox.local) in a browser to browse your
library and control playback. The player keeps playing and charging while you use it.
- To use it, set `Settings > System > Connections > With a Computer` to `Network`. You can also use
  `Automatic`, which tries the network first, or set `When Connected` to `Ask` and choose `Network` on
  the player
- Browse or search albums, artists, songs and playlists, then play them or add them to the queue
- Control playback and volume, and see what's up next. You can jump to a track in the queue or remove it
- Read liner notes and biographies, if you have them
- Keep a mini player on top of other windows, and see a pop-up when the track changes
- Choose `Disk Mode` in the corner to use the player as a disk without unplugging it
- There's nothing to install, and you don't need the internet. Your computer's internet traffic doesn't go
  through the player. If `podbox.local` doesn't open, use [192.168.77.1](http://192.168.77.1)
- Developers can build apps and pages with the [web API](docs/podbox/web-api.md)
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini, HiFi Walker H2

### Sound Card

<img src="docs/podbox/images/conn_sound_card.svg" alt="The player as a USB sound card for a laptop or an iPhone"/>

Use your player as a sound card (a USB DAC) for a computer or iPhone. The sound comes out of the player's
headphone socket.
- Tested on Windows, macOS, Ubuntu and iOS
- Set `Settings > System > Connections > With a Computer` to `Sound Card`. You can still use the player while
  it's connected
- To use the sound card and the disk together, turn on
  `Settings > System > Connections > Computer > Sound Card with Disk Mode`
- Turn the wheel to change the volume
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini, HiFi Walker H2

### USB Host

<img src="docs/podbox/images/conn_usb_dac.svg" alt="The player sending digital audio to a USB DAC, which is powered by its own supply or by an injector in the cable"/>

Connect a USB DAC or headphone amp to your player. The player sends it digital audio, and the DAC converts it
to sound.
- `Settings > System > Connections > USB DAC Output > Start Automatically` is on by default. If your DAC has its
  own power supply and doesn't charge the player, choose `Turn On` instead
- iPods don't supply power over USB. Use a DAC with a power supply, or a USB splitter with a charger connected
- The HiFi Walker H2 can power the DAC. Plug it in and choose `Turn On`. If you use a splitter with a charger,
  `Start Automatically` works as it does on an iPod. Only hardware revision 4 has been tested
- Most USB audio DACs should work, as long as they support 44.1 or 48 kHz
- You can connect a DAC through a USB hub. The player uses the first device it finds
- If the DAC has a volume control, the player adjusts that. The music stays bit-perfect at any volume
- To send DSD to the DAC without converting it, turn on
  `Settings > System > Connections > USB DAC Output > Send DSD to DAC`. It uses native DSD or DSD over PCM (DoP).
  Off by default
- To turn the DAC on or off, use `System > Change Connection`, or hold `Select` on the Now Playing screen and
  choose `Change Connection`
- You can use the buttons on a headset if the DAC or Bluetooth dongle supports them, such as Apple's USB-C
  headphone adapter. If the headset only has a play/pause button, press it twice for the next track or three
  times for the previous one
- To change the player's volume with the headset's buttons, turn on
  `Settings > System > Connections > USB DAC Output > Headset Volume Keys`. Off by default
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini, HiFi Walker H2

### Docks and Receivers

<img src="docs/podbox/images/conn_spdif_dock.svg" alt="The iPod on a speaker dock; or plugged into an amplifier's USB socket, the amplifier showing the track playing"/>

Your iPod can send digital audio to docks that use the USB pins in the dock connector.
- This is on by default, in `Settings > System > Connections > Dock > Accessory Protocol`
- `Settings > System > Connections > With a Computer` must be set to `Disk Mode`, `Charge Only` or `Automatic`
- You can control playback with the dock's remote
- If an accessory takes control but doesn't play anything, try another model in
  `Settings > System > Connections > Car > Identify As`. Some accessories only support certain models

If your receiver or dock can browse an iPod, you can choose music with its screen and remote:
- See the artist, album and title of the track that's playing
- Browse playlists (including On Repeat), artists, albums, genres, composers and songs, if the accessory
  supports them. They're sorted the same way as in the Music menu
- `Settings > System > Connections > Car > Library in Car` sets how many songs a list can have. The default is
  10,000
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini, and the
  HiFi Walker H2 on a receiver's USB socket

You can also show the iPod's screen on a TV, through a dock with a video output.
- Choose `Settings > System > Connections > Dock > TV Out > Turn On`. It turns off when you restart the iPod
- Set `Size` to `1x` for a small, sharp picture in the middle of the TV, or `2x` to fill most of the screen
- On the iPod Video, set `Standard` to PAL or NTSC
- The iPod Video's own screen goes black while TV out is on
- Compatible with: iPod Classic, iPod Video

### Modern Cars

<img src="docs/podbox/images/conn_car.svg" alt="The player plugged into a car's USB socket; the car's screen shows the track playing"/>

Some cars support iPhones over USB but no longer support iPods. PodBox can connect to these cars using iAP2, the
same protocol as an iPhone. Your player appears as a USB media source; CarPlay isn't supported.
- Music plays through the car's speakers. You can use the car's buttons and steering wheel controls to play,
  pause, skip, shuffle and repeat
- The car shows the title, artist, album, cover art and progress
- You can browse your whole library on the car's screen, and choose an artist, album, playlist or song to play
- `Settings > System > Connections > Car > Support iPhone Accessories` is set to `Auto` by default. It detects
  whether you've connected a car or a computer, which adds about a second before a computer sees the disk. This
  setting only appears if `Accessory Protocol` is on
- `Settings > System > Connections > Car > Cover Art in Car` chooses which cover the car shows
  - `Prefer Cache`, the default, appears almost at once
  - `As Album Art`, `Prefer Embedded` and `Prefer Image File` send the original image. This is sharper but slower,
    and is more work for an iPod Video. The image must be a JPEG under 512 KB to be sent without changes
  - Docks and older cars always get the cover from the art cache. `Off` sends no cover to any of them
- `Settings > System > Connections > In a Car` chooses how the player connects to a car
  - `Play from Car`, the default, lets the car browse and play your library
  - `USB Drive` lets the car read the music files directly
  - `Charge Only` just charges the player
  - `Automatic` tries Play from Car, then USB Drive
  - To choose each time, set `When Connected` to `Ask`
- Compatible with: iPod Classic, iPod Video, iPod 4G, iPod photo, iPod mini,
  HiFi Walker H2

If your car stereo plays music from USB drives but doesn't recognise the player, set
`Settings > System > Connections > With a Computer` to `USB Drive`. You can also use `Automatic`, which tries
USB Drive after the network and Disk Mode. Docks that play over USB won't work while it's set to `USB Drive`.

### Headphones

<img src="docs/podbox/images/conn_remote.svg" alt="Controlling the iPod from the earphone remote"/>

You can control some iPod Classic models with the remote on your headphones.
- Works with any headphones that have a remote, not just Apple's EarPods
- Press once to play or pause, twice for the next track, or three times for the previous one. The volume buttons
  work too
- To make play/pause respond faster, turn off `Settings > Playback Settings > Remote Track Skip`, which is on by
  default. You won't then be able to skip tracks with the remote
- Compatible with: iPod Classic 120GB (Late 2008) and 160GB (Late 2009)

Buttons on a USB headset work on every player, through a USB DAC. See [USB Host](#usb-host).

---

# Reporting a problem

Please [open an issue](https://github.com/anthonyfletcher/podbox/issues). If you can make the problem happen again, a
log will help a lot:

1. In `Settings > System > Debug Logs`, turn on the log that matches the problem. There are logs for the database,
   album art, USB and accessories, battery, playback errors, themes and background tasks
2. Make the problem happen
3. Attach the log from `.rockbox/logs/`, and any `.1` file beside it

Logs turn off automatically after a while.

# Technical details

To learn about the history of PodBox, or how to build it yourself, see
[For the technically curious](docs/podbox/technically-curious.md).

To make a theme, see the [theme guide](docs/podbox/theme-guide.md) and the
[Theme IDE](https://anthonyfletcher.github.io/podbox/theme-ide/).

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

# Settings guide

This document is a guide to every setting PodBox has, in the order you meet
it, with what it does and whether it is hidden by default.

---

## Standard and Everything

The settings tree has one shape, and **Settings Mode** at the foot of it decides
how much you see.

- **Standard** hides the rows marked **Adv** below. It is what a new install
  shows.
- **Everything** shows all of them.

A row marked **Cfg** has no menu row in either mode: it is set by a line in a
theme's `.cfg` file, or one you add to a `.cfg` by hand.

Two kinds of row are shown in both modes:

- **the Maintenance actions**, so Update Database is always there for *my new
  album isn't showing up*;
- **Dynamic Colours and Dynamic Colours Background**, so a screen the artwork
  has recoloured can always be put back.

---

## Where things are

```
Settings
├─ Search…                     find a setting or a screen by name, or by what it is about
├─ Sound                       levels, tone, and the DSP effects
├─ Playback                    what happens as music plays, the now-playing
│                              screen, and playlists and resume
├─ Library                     the browsers, the database, artwork, the viewers,
│                              and Maintenance
├─ Appearance                  themes, fonts, colours, scrolling and the menus
├─ Battery & Power             brightness, backlight, sleep, disk and charging
├─ System                      USB, accessories, language, time, settings
│                              files, and the debug logs
├─ Settings Mode               Standard or Everything
└─ Changed Settings…           everything no longer at its default
```

The Sleep Timer, Sleep, Shut Down and Reboot are not in Settings: they are
under **Power & Sleep** on the main menu's **System** screen.

---

### Sound Settings

| Setting | What it does | Default | |
|---|---|---|---|
| Volume | Output level, and the same value the volume buttons move. Shown in decibels below maximum, so -25 dB is quieter than -10 dB. | -25 dB |  |
| Maximum Volume Limit | A ceiling the volume control cannot pass, and the top of the volume bar. Raise it above 0 dB for headphones that need more power; lower it for sensitive earphones, so the bar's whole length is usable. | 0 dB |  |
| Sound Profiles | Saves the EQ, tone, effects, Replaygain and Dithering under a name, so each pair of headphones keeps its own EQ, crossfeed and room. The volume, Maximum Volume Limit and the audio chip's own settings stay as they are. Pick one to load it; its context menu saves over it, renames or deletes it. Set Select Action to Next Sound Profile to switch between them while listening. | — |  |
| Bass | Lifts or cuts the low end. Bass Cutoff decides how far up it reaches. | 0 dB |  |
| Bass Cutoff | The frequency Bass works below. A lower number lifts only the deepest notes; a higher one reaches up into the lower mids and can muddy voices. Only does anything while Bass is set away from zero. | 2 (iPod Classic), 1 (iPod Video); not on the iPod 4G | **Adv** |
| Treble | Lifts or cuts the high end. Treble Cutoff decides how far down it reaches. | 0 dB |  |
| Treble Cutoff | The frequency Treble works above. Lower reaches down towards voices, higher affects only the very top. Only does anything while Treble is set away from zero. | 1 (not on the iPod 4G) | **Adv** |
| Balance | Shifts the output towards one ear. Meant for correcting a hearing difference or a worn earphone, not for effect. | 0% |  |
| Loudness Compensation | Quiet music loses its bass first. This lifts the bass as you turn the volume down below the Reference Volume, by as much as your ears lose, so it keeps the balance it has when loud. Off on a dock, car or USB DAC. | Off |  |
| Reference Volume | The volume you play music loud at with these headphones. At or above it Loudness Compensation does nothing; below it the bass lift grows as you turn down, up to 12 dB. It can be set up to +6 dB on the iPod Video and the iPod 4G, and +12 dB on the iPod Classic. | -10 dB |  |

### Sound Settings — Equalizer

| Setting | What it does | Default | |
|---|---|---|---|
| Enable EQ | Master switch for the ten-band equaliser. Changing a band in Edit EQ, or choosing a preset, switches it on. | No |  |
| Headphone Correction | Plays a correction for your headphones beside your own EQ, so presets and Edit EQ change only your bands and the correction stays. Put AutoEq's ParametricEQ.txt, or the Rockbox file autoeq.app makes, in /.rockbox/eqs/headphones; moving through the list plays each one. Corrections often lift the bass a lot, and with Auto Headroom on everything is turned down to make room, so the music gets quieter. | Off |  |
| If Too Many Bands | Your EQ and a headphone correction together can need more bands than the ten the player runs cheaply, so it fits them into ten. When no close fit exists, Correction Only plays the correction alone; Keep Both plays them as they are. On the iPod Video and iPod 4G, Keep Both with other effects on can overload the player, and the menus crawl. | Correction Only | **Adv** |
| Auto Headroom | Sets Precut from the curve: the equaliser is turned down by as much as its highest boost, so a boosted preset does not clip. Off leaves Precut where you set it; the curve editor then shows by how much the curve clips. | Yes | **Adv** |
| Precut | Attenuates everything before the equaliser runs, to leave room for bands you have boosted. Boosting a band without precut can push the signal past what the output can represent, which clips and sounds harsh. While Auto Headroom is on it is set for you and reads Auto; turn Auto Headroom off to set it yourself. | 0 dB | **Adv** |
| Fewer Filters | Plays your EQ through the fewest filters that stay within half a decibel of the curve you set, worked out in the background a second after each change. Each filter dropped saves about 3% of the iPod Video's processor; a smooth curve over many bands gains most, a few sharp bands little or nothing. With Hearing Correction on, it is fitted in too, a curve for each ear, and costs nothing of its own, unless Surround, Bass Enhancement, Reduce Harshness, Valve Amp or Channels other than Stereo is on. | No | **Adv** |
| Light Rounding | Bands above about 1 kHz drop the fraction left over from each sample rather than carrying it to the next, which saves about 7% of what each of those bands costs, 10% on the iPod Classic. The error stays over 40 dB below the quietest sound 16-bit audio can carry; bands below 1 kHz always keep the fraction. | No | **Adv** |

### Sound Settings — Hearing

| Setting | What it does | Default | |
|---|---|---|---|
| Take Hearing Test | Plays quiet tones to one ear at a time, and you turn each until it is only just there. Take it somewhere quiet, wearing the headphones you listen with; it takes about three minutes. A headphone correction, if set, is folded into the tones, so the result describes your ears rather than your headphones. It compares your ears and frequencies with each other; it is not a medical test. | — |  |
| Hearing Result | The kept test as a chart, lower meaning a tone had to be louder to be heard. The wheel changes Hearing Correction's strength as you look, and the footer shows the largest boost it makes and where. | — |  |
| Hearing Correction | Boosts what each ear hears less well, from the kept hearing test: Light makes up a quarter of the shortfall, Medium a third and Strong half, never more than 8 dB. The music is turned down by the largest boost and the volume raised to match, so it stays as loud as it was. With the EQ's Fewer Filters on, it plays inside the EQ and costs almost nothing. | Off |  |

### Sound Settings — Effects

| Setting | What it does | Default | |
|---|---|---|---|
| Bass Enhancement | Adds harmonics above notes that are too low for small drivers to reproduce, so the ear infers the bass that is not physically there. Strength is a percentage; it distorts if pushed. | 0% |  |
| Bass Enhancement Precut | Attenuates the signal so the harmonics the effect adds do not push it into clipping. | -2.5 dB | **Adv** |
| Reduce Harshness | Tames the harshness that makes long listening tiring, mostly in the upper mids. If you can hear it working, it is set too high. | Off |  |
| Channels | What ends up in each ear: normal stereo, both channels mixed to mono, one channel in both ears, the two swapped, or karaoke, which cancels whatever is common to both and so removes most centred vocals. Custom sets the width with Stereo Width. Mono is the useful one if you often listen with a single earbud. | Stereo |  |
| Stereo Width | Shown when Channels is Custom. Widens or narrows the stereo image. Below 100% pulls it towards mono; above pushes it apart, which can sound impressive briefly and tiring for long. | 100% |  |

### Sound Settings — Effects — Spatial — Crossfeed

| Setting | What it does | Default | |
|---|---|---|---|
| Type | Bleeds a little of each channel into the other, with a delay, so headphones sound less like two separate sources bolted to your head. Most noticeable on older recordings mixed hard left and right. Virtual Speakers places the music on a pair of speakers in front of you, using measurements of how heads and ears hear them. It is quieter than Off, so it never clips. Direct Gain and the settings below it shape Custom only. | Off |  |
| Speaker Angle | How far either side of straight ahead Virtual Speakers puts its speakers. 30 Degrees is the usual stereo setup; 45 Degrees is wider. | 30 Degrees |  |
| Direct Gain | The level of the sound that reaches the ear it was mixed for. Lowering it makes the effect stronger by making the crossfed path relatively louder. | -1.5 dB | **Adv** |
| Cross Gain | The level of the sound crossing to the other ear. The main strength control: closer to the direct gain means a narrower, more speaker-like image. | -6.0 dB | **Adv** |
| High-Frequency Attenuation | How much the crossed-over sound is dulled. A real head blocks high frequencies far more than low ones, so this is what makes the effect sound natural rather than like an echo. | -16.0 dB | **Adv** |
| High-Frequency Cutoff | The frequency above which the crossfed signal -- the part bled into the opposite ear -- starts being dulled. Lower values roll it off earlier and give a warmer, more distant effect. | 700 Hz | **Adv** |

### Sound Settings — Effects — Spatial — Room

| Setting | What it does | Default | |
|---|---|---|---|
| Room Size | Adds the reflections of a small room around a pair of speakers in front of you, so the music sounds in front and at a distance rather than inside your head. Use it with Crossfeed on. Larger rooms sound further away. | Off |  |
| Room Level | How much room you hear against the music: at 100% as much as the music itself, at 50% a quarter of it. The overall volume is kept the same, so higher levels sound further away, not louder. | 50% |  |
| Room Tail | Adds the room's fading echo after the reflections, so it sounds more like a real space. It can blur fast, busy music a little and uses more battery. | Off |  |
| Room Reflections | How many reflections each ear hears. Fewer cost less battery. 8, Half Rate gives all eight for about the cost of four by working them out at half the sample rate, which can soften the very top of the reflections. It belongs to the player, so a sound profile leaves it as it is. | 8 (iPod Classic), 6 (iPod Video, iPod 4G) | **Adv** |

### Sound Settings — Effects — Spatial — Surround

| Setting | What it does | Default | |
|---|---|---|---|
| Delay | Delay in milliseconds for the Haas effect, which widens the image by delaying part of the signal rather than by changing its level. Zero is off. | Off |  |
| Surround Balance | How the widened signal is weighted between left and right. | 35% | **Adv** |
| High Band Cutoff | The upper frequency limit of the Haas effect. The effect works by delaying part of the signal, which smears sound that has sharp attacks. Keeping the band away from the top end leaves cymbals and consonants alone. | 3400 Hz | **Adv** |
| Low Band Cutoff | The lower frequency limit of the Haas effect. Bass carries most of the energy and almost none of the directional information, so leaving it out of the effect keeps the low end solid. | 320 Hz | **Adv** |
| Side Only | Applies the effect only to the difference between the channels, leaving anything mixed to the centre -- usually the voice -- untouched. | No | **Adv** |
| Surround Amount | How much of the effect is blended with the untouched signal. Lower values keep the original intact and add a suggestion of width. | 50% |  |

### Sound Settings — Effects — Vinyl

| Setting | What it does | Default | |
|---|---|---|---|
| Record Sound | Makes music sound as though it plays from a record: centred bass, a softer top end, a little distortion on loud passages, and surface noise. It is about 1 dB quieter than Off. | Off |  |
| Surface Noise | How worn the record sounds. Light is a quiet hiss and the odd crackle; Medium adds pops and a tick on every turn; Heavy is a well-played record. Off keeps the rest of Vinyl with no noise. | Light |  |
| Wow and Flutter | Adds the slow pitch wander of a turntable. Most easily heard on piano and long held notes. | Off |  |

### Sound Settings — Effects — Valve Amp

| Setting | What it does | Default | |
|---|---|---|---|
| Strength | Adds the warmth of a valve amplifier: even-harmonic colour that grows on loud passages, with the peaks rounded. Subtle is a light touch; Hot is plainly coloured. Warm plays about 1 dB quieter than Off and Hot about 2.5 dB, so the loudest peaks still fit. | Off |  |
| Valve Sag | Lets loud hits dip briefly, as a valve amplifier's power supply gives way under them, so drums soften a little. Light dips up to 1.5 dB, Heavy up to 3 dB; Off keeps the level steady. | Light |  |
| Valve Drive | What drives the amplifier. Fixed colours each track by its own loudness, whatever the volume. With Volume also follows the volume control, as a real amplifier does: turning up adds colour, turning down takes it away. On a dock, car or USB DAC it acts as Fixed. | Fixed |  |

### Sound Settings — Effects — Compressor

| Setting | What it does | Default | |
|---|---|---|---|
| Strength | Evens out loud and quiet, so quiet passages stay audible on a noisy train or at a low volume. Light is barely noticeable; Strong holds the music close to one level, at the cost of its dynamics. Each choice sets the six settings below it, chosen by measuring real music so that none of them clips. Custom shows the six, to set by hand. | Off |  |
| Threshold | The level above which compression starts, and the switch for the whole effect -- at 0 dB nothing is compressed. Compression narrows the gap between loud and quiet, which keeps quiet passages audible on a noisy train at the cost of some dynamics. | Off | **Adv** |
| Makeup Gain | Compression makes loud parts quieter, so the whole track ends up quieter. This puts the level back. Auto works out how much was lost and adds it back, which is what you want unless you are matching another device. | Auto | **Adv** |
| Ratio | How hard the signal is held down once past the threshold. 2:1 is gentle, Limit allows essentially nothing above it. | 4:1 | **Adv** |
| Knee | How abruptly compression starts once the signal passes the threshold. Hard knee applies the full ratio the moment the threshold is crossed. Soft knee eases it in over a few decibels, which is less audible on music. | Soft Knee | **Adv** |
| Attack Time | How quickly compression clamps down after a loud passage begins. Short catches transients and can dull drums; longer lets the initial hit through. | 5 ms | **Adv** |
| Release Time | How quickly it lets go again. Too short pumps audibly on bass notes; too long leaves quiet material compressed after the loud part has passed. | 500 ms | **Adv** |

### Sound Settings — Outputs — USB DAC Sound

| Setting | What it does | Default | |
|---|---|---|---|
| USB DAC Sound | Which sound settings reach a USB DAC: the headphones', a set of its own, or none. Set up its own with Edit USB DAC Sound, below this. ReplayGain and crossfade apply whichever you choose. | Same as Headphones |  |
| Edit USB DAC Sound | The EQ and effects the USB DAC gets when USB DAC Sound is Own. You can set them up with or without the DAC attached, and you hear them on whatever is playing while you do. While the DAC plays, Sound Settings changes them too. | — |  |

### Sound Settings — Outputs — Dock and Car Sound

| Setting | What it does | Default | |
|---|---|---|---|
| Dock and Car Sound | Which sound settings reach a dock, receiver or car playing over USB. Off, the default, sends the music flat, so the amplifier's or car's own EQ is not stacked on yours. Own gives it a set of its own, set up with Edit Dock and Car Sound. | Off |  |
| Edit Dock and Car Sound | The EQ and effects a dock or car gets when Dock and Car Sound is Own. You can set them up with or without it attached, and you hear them on whatever is playing while you do. While it plays, Sound Settings changes them too. | — |  |

### Sound Settings — Outputs — Bluetooth Sound

| Setting | What it does | Default | |
|---|---|---|---|
| Bluetooth Sound | Which sound settings reach Bluetooth headphones or a speaker: the headphones', a set of its own, or none. Set up its own with Edit Bluetooth Sound, below this. ReplayGain and crossfade apply whichever you choose. | Same as Headphones |  |
| Edit Bluetooth Sound | The EQ and effects Bluetooth gets when Bluetooth Sound is Own. You can set them up with or without a device connected, and you hear them on whatever is playing while you do. While Bluetooth plays, Sound Settings changes them too. | — |  |

### Sound Settings — Output Quality

| Setting | What it does | Default | |
|---|---|---|---|
| Dithering | Adds a very quiet noise when reducing bit depth, which trades a little hiss for the absence of a particular kind of distortion on very quiet passages. Inaudible on almost all material through headphones. Automatic adds it only where it is needed. A 16-bit file plays exactly as it is in the file, bit for bit, unless Replaygain or a sound effect changes it; 24-bit and lossy files are dithered. A USB DAC gets the same at any volume if it has its own volume control, and otherwise at 0 dB or above. Always dithers everything. | Auto on a new install | **Adv** |
| Full Codec Voltage | Powers the audio chip at 3.0 V, as Apple's firmware does, instead of 2.5 V. On paper that is a little less hiss and a little more headroom before loud music distorts. Changed while a track is playing or paused, it takes effect the next time the player starts. | No (iPod Video only) | **Adv** |
| Codec Reference | How firmly the audio chip holds the middle voltage its outputs swing around. Low Power is the long-standing default; Normal is the chip maker's value for playback, and may lower hiss a little. The difference has not been measured on a player, so listen to both. | Low Power (iPod Video only) | **Adv** |
| Headphone Amp Supply | How the headphone amplifier is powered. Adaptive moves it between a low and a high supply as the music needs, which saves battery; Full keeps it on the high one at all times, which costs some battery. The difference has not been measured on a player, so listen to both. | Adaptive (iPod Classic only) | **Adv** |
| DAC filter roll-off | Which digital filter the DAC uses above the audible range. Sharp is the usual choice; Slow, Short and Bypass give up some of its cut-off for less ringing or delay. The differences are slight, so listen to each. | Sharp (HiFi Walker H2 only) | **Adv** |
| Output Select | Whether the jack is treated as headphones or line out. Auto decides from what is plugged in; Headphone or Line Out holds it there, for a plug the player misjudges. | Auto (HiFi Walker H2 only) | **Adv** |

### Playback

| Setting | What it does | Default | |
|---|---|---|---|
| Shuffle | Plays the current list in a random order. Changing it reshuffles what is already playing rather than waiting for the next list. | No |  |
| Repeat | What happens at the end of the list: stop, start again, repeat the one track, reshuffle and go again, or loop between two marks you set. | Off |  |
| Play Selected First | Choosing a track starts from that track rather than from the top of the folder, with the rest of the folder queued behind it. | Yes |  |
| Anti-Skip Buffer | How much audio is read ahead and held in memory before the disk is allowed to stop. Raise it if playback stutters when the player is jostled. The cost is battery: a bigger buffer means longer reads, but fewer of them. | 5 s | **Adv** |
| Fade on Stop/Pause | Ramps the volume down and up on stop and pause instead of cutting, which avoids the click a hard stop can produce. | Yes |  |
| Single Mode | Stops after the current track, album, artist, genre or playlist instead of carrying on. Useful for falling asleep to one record. | Off |  |
| Track Skip Beep | A short beep when skipping tracks, as feedback that the press registered. | Off | **Adv** |
| Auto-Change Directory | At the end of a folder, move on rather than stopping: to the next folder, or to one picked at random. The In Start Directory choices never leave the folder set with Start Directory in the file browser. Random picks one level at a time: each artist folder has the same chance, then each album in it, so an artist with one album comes up as often as one with twenty. | No |  |
| Cuesheet Support | Reads .cue files, so an album ripped as one long file still shows track names and can be skipped through. | No | **Adv** |
| Chapter Marks | Reads the chapter list a file carries inside it, so one long file shows its chapter names, skips between them and marks them on the progress bar. Spoken Word reads them from audiobooks and podcasts only; All reads them from music too, such as a symphony marked by movement. It reads .m4b, .m4a, .mp3, Ogg and Opus files, and lists the first 999 chapters of a longer list. | Spoken Word | **Adv** |
| Skip Length | Makes skip jump a fixed amount of time instead of a whole track. For long podcasts and mixes, where a track is an hour. | Skip Track | **Adv** |
| Spoken Word Skip Length | Skip Length for audiobooks and podcasts alone, so a book can skip 30 seconds while music skips whole tracks. Same as Music uses Skip Length. | Same as Music | **Adv** |
| Spoken Word Speed | Plays audiobooks and podcasts faster or slower without changing the voice's pitch; music always plays at its own speed. Also in Now Playing's menu while spoken word plays. The first change from 100% restarts the playing track once. | 100% |  |
| Prevent Track Skipping | Disables skipping entirely. For handing the player to someone else, or a pocket that presses buttons. | No | **Adv** |
| Remote Track Skip | Two clicks on the Classic's earphone remote, or on the play/pause button of a USB headset on a DAC, skip to the next track, and three go back to the previous one. The cost is that a single click waits about a third of a second to see whether another is coming, so play/pause responds that much later. A headset whose dongle sends its own skips is left as it is. Off, every click is play/pause and acts at once. | Yes |  |
| Output Sample Rate | The sample rate the output runs at. Auto follows the file and is right almost always; forcing a rate resamples everything. | Auto | **Adv** |
| Logging | Records what was played and when. On feeds the listening statistics; On + Last.fm also writes a scrobble log a computer can upload, and an uploader that empties it after sending leaves the Playback Report's totals and streaks as they were. | On | **Adv** |

### Playback — Fast-Forward/Rewind

| Setting | What it does | Default | |
|---|---|---|---|
| Minimum Step | How far the first press of fast forward or rewind moves. Smaller is better for finding a moment in a song, larger for crossing a long file. | 1 s | **Adv** |
| Acceleration | How quickly held seeking speeds up. Faster crosses an hour-long file in a moment but overshoots a three-minute song. | Normal | **Adv** |
| Rewind Across Tracks | Rewinding past the start of a track continues into the previous one instead of stopping at the beginning. | No | **Adv** |
| Rewind Before Resume | Backs up a few seconds when resuming, so you hear a little of what came before rather than restarting mid-word. | Off | **Adv** |
| Spoken Word Rewind Before Resume | Rewind Before Resume for audiobooks and podcasts alone, so a book can back up a few seconds while music starts where it stopped. Same as Music uses Rewind Before Resume. | Same as Music | **Adv** |
| Rewind on Pause | Backs up a few seconds every time you unpause, so you hear a little of what came before rather than restarting mid-word. | Off | **Adv** |
| Spoken Word Rewind on Pause | Rewind on Pause for audiobooks and podcasts alone, so a book can back up a few seconds while music carries on where it paused. Same as Music uses Rewind on Pause. | Same as Music | **Adv** |

### Playback — Crossfade

| Setting | What it does | Default | |
|---|---|---|---|
| Enable Crossfade | Overlaps the end of one track with the start of the next. The setting chooses when it happens: only when a track ends on its own, only when you skip, or always. Overlapping a deliberately gapless album is usually not what you want. | Off |  |
| Fade-In Delay | How long to wait after the incoming track starts before its volume begins to rise. | 0 s | **Adv** |
| Fade-In Duration | How long the incoming track takes to reach full volume. | 2 s | **Adv** |
| Fade-Out Delay | How long the outgoing track holds its level before starting to fall. | 0 s | **Adv** |
| Fade-Out Duration | How long the outgoing track takes to fall silent. Longer overlaps blur the join more. | 2 s | **Adv** |
| Fade-Out Mode | Crossfade dips both tracks through the join. Mix holds the total level roughly constant, which sounds fuller but muddier where both tracks are busy. | Crossfade | **Adv** |

### Playback — Replaygain

| Setting | What it does | Default | |
|---|---|---|---|
| Replaygain Type | Uses the loudness information many rippers write into files, so albums recorded at different levels play at a similar volume. Album gain keeps the balance between tracks on one record; track gain levels everything, which suits shuffling. Off plays each file at its own level, which a file needs to play bit for bit. | Off on a new install |  |
| Prevent Clipping | Backs the gain off when applying it would push the track into clipping, rather than clipping it. | No | **Adv** |
| Pre-amp | A fixed adjustment applied on top of whatever Replaygain works out. Useful if the whole library ends up quieter than you want once levelling is applied. | 0 dB | **Adv** |

### Playback — Pause on Unplug

| Setting | What it does | Default | |
|---|---|---|---|
| Pause on Unplug | Pauses when whatever is playing is unplugged -- headphones, a USB DAC, a dock or a car -- so the music does not carry on without you or out of the iPod's socket. Pause and Resume carries on when the same one is plugged back in, unless it is a car that starts the music itself. | Pause and Resume |  |
| No Resume Without Headphones | Stops the player resuming at power-on when nothing is plugged in, which otherwise plays into a dock or an empty socket. | No | **Adv** |

### Playback — Playlists

| Setting | What it does | Default | |
|---|---|---|---|
| Sort Playlists | The order saved playlists are listed in: by name, or by when they were made. | Alphabetical |  |
| Playlist Viewer Settings ▸ Show Icons | Draws icons beside the entries in the playing queue. | Yes |  |
| Playlist Viewer Settings ▸ Show Indices | Numbers the entries in the playing queue. | Yes |  |
| Playlist Viewer Settings ▸ Track Display | What each entry in the queue and in a saved playlist shows: the filename, the full path, or the title from the tags, alone or with the album. Number, Title & Album also puts the disc and track number first, which shows whether an album's tracks are still in order. | Title from ID3 Tags |  |
| Include Subfolders | Adding a folder to a playlist also adds everything in its subfolders. | On |  |
| On Repeat | Which plays On Repeat counts. Weekly uses last week's and keeps the same tracks all week, changing when the Weekly moods do. Monthly uses last month's and keeps them all month. Rolling uses the seven days up to now, so it can change every time. On Repeat is on the Playlists screen, above the saved playlists, and in a car's or dock's playlists, whenever there is something in it. It is read from Playback > Logging, so it knows nothing played while that was off. | Weekly |  |
| On Repeat Length | The most tracks On Repeat holds; a quiet week gives fewer. They play in a new order each time, shuffled -- or with the Playlist Engine on and Shuffle off, from a random first track with each followed by one that sounds like it. | 30 | **Adv** |
| Decades and Genres | Whether a decade's or a genre's playlist changes between runs. Predictable gives the same playlist every time, until the library changes. Weekly gives the same one all week and a new one next week, when the Weekly moods change. Variable draws a new one every time. Decades and Genres are on the Playlists screen, whenever the library has a decade or genre with enough music, by enough artists, to fill one. | Weekly |  |
| Decades and Genres Length | The most tracks a decade's or a genre's playlist holds. No artist plays twice within three tracks, so one held by few artists can give fewer. | 40 | **Adv** |
| Station Memory | How long a Radio station keeps a track off the air once it has played, so a station you listen to every day does not keep coming back to the same songs. A station with too little music to keep it all off plays the least recently heard instead of going quiet. Radio is on the Playlists screen. | 1 Week |  |
| Queue ▸ Warn When Replacing Queue | Asks before replacing a queue you have built up by hand, which is otherwise easy to lose with one Select. Choosing one track while the queue plays offers Play Now instead, which plays it at once and keeps the rest of the queue. | Yes |  |
| Queue ▸ Party Mode | Anything selected is added to the end of the queue instead of replacing it, so a second person cannot wipe out what is already lined up. | No |  |
| Queue ▸ Keep Current Track When Replacing Playlist | Leaves the playing track in place when a new selection replaces the queue, so the music does not stop mid-song. Shuffle Songs always starts at once. | Yes | **Adv** |
| Queue ▸ Show Shuffled Adding Options | Adds Play Later Shuffled and Play Last Shuffled to the More menu of a folder, album or playlist. | Yes | **Adv** |

### Playback — Automatic Resume

| Setting | What it does | Default | |
|---|---|---|---|
| Automatic Resume | Remembers how far through each track you were, and returns there rather than starting from the beginning. Meant for audiobooks and long podcasts. Needs a working database. | No |  |
| Resume on Automatic Track Change | Whether an automatic position is also remembered when a track changes on its own. Custom limits it to folders you nominate, which is how to keep it for podcasts without applying it to albums. | No | **Adv** |

### Playback — Now Playing Screen

| Setting | What it does | Default | |
|---|---|---|---|
| Select Action | What a press of Select does on the now-playing screen: go back to the previous screen as Menu Action does, or to the browser last used, to Music, Album Covers or Files, open the lyrics, the liner notes, the queue, Theme Options or Spoken Word Speed, or one of the now-playing menu's other actions. Go to Album opens the playing track's album on that track, where Go to Album Via says; a podcast or book kept apart opens in its own menu. Theme Options says Unavailable when the theme has none. Theme Toggle is offered once a theme option has been assigned to a button in Theme Options, or the theme names one. Scrub makes the wheel move through the song, as Select does on Apple's firmware: the music jumps there once the wheel rests, Select or five seconds untouched end it, and Menu leaves as usual. Next Sound Profile loads the next of the Sound Profiles. Holding Select always opens the now-playing menu. | Previous Browser |  |
| Select + Play Action | What pressing Select and Play together does on the now-playing screen: any of the actions Select offers, or the whole now-playing menu, or nothing. On the radio it does the same while a station plays, except for the actions about the playlist, a book or the play position, and Delete. | Lyrics |  |
| Menu Action | Where Menu goes from the now-playing screen. Previous Screen goes back to the list the music was started from, in the same place -- a Music list, Files, Playlists, Podcasts, the queue, Album Covers or Artist Portraits -- and Menu from there reaches the main menu. Music started anywhere else goes back to the main menu. Main Menu goes straight there. Menu can also go anywhere else Select can -- Music, Files, Go to Album -- or stop playback. | Previous Screen |  |
| Long Press Play Action | What a long press of Play does on the now-playing screen: open Album Covers over it, stop playback, or any of the actions Select offers. Stop happens as Play is let go, so holding on puts the player to sleep instead; every other choice happens at once, and that hold does not sleep. | Album Covers |  |
| Go to Album Via | Where Go to Album on the now-playing screen opens the album. Direct opens it on its own, and Left goes back to the now-playing screen. Album, Album Artist, Artist and Genre open it inside Music under that list, as though browsed to, and Left climbs back up it. Under Artist or Genre the album shows only that artist's or that genre's tracks. Where the list is hidden or does not reach the album, it opens on its own. | Direct | **Adv** |

**Appearance** opens `Settings > Appearance > Now Playing Screen`, below.

### Library

| Setting | What it does | Default | |
|---|---|---|---|
| Default Browser | Which browser the root and the now-playing screen return to: Music, Files or Playlists. | Music |  |

### Library — Files

| Setting | What it does | Default | |
|---|---|---|---|
| Sort ▸ Case Sensitive | Whether uppercase sorts separately from lowercase, so that "Zoo" can come before "apple". | No | **Adv** |
| Sort ▸ Directories | The order folders are listed in: by name, or by when they were last written. | Alphabetical |  |
| Sort ▸ Files | The order files are listed in, including grouping by type. | Alphabetical |  |
| Sort ▸ Books | The order of the books in Books' lists: by name, or by author and then name, so each author's books sit together. One author's books are always in name order. | Name | **Adv** |
| Sort ▸ Documents | The order of the Documents list: by name either way, or the newest file first. Newest goes by when a file was last changed. | Alphabetical | **Adv** |
| Sort ▸ Images | The order of the Images list: by name either way, or the newest picture first. Newest goes by when a file was last changed. | Alphabetical | **Adv** |
| Sort ▸ Interpret Numbers | Whether "track2" comes before "track10" by reading the digits as a number, or after it by comparing them one character at a time. | As Whole Numbers | **Adv** |
| Show Files | Which files the browser shows: everything, only what can be opened, only music, or only playlists. The quickest way to make a cluttered folder readable. | Supported |  |
| Show Filename Extensions | Whether names are shown with their extension. Hiding it is tidier; showing it helps when several files share a name. | Only When Viewing All Types |  |
| Follow Playlist | Opens the browser at the folder the playing track came from, rather than where you last were. | No |  |
| Show Path | Puts the current folder, or the whole path to it, in the title bar. | Current Directory Only |  |
| Directory Cache | Keeps the layout of the disk in memory so the file browser does not have to read it each time. Makes browsing much faster and costs a little memory. Takes effect when you leave the setting. | Yes | **Adv** |
| Hotkey | What the hotkey button does in the file browser. | Off | **Adv** |

### Library — Music

| Setting | What it does | Default | |
|---|---|---|---|
| Sort ▸ Albums By ▸ All Albums | The order for the Albums list opened straight from the Music menu, which holds every album on the player. Default follows Other Lists, so this row only needs setting when you want this one list to differ. | Default | **Adv** |
| Sort ▸ Albums By ▸ Artist | The order for the album list inside an artist. Year here reads as a discography in release order, which is usually what an artist's albums want. Every album in the list is by the one artist, so the artist orders are not offered, and a Default that names one sorts by the rest. | Default | **Adv** |
| Sort ▸ Albums By ▸ Album Artist | The order for the album list inside an album artist. Genre, Year and the Playback History artist lists group by album artist too, so they follow this row as well. The artist orders are not offered, as under Artist, and a Default that names one sorts by the rest. | Default | **Adv** |
| Sort ▸ Albums By ▸ Composer | The order for the album list inside a composer. | Default | **Adv** |
| Sort ▸ Albums By ▸ Other Lists | The order for every album list that has no row of its own under Albums By: by name, by release year with either end first, or by album artist and then name or year. The four rows above it override this for the lists they name, so this is what the rest of the Music menu follows. | Name |  |
| Sort ▸ Artists By | The order of the artist lists in Music: by name, or most played first. Plays are counted from the albums an artist heads, so an artist who only guests on other albums sorts with the unplayed ones. | Name |  |
| Sort ▸ Audiobooks By | The order of the books in Audiobooks: by name, or by author and then name, so each author's books sit together. | Name | **Adv** |
| Sort ▸ Shows By | The order of the shows in Podcasts: by name, or the show with the newest episode first. Newest goes by when an episode's file arrived on the player. | Name | **Adv** |
| Sort ▸ Episodes By | The order of a show's episodes in Podcasts: newest at the top, or oldest at the top to work through a show from the start. The In Progress, Not Started, Finished and All Episodes lists keep their own order. | Newest First | **Adv** |
| Sort ▸ Ignore The/A/An | Sorts artists and albums as if a leading "The", "A" or "An" were not there, so The Beatles sits among the Bs. The names still show in full. Applies to the Music lists and By First Letter. The carousel has its own. | No |  |
| Show Year in Album Lists | Shows each album's release year in the Music lists, before or after its name, so a discography reads in order at a glance. The carousel has its own setting. | No |  |
| Extra Rows ▸ [All Tracks] | Shows the [All Tracks] row at the top of the Music lists above the tracks, which plays everything below it: every track by an artist, in a genre and so on. Off only hides the row: playing or queueing an artist or genre from its context menu still takes every track. | Yes |  |
| Extra Rows ▸ [Random] | Shows the [Random] row at the top of the Music lists, which opens a random entry of the list, or plays a random track of an album. | Yes |  |
| Extra Rows ▸ [Shuffle Albums] | Shows the [Shuffle Albums] row at the top of a list of albums, which plays the albums in a random order, each whole and in order. | Yes |  |
| Featured Artists | Reads guest credits -- the "feat. Somebody" in a title or artist -- and lets you browse by them: Music gains a Featured Artists row, an artist's album list gains the records they only guest on, and Go to Artist on a track offers its guests. Needs the database loaded to RAM. A name with a comma or ampersand, like Tyler, The Creator, reads as two people unless an album is under it. List such names one per line in /.rockbox/library/user/known_artists.txt, then reboot, or switch Featured Artists off and on. | No |  |
| Split Album Artists | Files an album under each artist its Album Artist tag names, separated by a semicolon: "Madonna; Charli XCX" lists the album, whole, under both, in the Album Artist list, Artist Portraits, the artist charts and Search. Only ";" splits, never "&". Where the album's artist is shown, the names read "Madonna & Charli XCX", or "A, B & C" for three. The first name is the album's artist for sorting and folder pictures. Needs the database loaded to RAM. | No |  |
| Liner Notes and Biographies ▸ Enabled | A page for every artist and album, with the liner notes and biographies you write as Markdown files in /Notes or beside the music, and links between them. Opened from the Now Playing, album and artist menus. On, a background task reads /Notes after each change, and /Notes is left out of Books. | Off |  |
| Liner Notes and Biographies ▸ Colours | Where a page's colours come from. Page's Art tints each page from its own album cover or artist picture, links in its most vivid colour, or the theme's when the picture has no colour in it; a page with no picture keeps the last page's. Theme follows the theme and its dynamic colours, so pages take the playing album's. Text Viewer's uses the text viewer's colour mode, Custom included. Custom sets each part of the page apart. | Page's Art |  |
| Liner Notes and Biographies ▸ Text Colour | The colour of a page's text under Custom. Page's Art is the picture's most vivid colour, held to a tone that reads on the page. Chosen Colour opens the colour picker. | White |  |
| Liner Notes and Biographies ▸ Link Colour | The colour of a page's links under Custom; the current one is drawn in the page's colour on it. Page's Art is the picture's most vivid colour, or the theme's when the picture has no colour in it. Chosen Colour opens the colour picker. | Page's Art |  |
| Liner Notes and Biographies ▸ Page Colour | The colour of the page under Custom. Page's Art is a deep tint of the picture's main colour under light text, a pale one under dark. Chosen Colour opens the colour picker. | Black |  |
| Liner Notes and Biographies ▸ Dim Text Colour | The colour of dimmed text under Custom. Auto is the text colour faded toward the page. Chosen Colour opens the colour picker. | Auto |  |
| Liner Notes and Biographies ▸ Heading Colour | The colour of headings under Custom. Auto is the text colour. Chosen Colour opens the colour picker. | Auto |  |
| Liner Notes and Biographies ▸ Pull Line Colour | The colour of the line beside a pull line, written > like this, under Custom. Auto is the link colour. Chosen Colour opens the colour picker. | Auto |  |
| Liner Notes and Biographies ▸ Banners | Shows a picture at the top of each page: your own, or a band of the artist's picture or the album's cover. Off, every page starts with its name, and opens a little faster. | Yes |  |
| Liner Notes and Biographies ▸ Progress Line | Shows how far the playing track has got, as a thin line along the foot of each page. | Yes |  |
| Liner Notes and Biographies ▸ Lyrics in Track Lists | Puts a Lyrics link after each track in an album page's track list, written pages and made-up ones alike. Once the library and the folder list have loaded after the player starts, only tracks with a lyrics file of their own name beside them get one; before then every track does. | Off |  |
| Liner Notes and Biographies ▸ Lyrics Links | What a link to a track's lyrics opens. Lyrics Viewer When Playing opens the lyrics screen, in time with the song, for the track that is playing, and the lyrics as a page for any other. Always a Page opens every track's lyrics as a page. Left comes back to where you were. | Lyrics Viewer When Playing |  |
| Liner Notes and Biographies ▸ Subheadings | How a page's lesser headings (## and deeper) are set: underlined, or bold at the size of the text with no line under them. | Underlined |  |
| Liner Notes and Biographies ▸ Open At | Where Liner Notes opens from Now Playing. Playing Track opens at the playing track's write-up, or its row in the album's track list. Top of Album Page always opens at the top of the album's page. | Playing Track |  |
| Liner Notes and Biographies ▸ When Playing | What happens when you play a track or album from a page. Go to Now Playing shows the now-playing screen. Stay on Page starts the music and leaves you on the page, where you were. | Go to Now Playing |  |
| Segregate Audiobooks | Auto keeps audiobooks out of the music and gives them an Audiobooks row on the main menu, whenever the library has any; albums, artists, genres, the carousel, search and the Playback Report then show music only. Off lists them with the music. A book is a track whose genre contains "audiobook", "audio book" or "spoken word", or is exactly "book", "speech" and the like, or whose media type is Audiobook. Podcasts have their own setting. Books keep their place either way: open one again under Audiobooks and a Resume row heads its chapters. An album with one music track stays with the music. | Auto |  |
| Segregate Podcasts | Auto keeps podcasts out of the music and gives them a Podcasts row on the main menu, listing each show with its newest episode first, whenever the library has any, and leaves them out of the genres and the Playback Report. Off lists them with the music. A podcast is a track whose genre is "Podcast" or "Podcasts", alone or before a slash as in "Podcast/News", or whose media type is Podcast. Either way, each episode keeps its place. | Auto |  |

In Standard, **Sort** shows Other Lists as a single row, **Albums By**; the
four lists it can be set apart for are shown in Everything.

**Appearance** opens Art Rows, from
`Settings > Appearance > Interface Elements`.

**Segregate Audiobooks in full.** A genre counts as spoken word if it contains
"audiobook", "audio book" or "spoken word" anywhere — so Audiobooks,
Audiobook/Fiction and Spoken Word & Poetry all match — or if it is exactly
"book", "books", "spoken", "speech", "non-music" or "nonmusic"; "podcast" and
"podcasts" are Segregate Podcasts' instead. Capitals make no difference. A
track whose media type says Audiobook counts as well -- a `MEDIATYPE`,
`MEDIA TYPE` or `ITUNESMEDIATYPE` tag, ID3's `TMED`, or iTunes's media kind --
and its genre is read as the two together, so a Fantasy book is listed under
"Audiobook/Fantasy"; update the database after changing one. Nothing but the
genre and media type is read, so a book tagged as music browses as music:
retag it. An album counts as a book only
when every track on it is spoken word; under an album artist, a book and a music
album with the same name are told apart. An artist with books and music is
listed in both menus. The genre list leaves out the genres of every kind kept
apart, and Audiobooks' By Genre lists the books' own; give a book a genre such
as "Audiobook/Fantasy" to file it there. The composer list is left as it is.

Pausing, stopping, switching off or starting something else saves a book's
place, and the last 1,024 books are remembered. A place is kept under the book's
album and album artist, so retagging either loses it. Choosing a chapter plays
it from its start. A book held in a single file has a chapter list only when Chapter
Marks reads one from it and Cuesheet Support finds no cuesheet; otherwise
playing it resumes it. The Audiobooks menu's Finished, Not Started and
In Progress sort the books by how far into them you are, each shown while it
has a book in it; podcasts are in none of them. A book stopped in its last 2% counts as
Finished, so the closing credits need not play out. A book's context menu, on a shelf or in any Audiobooks list,
offers ways to queue it, Add to Playlist, its info, Listening Progress, Show in
Files and Mark as..., which moves it to any of the three until it is played
again, though not for a podcast. Now Playing's More... has Create Bookmark
while a book plays, and a book with bookmarks has a Bookmarks row there and in
its own menu: choosing one plays the book from that place. A list with no books in it has no row. The
Audiobooks lists have no <All Tracks> or <Random> rows.


### Library — Search

| Setting | What it does | Default | |
|---|---|---|---|
| Maximum Results | How many results a search keeps, in Music, Audiobooks, Podcasts and Books. More results take longer to scroll than to find; another letter is usually quicker. | 50 | **Adv** |
| Minimum Letters | How many letters must be typed before searching starts, in Music, Audiobooks, Podcasts and Books. Raise it if one-letter searches return more than they are worth. | 1 | **Adv** |
| Restrict Letters | The wheel skips any letter that would leave a search finding nothing, in Music, Audiobooks, Podcasts and Books. Each new place in the text takes one read of the library, so on a large one the first turn there can pause. | Off | **Adv** |
| Music Order | Which of tracks, albums and artists Music's search lists first. | Tracks, Albums, Artists | **Adv** |
| Audiobook Order | Which of chapters, books and authors Audiobooks' search lists first. | Books, Authors, Chapters | **Adv** |
| Podcast Order | Whether Podcasts' search lists matching episodes or matching shows first. | Episodes, Shows | **Adv** |
| Book Order | Whether Books' search lists matching titles or matching authors first. | Titles, Authors | **Adv** |

### Library — Carousel

| Setting | What it does | Default | |
|---|---|---|---|
| Sort ▸ Same as Music | Sorts the carousels the way the Music lists are sorted: albums as All Albums, artists and The/A/An as their Music settings. The carousel's own sort settings are hidden while it is on. Choosing an order inside the carousel turns it off. | No |  |
| Sort ▸ Albums By | The order covers appear in: by album name, by release year with either end first, or by album artist and then name or year. | Artist + Name |  |
| Sort ▸ Artists By | The order artist portraits appear in: by name, or most played first. | Name |  |
| Sort ▸ Ignore The/A/An | Sorts covers and portraits as if a leading "The", "A" or "An" were not there, so The Beatles sits among the Bs. The names still show in full. | No |  |
| On Album Select | What Select does on a cover: open the album's track list, or start playing it. | Show tracks |  |
| Random Spin Length | How many covers go past when holding Play picks an album at random. Long makes more of a show of it and takes a little longer to land. | Medium | **Adv** |

**Appearance** opens `Settings > Appearance > Carousel`, below.

### Library — Database

| Setting | What it does | Default | |
|---|---|---|---|
| Scan on Startup | Rescans the library at every boot. Mostly redundant if Scan on Eject is on, since that is when the music can actually have changed, and it costs time at every start. | No | **Adv** |
| Scan on Eject | Rescans after a USB session, which is the moment new music normally arrives. | Yes | **Adv** |
| Select Directories to Scan | Restricts scanning to chosen folders, so spoken-word or sample libraries stay out of the music database. The next update removes the tracks that are now outside the chosen folders, or inside a folder holding a database.ignore file. | / | **Adv** |
| Year From Folder Name | Takes the year from the track's folder when its name starts with one, as in "1998 - Album", instead of from the tags; a disc folder such as CD1 takes it from the folder above. For libraries where the tags hold each track's own release date and the folder holds the album's. It replaces the year in the Music lists, album sorting and the carousel; the now playing screen still shows the tag. Takes effect at the next rebuild. | No | **Adv** |
| Skip iPod Games | Leaves the sounds of the click-wheel games iTunes copies to the player, in iPod_Control/Games_RO, out of the music database. Without it, a player synced by iTunes lists hundreds of game sounds among its tracks. Takes effect at the next update, which removes or adds them. | Yes | **Adv** |

### Library — Art Cache

| Setting | What it does | Default | |
|---|---|---|---|
| Album Art Source | Where covers of albums, books and podcasts come from: the image in the folder, the art embedded in the files, or both, the first named taking precedence. An image in /Artwork/Covers, or one named after a book, is used whichever is chosen. Pictures of artists and authors only ever come from image files. Changing it reads every cover again, which takes a while on a large library. | Image Files, Then Embedded |  |
| Fast Build | Decodes each image once for the largest thumbnail and derives the smaller sizes from it, instead of decoding once per size. Much faster, slightly softer. Applies only to thumbnails made from now on. | No | **Adv** |
| Check a File's Art | Pick a track or a book to make its art again and see how it was found: where the cache looked for its cover and its artist's or author's picture, what it found, and how each thumbnail was made. Use it on a cover that looks wrong or is missing. It reads the whole library first, so it takes a few seconds on a large one. | — |  |

### Library — Playlist Engine

| Setting | What it does | Default | |
|---|---|---|---|
| Enabled | Measures how each track actually sounds -- its tempo, loudness, tonal balance and key -- so a playlist can be built from a song rather than from its tags. Switching this on starts the analysis, which asks before it begins. The analysis needs the charger and takes hours on a full library. Switching it off hides the feature and leaves what has been measured on disk, so switching it back on costs nothing. | No |  |
| Analysis Depth | How much of each track the analysis listens to. Thorough takes forty seconds. Quick stops once the tempo has settled, around eleven, about three and a half times faster -- but loudness, tone and key are measured over that shorter stretch too, so its matches are noticeably worse. Use Quick only if a full analysis on the player is too long to sit through; the desktop tool does a whole library thoroughly. Changing this re-measures nothing: Rebuild Sound Analysis does. | Thorough | **Adv** |
| Playlist Length | The most tracks Play Similar, a mood or a journey puts in the playlist. Forty is about an evening. It is a limit rather than a target. Only tracks that really do sound like what was asked for are used, so a mood your library holds little of gives a short playlist rather than a long one filled out with whatever was nearest. A journey spreads its change across whatever length is set, so a short one moves between its two moods in fewer steps rather than covering less ground. | 40 |  |
| Track Playlist | How much Play Similar varies between runs. Predictable gives the same playlist every time from the same song, until the library changes. Weekly gives the same one all week and a new one next week. Variable picks between the nearest few at each step, so every run differs. None of them reach further out for the difference -- the playlist is drawn from the same neighbourhood either way. | Predictable | **Adv** |
| Mood Playlist | How much a mood or a journey varies between runs. Predictable gives the same playlist every time, until the library changes. Weekly gives the same one all week and a new one next week. Variable picks between the nearest few at each step, so every run differs. Moods and journeys are on the Playlists screen, above the saved playlists. | Weekly | **Adv** |
| Play Chosen Track First | Whether Play Similar and Wind Down play the track you chose them from first. Off, it is left out, and the playlist starts with the nearest match to it. | Yes |  |
| Continue Playing | Keeps the music going when a playlist runs out, by adding more tracks that sound like what has been playing and carrying on into them. Works for any playlist -- an album, a saved one, a folder, or one the engine built. A playlist the engine built is continued on its own terms: a mood keeps aiming at that mood rather than drifting away from it one extension at a time. Anything else is continued from the track that just finished. Nothing already in the playlist is added again. A playlist that ends on an audiobook or podcast stops there. | No |  |
| Library Sound | What the analysis found across the whole library: how much of it has been measured, how many tracks each mood can draw on, how tempos and keys are spread, and how loud each decade's music is. Percentages are of the measured tracks. Hold Select on a section to explain its rows. | — |  |

**Analysis Depth:** Quick and Thorough disagree about a track's closest match
about two times in three.


### Library — Maintenance

Not settings but actions, listed cheapest first. Each asks before it starts,
and most queue work for the background and return at once; the exceptions are
below the table.

| Action | What it does |
|---|---|
| Update Database | Finds music added since the last scan. The fix for *my new album isn't showing up*. |
| Update Index | Makes Album Covers lay out its covers afresh the next time it opens. |
| Update Art Cache | Fills in thumbnails that are missing, for artwork added to folders already scanned, and redoes those whose image was replaced or deleted. |
| Rebuild File Index | Rebuilds the Books lists, the flat Documents and Images lists and the Arcade. Normally reruns itself after a USB session. |
| Update Sound Analysis | Measures tracks the sound analysis has not covered, and retries any it could not read. Audiobooks and podcasts are left out. Needs the charger, and holds the player while it runs. |
| Rebuild Playback Report | Discards the report's saved figures, the track names it resolved and the moved folders it matched, so it reads the log and the database again. For names that still look wrong after a database update. |
| Rebuild Database | Reads every file again, keeping play counts and ratings; the old database stays until the new one is finished. Slow. |
| Rebuild Art Cache | Purges every thumbnail and regenerates from the original artwork. |
| Rebuild Sound Analysis | Measures every track again. Hours on a full library. |

The two Sound Analysis rows appear only once **Playlist Engine** is on, and
unlike the rest they hold the player rather than queueing work. **Rebuild
Playback Report** queues nothing: it clears two cached files, and the
report rebuilds them itself the next time you open it.

**Update Database** and **Rebuild Database** are much faster from a Windows PC:
`database_pb.exe` in `.rockbox/tools/` does the same work on the connected
player, or `database_pb.exe --rebuild` for a rebuild. The player restarts
itself when ejected, to load the new database. **Update Art Cache** and
**Rebuild Art Cache** have `artcache_pb.exe` beside it, run the same way;
after new music, run it after `database_pb.exe`.

### Appearance

| Setting | What it does | Default | |
|---|---|---|---|
| Theme Options | The loaded theme's own choices, such as what its playing screen shows. Here only when the theme offers them. Each change is saved at once and shows as soon as you leave. It can also go on the Now Playing screen's context menu: turn it on in Context Menus > Now Playing Menu. It is not offered there for a theme that has to reload to show a change, since reloading stops the music. To change an option from a button, choose Assign to Button in its context menu, then set a button to Theme Toggle in Playback > Now Playing Screen. Each press moves the option to its next choice. A theme can name one for you; assigning your own replaces it. | — |  |
| Font | The typeface used throughout the interface. A larger font is easier to read and fits fewer rows on screen. | — |  |

### Appearance — Skins

| Setting | What it does | Default | |
|---|---|---|---|
| While Playing Screen | The skin drawn while music is playing. Part of a theme; loading a theme sets it. | — |  |
| Base Skin | The base skin -- the frame drawn behind lists and menus. Part of a theme. | — |  |

### Appearance (continued)

| Setting | What it does | Default | |
|---|---|---|---|
| Contrast | How dark the screen draws, on the iPod 4G's grey panel. Higher makes black blacker but darkens the two greys between; lower lightens everything. | 38 (iPod 4G only) |  |

### Appearance — Interface Colours

| Setting | What it does | Default | |
|---|---|---|---|
| Dynamic Colours | Recolours the interface from the artwork of whatever is playing. A skin not written for it will look wrong, since it cannot know what its colours will become. | No |  |
| Dynamic Colours Background | Which of the album's two colours becomes the background. Auto takes the one the artwork has most of; Light and Dark always take the lighter or the darker. Light keeps a light theme light whatever is playing; the text is then the darker colour, which may be harder to read where a skin draws it over the art. | Auto |  |
| Foreground Colour | The colour of text and lines. Reset by loading a theme. | e7f3ef |  |
| Background Colour | The colour behind them. Reset by loading a theme. | 000c21 |  |
| Line Selector Colours ▸ Primary Colour | The colour of the bar drawn behind the selected row, or its top edge when the selector is a gradient. | ffeb9c |  |
| Line Selector Colours ▸ Secondary Colour | The colour at the bottom of the graduated bar behind the highlighted row. Setting it the same as the start colour gives a flat bar instead of a fade. | b58e00 |  |
| Line Selector Colours ▸ Selected Text Colour | The colour of the text on the highlighted row, which has to read against the bar rather than against the background. | 000000 |  |
| Line Separator Colour | The colour of the rule drawn between rows in lists. Only visible where the separator has a height to draw. | 848284 |  |

Several rows here are listed only while something reads them, whatever Settings
Mode says. Line Selector Colours needs a selector type that draws a coloured
bar, and its Secondary Colour needs the gradient. Separator Colour needs Line
Separator set above zero.

### Appearance — Screen Colour

| Setting | What it does | Default | |
|---|---|---|---|
| Mode | Changes the whole screen on its way to the panel, whatever the theme draws. Night keeps the reds and takes out much of the blue and some of the green, for a warmer screen in the dark; Auto Night does that between Night From and Night Until, fading in and out. Black and White shows every colour as a grey. Videos are shown as they are. Not on the iPod 4G, whose screen is grey already. | Off |  |
| Night Warmth | How warm Night makes the screen, as the colour temperature of its white: lower is warmer, with less blue. 4400 K is gentle; below 3000 K whites turn orange and blues lose their shading. | 4400 K |  |
| Night From | When Auto Night starts warming the screen, by the player's clock. It fades in over up to a minute; with the screen off it is simply there when it wakes. | 22:00 |  |
| Night Until | When Auto Night ends, by the player's clock, fading back to the theme's own colours. Set it earlier than Night From for a night that runs past midnight. | 07:00 |  |

Night Warmth is listed only while Mode is Night or Auto Night, and Night From
and Night Until only while it is Auto Night.

### Appearance — Interface Elements

| Setting | What it does | Default | |
|---|---|---|---|
| Art Rows ▸ Album Art Rows | Draws album thumbnails beside the rows in the database browser and the album charts. Needs a theme that supports artwork in lists, or the rows are tall and empty. | Yes |  |
| Art Rows ▸ Artist Art Rows | Draws artist photographs beside the rows in the database browser and the artist charts, from /Artwork/People or the artist's folder. Needs a theme that supports artwork in lists, or the rows are tall and empty. | No |  |
| Art Rows ▸ Album Cover If No Photo | Shows the cover of an artist's latest album when there is no photograph of them, instead of the placeholder: beside their row, in Artist Portraits, and on the now-playing screen when it shows the artist photograph. | No | **Adv** |
| Art Rows ▸ Featured Artist Art Rows | Draws a photograph beside each guest in Featured Artists, from an image named after them in /Artwork/People. Without one the row shows a placeholder. | No | **Adv** |
| Art Rows ▸ Audiobook Art Rows | Draws cover art beside the rows in the Audiobooks browser. Needs a theme that supports artwork in lists, or the rows are tall and empty. | Yes |  |
| Art Rows ▸ Audiobook Author Art Rows | Draws a photograph beside each author in the Audiobooks browser, from an image named after them in /Artwork/People or a folder.jpg in the author's folder. Without one the row shows a placeholder. | No | **Adv** |
| Art Rows ▸ Audiobook Cover If No Photo | Shows the cover of an audiobook author's latest book beside their row when there is no photograph of them, instead of the placeholder. Only shown where Audiobook Author Art Rows is on. | No | **Adv** |
| Art Rows ▸ Book Art Rows | Draws each book's cover beside its row in the Books lists. Needs a theme that supports artwork in lists, or the rows are tall and empty. | Yes |  |
| Art Rows ▸ Book Author Art Rows | Draws a photograph beside each author in Books > By Author, from an image named after them in /Artwork/People, or a folder.jpg in a folder named after them, or else in the folder the book is in or the one above. | No | **Adv** |
| Art Rows ▸ Video Art Rows | Draws each video's poster beside its row in the Videos lists: a movie's, a show's and a music video's. A season's episodes are numbered instead. Needs a theme that supports artwork in lists, or the rows are tall and empty. | Yes |  |
| Art Rows ▸ Podcast Art Rows | Draws each show's art beside its row in the Podcasts list, from an image named after the show in /Artwork/Covers, the art its episodes carry or a folder.jpg beside them. Needs a theme that supports artwork in lists, or the rows are tall and empty. | Yes |  |
| Art Dithering | How covers and other pictures are drawn in the screen's four greys. Smooth keeps the most detail in a photograph; Pattern uses the screen's own even texture, as menus and backgrounds do; Classic is starker and higher in contrast, with less in the shadows. iPod 4G only. | Smooth |  |
| `database art row height` | Row height in the database browser when album or artist art is shown beside rows. A theme-author setting -- it has to match the artwork the theme draws. | 52 px | **Cfg** |
| Show Icons | Draws an icon beside each row in lists and menus. Turning them off gives the text more room. | Yes |  |
| Status Bar | Whether the clock and battery strip is drawn, and at which edge. | Top |  |
| Scroll Bar ▸ Scroll Bar | Whether a scroll bar is drawn beside lists, and on which side. A theme that draws its own lists can draw its own bar instead, where it chooses; loading a theme sets this to the theme's own choice. | Left |  |
| Scroll Bar ▸ Scroll Bar Width | How wide the scroll bar beside lists is, in pixels. | 6 px | **Adv** |
| Battery Display | Whether the status bar shows the battery as an icon or as a percentage. | Graphic |  |
| Volume Display | Whether the status bar shows the volume as a bar or as a number. | Graphic |  |
| Line Selector Type | How the highlighted row is marked: a pointer beside it, the row inverted, or a bar behind it in a flat or graduated colour. | Bar (Gradient Colour) |  |
| Line Separator | The thickness of the rule between rows, in pixels. Auto follows the font, and off draws none. | Off | **Adv** |
| Screen Transitions | How one screen gives way to the next when you go into a menu, a list, a carousel or Now Playing and back. Slide moves the new screen in from the side, as an iPod does; Off changes it at once. A theme can set it, and a change you make is kept with the theme you are using. | Off |  |

### Appearance — Interface Elements — Activity Indicators

| Setting | What it does | Default | |
|---|---|---|---|
| Show Disk Activity | Lets the theme show an indicator while the disk is being read or written. While music plays the disk is read often enough to keep it on, and every frame it animates repaints the status bar, which slows the screen underneath. | No | **Adv** |
| Show Background Tasks | Lets the theme show an indicator while the database, the artwork cache or the document index is being built in the background. | Yes | **Adv** |
| Show Working | Lets the theme show an indicator while the screen is busy loading something it was asked for. | Yes | **Adv** |

### Appearance — Now Playing Screen

| Setting | What it does | Default | |
|---|---|---|---|
| Now Playing Art Source | Where cover art comes from: the thumbnail cache, image files in /Artwork/Covers or beside the music, or tags embedded in the files. Prefer Cache is fastest. | Prefer Cache | **Adv** |
| Now Playing Artwork | Which picture the now-playing screen shows. Auto uses the artist photograph if you arrived through the artist menu, and the album cover otherwise. | Album Art |  |
| Trim Titles | Shortens the album and track names on the now playing screen and in the Playback Report by dropping a trailing note about the pressing -- "(feat. Clairo)", "[Live]", "- 2021 Remaster". Useful where long names scroll or get cut off. The report counts the trimmed names together. Files and the database are untouched, so browsing and search still see full names. The notes are patterns in /.rockbox/trim.config, one per line, with * matching anything. Add your own to /.rockbox/library/user/trim.txt, which an install leaves alone; switch this off and on to re-read them. | No |  |

Also reached as **Appearance** under `Settings > Playback > Now Playing Screen`.

**Trim Titles** never removes a note at the start of a name.

### Appearance — Carousel

| Setting | What it does | Default | |
|---|---|---|---|
| Show Album Title | Whether the album name is drawn over the covers, and where. | Show Album and Artist at the Bottom |  |
| Show Year in Album Title | Shows the release year in the caption, before or after the album's name. | No |  |
| Background | Which colour fills the screen behind the covers: one of the theme's, which follows Dynamic Colours, or Custom, a colour of your own that stays put. Choosing Custom opens a colour picker; Custom Colour below it changes the colour later. The captions turn black or white to read on it. | Background Colour |  |
| Custom Colour | The colour behind the carousel's covers while Background is Custom. Dynamic Colours leave it alone, and the captions turn black or white to read on it. | 000000 |  |
| Status Bar | Draws the status bar over the carousel. Off gives the covers the whole screen. | No |  |
| Reflection | Mirrors the foot of each cover beneath it, fading into the background, and moves the covers up to make room. Tall is deeper; each step costs the carousel a little speed while scrolling. | Tall |  |
| View Mode | 3D angles the covers away on both sides. Flat lays them face-on and the same size, in two piles either side of the current one. | 3D |  |
| 3D Centre Margin | The gap between the front cover and its neighbours in the 3D view. | 0 | **Adv** |
| 3D Slide Tuck | How far the side covers stack back behind the front one in the 3D view. | 32 | **Adv** |
| 3D Parallel Slides | Draws the side covers face-on rather than angled, which reads as a row of covers rather than a tunnel. | Yes | **Adv** |
| Flat Pile Fade | How far the two piles in the Flat view are blended towards the background, so the cover in the middle stands out. Zero leaves them solid. | 0% | **Adv** |
| Flat Pile Offset | How far below the middle cover the Flat view's piles sit. A cover eases down onto its pile as it leaves and back up as it arrives. | 0 px | **Adv** |
| Artwork Filter ▸ Filter 1 | First of three image adjustments applied to the covers in the carousel. Art rows in the browser are not affected. | Off | **Adv** |
| Artwork Filter ▸ Filter 2 | Second image adjustment in the chain, applied after the first. | Off | **Adv** |
| Artwork Filter ▸ Filter 3 | Third and last image adjustment in the chain. | Off | **Adv** |

Also reached as **Appearance** under `Settings > Library > Carousel`.

### Appearance — Dialogs

| Setting | What it does | Default | |
|---|---|---|---|
| Box Border Width | The thickness of the line around a dialog, in pixels. Zero draws none. | 1 px | **Adv** |
| Box Corner Radius | How rounded a dialog's corners are, in pixels. Zero is square. | 8 px | **Adv** |
| Box Margin | The space between a dialog's edge and what is inside it. | 10 px | **Adv** |
| Box Shadow | A soft shadow under the box, which lifts it off whatever is behind it. The number is how far the shadow spreads; zero turns it off. A screen of four greys draws it solid instead. Applies whatever Dialog Colour Mode is set to, so a theme can style the shadow without taking over all nine colours. | 8 px | **Adv** |
| Box Shadow Colour | The colour of the shadow under confirmation and message boxes. Black by default. | 000000 |  |
| Button Border Width | The thickness of a dialog button's border, in pixels. | 2 px | **Adv** |
| Button Corner Radius | How rounded the corners of a dialog button are. Zero is square. | 5 px | **Adv** |
| Dialog Colour Mode | How the confirmation and message boxes are coloured. Auto, the default, takes the colours of the built-in screens such as the EQ and System Info: the album's while Dynamic Colours is running, light or dark as the album is, else the theme's own. The selected button is filled with the accent, and the box sits a little off the screen. Off is the theme's two colours drawn flat, with plain outlines. On ignores both and uses the nine colours below, which appear only in that mode. | Auto |  |
| Box Text | The text colour inside a dialog. Only used when Dialog Colour Mode is On. | e7f3ef |  |
| Box Background | The fill colour inside a dialog. Only used when Dialog Colour Mode is On. | 000c21 |  |
| Box Border | The colour of a dialog's own border. Only used when Dialog Colour Mode is On. | e7f3ef |  |
| Button Text | The text colour of an unselected dialog button. | e7f3ef |  |
| Button Background | The fill colour of an unselected dialog button. | 000c21 |  |
| Button Border | The border colour of an unselected dialog button. | e7f3ef |  |
| Selected Button Text | The text colour of the selected dialog button. | 000c21 |  |
| Selected Button Background | The fill colour of the selected dialog button, which is what marks it as chosen. | e7f3ef |  |
| Selected Button Border | The border colour of the selected dialog button. | e7f3ef |  |

The nine palette rows — everything from Box Text down — are listed only
while Dialog Colour Mode is On, whatever Settings Mode says, and Box
Shadow Colour only while there is a shadow to colour.

### Appearance — Scrolling

| Setting | What it does | Default | |
|---|---|---|---|
| Enabled | Whether text too long for its line scrolls. Off, it is cut short with "..." instead, in lists, menus, the theme's own scrolling lines and the carousel's captions, and the other scroll settings then have nothing to move. | Yes |  |
| Scroll Speed | How quickly text too long for its line moves. | 9 |  |
| Vertical Scroll Speed | How quickly a box of text too long for it moves up, such as a podcast episode's notes, apart from Scroll Speed's sideways lines. | 10 | **Adv** |
| Scroll Start Delay | How long text waits before it starts moving, so a row can be read before it slides. | 1 s |  |
| Scroll Step Size | How many pixels each step of scrolling text moves. One is smooth and costs more work; larger steps are jerkier and cheaper. | 6 px | **Adv** |
| Bidirectional Scroll Limit | Text narrower than this share of the line bounces back and forth instead of scrolling off one side and round again. Bigger numbers mean more lines bounce. At 0 everything scrolls in one direction. | 50% | **Adv** |
| Screen Scrolls Out of View | Lets a line of scrolling text carry on past the edge of its viewport instead of stopping at it. Looks better on a theme whose list has room to spare, and clips awkwardly on one that does not. | No | **Adv** |
| Disable Main Menu Scrolling | Stops long entries scrolling on the main menu, leaving them truncated. Useful if text moving under the cursor distracts you. | No | **Adv** |
| Screen Scroll Step Size | How many pixels each step moves when a whole screen slides, rather than when text scrolls within one line. Smaller is smoother and costs more work. | 16 px | **Adv** |
| Paged Scrolling | Lists move a screenful at a time instead of a row at a time. | No |  |
| List Wraparound | Passing the last item returns to the first, rather than stopping. | Yes |  |
| List Order | Whether lists are traversed from the top down or the bottom up. | Ascending | **Adv** |

### Appearance / Library — Viewers

| Setting | What it does | Default | |
|---|---|---|---|
| Text Viewer ▸ Font | A font used only by the text viewer, so reading can use a different typeface from the menus. It starts as 22-noto-serif; the interface's own font is in the list too. | 22-noto-serif |  |
| Text Viewer ▸ Line Spacing | Extra pixels between lines. A little space makes a wall of text much easier to follow. | 0 | **Adv** |
| Text Viewer ▸ Alignment | Justified spreads each full line across the page, as a printed book does; a paragraph's last line stays left. Left leaves a ragged right edge. | Left |  |
| Text Viewer ▸ Paragraph Indent | Indents the first line of each paragraph, as a printed book does, so that paragraphs are easy to tell apart. Headings are never indented. | On |  |
| Text Viewer ▸ Margin | Insets the text from the edges of the screen, which is easier to read at the cost of a few characters per line. | Yes |  |
| Text Viewer ▸ Footer | What the line at the foot of the page shows. Page counts the pages of the chapter; Chapter Progress shows the chapter, roughly how many pages are left in it, and how long they take at your own reading speed; Book Progress shows how far through the book you are. | No |  |
| Text Viewer ▸ Pictures | Shows a book's pictures, its cover among them, each on a page of its own, fitted inside the margins with no footer. Off, or while Read Aloud is on, they are passed over, as is a picture that will not open. EPUB, FB2 and MOBI books only. | Yes |  |
| Text Viewer ▸ Colour Mode | Whether the text viewer follows the theme, inverts it, uses plain black on white or white on black, or a reading scheme: Cream, Peach, Yellow and Sepia are softer on the eyes than white, and Night is dim amber on black for a dark room. Custom uses a Text Colour and a Page Colour of your own. | White on Black |  |
| Text Viewer ▸ Reading Brightness | The backlight's brightness while the text viewer is open, put back to the player's own Brightness when you leave it. Same as Player changes nothing. | Same as Player |  |
| Text Viewer ▸ Reading Backlight | How long the backlight stays on after the last button press while the text viewer is open, put back to the player's own Backlight when you leave it. Always keeps it lit, which costs battery if the player is set down mid-page. | Same as Player |  |
| Text Viewer ▸ Reading Orientation | Holds the page sideways, taller than wide, for reading in one hand. Right Hand turns pages with PLAY and MENU, Left Hand with MENU and PLAY. Double-click PLAY on an upright page to turn it, right hand. Sideways, the button at the top leaves, as MENU does upright; hold the one at the bottom to stand the page up again, or double-click it to swap hands. | Upright |  |
| Text Viewer ▸ Wheel Scrubs | Turning the wheel moves through the book a percent at a time, showing the chapter and percentage it would go to; Select goes there, and any other button stays put. | No |  |
| Text Viewer ▸ Read Aloud | Reads the text aloud in the synthesised voice, whether or not Speak Aloud is on. Each Page reads the page you turn to, finishing the sentence it ends in; Continuously turns the page itself and carries on, until the last page or until you leave. Select (or PLAY, upright) pauses it and goes on from the same sentence; with the Hold switch on the screen goes dark and it reads on. With Speak Aloud off, switching it on restarts the playing song once, to make room for the voice, which then stays loaded while Read Aloud is on. | Off |  |
| Lyrics Viewer ▸ Colour Mode | Whether the lyrics screen follows the theme, inverts it, or uses plain black on white or white on black. | Theme |  |
| Lyrics Viewer ▸ Alignment | Whether lyric lines are aligned left, centred or right. | Centre |  |
| Lyrics Viewer ▸ Line Spacing | Extra pixels between lyric lines. | 2 | **Adv** |
| Lyrics Viewer ▸ Previous Line | How far lines that have already been sung fade back. Lower makes the current line stand out more. | 30% | **Adv** |
| Lyrics Viewer ▸ Next Line | How far lines still to come fade back. | 55% | **Adv** |
| Lyrics Viewer ▸ Animation | How the display moves from one line to the next: instantly, or scrolling at one of three speeds. | Normal |  |
| Lyrics Viewer ▸ Highlight Sung Words | Highlights individual words as they are sung, where the file carries word timings. Files with only line timings are unaffected. | Yes |  |
| Lyrics Viewer ▸ Keep Backlight On | Holds the backlight on while lyrics are showing, so they can be followed without pressing a button. A track without lyrics goes dark as usual. Costs battery. | Yes |  |
| Lyrics Viewer ▸ Font | A font used only by the lyrics screen. Unset uses the interface font. | — |  |
| Playback Report ▸ Artwork | Whether the report's cards show album and artist sleeves. A card without one draws a pattern instead. Off also gives the pictures' memory to the statistics, so on a very large library fewer rows are dropped. Changing it inside the report reads the log again, the same pause a change of year costs. | Yes |  |
| Playback Report ▸ Top Rows | How many rows the Top Artists, Top Songs and Top Albums sections show. Ten is enough to see a shape without walking a long way; five is a podium and twenty-five is a survey. | 10 |  |
| Playback Report ▸ Achievement Order | How the Achievements section is arranged. As Listed keeps the order the achievements were written in, which groups related ones together. Earned First puts what you have won at the front, Newest First orders those by when, and Closest First leads with whatever you are nearest to winning. | As Listed |  |
| Playback Report ▸ Ranked By | What the Top Artists, Top Songs and Top Albums sections are ordered on. Plays counts how often you started something. Minutes counts how long you listened to it. The two disagree more than you would expect. Plays favours short tracks and a song you keep restarting; minutes favours albums you sit through and anything long. Skips and night plays are counted either way, because neither has a listening time to rank by. | Plays |  |

### Appearance — Peak Meter

| Setting | What it does | Default | |
|---|---|---|---|
| Peak Release | How quickly the level meter falls back after a peak. Slower is easier to read, faster is more honest about the signal. | 8 | **Adv** |
| Peak Hold Time | How long the meter holds at a peak before starting to fall. | 500 ms | **Adv** |
| Clip Hold Time | How long a clipping indication stays on screen once triggered. | 1 min | **Adv** |
| Scale | Whether the meter's scale is in decibels, which matches how loudness is perceived, or a straight percentage. | Logarithmic (dB) | **Adv** |
| Minimum of Range | The quiet end of the meter's range. | -60 dB | **Adv** |
| Maximum of Range | The loud end of the meter's range. | 0 dB | **Adv** |

### Appearance — Menus

| Setting | What it does | Default | |
|---|---|---|---|
| Remember List Positions | Opens the settings menus and the Music lists on the row you last left them on, rather than at the top. The places are kept until the player is turned off. | Off |  |
| Menu Returns to Top | Opens the main menu on its first row whenever you press Menu to reach it, rather than on the row you went in from. Left still goes back to that row. | Off |  |

#### Edit Menus

One editor for each menu whose rows you can turn off or put in your own order.
Each lists every row with **On** or **Off**: Select turns one on or off, and
holding Select offers **Move** (turn the wheel, then Select to drop it there)
and **Reset to Default**. Holding Select on a row in the menu itself offers
**Move** and **Hide** too. A row added in an update appears in its usual place.

| Action | What it does |
|---|---|
| Main Menu | The main menu's rows, and which Music views sit on it. |
| Music | The views inside Music. Your own `tagnavi_user.config` rows keep their choices when you edit the file. |
| Audiobooks | The rows of Audiobooks. Search and By Title always stay. |
| Podcasts | The rows of Podcasts. Search and By Show always stay. |
| Playlists | The rows above your playlists: Radio, Moods, On Repeat and the rest. Search always stays. |
| Moods Menu | The moods in Playlists > Moods, so the ones you play most can come first. |
| Journeys | The journeys in Playlists > Journeys. |
| Books | The rows at the top of Books. Search and By Title always stay. |
| Videos | The rows at the top of Videos. Search, Movies and TV Shows always stay. |
| System | The rows of System. About always stays. |
| Context Menus | Which rows each kind of context menu shows, one screen per kind: Now Playing, Track, Album, Artist, Folder, Audiobook, Podcast, Book and Radio. These hide rows but do not reorder them. |

### Battery & Power

| Setting | What it does | Default | |
|---|---|---|---|
| Brightness | Panel brightness. Second only to the backlight timeout as a drain on the battery. | 32 (iPod Classic), 16 (iPod Video), 20 (iPod 4G) |  |
| Backlight ▸ On Battery | How long the backlight stays on after the last button press. The single biggest lever on battery life. | 15 s |  |
| Backlight ▸ When Plugged In | How long the backlight stays on after the last button press while the player is charging. It can be set longer than On Battery without costing battery life. | 15 s |  |
| Backlight ▸ When Locked | What the backlight does while the hold switch is on: behave normally, stay off, or stay on. | Off | **Adv** |
| Backlight ▸ On Track Change | Wakes the backlight briefly at each track change, so you can see what started without touching anything. Costs battery on a long album. | No | **Adv** |
| Backlight ▸ Fade In | How long the backlight takes to come up rather than snapping on. | 300 ms | **Adv** |
| Backlight ▸ Fade Out | How long it takes to go down. A slow fade is gentler in the dark. | 2 s | **Adv** |
| Backlight ▸ Screen Off After | Powers the panel down entirely a while after the backlight goes out. Saves more than the backlight alone, and costs a moment to wake. | 5 s | **Adv** |
| Backlight ▸ First Button Press | Only Lights Screen: the press that wakes the screen does nothing else, so you cannot change a setting you could not see. Costs one extra press each time. Also Acts lets that press do its job as well. A remote's or dock's buttons always act. | Only Lights Screen | **Adv** |
| Backlight ▸ Exemptions ▸ Enabled | Lets the presses chosen in Exemptions -- play, seek, skip or volume on the Now Playing screen and main menu -- work without lighting the screen. Saves battery when you control playback blind. | No | **Adv** |
| Sleep After | How long the player sits idle, not playing, before it goes to sleep: the screen goes dark and everything stays in memory, so any button wakes it where it was, with no start-up. Zero never sleeps. Holding Play for about 3 seconds also puts it to sleep, and holding it about 3 seconds more switches it off; the iPod Video and 4G do not switch off while charging. On the 4G the screen is blank while it sleeps. | 5 min |  |
| Storage ▸ Disk Spindown | How long the drive sits idle before it is allowed to stop. The single largest battery saving on a player with a spinning disk, and it does nothing at all on one with an SSD fitted. | 5 s | **Adv** |
| Storage ▸ Mode | Tells power management what kind of drive is fitted, which decides whether it is worth spinning down and how aggressively. Auto detects it. Set it by hand only if a replacement drive is being detected wrongly. | Auto | **Adv** |
| Battery Capacity | The capacity of the cell actually fitted, in mAh. Only affects the runtime estimate, not charging. Worth correcting after a battery replacement, since a new cell is often a different size from the original. | 550 mAh (iPod Classic), 400 or 600 mAh by model (iPod Video), 630 mAh (iPod 4G) | **Adv** |
| Turn Off After Sleep | How long the player may sleep on battery before it switches itself off. Turn Off After Using may switch it off sooner. On a charger it never switches off, and below 20 % it does after 10 minutes, whatever this says. | 24 hours | **Adv** |
| Turn Off After Using | Switches the player off once a sleep has used this much of the battery, as the battery reads from the sleep's first half hour on, if Turn Off After Sleep has not already. Off leaves it to Turn Off After Sleep alone. | 5 % | **Adv** |
| Deep Sleep | Lets a sleep go deeper, the processor's clocks stopped, so that days asleep cost little battery; any button still wakes it where it was. Off keeps a lighter sleep that drains the battery much faster. Switch it off if the player will not wake from sleep, as with some kits wired to the battery. | On | **Adv** |

### System

**Change Connection**, which changes what the player is over USB without
unplugging or turns a USB DAC on or off, is under About in the main menu's
System, and on Now Playing's context menu.

| Setting | What it does | Default | |
|---|---|---|---|
| Quick Screen | Whether a long press opens the quick screen or the shortcuts menu. | On |  |
| Menu Button | What a press of Menu does in lists, menus and dialogs: go to the main menu, or go back one level, as Left does and as a stock iPod's Menu does. Holding Menu still opens the quick screen, and Now Playing's Menu has its own setting. | Main Menu |  |
| Volume Adjustment Mode | Direct moves the volume in fixed decibel steps. Perceptual divides the range, up to Maximum Volume Limit, into steps that sound evenly spaced, which suits the bottom of the scale where a decibel is a large change. | Perceptual | **Adv** |
| Number of Volume Steps | How many steps Perceptual mode divides the range into, up to Maximum Volume Limit. More steps mean finer control and more presses to cross the range. Used only in Perceptual mode. | 50 | **Adv** |
| Show Debug Menu | Reveals the debug screens under System. They read hardware and internal state; nothing there is needed in normal use. | No | **Adv** |

### System — Connections

| Setting | What it does | Default | |
|---|---|---|---|
| When Connected | What any USB connection becomes. Automatic works out whether a car is at the other end: a car gets In a Car's choice, anything else With a Computer's. Ask connects nothing until it is answered: a card lists every way to connect, the cursor on the last one chosen, and left alone takes it after ten seconds; Menu closes it to charge. It comes up for a wall charger too, and a DAC is its DAC row. A dock that plays over USB needs Play from Car or Dock, or Disk Mode; one on the dock connector's serial pins is not asked, and charges. Charge Only charges from anything and shows it nothing. A change takes effect at once. | Automatic |  |
| With a Computer | What a computer, or any other host that is not a car, gets while When Connected is Automatic. Disk Mode presents the disk, and the sound card with it while Sound Card with Disk Mode is on. Sound Card is the sound card alone, and the player stays in use. Charge Only charges and leaves playback alone. Network presents a network adapter in place of the disk, and the player stays in use. USB Drive presents the disk alone, as a plain USB stick rather than an iPod, for a car stereo that will not take the player. Automatic tries the network, then Disk Mode, then USB Drive, each for Try Each Mode For, and stays with the first the computer uses; if it uses none, the player only charges. A change takes effect at once. | Disk Mode |  |
| In a Car | What a car gets while When Connected is Automatic. Play from Car lets the car browse and play from the player, with covers. USB Drive shows it the disk alone, for the car's own player to read the files. Charge Only gives it nothing but power. Automatic tries Play from Car, then USB Drive, each for Try Each Mode For, and only charges if the car uses neither. A car is known by its request for an iPhone or for Android Auto; one that sends neither, such as a stereo that only reads USB sticks, gets With a Computer's choice. | Play from Car |  |
| Try Each Mode For | How long Automatic, in With a Computer or In a Car, gives each way of connecting before it tries the next. The time runs from when the computer or car accepts the connection. A slow car may need longer. | 2 s | **Adv** |
| Charge from USB | Whether the player charges from a USB connection. Force charges even from a port that does not advertise enough current, which not every port tolerates. On an iPod Classic, Force also tops up a nearly full battery from a plain charger, which it otherwise leaves alone. | Yes (iPod Classic), Force (iPod Video) |  |

With a Computer and In a Car are listed only while When Connected is
Automatic, and Try Each Mode For only while one of them is Automatic.

### System — Connections — Computer

| Setting | What it does | Default | |
|---|---|---|---|
| Sound Card with Disk Mode | Disk Mode brings a sound card with the disk, so a computer that has the disk can play through the player too, out of the headphone socket; the wheel sets the volume. Every Disk Mode follows it: With a Computer's, Automatic's, the one chosen when When Connected asks, and the web page's switch from the network. Sound Card, in With a Computer, is the sound card without the disk. | No |  |
| Act as Keyboard | Presents the player as a keyboard or remote control to the computer, so its buttons can drive playback there. On the iPod Video, 4G, photo and mini, Sound Card with Disk Mode leaves it out of Disk Mode: there is room for only one of the two beside the disk. | No | **Adv** |
| Keyboard Keys | What the buttons send while acting as a USB device: media keys, a mouse, or presentation controls. | Multimedia | **Adv** |

### System — Connections — Car

| Setting | What it does | Default | |
|---|---|---|---|
| Library in Car | Lets a receiver, car or dock browse artists, albums, genres, composers and audiobooks, up to this many songs in a list; a dock or receiver can also play Playlist Engine moods. Its memory is taken when browsing starts, or with a car's first cover, briefly rebuffering playback, and given back on unplugging. Needs the database in RAM. Off offers only the Queue and saved playlists, and a car no library at all; a car connected while it was Off sees one only once plugged in again. | 10000 | **Adv** |
| Cover Art in Car | The cover a car shows with each track, sent over Apple's accessory protocol. Prefer Cache sends the art cache's 300-pixel cover, which appears at once, and the album's image while the cache has not reached it. The other choices send the image itself: sharper on a large screen, but a large one takes seconds to arrive; only a JPEG is sent as it is, and none over 512 KB. As Album Art follows the Now Playing Art Source setting. Off sends none, and a car that looks covers up itself shows its own. An older car or a dock gets the art cache's cover whichever is chosen, and none with Off. | Prefer Cache |  |
| Follow Ignition | Pauses when external power is cut and resumes when it returns, so the player follows the car's ignition. | No | **Adv** |
| Delay Before Resume | How long to wait after power returns before resuming, so a stall or a restart does not start the music. | 5 s | **Adv** |
| Identify As | The model a car or dock is told the player is. Try another if an accessory takes control but plays nothing: some judge what a player can do by its model. Changed with something connected over USB, the player drops off USB for a moment and comes back with the change, unless a computer has the disk: then it waits for the next connection. A computer with Apple's drivers may not show the disk with iPhone 4 or iPhone 5 or later. iPhone 5 or later is for head units that accept only Lightning iPhones, such as Uconnect 5. Any model but This Player also gives Apple's maker and product names, so a computer shows an iPod or iPhone rather than PodBox; some head units look for them to find the player's sound card. The HiFi Walker H2 has no This Player: it is an iPod Classic unless you choose another. Shown only while Accessory Protocol is on. | This Player | **Adv** |
| Support iPhone Accessories | Answers cars and other accessories that expect an iPhone, over USB. Auto knows a car by a request of Apple's that a car sends and a computer does not, and waits a second before handing a computer the disk, so a car never takes it. On answers any accessory that asks and never offers the disk: a computer gets none, and may retry the connection for a moment first. Off answers none, as an iPod does. Changed with something connected over USB, the player drops off USB for a moment and comes back with the change, unless a computer has the disk: then it waits for the next connection. Shown only while Accessory Protocol is on. With Sound Card with Disk Mode on, a car makes the player drop off USB for a moment and come back without the sound card. | Auto | **Adv** |

A car is not offered Playlist Engine moods through **Library in Car**.

Library in Car, Cover Art in Car, Identify As and Support iPhone
Accessories are listed only while Accessory Protocol, under Dock, is On.

### System — Connections — Dock

| Setting | What it does | Default | |
|---|---|---|---|
| Accessory Protocol | Answers docks, car kits and remotes that speak Apple's accessory protocol, over the dock connector or USB. Off, they get no reply: a dock charges but will not play or take its remote. Changed with something connected over USB, the player drops off USB for a moment and comes back with the change, unless a computer has the disk: then it waits for the next connection. | Yes | **Adv** |
| Line Out | Enables the dock's line output, which bypasses the volume control and feeds an amplifier at a fixed level. | Yes | **Adv** |
| Accessory Power | Powers the accessory pin on the dock connector. Needed by some adapters, and a constant drain if nothing is attached. | Yes | **Adv** |
| Serial Bitrate | The speed of the dock connector's serial line. Auto suits every accessory that follows the standard. | Auto | **Adv** |

Serial Bitrate is listed only while Accessory Protocol is On.

### System — Connections — Dock — TV Out

**Turn On** shows the screen on a TV through a dock's video output, and
**Turn Off** stops it. On an iPod Video the player's own screen goes black
while it is on; an iPod Classic keeps both. Turning it on takes some memory,
which briefly rebuffers playback. It is always off after a restart. On an
iPod Classic with no dock attached, Turn On waits for one until turned off.
On an iPod Video, using TV Out keeps the screen powered until the next
restart, which costs battery life: restart the player afterwards.

| Setting | What it does | Default | |
|---|---|---|---|
| Size | How large the screen is on the TV. 1x shows it pixel for pixel, sharp but small in the middle. 2x fills most of the TV; on an iPod Video it is slower to follow the screen, and on an iPod Classic it is softer. | 1x |  |
| Standard | The video standard the TV expects. Most TVs take either; use the one that looks steadier. iPod Video only: an iPod Classic always sends NTSC. | NTSC | **Adv** |

### System — Connections — USB DAC Output

| Setting | What it does | Default | |
|---|---|---|---|
| Start Automatically | On, a USB DAC plugged into the dock connector takes over playback, and unplugging it hands playback back to the headphone socket, paused as Pause on Unplug says. It is looked for only when no computer answers within two seconds, and not while a dock is talking to the player. The check needs a charger's power, such as a USB-C splitter with a charger in it. A DAC that goes unnoticed, such as one on its own supply with nothing else on the cable, starts with Turn On, below this, once no computer or dock is connected. Off leaves every cable to the computer and charging. | Yes |  |
| Send DSD to DAC | On, a DSD track playing to a USB DAC goes to it as DSD, instead of being converted to PCM on the player: natively where the DAC has a DSD setting, otherwise by DSD over PCM (DoP). A DAC that plays static does not take DSD that way: choose another way in System > Debug > DSD Output (Show Debug Menu on), which the player then keeps for that DAC. Where the DAC has no volume control the player can set, the player's volume does not apply: use the DAC's own knob. While DSD plays, keyclicks and spoken menus are silent and the sound settings do not apply. It needs the DAC connected without a hub, and a change restarts a DAC that is playing. | No | **Adv** |
| Headset Volume Keys | On, a headset's volume presses or swipes change the player's volume, through a USB DAC's Bluetooth dongle or a USB headset's own buttons. A Bluetooth headset also changes its own volume, so both change at once. Off, a Bluetooth headset sets only its own volume, and a wired USB headset's volume buttons do nothing. Play, pause and skip work either way. | Off |  |

### System — Bluetooth

On the HiFi Walker H2.

| Setting | What it does | Default | |
|---|---|---|---|
| Bluetooth | Turns the Bluetooth radio on and connects the headphones or speaker last used. Playback moves to them once they connect, and back to the headphone socket, paused, when they go. The radio costs battery while it is on. It needs the radio's patch from the player's own firmware, copied to the .rockbox/bluetooth folder; without it Bluetooth stays off. For now it works on the newest hardware revision only. | Off |  |
| Enable on Startup | Turns Bluetooth on at every startup and connects the headphones or speaker last used. It happens in the background, so startup does not wait for it. | Off |  |
| Auto Off When Idle | Turns Bluetooth off after this long with nothing connected, to save the battery. Off keeps it on until it is turned off by hand. | 10 min |  |
| Preferred Codec | The codec tried first when headphones connect. If they do not take it, the others are tried from the best down to SBC, which every pair takes; Auto starts from the best. LDAC and aptX cost more processing, and so more battery, than SBC. | Auto | **Adv** |
| LDAC Quality | LDAC's bit rate. Adaptive lowers it when the link struggles and raises it again when it recovers. A fixed rate sounds the same throughout, but can drop out at a distance or through a pocket. | Adaptive | **Adv** |

**Devices** turns Bluetooth on and searches for headphones and speakers nearby, listed below the ones already paired. Select one to connect to it, pairing first if it is new; hold Select on the one connected to disconnect it. **Forget Devices** lists the paired headphones and speakers. Select one to remove its pairing, so it has to pair again before it can connect.



### System — Keyclick

| Setting | What it does | Default | |
|---|---|---|---|
| Headphone Keyclick | A click through the headphones on each button press. Feedback in a pocket, irritating on a quiet passage. | Off | **Adv** |
| Speaker Keyclick | A click from the player's own speaker on each button press, rather than through the headphones. Audible without anything plugged in. | Yes | **Adv** |
| Keyclick Repeats | Whether auto-repeat -- a held button -- clicks each time or only once. | No | **Adv** |

### System — Limits

| Setting | What it does | Default | |
|---|---|---|---|
| Max Entries in File Browser | The largest number of entries loaded from one folder or one Music list. A longer folder is cut short; a longer Music list is shown a page at a time in the database's order, so The/A/An and numbers are not sorted. Takes effect after a restart. | 5000 | **Adv** |
| Max Playlist Size | The largest number of tracks a playlist may hold. Building very large lists is slow on this hardware, so raise it only if a playlist is being cut short. | 10000 (iPod Classic, iPod 4G), 2000 (iPod Video) | **Adv** |
| Glyphs to Cache | How many characters of the font are kept in memory at once. The default is plenty for European languages. Raise it if text in Chinese, Japanese or Korean redraws slowly, since those need far more than 250 characters on screen over time. | 250 | **Adv** |

### System — Time & Date Settings

| Setting | What it does | Default | |
|---|---|---|---|
| Time Format | Whether times are shown on a 12- or 24-hour clock. | 12 Hour Clock |  |

### System — Startup/Shutdown

| Setting | What it does | Default | |
|---|---|---|---|
| Show Shutdown Message | Shows a message while shutting down, rather than the screen simply going dark. | Yes | **Adv** |
| Start Screen | Which screen opens at power-on. | Main Menu |  |

### System — Language & Text

| Setting | What it does | Default | |
|---|---|---|---|
| Language | The language of the interface. Loading one replaces the built-in English. | — |  |
| Default Codepage | The character set assumed for tags that do not say which they use. Wrong guesses show accented characters as nonsense; Unicode is right for anything tagged recently. | Unicode (UTF-8) | **Adv** |
| Capitalise Words | The keyboard types capitals only. With this on, each letter you type after the first of a word is saved in lower case, so HALLOWEEN becomes Halloween. Letters you leave alone keep their case; switch it off for names in capitals. | On |  |

### System — Language & Text — Voice

| Setting | What it does | Default | |
|---|---|---|---|
| Speak Aloud | Speaks the player aloud: menus, settings, dialogs and the names of your music. Off, nothing is spoken and no voice is loaded. | No |  |
| Voice | Which voice speaks. Built-in is the synthesised voice throughout and needs no voice file. Voice File for Menus speaks the menus in a voice file's recorded voice and the names in the synthesised one; Voice File Only uses the voice file alone and spells names out. Without a voice file that matches this firmware, the built-in voice speaks instead. The synthesised voice takes 1.5 MB of memory and a voice file about 5 MB, so changing this during playback can restart the current track. | Built-in |  |
| Speech Rate | How fast the synthesised voice speaks. Recorded voice files are not affected. | 100% |  |
| Voice Directories | Whether folder names are spoken, and whether by number or by name. Spell reads the name, or spells it out with Voice File Only. | Spell | **Adv** |
| Use Directory .talk Clips | Plays a recorded .talk clip for a folder where one exists, instead of speaking the name. | No | **Adv** |
| Voice Filenames | Whether filenames are spoken, and how. Spell reads the name, or spells it out with Voice File Only. | Spell | **Adv** |
| Use File .talk Clips | Plays a recorded .talk clip for an individual file where one exists, instead of speaking its name. | No | **Adv** |
| Say File Type | Speaks the file's type along with its name. | No | **Adv** |
| Say List Titles | Says a list's title before its first row when you go into it, so you hear where you are as well as what is selected. | No | **Adv** |
| Announce Track Change | Says the title and artist of each new track as it starts, with Speak Aloud on. Over the Music speaks on top of it; Pause the Music pauses for the announcement and carries on after it. | Off |  |
| Announce Battery Level | Says the battery level aloud as it falls past 50, 30, 15 and 5 percent. Needs Speak Aloud on. | No | **Adv** |
| Voice Prompt Volume | How loud speech is relative to the music underneath it. | 100% | **Adv** |

### System — Manage Settings

| Setting | What it does | Default | |
|---|---|---|---|
| Settings Mode | How much of the settings tree is shown. Standard hides the advanced rows; Everything shows all of them. | Standard |  |

### System — Debug Logs

| Setting | What it does | Default | |
|---|---|---|---|
| Database Log | Writes the database's loads, scans and rebuilds to tagcache.log in the .rockbox/logs folder, with each file a scan could not read and its path. For working out why the database will not load or a track is missing from it. Lines wait in memory until the disk is about to sleep, so a crash can lose the last few. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| Album Art Log | Writes thumbnail generation to art.log in the .rockbox/logs folder, with a line for each album or artist left without art and the reason. For working out why a particular album has no art. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| USB and Accessory Log | Writes every USB connection step to usb.log in the .rockbox/logs folder, without the USB Log debug screen open, and every message a dock or car exchanges, over USB or the dock connector's serial pins. For working out why a computer, dock or car will not connect. It writes to the disk whenever the log grows, and connection steps wait for the log to reach the disk, which can slow them. With a car, it also records every five seconds how much audio the car took. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| Network Log | Writes what the player's web page did to network.log in the .rockbox/logs folder: each request with its answer, size and time, why one was refused, the computer getting its address, and a summary when the link closes. For working out why the page will not load or an action on it fails. Lines wait in memory until the disk is about to sleep, or until the page reads a log. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| Bluetooth Log | Writes Bluetooth's steps, and the radio's own errors and warnings, to bluetooth.log in the .rockbox/logs folder, and each start's radio traffic to bt_hci.pcap in the .rockbox folder, for Wireshark. For working out why headphones will not pair, connect or play. Each line reaches the disk at once. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| Battery Log | Writes a line a minute to battery.csv in the .rockbox/logs folder: the battery voltage and level, and how much of the minute was spent playing, boosted, with the backlight or screen on, and with the disk running. For working out what a fast drain was spent on. The log waits until the disk is about to sleep, so it never spins the disk up itself. It costs a little CPU every tick, and switches itself off after the time set in Switch Off After. | No | **Adv** |
| Playback Error Log | Writes a line to playback_errors.log in the .rockbox/logs folder for every track playback skips or cannot finish, saying why: the file would not open, had no codec, or the codec failed. For working out why tracks skip. Also each cover Now Playing loads, written before it is decoded, so a cover that never appears, or a freeze while one loads, is the last line. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| Theme Log | Writes a line to theme.log in the .rockbox/logs folder for each skin file a theme loads: whether it loaded and how much memory it took, and any font or bitmap that would not load. For working out why a theme looks wrong or will not load. A skin that does not parse is logged without its line; CheckWPS gives that. Each line reaches the disk at once, so a theme change is a little slower. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| Background Task Log | Writes a line to tasks.log in the .rockbox/logs folder whenever a background task starts or finishes: database updates, album art and the documents and images index, with what each pass came to, and a line whenever the disk has trouble: a sector that would not read, or on the Classic a transfer it had to retry. For working out why the Building indicator will not go away, why a pass keeps starting, or where the disk is failing. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| Video Log | Writes to video.log in the .rockbox/logs folder for every video played: how long the first picture and the sound took, then a line a second with the slowest decode, drawing and disk read, how late the picture was, and how many pictures were shown and skipped. For working out why a video stutters. Switches itself off after the time set in Switch Off After. | No | **Adv** |
| Switch Off After | How long the debug logs stay on, counted by the clock from when a log was switched on, whether the player is on or off. When the time is up every log switches itself off, and a message says so. Switching a log on starts the count again. Never keeps them on until they are switched off by hand, for chasing a fault that comes and goes. | 24 hours | **Adv** |
| Turn All Off | Switches every debug log off at once. The files stay in the .rockbox/logs folder. | — |  |

Below the switches, the menu shows how long is left before the logs switch
off, and how much space their files take. A log file that reaches 256 KB is
renamed with `.1` before its extension, replacing the last one, and a new file
starts; send both when asked for a log. While any log is on, a message at
startup says so, and how long is left.

### Main Menu — System — Power & Sleep

| Setting | What it does | Default | |
|---|---|---|---|
| Sleep Timer ▸ Default Sleep Timer Duration | How long the sleep timer runs for, after which the music pauses and the player goes to sleep. Sets the length only; starting the timer is a separate entry on the same screen. | 30 min |  |
| Sleep Timer ▸ Start Sleep Timer on Boot | Starts the sleep timer automatically at power-on, for a player used mostly to fall asleep to. | No | **Adv** |
| Sleep Timer ▸ Restart Sleep Timer on Keypress | Any button press resets the countdown, so the timer only fires once you have actually stopped touching it. | No | **Adv** |
| Sleep | Puts the player to sleep now, as holding Play does: the screen goes dark and everything stays in memory, so any button wakes it where it was. | — |  |
| Shut Down | Switches the player off now, as holding Play for about 6 seconds does. Refused while charging, on a player that cannot switch off on the charger. | — |  |
| Reboot | Restarts the player now. Refused while charging, as Shut Down is. | — |  |

---

## Settings a theme resets

Loading a theme returns every setting that describes the look to its default
before reading the theme's own `.cfg`, so a theme looks the same whatever was
loaded before it.

That covers everything in Appearance, plus the artwork rows, the carousel's
geometry, the scrolling settings and the dialog chrome.

**What you set by hand is not lost.** Changes made through the settings screens
while a theme is loaded are kept in `/.rockbox/themes/<name>.usercfg`, read
straight after the theme, so they survive the reset. *Forget My Changes*, at
the foot of `Settings > Appearance`, throws them away and reloads the theme as
its author shipped it.

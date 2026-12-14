# A plain guide to the sound settings

PodBox can change how your music sounds in a lot of ways. This guide is for
anyone who has opened **Settings > Sound**, seen words like *crossfeed* and
*compressor*, and wondered what they would actually hear.

Every effect here is **off when you start**, except Dithering (in **Output
Quality**), which starts on Auto. With them all off, the player plays your
files exactly as they are.

The [Settings guide](settings-guide.md) lists every option and its default.
This guide is the gentler version: what each effect is for and when to reach
for it.

Each effect you turn on adds to the work the player's processor does while
the music plays: some barely at all, some a lot. **How hard each effect makes
the processor work**, near the end, compares them.

A few settings named here — **Output Quality**, **Side Only**, **Room
Reflections**, Replaygain's **Pre-amp**, and the EQ's **Fewer Filters** and
**Light Rounding** — are hidden until **Settings > Settings Mode** is set to
**Everything**.

This guide describes the iPods. On the HiFi Walker H2, its
[guide](h2-guide.md#how-it-differs-from-the-ipods) lists what differs.

---

## Start here: what do you want to fix?

| If… | Try |
|---|---|
| Headphones sound like the music is *inside your head* | **Crossfeed**, set to Virtual Speakers, then add **Room** |
| Earbuds have no bass | the **Bass Boost** EQ preset, or **Bass Enhancement** |
| Your headphones have a sound of their own you'd rather not hear | **Headphone Correction** |
| One ear, or the treble, sounds duller to you than it should | **Hearing Correction** |
| Music sounds thin when you listen quietly | **Loudness Compensation** |
| You can't hear the quiet parts on a train or bus | **Compressor**, Light or Medium |
| Some albums are much louder than others | **Replaygain** |
| Long listening sessions get tiring | **Reduce Harshness**, or the **Warm** or **Late Night** presets |
| You listen with one earbud | **Channels**, set to Mono |
| Audiobooks and podcasts are muffled | the **Spoken Word** EQ preset |
| You want the gaps between songs to blend | **Crossfade** |
| You just want it to sound like a record | **Vinyl** |
| You want the warmth of a valve amplifier | **Valve Amp** |

Change one thing at a time and listen to a song you know well. Effects that
sound impressive at first can become tiring after an hour, so judge them over
a few days.

---

## Tone

### Bass and Treble

The simplest controls: turn the low end or the high end up or down. If you
only want a nudge, start here before touching the equaliser.

### Loudness Compensation

Your ears hear less bass when music is quiet. This brings the bass back up as
you turn the volume down, so music sounds the same at low volume as it does
loud. Set **Reference Volume** to the volume you normally listen at loudly;
below that, the bass lift grows as you turn down.

It switches itself off when you play through a dock, car or USB DAC, since
their volume is set elsewhere.

### Equaliser (EQ)

The equaliser splits the sound into ten bands, from deep bass to the very
top, and lets you raise or lower each one. It's the most powerful tone control
and the easiest one to overdo.

**Use a preset first.** Open **EQ Presets** and scroll through: each one plays
straight away so you can hear it. Select keeps one; Menu puts back what you had.

- **Neutral, Warm, Vivid** — gentle changes that suit most music.
- **Bright** — for recordings that sound dull.
- **Bass Boost** — more bass, of the kind earbuds can actually play.
- **Sub Bass** — only the very deepest notes.
- **Late Night** — for quiet listening over a long time.
- **Spoken Word** — clearer voices for audiobooks and podcasts.

**Edit EQ** shows the curve. Left and right pick a band, the wheel raises or
lowers it, and holding Play lets you compare with the EQ off. If you make
something you like, save it as a preset. With a headphone correction on,
holding Play leaves the correction playing, so you hear just what your own
bands add.

Leave **Auto Headroom** on. It turns the music down by as much as your biggest
boost, so a bass-heavy curve won't clip. The music will sound a little quieter
— turn up the volume to compensate.

**Fewer Filters** and **Light Rounding** make a curve cheaper to play without
changing what you hear: the first plays it through as few bands as stay within
half a decibel of it, the second does less arithmetic on the bands above about
1 kHz. Turn them on if the EQ is part of a heavy setup. With **Hearing
Correction** on as well, Fewer Filters fits it into the EQ, a curve for each
ear, so it costs nothing of its own.

### Headphone Correction

Every pair of headphones colours the sound: a little too much bass, a bright
peak, a dip in the middle. A headphone correction undoes that, so they sound
closer to neutral. The corrections come from AutoEq, which has measured
thousands of models.

**Getting one.** Go to autoeq.app on a computer, choose your headphones, pick
**Rockbox** as the equaliser and download the file. Copy it to the player's
`.rockbox/eqs/headphones` folder. AutoEq's own `ParametricEQ.txt` files work
too.

**Choosing it.** Open **Equalizer > Headphone Correction**. Moving through the
list plays each one straight away; Select keeps one. A file the player can't
use says why after its name.

**It sits under your own EQ.** Presets and Edit EQ change only your bands, so
you can choose Warm or lift the bass and the correction stays. Edit EQ draws
the correction as a thin line under your curve.

**The music gets quieter.** Most corrections lift the bass a lot, and Auto
Headroom turns everything down to make room. The list shows how much each one
costs, and you'll want the volume a little higher. On a pair that's hard to
drive, the iPod Video and iPod 4G can run out of volume.

**One for each pair.** Save a **Sound Profile** with each pair's correction
chosen, and switching profiles switches headphones.

**After a change, the sound settles.** Your EQ and the correction together
are too much for the player to run as they are, so after you change either,
it works out one curve that sounds the same and costs no more than a full EQ.
While it works, you hear only the half you changed: your own bands after a
preset or Edit EQ, the correction alone after choosing one. Then the full
sound comes back. On the iPod Video and iPod 4G this takes up to about half a
minute the first time, and the menus can be slow meanwhile. A combination
you've had before comes back at once, after a restart too. **System >
Background Tasks** shows **EQ Fit** while it works.

**If Too Many Bands** (shown once a correction is chosen, with Settings Mode
set to Everything). Almost every combination can be made into one curve.
When one can't, **Correction Only** drops your own bands, and **Keep Both**
plays them as they are. On the iPod Video and iPod 4G, Keep Both with other
effects on can overload the player, and the menus crawl.

### Hearing Correction

Headphone Correction fixes the headphones; this fixes for you. Hardly anyone
hears both ears alike, and most of us lose the treble first. The player
measures that with a short test and then boosts, for each ear, the part it
hears less well.

**Taking the test.** Open **Sound Settings > Hearing > Take Hearing Test**,
somewhere quiet, wearing the headphones you listen with. Each ear hears seven
tones; turn each until it is only just there and press Select. It takes about
three minutes. Choose a headphone correction first if you have one: it is
folded into the tones, so the result describes your ears rather than the
headphones, and holds for any pair you wear.

**Reading the result.** The chart shows each ear, lower meaning a tone had
to be louder for you to hear it. It compares your ears and frequencies with
each other, not with anyone else's, so it is not a medical test. If the
1 kHz tone heard at the end of an ear disagreed with the first, the chart
says the results vary, and taking it again somewhere quieter is worth it.

**Strength.** **Hearing Correction** makes up part of what each ear lacks:
Light a quarter, Medium a third, Strong half, and never more than 8 dB. The
wheel changes it on the result screen, so you can listen as you choose. The
music is turned down by the largest boost and the volume raised to match,
so switching it on does not make everything quieter.

**Mono tracks too.** A mono recording, as many audiobooks are, is played as
two channels so that each ear gets its own correction. A mono track already
playing when you switch it on is corrected from the next track.

**Cheaper with Fewer Filters.** With the EQ's **Fewer Filters** on, the
correction is fitted into the EQ, a curve for each ear, and its own pass
stops; **Signal Path** shows it as played in the EQ. Surround, Bass
Enhancement, Reduce Harshness, Valve Amp and any Channels setting but Stereo
come between the two, so with any of them on it plays on its own.

### Bass Enhancement

Small earbuds can't physically play very deep notes. This adds higher
overtones of those notes, and your brain fills in the bass that isn't there.
It works surprisingly well on small earbuds. Pushed too far it sounds
distorted, so keep the strength modest.

### Reduce Harshness

Softens the sharp upper-middle frequencies that make long listening tiring —
bright guitars, sibilant vocals, harsh recordings. If you can clearly hear it
working, it's set too high.

---

## Stereo

### Channels

What goes to each ear. **Mono** mixes both sides together, which is the one to
use with a single earbud — otherwise you can miss instruments panned to the
other side. **Karaoke** removes most of whatever is in the centre, usually the
singer. **Custom** sets the width with Stereo Width, below. The others swap or
duplicate the channels.

### Stereo Width

Shown when Channels is Custom. Makes the stereo image narrower or wider.
Narrower sounds more like a single speaker; wider can sound spacious but
becomes tiring over time.

---

## Making headphones sound like speakers

On speakers, both ears hear both speakers, from in front of you. On
headphones, each ear hears only its own side, so music seems to sit inside
your head, and old recordings with instruments hard left or right can be
uncomfortable. These effects put the music back out in front of you. They are
found under **Effects > Spatial**.

### Crossfeed

Lets a little of each side leak into the other ear, slightly late and slightly
muffled, as a real head would hear it. The difference is clearest on 1960s
stereo recordings.

**Virtual Speakers** is the most realistic choice: it places the music on a
pair of speakers in front of you, based on measurements of how real ears hear
real speakers. **Speaker Angle** sets how far apart they are — 30 degrees is a
normal stereo setup, 45 is wider. The other crossfeed types are simpler;
**Custom** lets you set every part of it yourself.

### Room

Adds the echoes from the walls of a small room around those speakers, so the
music sounds further away and more natural. Use it **together with Crossfeed**.

- **Larger rooms** sound further away.
- **Room Level** is how much room you hear. The overall volume stays the same,
  so more room sounds more distant, not louder.
- **Room Tail** adds the room's fading echo for a more convincing space. It can
  slightly blur fast, busy music and uses more battery.

### Surround

A different way of widening the sound: it delays part of the signal by a few
milliseconds, which the ear hears as width. **Surround Amount** controls how
much is mixed in; lower values just suggest extra space. **Side Only** leaves
the centre — usually the voice — untouched.

Try one spatial effect at a time. Crossfeed with Room is the combination
designed to work together; Surround is an alternative to them.

---

## Loud and quiet

### Compressor

Narrows the gap between loud and quiet, so quiet passages stay audible over
background noise. Useful on public transport, in the car, or listening at low
volume — less useful at home, where you want the music's full range.

Pick **Light**, **Medium** or **Strong**. Light is barely noticeable; Strong
keeps everything close to one level, which flattens the music's drama.
**Custom** shows the six settings behind them, for people who already know
compressors.

### Replaygain

*(Settings > Playback > Replaygain)* Many ripping programs store how loud each
track is. Replaygain uses that to play everything at a similar volume, so you
aren't reaching for the volume between albums.

- **Album** keeps quiet songs quiet within an album, as the artist intended.
  Best for listening to whole albums.
- **Track** levels every song, which suits shuffle.
- **Track Gain If Shuffling** uses Track while shuffling and Album otherwise.

It only works on files that carry Replaygain information. If your library
ends up quieter than you'd like, raise **Pre-amp**.

---

## Character

### Vinyl

Makes your music sound like it is playing from a record: bass gathered into
the middle, a softer top end, a little warmth on loud passages, and surface
noise. Turn on **Record Sound** under **Effects > Vinyl**.

- **Surface Noise** — from a light hiss and the odd crackle, up to a
  well-played record. Off keeps the record sound without the noise.
- **Wow and Flutter** — the slight pitch wobble of a turntable, most obvious on
  piano and long held notes.

### Valve Amp

Adds the warmth of a valve amplifier: a gentle colour that grows on loud
passages, with the peaks rounded off. Set **Strength** under
**Effects > Valve Amp**: **Subtle** is a light touch, **Hot** is plainly
coloured, and the stronger settings play a little quieter so the loudest
peaks still fit.

- **Valve Sag** — lets loud hits dip briefly, so drums soften a little, as a
  real amplifier's power supply gives way under them. Light by default.
- **Valve Drive** — **Fixed** colours each track by its own loudness;
  **With Volume** adds colour as you turn up and takes it away as you turn
  down, as a real amplifier does. On a dock, car or USB DAC it acts as Fixed.

---

## Between songs

### Crossfade

*(Settings > Playback > Crossfade)* Fades one song out while the next fades
in. You can choose to do it only when a song ends by itself,
only when you skip, or always.

Leave it off for albums meant to run continuously — live albums, classical,
DJ mixes — or the join will be blurred.

---

## Keeping it all organised

### Sound Profiles

Saves your whole sound setup — EQ, crossfeed, room and the rest — under a
name. Make one for each pair of headphones and switch between them. If you set
**Select Action** to **Next Sound Profile**, you can switch while listening.

### Docks, cars and USB DACs

When you play through something else, your headphone settings may not suit it:

- **Dock and Car Sound** is **off** by default, so a car or stereo with its own
  EQ gets your music untouched. Choose **Own** to give it settings of its own.
- **USB DAC Sound** uses your headphone settings by default. You can give the
  DAC its own, or none.

### Seeing what's switched on

![ss_signal_path.png](images/ss_signal_path.png)

**Signal Path**, in the main menu's **System**, shows everything that is
happening to the sound on its way out — which effects are on, and where the
level is being turned down to make room. If the music sounds wrong and you're
not sure why, look here first.

---

## How hard each effect makes the processor work

An effect that is off costs nothing. These were measured on the iPod Video;
the iPod 4G's processor is much the same, and the iPod Classic's is faster, so
every effect is a smaller share of its work.

| Load | Effects |
|---|---|
| **None** | Volume, Bass, Treble and Balance: the audio chip does these itself |
| **Very little** | Loudness Compensation, Replaygain, Dithering, Channels, Stereo Width, Crossfeed's types other than Virtual Speakers, Hearing Correction, and each EQ band moved away from 0 dB |
| **Moderate** | Virtual Speakers, Room, Reduce Harshness, Surround, Compressor, Valve Amp |
| **Heavy** | an EQ curve that moves all ten bands, Headphone Correction (with or without your own EQ, once fitted together), Bass Enhancement, Room with Room Tail, Vinyl |

The loads add up, so Virtual Speakers with Room and a full EQ curve is heavier
than any one of them. Within an effect, **Room Reflections** set lower and
Vinyl without **Wow and Flutter** are lighter. Playing a hi-res file, above
48 kHz, is heavy whatever is switched on, because it is converted down first.

---

## Settings you can leave alone

**Output Quality** holds Dithering and, on the iPod Classic and iPod Video,
settings for the audio chip.
The defaults are right for almost everyone, and the differences, if any, are
very small. Change them only if you're curious and want to listen for
yourself. They are hidden until **Settings > Settings Mode** is set to
**Everything**.

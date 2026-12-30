# Build a Playlist

A playlist made from rules, such as "Jazz or Soul, from 1965 to 1979, rated
4 or more or never played". It is saved with your other playlists, plays
like any of them, and can be put on the radio.

Open it at **Playlists > Build a Playlist**. The row is there while the
library is loaded.

---

## Rules

The first row, **Match**, says how the rules combine: **All** means a song
must match every rule, **Any** means one is enough. Select flips it. The
title line counts the songs that match, as you change the rules.

**Add a Rule...** opens the rule's own screen. Every rule has the same rows:
**Field**, **Match**, its values, then **Done** and **Cancel**. Choose the
field first, from these:

| Field | You choose | Matches |
|---|---|---|
| Genre, Artist, Album Artist, Album, Composer, Work | values from your library, each On or Off | Is, or Is Not, any of the values On |
| Decade | the decades your library holds | Is, or Is Not |
| Year | one year, or two for a range | Is, Before, After, Between |
| Rating | stars | At Least, At Most, Is |
| Play Count | a number, or two for a range; 0 is **Never played** | Is, At Least, At Most, Between |
| Length | minutes | Shorter Than, Longer Than |
| Added | days | In the Last, Over (days ago) |

A list field goes straight on to its values, where Select turns each one On
or Off; the number after a value is how many songs have it. Turning two on,
such as Jazz and Soul, makes "Jazz or Soul" in one rule. Back on the rule,
the **Values** row shows what is on, and Select opens the list again.

Select on **Match**, or on a number, outlines its value: the wheel changes
it, and Select or Left puts it down. The title counts the songs as you turn.
A year starts as your library's first and last.

**Done** keeps the rule. **Cancel** puts it back as it was, and a new rule is
not added. Left does the same as Cancel, asking first if anything changed.
Opening a rule on the list shows the same screen.

Added is the date of the file on the player. A file changed on a computer
counts as added again.

## Groups

To mix "and" with "or", group rules. Hold `Select` on a rule and choose
**Group with Next**: that rule and the one after it become a group, set to
**Any**. On the list a group reads as its rules joined, such as "Rating 4
or more or never played". Select opens it, with its own **Match** row.

A group holds up to eight rules. It cannot hold another group.

Hold `Select` on a rule for the rest: **Change**, **Reverse** (Is becomes Is
Not, At Least becomes At Most), **Ungroup**, **Move Out of Group**, **Move
Up**, **Move Down** and **Delete**.

## Options

| Option | What it does | Default |
|---|---|---|
| Limit | All the songs that match, or 25, 50, 100 or 250 of them, or 1, 2, 5 or 10 hours | All |
| Choose By | Which songs fill the limit, and their order: Random, Most Played, Least Recently Played, Recently Added or Highest Rated | Random |
| Keep Up to Date | Work the playlist out again after the library changes | On |
| Leave Out Spoken Word | Leave out audiobooks and podcasts | On |

With the Playlist Engine on, a Random playlist of up to 100 songs is put in
an order where each song leads into the next.

## Saving

**Save...** reads the rules back as one sentence, so you can check them. Then:

- **Name** — offered from your first rule, such as "Jazz".
- **Save and Play**
- **Save**
- **Save and Add to Radio** — saves it, then adds it to the radio as a
  station. A station plays from the first 2,000 songs of a playlist.

Leaving with changes asks whether to save them.

To change a saved one, hold `Select` on it in **Playlists** and choose
**Edit Rules**.

## Keeping it up to date

With **Keep Up to Date** on, the playlist is worked out again a little after
each library update. A Random playlist keeps the songs it has that still
match, in their order, and adds new ones to fill its limit. The other orders
are worked out afresh.

Adding songs to it yourself, or saving it from the playlist viewer, asks
first: **Stop keeping it up to date?** Yes keeps your change and turns Keep
Up to Date off. No leaves the playlist as it was.

The rules are stored at the top of the playlist file, as lines starting with
`#`. Other players skip them, and a copy of the file keeps its rules.

# The web API

While a PodBox player is plugged in as **Network** -- chosen in **With a Computer**,
reached by its **Automatic**, or chosen when **When Connected** asks -- it is a small
network of its own, and serves its library, playback,
playlists and files over HTTP. Its own web page at http://podbox.local is
built on this API; anything else can be too.

This guide covers what every request shares. Each endpoint, with its fields
and answers, is in the [API reference](https://anthonyfletcher.github.io/podbox/api/),
made from [`web-api.yaml`](web-api.yaml), an OpenAPI 3.1 file. Open the
file in Postman or Insomnia to send requests to a plugged-in player, or
generate a client from it with an OpenAPI generator.

## Connecting

The player is `http://podbox.local`, or `http://192.168.77.1` where `.local`
names do not resolve. It gives the computer the address 192.168.77.2 and
nothing else: no route and no DNS server, so the computer's internet traffic
never goes through the player. Port 80, plain HTTP. The API is under
`/api/v1`.

The link is up only while the player is plugged in and on the network. In
Disk Mode, or unplugged, there is nothing to connect to, and requests fail
to connect.

## Two rules for every request

- **The Host header** must be `podbox.local` or `192.168.77.1`, with or
  without `:80`. Anything else is answered `403 forbidden`. A browser or
  HTTP library sends the right one when given one of those addresses.
- **Every request but GET and HEAD** carries the header `X-PodBox: 1`.
  Without it the answer is `403 forbidden`. It is not a secret.

## Building an app

Any program on the computer the player is plugged into can use the API: a
script, a desktop app, a command-line tool, in any language with an HTTP
library. Nothing needs setting up on the player.

A web page is different, since a browser lets a page call another site only
when that site allows it, and the player allows none. A page that uses the
API is served by the player itself: put its files in `/.rockbox/web-own/`
on the player's disk, and it is served from `http://podbox.local/` in place
of the player's own page, free to call the API. A page on any other site,
or opened from a file, cannot reach the player.

## Sending a body

Bodies are JSON, and the player reads them simply:

- Send compact JSON, as `JSON.stringify` writes it without indentation.
  Spaces are fine; a line break or tab beside a colon is not.
- Send each field name once. The player reads the first appearance of a
  name anywhere in the body, nested or not.
- Strings cannot contain `"` or `\`, since escapes are not decoded.
- Numbers are plain numbers, not strings, and booleans are `true` and
  `false`.
- A body is at most 1024 bytes, except a file written with `PUT /files/…`.
  That limits a `tracks` source to about 50 ids; make a longer list with
  several requests adding to a playlist.

A body over 1024 bytes to anything but `PUT /files/…` is answered with a
bare `413` and the connection closes.

## Answers

JSON, never cached (`Cache-Control: no-store`). A field with no value is
left out rather than sent as `null`, so treat every field the schema does not
mark required as optional.

- **Objects** have `type` and `href`, and an `id` where they can be named.
  A reference to another object is `{"id", "type", "name", "href"}`.
- **Ids** survive a library rebuild. An album's, artist's and genre's are 8
  lowercase hex digits, from their names; a track's 16, from its file's
  path, so it changes if the file moves. Ids are lowercase: `9F3E01AA` is
  not found.
- **Units** are in the names: `_ms` milliseconds, `_s` seconds, `_at` Unix
  seconds, `_db` decibels, `_kib` kibibytes.
- **Lists** are `{"total", "offset", "limit", "items"}`. Page with `offset`
  and `limit`; `limit` is 100 by default and at most 500 for most lists.
- **A single answer is at most 4 KB.** An album's `tracks` stops short past
  that, with no sign: compare its length with `track_count`, and read
  `tracks_href` for the whole list. Lists have no such limit.

A long list is sent while the player walks the library. If the library
changes in the middle, the list ends early: when its JSON does not parse, or
it holds fewer items than it should, ask again.

### Following a redirect

`/albums/{id}/art`, `/artists/{id}/art`, `/tracks/{id}/art` and
`/player/art` answer `302` to the picture in `/art`, and `/albums/{id}/notes`
and `/artists/{id}/bio` to the page in `/notes`. HTTP libraries follow these
themselves.

## Errors

An error is RFC 9457 `application/problem+json`:

```json
{"type":"not-found","title":"Not found","status":404,"detail":"No such album."}
```

Act on `status` and `type`; `detail` is a sentence for a person. The types:

| type | status | means |
|---|---|---|
| `bad-request` | 400, 405, 413, 501 | The request is not one this endpoint takes. 405 is a method the path does not use, 501 something not built yet |
| `not-found` | 404 | No such path, id or file |
| `forbidden` | 403 | The Host or `X-PodBox` rule was broken |
| `read-only-path` | 403 | A write under `/.rockbox` outside the folders that may change (see Files) |
| `conflict` | 409 | Cannot be done as things stand: a name taken, a place in the queue gone, no saved report |
| `party-mode` | 409 | Party Mode is on and something is playing, so the queue is locked |
| `busy` | 503 | Another change is still being made. Try again shortly |
| `library-loading` | 503 | The library is still loading after the player started |
| `disk-full` | 507 | A file could not be written |
| `server-error` | 500 | The player could not do it |
| `too-large` | 500 | The answer outgrew 4 KB |

A few errors come from below the API and have no body: `400` for a request
line that is not HTTP/1.x, `413` as above, `416` for a range outside a file,
`431` for headers over 2 KB, and `503` when all connections or event streams
are in use. The last carries `Retry-After: 1` when connections ran out.

## Jobs

A change that waits on the player's audio or its disk is a **job**: the
queue, shuffle and repeat, playlists, and marking a book. It is answered
`202 Accepted` at once, with a `Location` of `/api/v1/jobs/{id}` and the job
in the body:

```json
{"id":"7","type":"job","href":"/api/v1/jobs/7","kind":"queue","state":"running"}
```

When it ends, a `job` event carries it on the event stream, with `state`
`done` or `failed`. A failed job has `status`, an HTTP status saying why,
and `detail`. A job that made something, such as a new playlist, has
`result`, the new thing's href. Without an event stream, read
`/api/v1/jobs/{id}` instead; the last four jobs are kept.

One job runs at a time. Starting another meanwhile is answered
`503 busy`.

Settings, the sound, power and Disk Mode are not jobs, but are carried out
on the player a moment after their `202`, which has no body. Read the
setting back to see that it took.

## The event stream

`GET /api/v1/events` is a Server-Sent Events stream that stays open. In a
browser, `new EventSource('/api/v1/events')`.

| event | data | sent |
|---|---|---|
| `player` | the whole `/player` object | when the stream opens, and whenever what is playing, its state, the queue, shuffle, repeat or the volume changes, or a seek moves it |
| `job` | a finished job | when a job ends |
| `mode` | `{"mode":"disk"}` | as the player leaves for Disk Mode |

A `: ping` comment comes every 5 seconds when nothing else has. A stream
that falls behind is closed; open it again. Opening a stream sends a
`player` event to every stream open.

The position is not sent as it moves. Each `player` event carries
`position_ms` and `at_ms`, the player's clock when it was read: while
`state` is `playing`, the position now is `position_ms` plus the time since
the event arrived.

## Playing something

A **source** names what to play or add: an album, an artist, a genre, a
year, tracks, a playlist, the whole library, a mood or journey, a radio
station, a mix from a track, a wind-down, On Repeat, or a decade or genre
playlist. The `Source` schema lists each one's fields.

```http
PUT /api/v1/queue
X-PodBox: 1
Content-Type: application/json

{"source":{"type":"album","id":"9f3e01aa"},"start":{"track":"00a1b2c3d4e5f607"}}
```

replaces the queue with the album and plays it from that track. `POST
/api/v1/queue/items` adds a source after the playing track or at the end, and
`POST /api/v1/playlists` saves one as a playlist. A station, mix or
wind-down can only be played; the queue itself, as a source, can only be
saved.

`PATCH /api/v1/player` plays, pauses, seeks, sets the volume, shuffle or
repeat, or jumps to a place in the queue, any of them in one request.

## Art

`/api/v1/art/{key}` is a 16-bit RGB565 BMP, rows top down, at `?size=small`
(a list row's size, 44 px on a 320x240 player), `medium` (128 px, the
default) or `large` (300 px). A browser shows it as it is, in an `<img>` or
drawn to a canvas.

Art answers are cached for a year, but the player remakes its art when
covers change. `art_generation` in `/api/v1/library` changes when it does:
a client that caches should add it to each art URL, as `&g=7`, so that a new
generation is fetched again. The player ignores the extra field.

## Files

`/api/v1/files/{path}` is the player's disk. GET lists a folder, or sends a
file, with `Range` support for a part of it. The path keeps its slashes,
with each part percent-encoded: `/api/v1/files/Music/My%20Album/01.mp3`.

`PUT` writes a file of any size; the body is its bytes. A file over 1 KB is
written beside its place and moved there once it is all in, so a cut
connection leaves the old file as it was. One upload runs at a time. The
folder must exist: make it first with `POST`. Writing is slower than in
Disk Mode, where the computer writes the disk directly, so use Disk Mode for
a large copy.

Everything outside `/.rockbox` may be written. Inside it, only these four
folders, and what is in them:

| folder | holds |
|---|---|
| `/.rockbox/web-own` | a web page served in place of the player's own |
| `/.rockbox/Playlists` | playlists |
| `/.rockbox/eqs` | EQ presets and headphone corrections |
| `/.rockbox/sound` | sound profiles |

## Limits

- 8 connections at once, event streams included, and 4 event streams. A new
  connection past 8 takes the place of the oldest idle one, or is refused
  with `503` when none is idle.
- An idle connection closes after 5 seconds.
- Headers up to 2 KB; bodies as in "Sending a body".
- One job, one upload and one listing of a folder at a time. A second
  folder listing ends one still being sent.

## While the library loads

Just after the player starts, its library is still loading. The
library's lists, search, charts, books, podcasts, stations, mixes and
anything played from the library answer `503 library-loading` until it is
ready. `/api/v1/library` answers throughout, with `state` `loading` or
`ready`; the player, files, settings and device answer too.

## Disk Mode

`PUT /api/v1/device/mode` with `{"mode":"disk"}` sends a `mode` event, and a
moment later the player leaves the network and comes back as a disk, as
it does in Disk Mode. Every connection closes. Ejecting the disk
on the computer brings the network back, and the page can reconnect.

## Versions

This is version 1, at `/api/v1`. A change that would break a client goes in
`/api/v2`, served beside it. Fields may be added to any answer within a
version, so ignore fields you do not know.

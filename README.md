# Lathe

A stable, 64-bit Mac app for CD premastering: assemble tracks, set PQ codes, ISRC and CD-Text,
run your AU/VST3 mastering chain, and deliver a verified DDP 2.0 image for replication.

## What it does (v0.1)

- **Assembly**: drag in WAV / AIFF / FLAC files at any sample rate. Per-track gap, pause (index 00),
  gain, fade in/out, crossfades (negative gap), and sub-indexes (press **I** at the playhead).
- **PQ / metadata**: ISRC, UPC/EAN (check digit verified), DCP and pre-emphasis flags, disc and
  track CD-Text (title, performer). Red Book rules are checked live at the bottom of the window.
- **Processing**: AU and VST3 insert chain with bypass and full state recall. Plugins are run with
  delay compensation on export. NaN/inf output from a misbehaving plugin is silenced, not passed on.
- **Export**: DDP 2.0 (DDPID, DDPMS, PQDESCR, IMAGE.DAT, CDTEXT.BIN, MD5 + CRC32 checksums, cue
  sheet, PQ log with QC numbers), track WAVs 16/44.1, programme WAVs at 24-bit or 32-bit float.
  Every DDP is re-read and checksummed right after it's written.
- **QC**: BS.1770-4 / EBU R128 loudness (momentary, short-term, integrated, LRA), 4x oversampled
  true peak, and full-scale sample counts, live and as an offline report per track.
- **Verify DDP**: open any DDP folder (from Lathe or another tool) to check its checksums and read
  back the PQ list and CD-Text.

Signal path on export: clips → plugin chain at project rate → r8brain SRC to 44.1 kHz →
TPDF dither (flat, light or strong noise shaping) → 16-bit.

## Products and delivery paperwork (v0.8)

- **Products & Splitting** (Delivery menu): cut one programme into CDs, 12"/10"/7" vinyl sides or
  cassette sides. Each unit is a window on the timeline with its own fade-in and fade-out, applied
  after the master chain and before dither, to that unit only; the full programme still renders as
  one piece for digital delivery. Units may overlap so music can fade out at the end of side A and
  fade back in on side B.
- **Auto-Split** balances unit lengths under each format's limit, breaking at track starts where it
  can and at the quietest moment near the ideal point where it can't (run Analyse first).
  **Fill to track markers** (v0.11) instead puts as many whole tracks on each unit as fit and always
  breaks at a track marker. **Auto-split new products** can be turned off: a new product then starts
  as one unit for the whole programme.
- **On the timeline** (v0.11): drag a unit's edges in the product strip (a butt break moves both
  sides; Snap applies); right-click the strip to split a unit at that point, join units at a break,
  auto-split either way, or show another product.
- **Break Editor** (K): the outgoing unit's fade-out and the incoming unit's fade-in over the
  waveform, draggable, with an audition that plays through the flip gap (or no gap).
- **Rendering**: a verified DDP per disc (a "(cont.)" track reusing the ISRC when a disc starts
  mid-track, 2 s pregap added automatically, -D1/-D2 master IDs) and a hi-res WAV per side.
- **Paperwork**: CD PQ sheet per disc, cutting / duplication sheet per side, label copy and a
  delivery manifest (every file with size and MD5), as PDFs with the studio name, contact details
  and logo, plus Track Metadata.csv and Delivery.json.
- **Metadata**: Release Info (label, catalogue, release date, (P)/(C), CD-Text genre and disc ID,
  PQ offset, hidden track one audio) and Track Credits (writers, arranger, publisher, PRO, explicit).
  CD-Text now includes packs 0x86 (disc ID), 0x87 (genre) and 0x8E (UPC/ISRC).

## Editing, PQ and assembly (v0.9)

- **Two timelines**: a source timeline above the destination, each with its own zoom, In / Out,
  Edit Point and lane targets (D / S / N). Play either, or link them and switch which you hear
  with Tab. Edits: Insert, Replace, Replace Left, Replace Constrained, Fit (4-point), Overlay,
  Append, with 3-point rules from either side. Cut / Copy / Paste with the same modes.
- **Edit Point** separate from the playhead; Play to / from In and Out with pre- and post-roll
  (F5-F8), Play Through Edit Point, repeat play, Find / Clear / nudge (A / B / C) / Move points,
  Move In to Out, SRPs (named reference points, lockable).
- **Edit Fade**: outgoing, incoming and the rendered result; Lock Sound, ripple / ripple until
  black; per-fade shape, length, offset, and a Custom shape set by dB down and alpha; Power Lock,
  Align Fades; per-side edit point and slip nudges with auto-audition; a ten-slot fade library
  (Option-0 to 9), slot 0 being the default crossfade put on every new edit.
- **PQ**: start, track 1, on-an-edit and end offsets, minimum index width, per-track offset;
  Mark Info (reorder tracks with their audio by dragging, lock, ISRC numbering); Segments to
  Marks, Edited Black and Analog Black to Marks; AutoSpace; warning for audio before track 1.
- **Assembly**: Shift-drag inserts, Command-drag replaces, snap to gap; track bar to reorder;
  Text View of every segment; Segment Gain (set, change, normalize, polarity).
- **Timeline gain**: nodes over the whole programme, 1 dB steps (0.1 dB with Option), groups,
  locks, bypass. Lock All Marks and Lock All Gain are global settings.
- **Lanes**: mono, stereo or 5.1. A 5.1 programme plays on six outputs and exports as a
  six-channel WAV; CD, DDP and vinyl stay stereo. Export Selected Segments writes any segment
  or In-Out as its own file.
- **Key presets**: Lathe (default) and Legacy (function-key transport, [ ] for In / Out, F9-F11
  marks), under Help > Key Preset or in Edit Key Commands.

## Metering (v0.10)

- **Meter Bridge** (Tools > Meter Bridge, Cmd-Shift-B), a window of its own for a second screen:
  - **Radar**: short-term loudness swept around a dial against the target (1 to 60 minutes per
    turn), momentary loudness on the outer ring, programme loudness against the target, LRA,
    max true peak and elapsed time.
  - **Loudness**: L / R peak bars with true-peak holds, M / S / I bars on an LU scale around
    the target, five minutes of momentary and short-term history, statistics (integrated, LRA,
    max M / S, true and sample peak per channel, PLR, PSR, overs) and compliance against a
    standard: EBU R128, ATSC A/85, ARIB, OP-59, streaming -14, Apple -16, Amazon, podcast, or
    the session's own target.
  - **Balance**: the programme's average spectrum against the mids, a target zone built from
    the session's reference tracks, six ranges (sub to air) with how far each sits from the
    zone, plain notes for the ones outside it, a mono check line and an optional 3 dB / octave
    tilt.
  - **Stereo**: goniometer, correlation with its lowest reading, width (side against mid),
    left / right balance, a minute of correlation history and correlation per band.
- The main window keeps a compact meter: peak bars, integrated loudness coloured against the
  target, momentary, short-term, LRA, true peak, PLR / PSR and correlation.

## Compare Unprocessed (v0.11)

- **W** switches between the processed mix (A) and the mix without the master plugins and region
  effects (B). Edits, gains and fades stay in both. The two play side by side, time-aligned (the
  unprocessed side is delayed by the master chain's latency; region effect latency is compensated
  per region), so the switch is instant and crossfades in 10 ms.
- A banner across the top of the plugin list shows the side you're hearing while the compare is on.
- **Level Match** (Shift-W, or the banner's button) adds C: the processed side turned down to the
  unprocessed loudness, so W switches B / C and you hear what the processing does, not just that it
  is louder. The loudness of both sides is measured as the session plays (BS.1770, the last ten
  seconds or so, pauses left out); it only ever turns the processed side down. No Analyse needed.
- **End** (Option-W) returns to normal playback. Nothing here reaches an export, and the meters
  always read the processed side (A).

## Audio Setup, input meters and Capture (v0.12)

- **Audio Setup** (Tools > Audio Setup) is now a full window in three parts:
  - **Output**: interface, sample rate, buffer size and the output pair you monitor on (with six
    outputs from that pair for a 5.1 programme, when the interface has them).
  - **Input**: the input interface, which input pairs are switched on, and the default input pair.
  - **Recording**: where recordings go (next to the session by default, in "<Session> Recordings",
    or a folder you choose, shown with its full path and the free space), the format (24-bit or
    32-bit float; this moved here from the Record window), how files are named (session, then
    Recording / Print / Capture, then date and time), the round-trip delay, and input monitoring
    through Lathe (off by default).
  - The **round-trip delay** is measured with one click on the sockets you choose, and remembered
    for that interface, output pair, input pair, sample rate and buffer size.
  - It warns when inputs and outputs are on different interfaces (their clocks drift) and when
    the interface isn't at the session's sample rate.
- **Input meters**. Whenever the inputs are armed (the Record or Capture window is open, or
  Transport > Arm Inputs, Ctrl-Shift-R), the main meter splits into **OUT | IN**. The IN side shows
  peak, true peak, a 3 s hold, the maximum, momentary loudness, and a clip light with an overs count
  that both stay lit until you click them. The Meter Bridge has a source choice: **Output**,
  **Input** or **Both**. On Both, the Loudness view shows the two sets of bars side by side and the
  gain through the outboard in LU.
- **Capture Through Outboard** (Transport menu, Ctrl-R) sends the programme through your gear and
  records what comes back:
  - **Route**: an output pair to the gear and an input pair for the return. The saved round-trip
    delay for those sockets is used; Measure now re-measures it.
  - **Level check** plays the range round and round through the gear without recording, with OUT
    and IN meters and the gain between them; it warns within 1 dB of clipping and when nothing comes
    back.
  - **What is captured**: the destination In-Out, or the whole programme when nothing is selected,
    with a 2 s pre-roll and a post-roll for the gear's tail. The channels follow the lane type:
    mono, stereo or 5.1.
  - **The result** lands on a new lane directly under the original, in sync with it: the round trip
    and the master plugins' own delay are taken off, to the sample. The pre-roll and the tail stay in
    the file behind the region's edges. The original is left playing unless "Mute the original" is
    ticked (only the captured stretch is muted).
  - **Check the capture**: switch between what was sent and what came back, in step and
    level-matched (the louder side is turned down), and run a **null test** that reports timing,
    polarity, level and what is left over. With a cable in place of the gear, nothing should be left.
  - **Safety**: free disk space is checked before it starts, the recording runs on the audio and
    disk threads (a busy screen doesn't interrupt it), and stopping early keeps what was recorded.
- While capturing, Lathe plays nothing on your output pair unless input monitoring is on, and it
  never plays the return back onto the outputs that feed the gear.

## External Gear insert, Print and Rename (v0.13)

- **External Gear** is a hardware insert for the master chain (Add under the plugin list: it is at the top of the menu). What
  reaches it goes out on an output pair to your gear; what comes back on an input pair carries on
  down the chain. It can sit anywhere in the chain, and there can be several, each on its own
  sockets. Stereo.
  - **Controls**: send level, return level, dry / wet, polarity, send and return meters with clip
    lights. The chain's Bypass button bypasses it and keeps its delay, so switching doesn't jump.
  - **Ping** measures the round trip with one click. The insert reports it as its delay, so the
    rest of the chain, Compare Unprocessed, the dry / wet mix and the meters stay lined up. It is
    saved with the insert.
  - **Safety**: the pair you monitor on is refused as a send (it would feed back) and nothing is
    ever sent to it; warnings for a clipping return, a silent return, and inputs and outputs on
    different interfaces.
- **Exports never leave the gear out.** Hardware can't be rendered faster than real time, so while
  anything still has to pass through a switched-in External Gear insert, exports and Analyse are
  refused with a message pointing to Print (or bypass the insert to export without it).
- **Print** (in the insert's window) plays the In-Out, or the whole programme, through the gear in
  real time and records what leaves the insert onto a new lane under the original, in sync to the
  sample. The printed stretch replaces the live path there:
  - the print joins the master chain *after* the insert, so the plugins above it and the gear are
    not applied twice, and the plugins below it still are;
  - unprinted material keeps going through the gear live, so a part-printed session sounds the same
    across the joins;
  - once everything is printed, exports run at full speed from the prints.
- **Switching back**: Use live gear / Use the print flips between the two (nothing is deleted),
  and Undo removes a print. **A/B** runs the live gear and its print side by side, in step, and
  switches between them at the insert, level-matched.
- **Rename Region / Audio File** (Edit menu, Ctrl-N): renames the selected region, and with the box
  ticked the audio file on disk too. Every region using the file follows it, and earlier undo steps
  keep working.
- The printed key command guide now shows Control and Command correctly.

## Timecode strip, markers while recording, Edit Fade, exports in any format (v0.14)

- **Timecode strip** across the top of the main window:
  - a large main counter: the playhead, or the Edit Point when stopped, and the take while
    recording;
  - **IN / OUT / DUR** of the In-Out;
  - **LEFT / RIGHT / DUR** of what is selected: a region, or several segments in the Text View;
  - one units setting for all of them, picked by clicking the units line: CD time (default), h:mm:ss.ms,
    samples, seconds, SMPTE 24 / 25 / 30;
  - it follows the active timeline (SRC / DEST);
  - click IN, OUT, DUR or the main counter to type a time (DUR moves the Out).
- **Markers while recording, Print or Capture**: M (track), Shift-M (index), P (pause) note the moment
  without interrupting the take, show it as a dashed line, and become real markers on the take when
  it stops. Stopping early keeps the ones inside what was recorded. The keys also work while the
  Capture or External Gear window is in front.
- **While recording** the timeline shows the take growing on its lane, with its level drawn as it
  comes in, and the playhead follows it.
- **Edit Fade**:
  - opens from the right-click menu on a region, by double-clicking a join or a region's start or
    end, with X, or with the "Edit Fade..." button;
  - works on the source timeline too;
  - also edits a region's own **fade-in or fade-out** as a single fade, with the same shapes, Custom
    dB down and alpha, nudges, audition and the fade library;
  - says so when there is nothing to edit.
- **Export menu**: everything is on the Export button, in four groups:
  - Disc: DDP;
  - Whole programme: WAV 24 / 32 float, or another format;
  - Each track: the CD WAVs, 24-bit WAVs, or another format;
  - Part: the In-Out of the active timeline, or selected segments.
  - The formats are WAV (CD, 24-bit, 32-bit float), **MP3** (320 kbps or V0), **AAC** (256 kbps,
    .m4a) and **Apple Lossless** (.m4a). Compressed files are tagged from the CD-Text and release
    details (title, artist, album, track n/N, ISRC, year, genre), with an optional cover image. After
    encoding, each lossy file is checked for peaks over full scale.
  - When both an In-Out and a region are selected, Export Selected Segments asks which you mean. The
    source exports raw, as it plays.
  - The MP3 encoder is LAME 3.100 (LGPL), built from its official release and carried inside the app
    as its own program (Contents/Resources/lame, licence beside it).
- **Fixes and layout**:
  - closing Mark Info (and ten other windows with lists) while a cell was being edited could crash
    Lathe; fixed;
  - pausing the Meter Bridge no longer shrinks the meters;
  - the plugin buttons sit directly under the plugin list, with a labelled "Problems & notes" box
    below.

## Analyse, rebuilt (v0.17)

Analyse (Cmd+Shift+A) is now a working tool: every finding comes with its fix, and the window
shows the whole album at a glance.

- **Findings, each with its fix.**
  - True-peak overs and clipping: **Lower Master** by exactly enough for -1 dBTP. This is a new
    master trim after the plugins, in playback and every export, with Reset beside it.
  - Recording faults and clicks: **Repair** opens the Repair window with all of them listed.
  - A region starting or ending with no fade: **Fade 2 ms**.
  - DC offset: **Restore...** opens Restore Region on it.
  - Anything can be **dismissed** ("I meant that"); dismissals are kept with the session and
    survive analysing again. Show dismissed brings them back.
- **New checks:** heavy limiting (peak-to-loudness), a limiter held at the ceiling, low end out of
  phase below 150 Hz, left / right imbalance, abrupt starts and ends, noise in the quiet ends of
  tracks, recording faults (repeated audio) and clicks in the sources, and suspicious source files:
  a 24-bit or float file holding only 16-bit audio, a 96 kHz file with nothing above 20 kHz, and
  the 16 kHz cutoff of something that has been through MP3 or AAC.
- **Album consistency:** each track against the rest of the album (loudness, density, low end,
  top end), and against the reference tracks if you have any.
- **The window:** headline numbers; Findings; a sortable **Tracks** table (loudness, LRA, true
  peak, peak-to-loudness, low end, top end, balance, low-end correlation, head and tail silence,
  gap noise, outliers in yellow); **Graphs** of short-term loudness against the unprocessed mix,
  peak-to-loudness, correlation and a spectrogram (click to go there); and **What the mastering
  did**: loudness, range and density change per track and the average EQ the chain applied.
- **Analyse In-Out** (Cmd+Option+Shift+A) checks just the In-Out.
- **Keep up to date:** after an edit, a pause of a few seconds with nothing playing brings an
  open Analysis window up to date in the background. Anything you do (play, click, a key) stops
  it straight away.

## Signed and notarized installers (v0.16.1)

- Lathe now comes as a disk image (open it, drag Lathe to Applications) and as an installer
  package, both signed with a Developer ID and notarized by Apple: no more right-click > Open
  or security warnings, on any Mac.
- The first time a signed Lathe records, macOS asks once more for permission to use the
  audio inputs, because the signature has changed.

## Align, lane heights, deeper zoom, Zoom to Region (v0.16)

- **Align Regions** (Edit > Align Regions..., Cmd+Option+A). Select the region the others
  should line up with, tick the ones to move, and choose how:
  - *By matching the audio*: finds where each one matches the reference, however far apart they
    sit. Copies of the same recording (two machines, 24-bit and 32-bit float) line up to the
    sample; different microphones or takes of the same performance line up on their best
    match. The report gives a match figure for each, and says when a match is weak or the
    polarity is inverted. Audio that doesn't match is left where it was.
  - *By sync points*: put the Edit Point on the same spot in each region (a clap, a downbeat)
    and choose Edit > Set Sync Point at Edit Point. A small blue diamond marks it.
  - Aligned regions go onto the lanes directly under the reference, at the matching time; new
    lanes are added when those are occupied. The reference never moves. One Undo puts it all
    back.
- **Lane heights.** View > Taller Lanes / Shorter Lanes (Cmd+Option+Down / Up) sizes every lane;
  drag a lane's bottom edge, at its left end, to size just that one (double-click the edge to
  reset it); View > Reset Lane Heights. When lanes no longer fit, the wheel scrolls them and a
  scroll bar appears at the right (Shift+wheel, or a sideways swipe, still scrolls time).
  Heights are saved with the session.
- **Zoom** goes in to about one sample per pixel and out to many hours across the window.
- **Zoom to Region** (View, Cmd+Option+0) fits the selected region without touching the In-Out.
- **Export warning**: "Don't show this again" on the warning about muted, soloed or gain-off
  lanes. File > Warn Before Exporting with Lanes Muted turns it back on. With it off, the
  errors field still notes what the last export left out.
- **New Session** clears the name in the title bar ("Lathe - Untitled"), and New, Open and Open
  Recent ask to save changes first. Saving over a different session's file asks, naming that
  session and when it was last saved.

## Repairs, recording health, lane buttons, track selection, Close and Open Recent (v0.15)

- **Repair** (Edit > Repair..., Cmd+Option+D). The recording itself is never changed: a repair
  is a few samples kept in a small file beside the session and swapped in as the audio plays,
  so it can be undone, taken off again, and compared at any time.
  - **Repair In-Out** (Cmd+Option+I): mark the damage with In and Out and rebuild it.
    - *Interpolate* rebuilds up to about a quarter second from the audio either side (clicks,
      dropouts, repeated samples).
    - *Replace from similar audio* fills a longer gap from the closest-matching audio nearby.
    - *De-pop* takes out a low thump and leaves the music on top of it.
  - **Find Clicks** lists every click in the In-Out (or the whole region), marked on the
    timeline. Click one to hear it, untick anything that is really music, then **Repair
    Ticked**.
  - **Check for Recording Faults** looks for repeated audio and breaks.
  - **Hear the Repair / Hear Original / Hear What Was Removed** switch while playing. Exports
    always carry the repair, whichever is being auditioned.
  - Repaired spots show a small green tick under the waveform. **Remove Repairs in In-Out**
    puts the recorded audio back.
- **Recording health.** During Record, Print and Capture, Lathe counts audio the disk failed to
  take and dropouts the interface reports, and warns in red while it is happening. After every
  take the file is checked for repeated audio (the mark of a buffer fault). The errors field
  then says either "recorded cleanly, no dropouts" or what went wrong; faults are marked on the
  timeline and listed in the Repair window.
- **Null test** lines the two files up however far apart they start, then lists every spot
  where they differ with its time and kind (repeated audio and how far back, dropped samples,
  click) and which file has it. It re-aligns after dropped samples, so one fault isn't reported
  as a difference from there to the end. If one of the files is on the timeline, the spots are
  marked there too.
- **M, S and G on every lane.**
  - **M** mutes the lane. **S** solos it (Cmd-click: only this lane). Option-click M or S clears
    them all.
  - **G** shows that lane's gain line for editing. **Option-click G** switches the lane's gain
    changes off (the button turns purple, "GAIN OFF").
  - **Exports, DDP images and batch renders deliver exactly what plays**, and ask first when a
    lane is muted, soloed or has its gain off.
  - Right-click a lane's badge: Insert Lane Above / Below, Delete Lane (when it has no audio).
  - Analyse (Cmd+Shift+A) flags where the lanes add up to more than full scale.
- **Selecting tracks to export.** Click a track on the yellow track bar (Shift-click a run,
  Cmd-click to add or remove), or select rows in the track list; the two stay in step. Then
  Export > Each track > **Selected tracks...**, cut and tagged as on the CD.
  - Dragging a track still reorders it, but only after it moves a few pixels.
  - Double-click a track: In-Out to that track. Right-click: Export This Track, Play Track,
    Set In-Out to Track, Mark Info.
- **Marker flags** stay clearly highlighted when selected. A click goes there and selects the
  row in the list; a double-click opens Mark Info; right-click renames, locks or deletes.
- **File > Close Session** (Cmd+W) asks to save, stops playback and leaves an empty session.
  Meters, plugin windows and Audio Setup stay open.
- **File > Open Recent**: the last ten sessions, with their folder. A missing one says so and
  can be removed.
- **While recording, Play is a red Stop.** Play, Stop, Space and Record all end the take and
  keep it; none of them can start playback in the middle of a take.
- Fixed: a crash on quit after auditioning a side break.

## Stability by design

- Audio is streamed from disk on a background thread; the audio callback never touches the disk.
- Plugins are scanned in a separate helper process: a plugin that crashes or hangs only takes
  the helper down, is skipped, and the scan carries on. Plugins can be switched off in the
  Plugin Manager.
- Sessions save atomically (write-then-swap). An automatic backup is written every minute, and
  after a crash Lathe offers to restore it.
- 200 levels of undo (Cmd-Z / Cmd-Shift-Z).

## Not yet

CD-R burning, Japanese (MS-JIS) CD-Text, and a sign-off sheet.

## Building

GitHub Actions builds a universal (Apple Silicon + Intel) app on every push to `main` and
publishes it to the `builds` branch as:

- `Lathe-<version>.dmg`: open it and drag Lathe onto Applications.
- `Lathe-<version>.pkg`: an installer that puts Lathe in Applications.
- `Lathe-mac.zip`: the app on its own.

`BUILD_INFO.txt` says what was signed and notarized. Runs on macOS 10.15 Catalina or later,
Intel or Apple Silicon.

### Signing

`scripts/package-mac.sh` signs with a Developer ID, runs under Apple's hardened runtime
(`resources/Lathe.entitlements`: audio input, and loading other companies' plugins), has Apple
notarize the app, disk image and package, and staples the tickets. It reads these repository
secrets:

| Secret | What |
|---|---|
| `MACOS_CERTS_P12` | base64 of a `.p12` export holding the *Developer ID Application* certificate (and *Developer ID Installer*, for a signed package) with private keys |
| `MACOS_CERTS_PASSWORD` | the `.p12` password |
| `APPLE_ID` | the Apple ID of the developer account |
| `APPLE_TEAM_ID` | the 10-character Team ID |
| `APPLE_APP_PASSWORD` | an app-specific password for that Apple ID |

Without them the build still completes, with an ad-hoc signature and nothing notarized.

Locally: `cmake -S . -B build && cmake --build build`.

## Credits and licences

- JUCE 8 (AGPLv3 / commercial), r8brain-free-src (MIT, Aleksey Vaneev).
- DDP 2.00 field layouts follow the MIT-licensed notes at
  [ddp-reverse-eng](https://github.com/ddp-reverse-eng/ddp-reverse-eng) (spec/ddp2.md).
- Loudness filters per ITU-R BS.1770-4.

Lathe is an independent project.

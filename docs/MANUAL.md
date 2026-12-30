# ceremony: the manual

- [The idea](#the-idea)
- [Controls](#controls)
- [Loading a sample](#loading-a-sample)
- [Rolling the dice](#rolling-the-dice)
- [The track screens](#the-track-screens): [PLAY](#play), [SLICE](#slice), [PATTERN](#pattern), [FILTER](#filter),
  [COLOUR](#colour), [MIX](#mix), [MOD](#mod)
- [The global screens](#the-global-screens): [OVERVIEW](#overview), [PROJECT](#project), [SAMPLE](#sample),
  [FX](#fx), [MIXER](#mixer), [SCENES](#scenes)
- [Project settings](#project-settings)
- [Recording a take](#recording-a-take)
- [Tracks over USB](#tracks-over-usb)
- [Files on the card](#files-on-the-card)
- [BENCH](#bench)
- [If something seems wrong](#if-something-seems-wrong)

Controls go by Enaga's names, which are the same on every device: **F1-F8** are the block of eight function keys, two
rows of four, in reading order.

## The idea

There is one sample. Each of the eight tracks plays a **segment** of it, usually a short one, chosen at random. A track
is either a **drone**, looping its segment without end, or a **sequence**, playing it once each time a step of its
pattern fires. Patterns aren't programmed: each is a small window onto a field of perlin noise, and you move the window.

Play always starts from the top: every pattern at its first step, every drone at the start of its segment, every
modulator at the start of its wave or loop.

The rest is for shaping what chance hands you: crush it, filter it, modulate it, send it into a delay that falls apart,
store it as a scene, and roll again.

## Controls

| Control | Does | With F1 held |
|---|---|---|
| Lower row of pads, 1-8 | Selects a track | Mutes it |
| Upper row of pads, 1-7 | PLAY, SLICE, PATTERN, FILTER, COLOUR, MIX, MOD | |
| F2 | OVERVIEW | The [visualizer](#visualizer) |
| F3 | PROJECT | |
| F4 | SAMPLE | Records a [take](#recording-a-take) |
| F5 | Play, with every track [from the top](#the-idea) / stop | Starts again from the top |
| F6 | FX | [PERFORM](#perform): the pads play effects |
| F7 | MIXER | |
| F8 | SCENES | |
| STEP 1-16 | Recalls a scene | Stores it |
| Knobs A-D | The four parameters along the bottom of the screen | Turns in coarse steps |
| Push a knob | Returns it to its default | |
| SELECT left / right | The next four parameters, where a screen has more | |
| VALUE, or LEFT / RIGHT | The previous / next track (on MOD, LEFT / RIGHT pick the modulator; on the visualizer, VALUE turns [LATHE](#visualizer)) | |
| OK | Re-rolls the track (on PROJECT and SAMPLE: files) | Re-rolls all eight |
| CLR | Undoes the last roll (OK, F1 + OK, F1 + CLR) or F1 + STEP | Rolls the four knobs on screen; on OVERVIEW, everything on all eight tracks |

On [MIXER](#mixer) the lower pads mute, and solo with F1. Elsewhere, **hold a track's pad** for most of a second to
[lock](#locking-a-track) it, and again to let it go.

The small squares beside some screens' names show which group of four knobs you are on. The four dots at the top right
are the beats of the bar.

**Lights.** A track's pad is blue for a drone, green for a sequence (flashing as it triggers), red when it is silent,
and cyan when soloed; the selected track's is brighter. STEP keys are lit where a scene is stored, brightest for the last
one stored or recalled.

## Loading a sample

<img src="screens/browser.png" width="256" align="right" alt="The file browser in /SAMPLES">

On **SAMPLE** (F4) press **OK**, choose a WAV and press **OK**. Every track gets a new random segment, mode and
division.

- **Previews:** rest the cursor on a WAV for a moment and it plays from the card, straight through once, at the
  master level. The tracks drop to a quarter while it sounds and come back when it ends, when you move on or when
  you leave the browser. The bottom line shows where the preview is, as `0:12/1:30`. A take running meanwhile records
  the tracks as they were, without the preview.

- A new sample **clears all sixteen scenes**, since they describe segments of the old one. ceremony asks first. Save
  the project if you want to come back to it.
- WAVs can be mono or stereo, at any bit depth a WAV usually has.
- Long files give a piece of themselves: about 7 minutes of 48 kHz stereo, or 14 of mono, from anywhere in the file,
  and a different piece every time you load it. The screen says where it starts, as in `FROM 43:10 OF 121:33`. A
  project remembers which piece it had, so it comes back as it was. Of a file of 2 GiB or more, only the first 2 GiB
  are reached.
- The old sample plays on while the new one loads. If both don't fit in memory, the old one is let go first and there is
  silence until the new one is in.

<br clear="right">

## Rolling the dice

| Press | Re-rolls |
|---|---|
| OK | The selected track: a new segment, drone or sequence, and division |
| F1 + OK | The same, for all eight tracks |
| F1 + CLR | The four knobs on screen, each to anywhere in its range |
| F1 + CLR on OVERVIEW | Everything on all eight tracks: what F1 + OK does, and their sound, patterns and modulators; with MUTATE under 100 %, moves them only that far |
| CLR | Puts back what the last of these changed (one step back; after storing a scene, it undoes that instead) |

On **OVERVIEW**, F1 + CLR gives you eight new tracks. Its dice are loaded: each track starts plain and picks up an oddity
or two, so they don't all come out filtered, crushed and drenched. Now and then a modulator comes up plucked by another
track's hits (TRIG, FROM a sequence that isn't muted): about one in five of those that move something. Levels, mutes and solos stay as they are, and so does
everything the tracks share (tempo, MASTER, the delay and reverb). CLR brings the old tracks back, segments too, until
you recall a scene or load something; a track that has [drifted](#drift) to another cell since stays there.

**MUTATE** (OVERVIEW, knob D) sets how far F1 + CLR goes. At 100 % it is the roll above. Below that, it moves the
tracks from where they are instead, and the lower it is, the fewer tracks and settings change and the less each one
moves:

- **About 10 %**: a track or two, a setting or two each: pan a few points, the cutoff a semitone or two, an insert's
  knobs or a modulator's depth and rate a touch. The rhythm, segment and speed stay.
- **About 30 %**: most tracks; a rhythm with a hit or two different, the segment nudged along by a tenth of its
  length, a small detune or a step up or down.
- **About 60 %**: all of them, further: rhythms related rather than similar, segments moved by up to half their length,
  intervals like a fifth or an octave, and now and then a new division, insert or (seldom) drone or sequence.

What doesn't move keeps playing as it was. CLR takes it back. At 0 %, F1 + CLR does nothing, and CLR still undoes
what came before. To make a family of scenes, store one, mutate a little and store that in the next cell, and so on;
[DRIFT](#drift) can then wander among them.

After OK or F1 + OK, CLR puts back only the segments, drone or sequence and divisions: a knob you turned since stays
where you left it.

On the other screens, F1 + CLR leaves some things alone: levels, MASTER, the delay and reverb returns, BPM, TUNE, a modulator's TYPE and SYNC, DRIFT and
STRAY, CREEP and a modulator's depth on it, and the project's settings. On a modulator's depths, each comes up 0 half the time.
Only the big roll on OVERVIEW rolls CREEP, and leaves it off more often than not.

### Locking a track

Found a part that holds the piece together? **Hold its pad** (the lower row) for most of a second: the notice says
TRACK 3 LOCKED, and OVERVIEW shows a padlock over its level. Hold it again to let it go. A locked track is left out of
F1 + OK, F1 + CLR on OVERVIEW (the big roll and MUTATE) and [DRIFT](#drift), and plays on through them without a
break. What you do to it yourself still happens: OK on it, its knobs and F1 + CLR on its screens. A scene recall
changes it too, as it changes everything. Locks are saved with the project.

## The track screens

The badge at the top left is the selected track; it brightens with the track's level. Where a modulator is moving a
parameter, a small mark under the knob's ruler shows where it is now.

### PLAY

<img src="screens/play.png" width="256" align="right" alt="PLAY">

The segment, with its playhead. On a loop too short to follow, the playhead becomes a steady glow over the segment.

- **MODE**: DRONE loops the segment. SEQ plays it once per trigger.
- **DIV**: how often the pattern steps, from 1/1 to 1/16T. A `D` is dotted, a `T` a triplet.
- **SPEED**: -2.00 to 2.00. Negative plays backwards; 0 stands still. With [TUNE](#project) on, it shows the note
  instead: +7 is a fifth up, -12 an octave down, `<` in front backwards.
- **LEVEL**

<br clear="right">

### SLICE

<img src="screens/slice.png" width="256" align="right" alt="SLICE">

Where the segment is in the sample, above, and the segment itself, below. **OK** picks a new one. The first three knobs
are the rules for every random segment, on every track:

- **SLICES**: REL measures segments as a fraction of the sample; ABS measures them in time.
- **MIN**, **MAX**: the shortest and longest a segment can be. 1/256 to 1/16 of the sample, or 10 ms to 2 s.

Changing the rules doesn't move the segments you have, only the next ones.

The fourth is this track's **CREEP**: the segment slides slowly through the sample while it plays, so a drone you leave
running turns into something else, and tracks that started together drift apart. It shows how long the segment takes
to move on by its own length: `>30S` is forwards, once every 30 seconds; `<2M` is backwards, once every 2 minutes; from
once every 10 minutes to once a second. At either end of the sample it jumps round to the other end and goes on. It
works on drones and sequences, only while playing, and a modulator can drive it (a slow DRIFT shape makes it wander).

A scene keeps the segment where it was set, not where it has crept to, so switching to a scene is always the same:
recalling it, or a track [drifting](#drift) to it, puts each segment back where the scene has it, and it creeps on from
there. Play from the top puts every track back where its segment was set; a new segment (OK) creeps on from its own start.

<br clear="right">

### PATTERN

<img src="screens/pattern.png" width="256" align="right" alt="PATTERN">

On the left the noise field, with this track's window on it. On the right, the window's 4 x 4 cells: the sixteen steps,
left to right and top to bottom. A step fires where the noise is above the threshold.

- **X**, **Y**: move the window. Small moves change the pattern a little; big ones change it completely.
- **THRESH**: lower for more triggers, higher for fewer.
- **SCALE**: how quickly the noise changes from cell to cell. Low gives runs of steps; high gives scatter.

Each track has a field of its own. A pattern is only heard in SEQ mode.

<br clear="right">

### FILTER

<img src="screens/filter.png" width="256" align="right" alt="FILTER">

The filter's response as it is now, modulation included, drawn over the track's sound as it comes into the filter:
its spectrum, the dim shape beneath, so you can see where to put a cutoff, a resonant peak or a notch.

- **TYPE**: LP, HP or BP (low, high or band-pass), 24 dB an octave; LPG, a low-pass gate; or NOTCH, a gap cut
  out of the sound.
- **CUTOFF**: 50 Hz to 15 kHz.
- **RESO**: resonance.
- **BODY** (LP, HP and BP): saturation inside the filter, so its resonance rounds off and grows ragged instead of
  ringing clean, and peaks come out lower. Most of it is heard with RESO up; quiet sound passes as it was. 0 is the
  filter as it always was.
- **DECAY** (LPG): each time the track sounds anew (a hit, or a drone coming round its loop) the gate is struck: it
  opens as far as that moment is loud, up to CUTOFF, then closes over DECAY, 40 ms to 2.6 s, its brightness and
  level falling together, like something struck. Short DECAYs turn a loop into plucks; long ones barely close.
- **WIDTH** (NOTCH): two notches, together at CUTOFF (one deep, narrow gap) or parted up to an octave either side (a
  wide hollow); RESO narrows each. Sweep CUTOFF with a modulator for a moving hollow.

<br clear="right">

### COLOUR

<img src="screens/colour.png" width="256" align="right" alt="COLOUR">

The large curve is what goes in against what comes out. The small ones are a sine through the rate reduction, and the
tone's tilt.

- **RATE**: sample-rate reduction, down to 100 Hz. OFF at the top.
- **BITS**: bit crushing, down to 1. OFF at the top.
- **DRIVE**: overdrive. Even at 0 there is a slight, uneven saturation: that is ceremony's own sound.
- **TONE**: darker below 50 %, brighter above.

<br clear="right">

<img src="screens/insert.png" width="256" align="right" alt="COLOUR: the insert">

**SELECT right** is the track's insert: one more effect, of a type you choose with knob A. B and C are the type's own, and
D, **MIX**, is how much of it there is. A modulator can move all but the type.

| Type | What it does | Knob B | Knob C |
|---|---|---|---|
| **CHIME** | A small tuned metal bar, struck by every cut | NOTE, A2 to A7 on a pentatonic scale | RING, how long it sounds |
| **TWIN** | A second playhead, slightly faster, so the two slide out of phase | DRIFT, how much faster | WIDTH, the first to the left, the twin to the right |
| **DUST** | Crackle and hiss that rise and fall with the track | DENSE, crackles a second | GRAIN, dull to sharp |
| **TONE** | A tiny window of the track held as a glassy drone | PITCH, A0 to A3 | HOLD, how long before it catches a new window; STAY: never, until the track gets a new segment |
| **HALO** | Every cut smeared into a soft, blurred pad that hangs after it | BLUR, how long the smear takes to fade, 0.3 to 9.6 seconds | SOFT, clear to soft and dark |
| **VOWEL** | The track sung through a mouth: three formants, like a voice's | VOWEL, U O A E I, gliding between them | SIZE, a big voice to a toy's |
| **BOUNCE** | Each hit, or a drone coming round, comes back again and again, closer and quieter, like a marble dropped on a hard floor, ending in a little buzz. A hit while it is still bouncing passes through as it is | GAP, the first bounce, 30 to 600 ms after the hit | GRAVITY, how fast the bounces close in: low bounces on, high falls fast |

<br clear="right">

### MIX

<img src="screens/mix.png" width="256" align="right" alt="MIX">

The track in the stereo field, its meter, and how much it sends to the effects.

- **LEVEL**, **PAN**
- **DELAY**, **REVERB**: the sends. They follow the level and pan.

<br clear="right">

### MOD

<img src="screens/mod.png" width="256" align="right" alt="MOD">

Each track has four modulators. Press the MOD pad again, or LEFT / RIGHT, to go through them. SELECT moves from the
modulator's setup to its depths.

**Setup.** TYPE decides which of the other knobs there are:

| TYPE | Is | Its knobs |
|---|---|---|
| WAVE | An LFO | SHAPE (sine, triangle, saw, square, EXP, a decay, and DRIFT, a smooth random), SYNC, RATE or DIV, FOLD (folds the wave back on itself), WARP (leans it early or late), RANGE; FROM on TRIG |
| TURING | A looping random sequence | SYNC, RATE or DIV, PROB (the chance that each step is replaced: 0 % repeats exactly, 100 % never repeats), SMOOTH, LENGTH (2-16 steps), SCALE (snaps the steps to a scale), RANGE; FROM on TRIG |
| ENV | The loudness of a track | SOURCE (which track) |

- **SYNC**: FREE runs at RATE, in Hz. TEMPO follows the BPM, at DIV. TRIG waits for triggers: a WAVE plays once for
  each, a TURING steps once. **FROM**, on the last setup knobs, says whose: OWN, the track's own, or another track's
  (TRK 1-8), so one track's hits can pluck another's settings, a drone's too. The line under the picture shows ON TRIG
  or ON T3, and an ENV its SOURCE.
- **RANGE**: BI swings either side of the knob's setting; UNI only to one side.

**Depths**, from -100 to +100 %: one for each parameter that can be modulated. That is everything on the track except
MODE, DIV, the filter's TYPE and the pattern's SCALE. One modulator can move many parameters, but each parameter
follows only one modulator: giving it a depth here takes it from any other.

<br clear="right">

## The global screens

### OVERVIEW

<img src="screens/overview.png" width="256" align="right" alt="OVERVIEW">

All eight tracks: each one's segment and playhead, a wave for a drone or the division for a sequence, and its level.
A padlock over the level marks a locked track.

- **BPM**: 20 to 300.
- **SWING**: 50 % is straight. It moves the offbeats of 1/2, 1/4, 1/8 and 1/16.
- **MASTER**
- **MUTATE**: how far F1 + CLR moves the tracks, from a touch to the [big roll](#rolling-the-dice) at 100 %.

If Enaga's clock source is MIDI or SYNC IN, the tempo and the transport follow that instead.

<br clear="right">

### PROJECT

<img src="screens/project.png" width="256" align="right" alt="PROJECT">

The project's name and sample, its tempo and swing, and the audio load: the bar is the average, the mark the highest so
far. UNSAVED beside NAME means something has changed since the project was last loaded or saved (it survives
switching off: the autosave brings the changes back, not the save). CARD, top right, is how many minutes of
[takes](#recording-a-take) the card still has room for, bright under ten. The first three knobs are OVERVIEW's; SELECT
brings up the [project's settings](#project-settings).

- **TUNE**: OFF, or a scale (CHROM, MAJOR, MINOR, PMAJ, PMIN) every track's SPEED snaps to, counted from the sample's
  own pitch at 1.00. It snaps after the modulators, so one moving SPEED plays the scale's notes: a TURING a melody, a
  WAVE an arpeggio. Backwards stays backwards; slower than 1/16 isn't tuned. F1 + CLR leaves it alone.

**OK** opens the file menu:

- **LOAD SAMPLE**: as from SAMPLE.
- **LOAD PROJECT**: loads the project and the sample it names. With a sample loaded, it asks first: OK loads, CLR keeps
  what you have.
- **SAVE PROJECT**: saves under the project's name, or asks for one.
- **SAVE PROJECT AS**: asks for a name of up to 8 characters. LEFT / RIGHT move, VALUE changes the character, OK saves.
  If another project already has that name, it asks before saving over it: OK saves, CLR keeps the one on the card.
- **BENCH**: [a speed test](#bench).

<br clear="right">

### SAMPLE

<img src="screens/sample.png" width="256" align="right" alt="SAMPLE">

The whole sample, with every track's segment under it. **OK** loads another. The knobs are SLICE's rules.

<br clear="right">

### FX

One delay and one reverb, shared by all the tracks. Each track's sends are on [MIX](#mix), and how loud the effects come
back is on [MIXER](#mixer), in OUTPUT. SELECT goes through four groups.

<img src="screens/fx-delay.png" width="256" align="right" alt="FX: DELAY">

**DELAY**

- **TIME**: the left of the dial is note values that follow the tempo, 1/32 to 1/4D; the right is 10 ms to 1 s. At slow
  tempos a note value too long for the delay's memory is halved. The time in ms is shown above.
- **FEEDBK**: how many repeats.
- **TONE**: how bright the repeats are.
- **PINGPG**: repeats alternate left and right.

<br clear="right">

<img src="screens/fx-wear.png" width="256" align="right" alt="FX: WEAR">

**WEAR** damages the delay's repeats. Each pass does it again, so the more FEEDBK, the further it goes.

- **LOSS**: fewer bits and a lower sample rate, and darker.
- **WOBBLE**: the pitch drifts and shakes, like a tired tape. A little goes a long way.
- **SKIP**: pieces drop out or stutter.
- **SMEAR**: repeats blur into each other.

<br clear="right">

<img src="screens/fx-reverb.png" width="256" align="right" alt="FX: REVERB">

**REVERB**

- **SIZE**: of the space.
- **DECAY**: 0.2 to 12 seconds.
- **TONE**: dark to bright.
- **RATE**: the sample rate the reverb runs at, 4 to 24 kHz. Lower is grainier, and also larger and lower in pitch, like
  a tape slowed down.

<br clear="right">

<img src="screens/fx-grain.png" width="256" align="right" alt="FX: GRAIN">

**GRAIN** roughens the reverb.

- **ERODE**: takes bits away each time the sound goes round, so the tail gets coarser as it fades, then stops.
- **HOLD**: from a smooth output to a stepped one.

<br clear="right">

### PERFORM

<img src="screens/perform.png" width="256" align="right" alt="PERFORM">

**F1 + F6**. The pads change jobs: the upper seven are effects you hold, the lower eight choose which tracks go through
them. With none chosen, all of them do. F1 + a lower pad still mutes. The STEP buttons still recall scenes, and any other
screen's key leaves and lets go of everything.

| Upper pad | Held | Leaning in |
|---|---|---|
| **SKIP** | Repeats the last moment, like a stuck CD | Shorter: 1/8, 1/16, 1/32, then so short that it is a note, climbing a pentatonic scale |
| **REVERSE** | Plays what has just gone by backwards | In shorter pieces |
| **DROPOUT** | Random holes | More of them |
| **FREEZE** | Holds what is in the delay and the reverb, and lets nothing new in | Wears the delay's loop and the reverb away |
| **SEEK** | Jumps about the last two seconds, in time | Jumps more often |
| **PHASE** | Repeats the last 1/4, the right side a little shorter, so they drift apart | Faster apart |
| **AGE** | Wears the sound out the longer it is held | Sooner |

- **Knob A** is where the effect you pressed last starts. **Knob B**, PRESS, is how far pressure pushes it; at 0 the pads
  only switch. While you hold a pad, NOW shows where it has got to. From SKIP's own 1/8, a medium press plays 1/16 and
  1/32, and only a hard one a note. SKIP, REVERSE and SEEK stay on a length while your hand drifts a little; press
  clearly harder or lighter to move on.
- SKIP, REVERSE, SEEK and PHASE replace each other: the last one pressed is heard, and the one before it comes back when
  you let go. The rest combine freely.
- The delay and reverb still hear the tracks as they were, so their tails carry on under a skip.
- FREEZE needs something in the delay or the reverb: turn up some sends on [MIX](#mix). With WEAR at 0 the delay is a plain
  looper; with it up, the loop falls apart by itself.
- The picture is the last 2.7 seconds, now at the right, and where the effect is reading: the left side above, the
  right below.

<br clear="right">

### VISUALIZER

**F1 + F2**: the whole screen becomes ink in water. Each track is an unseen current circling the screen, stirring the
ink as strongly as the track is loud. A drone pours ink where its current is; a sequence's hit drops a ring that spreads
and smears; a track crossing to a new segment (a scene, DRIFT) drops a bright one. A crushed track's ink is blocky, a
HALO track's wide and soft, and a DUST track scatters specks, each as much as its insert's MIX. A muted track, or a stopped transport, stirs nothing.

The music goes on as everywhere else. The pads work as on [PERFORM](#perform): the upper ones hold the effects, the lower
ones choose the tracks, F1 + a lower pad mutes, and STEP recalls scenes. The effects also act on the ink: SKIP repeats
a band of it, REVERSE turns the currents back, DROPOUT blacks out bands, FREEZE holds it, SEEK jumps it about, PHASE
smears its right half, and AGE wears it down, each as hard as you push it: SKIP's band thins as its loop shortens,
REVERSE runs faster, DROPOUT's bands come wider and more, FREEZE wears the held ink, SEEK jumps more often, PHASE
smears further, AGE wears faster. What they do stays when you let go, and the currents carry it on. Any other
screen's key leaves.

**VALUE** turns **LATHE** (F1 + VALUE: in fives): the water becomes a spinning record. Each track is a needle at its own
distance from the middle, cutting its level into its groove as the disc turns under it, and its hits drop marbling, ink
and clear water by turns, that pushes the grooves out of true. The higher LATHE, the more the currents still, the
slower the ink fades, and the faster the disc spins. At 0 it is water again, and what was cut drifts off.

| Knob | | |
|---|---|---|
| A | **TRAIL** | How long the ink lasts: from a moment to seconds |
| B | **STIR** | How strongly the currents move it, and how fast the rings spread |
| C | **TEAR** | How often a hit tears a band of the picture sideways, and how far |
| D | **POUR** | How much the drones pour, against how much the hits splash |

The knob you turn shows its value along the bottom for a moment. The four, and LATHE, are kept with the project. The
screen draws at 30 frames a second here (20 elsewhere); the visualizer takes about 2 % of the processor (3 % with LATHE
up), none of it from the sound.

### MIXER

<img src="screens/mixer.png" width="256" align="right" alt="MIXER">

Eight faders and the master, with pan, mute (M) and solo (S) beneath. The frame shows which tracks the knobs hold.
SELECT goes through the levels, the pans, and **OUTPUT**: MASTER and the delay and reverb returns.

Here the **lower pads mute**, and **F1 + pad solos**. To select a track, use VALUE or LEFT / RIGHT. A muted track
pauses, its modulators too, and carries on from there.

<br clear="right">

### SCENES

<img src="screens/scenes.png" width="256" align="right" alt="SCENES">

A scene holds all eight tracks: segments, parameters, modulators, mutes and solos. It doesn't hold the effects, the tempo,
the master, DRIFT and STRAY, or the project's settings.

**F1 + STEP** stores and **STEP** recalls, from any screen. Storing over a scene doesn't ask, but **CLR** straight after
puts back what the scene held before (or leaves the cell empty again). CLR undoes one thing, the last: a store or a roll.

A recall is immediate, unless the project's [SCENES setting](#project-settings) makes it wait for the next step, beat or
bar. While a scene waits, its number, cell and STEP key blink. Press its STEP again to call it off, or another to have
that one instead. When the transport is stopped, a recall is always immediate, and stopping it lets a waiting scene in.

Each cell shows where its eight segments lie in the sample, so you can tell scenes apart.

<br clear="right">

#### Drift

Scenes can change by themselves: not one after another, like the parts of a song, but as places the piece wanders between.
The sixteen cells are a map. Now and then one track moves to a cell beside the one it is in, and takes on that scene's
version of itself. The others play on, so most of the time you hear a mixture nobody stored.

- **Knob A, DRIFT**, is how often each track moves, on average: OFF, or from every 8 minutes to every 4 seconds.
- **Knob B, STRAY**, is how far the tracks go their own ways. At 0 they follow each other, and the piece moves on once
  they have all arrived. At 100 each wanders alone.
- A track crosses when what it plays comes round: a drone at the end of its loop, a sequence at the end of its pattern.
- **An empty cell rolls the dice**, as OK does, for the track that comes to it. The cell stays empty. So drift needs no
  scenes at all, and each one you store is a familiar place among the surprises.

Marks at the right of a cell are the tracks in it, the first at the top; one that blinks is on its way there. The STEP keys
glow by how many are there.

You can play along:

- A track you work on (its knobs, its level or pan, OK) **stays put** until you have left it alone for three minutes; its
  mark is dim. Storing or recalling a scene, F1 + OK, and turning DRIFT up from OFF let every track go.
- A muted track doesn't move, nor one silenced by another's solo. Mutes and solos never change by themselves.
- **F1 + STEP** stores what you hear, mixture and all. **STEP** goes straight to a scene, and the piece wanders on from it.

Drift waits while the transport is stopped. DRIFT and STRAY are saved with the project.

## Project settings

<img src="screens/settings.png" width="256" align="right" alt="PROJECT with its settings on the knobs">

On **PROJECT** (F3), press **SELECT right** (twice for PAST). The settings are saved with the project.

| Setting | Default | Does |
|---|---|---|
| **GLITCH** | ON | The screen slips now and then on a trigger, and at every scene recall. OFF, it holds still. |
| **FLASH** | ON | Track pads flash on triggers. OFF, they stay steady. |
| **AUTOPL** (autoplay) | ON | Loading a sample or project starts the transport, and so does switching on. OFF, it stays as it was. |
| **SCENES** | OFF | What a scene recall waits for: the next STEP (a 1/16), BEAT or BAR. OFF, nothing. |
| **PAST** | 8 | How many bars before the press a [take](#recording-a-take) reaches back: 4, 8 or 16. OFF, takes start at the next bar. |

A new sample keeps the settings you have.

<br clear="right">

## Recording a take

**F1 + F4** records the main mix to the card, from bar line to bar line. Ceremony keeps the last minute or so of the
mix in memory while the transport runs, so a take can begin before you press: when something good has just happened,
it is already caught.

1. Press it once: recording starts [PAST](#project-settings) bars before the bar you are in (8 at first), and REC
   shows at the top with the bar it is on. It reaches back only as far as the transport has run since it last started
   (or since F1 + F5), and at most about a minute: at slow tempos, fewer bars. The notice says how far it got.
2. Press it again to finish at the end of the bar. Stopping the transport also ends the take. Press twice in the same
   bar to keep just what came before.

With PAST off, or the transport stopped, it arms instead: REC blinks, and recording starts at the next bar (if the
transport was stopped, it starts). Pressing it again before recording has started cancels it. Takes are 24-bit, 48 kHz stereo, saved as
`/SAMPLES/CEREMONY/TAKE001.WAV` and so on. Load one from SAMPLE to make a piece out of a piece.

## Tracks over USB

The device is a USB audio interface. When a computer records its **Multitrack** device, tracks 1-8 arrive on Out 1-8,
after their level and pan, without the delay, the reverb or the master. This needs a high-speed USB connection and, on
Windows, a program that opens the device itself, as DAWs do. Enaga's documentation has the details.

## Files on the card

| Path | Holds |
|---|---|
| `/ENAGA/APPS/CEREMONY/APP.ENA` | The app |
| `/SAMPLES` | Where the browser starts looking for WAVs |
| `/SAMPLES/CEREMONY/TAKEnnn.WAV` | Takes |
| `/ENAGA/DATA/CEREMONY/*.CMY` | Projects |
| `/ENAGA/DATA/CEREMONY/AUTOSAVE.CMY` | Where you left off: written on switching off or leaving the app, loaded at the next start |
| `/ENAGA/DATA/CEREMONY/BENCH.TXT` | BENCH's last results |

A project remembers where its sample is, not the sample itself. If you move or rename the WAV, the project can't load
it.

## BENCH

PROJECT, OK, **BENCH** measures how hard ceremony works the device. It is for development; you don't need it to play.
It takes about a minute and a half, makes sound while it runs, and writes `BENCH.TXT`. Your project comes back
afterwards, stopped. CLR ends it early.

It plays five cases. DEFLT is a fresh project; FX works both effects hard; STRES has all eight tracks droning at
double speed through every stage, with all 32 modulators, and is the same as in earlier versions, so its figures
can be compared. MAX is the most ceremony can be made to do at once: STRES with every track a sequence hitting on
every step together, every modulator a WAVE, TUNE on, BODY, HALO inserts on every track and every PERFORM effect
held. MAXB is MAX with BOUNCE in place of HALO. Three things can add to MAX that BENCH doesn't do: a computer playing the device's USB audio
(3-4 % more), the tracks going out over USB, and recording a take.

## If something seems wrong

- **No sound.** Is it playing? The beat dots move when it is; F5 starts it. Check MASTER, and that no track is soloed
  by accident (a cyan pad).
- **A sequence never fires.** Lower THRESH on PATTERN, or move X and Y.
- **No delay or reverb.** Raise the track's sends on MIX, and check the returns on MIXER, OUTPUT.
- **`SAMPLE MISSING`.** The project's WAV isn't where it was when the project was saved.
- **`NOT ENOUGH MEMORY`.** The sample didn't fit. Use a shorter one.
- **The screen tears.** It's meant to. Turn GLITCH off in the [project's settings](#project-settings).

# TempoSlice 1.1 manual

TempoSlice is a mod for the Analog Rytm MKII. This manual assumes you know the stock Rytm well: the sound setup menu, parameter locks, the SAMPLING menu and the Euclidean sequencer are named without explanation. Everything TempoSlice adds or changes is explained in full.

Contents:

1. [Overview](#1-overview)
2. [Install](#2-install)
3. [Selecting the machine](#3-selecting-the-machine)
4. [The SMPL page](#4-the-smpl-page)
5. [SLC AUTO](#5-slc-auto)
6. [EUCLIDEAN MODE tracks](#6-euclidean-mode-tracks)
7. [Varispeed](#7-varispeed)
8. [Knob actions](#8-knob-actions)
9. [The TMPOSLICE menu](#9-the-tmposlice-menu)
10. [The slice editor](#10-the-slice-editor)
11. [PRINT: slices to steps](#11-print-slices-to-steps)
12. [Messages and questions](#12-messages-and-questions)
13. [What is stored, and where](#13-what-is-stored-and-where)

Conventions follow the Analog Rytm MKII manual (section 1.1): keys are **[FUNC]**, knobs ***DATA ENTRY A***, LEDs <PATTERN PAGE>, menus TRIG MENU, parameters and actions **SLC**, setting values AUTO, and screen messages "PRINTED".

Terms used in this manual:

- TEMPO SLC is the sample machine TempoSlice adds.
- **EUCLIDEAN MODE** is the stock Euclidean sequencer setting on TRIG MENU page 2. TempoSlice adds no Euclidean mode of its own; it follows the stock setting.
- **TRIG track** means a track with **EUCLIDEAN MODE** off.
- **Saved entry** means a sample slot's saved slicing: **TEMPO**, **DIV**, **STRT** and **END**.

---

## 1. Overview

TempoSlice cuts a project sample into equal slices on a tempo grid. Any trig can pick which slice plays with a parameter lock, and on a **EUCLIDEAN MODE** track the slices can follow the sequencer position automatically. Stock's own sample engine plays the audio.

It adds:

1. **Machine:** TEMPO SLC, a sample machine with two new knobs on the SMPL page, **SLC** and **LEN**.
2. **Editor:** a full-screen slice editor, laid out like the SAMPLING menu's trim screen, with tempo detection.
3. **Print:** a command that writes the slices onto the current track as locked trigs.
4. **Varispeed:** a per-sound switch that makes pitch and length follow the tempo.
5. **Knob actions:** four **[FUNC]** + knob-press actions on the SMPL page.
6. **Menu:** a **TEMPOSLICE** row in the sound setup menu.

---

## 2. Install

No ready-made firmware is distributed: it would contain Elektron's OS. You build your own from the stock OS file, on your own computer. Nothing is uploaded anywhere.

### 2.1 What you need

- **An Analog Rytm MKII** (not the MKI).
- **The stock OS file** `Analog-Rytm_MKII_OS1.74.syx`, exactly as Elektron publishes it on the Analog Rytm MKII downloads page.
- **The mod files** (`.elemod`), or build them yourself ([2.8](#28-build-the-elemod-files-from-source)):
  - **core-ar2 0.34 or later** and **smpl-machines 0.8 or later**, from [elekloader's releases](https://github.com/elekloader/elekloader/releases) or the Mod Shop.
  - **temposlice 1.1**, from [this repository's releases](https://github.com/Iced-Cream/rytm2-temposlice/releases).
  - **If a release isn't there:** if one of these versions isn't published yet, build all three from source ([2.8](#28-build-the-elemod-files-from-source)).
- **Elektron Transfer**, to send the OS to the unit.

### 2.2 Before you flash

1. **Back up your projects.** Flashing is an OS update. Your projects stay, but keep a copy (Transfer, or a SysEx dump).
2. **Keep the stock OS file.** It is how you go back to stock ([2.7](#27-back-to-stock)).

### 2.3 Build in the web builder

1. **Open the builder:** <https://elekloader.github.io/elekloader/> (Chrome, Edge, Firefox or Safari). The build runs in the page; your files are never uploaded.
2. **Stock OS:** on the **Build** view, drop in `Analog-Rytm_MKII_OS1.74.syx`. The header shows Analog Rytm MKII 1.74.
3. **Add the mods:** under **Add your own `.elemod`**, drop in the three files from [2.1](#21-what-you-need).
4. **Tick all three.** The check below the list should read that there are no conflicts and the build is ready.
5. **OS version shown:** enter the 4 characters the unit will show as its OS version, for example `TS10`.
6. **Build firmware**, then download the `.syx` and the build manifest beside it. Keep the manifest with the `.syx`.

### 2.4 Build on the command line

You need Python 3.9 or newer and a copy of elekloader ([elekloader's INSTALL.md](https://github.com/elekloader/elekloader/blob/main/docs/INSTALL.md#from-source-on-any-system)). From the elekloader folder:

```bash
python -m elekloader.patch --stock Analog-Rytm_MKII_OS1.74.syx \
  --mod core-ar2-0.34.elemod --mod smpl-machines-0.8.elemod --mod temposlice-1.1.elemod \
  --out temposlice.syx --version TS11
```

- **Check first:** the same command with `--check` in place of `--out ... --version ...` only checks that the mods combine.
- **`--version`** is the 4 characters the unit shows as its OS version.
- **Keep the lockfile.** The build writes `analog-rytm-mk2.lock.json` next to the output. It records where TempoSlice's per-sound data sits in your projects. Build later versions into the same folder (or pass `--lockfile`) so projects you saved keep reading. If it is lost, `--lockfile-from temposlice.syx` gets it back from your last build.
- **Installed with pip,** the command is `elekpatch` instead of `python -m elekloader.patch`.

### 2.5 Install with TELOS

TELOS is elekloader's on-unit mod store: you flash it once, then send mods to the unit over USB and switch them on and off there, with no new firmware for each change. Full details: [elekloader's TELOS.md](https://github.com/elekloader/elekloader/blob/main/docs/TELOS.md).

1. **Build TELOS.** Open the [Mod Shop's TELOS page](https://elekloader.github.io/shop/#telos), pick the Analog Rytm MKII, drop in the stock OS file and press **Add TELOS to your build**. Use TELOS 0.6 or later and core-ar2 0.34 or later. Build and download the `.syx`. TempoSlice and smpl-machines don't go into this build.
2. **Flash it** as in [2.6](#26-flash).
3. **Send the mods.** Close Transfer and Overbridge first, since they hold the USB port, and set the unit's **USB CONFIG** to include MIDI. Send both `smpl-machines` and `temposlice`; TempoSlice needs smpl-machines loaded too. Either:
   - **in the browser:** open the [TELOS view](https://elekloader.github.io/elekloader/#telos) in Chrome or Edge, connect to the Rytm, and drop in both files; or
   - **on the command line:** `pip install git+https://github.com/elekloader/telos`, then
     `telos unit --device analog-rytm-mk2 add smpl-machines-0.8.elemod temposlice-1.1.elemod`.
4. **Switch them on:** in the SETTINGS > GLOBAL > MODS (TELOS) menu, set both to ON, then **APPLY & RESTART**.
5. **Check:** after the restart both mods show ON in the MODS menu (an `E` code means it was refused), and TEMPO SLC is in the sample machine list ([3](#3-selecting-the-machine)).

- **Updating:** send the new `.elemod` over the old one, then **APPLY & RESTART**.
- **Skipping mods once:** hold **[NO]** while powering on to start without the loaded mods. They come back on the next normal start.
- **Projects:** a project remembers which mods were running when it was saved. Loading a project saved with other mods asks "LOAD PROJECT MODS?".

### 2.6 Flash

1. **Connect** the Rytm over USB and open Elektron Transfer.
2. **Select** the unit and press **Connect**.
3. **Drag** the `.syx` onto **Drop files here**.
4. **Press [YES]** on the unit.

Don't turn the unit off until the update is done. Afterwards the SETTINGS > SYSTEM menu shows the version you entered.

### 2.7 Back to stock

Send `Analog-Rytm_MKII_OS1.74.syx` the same way. If a custom OS will not start, hold **[FUNC]** while powering on, press **[TRIG 4]** (OS UPGRADE), and send the stock file over DIN MIDI into the unit's MIDI IN with Transfer's "OS Upgrade via device startup menu" mode. USB MIDI does not work from the startup menu.

Projects saved while running stock OS lose TempoSlice's data ([13](#13-what-is-stored-and-where)).

### 2.8 Build the .elemod files from source

You can build TempoSlice's `.elemod`, and the core and smpl-machines it is built against, from this repository instead of downloading them. Do this if any of the three isn't available as a release.

You need:

- **Linux, macOS, or Windows with WSL**, with `bash`, `git` and Python 3.9 or newer.
- **The m68k cross toolchain** (`m68k-linux-gnu-gcc` and binutils). elekloader's [ADAPTING.md](https://github.com/elekloader/elekloader/blob/main/docs/ADAPTING.md) says how to get it. On Debian or Ubuntu: `sudo apt install gcc-m68k-linux-gnu binutils-m68k-linux-gnu`.
- **The stock OS file** `Analog-Rytm_MKII_OS1.74.syx`.

Then:

```bash
git clone https://github.com/Iced-Cream/rytm2-temposlice
cd rytm2-temposlice
tools/build.sh /path/to/Analog-Rytm_MKII_OS1.74.syx
```

- **What it does:** clones elekloader (the repo and branch named in the `ELEKLOADER` file, upstream main) into `.elekloader/`, builds core-ar2, smpl-machines and temposlice into `out/`, lints TempoSlice and checks that the three combine. It prints the sha256 of the TempoSlice `.elemod`.
- **A firmware file in the same step:** `tools/build.sh /path/to/Analog-Rytm_MKII_OS1.74.syx --patch out/temposlice.syx TS11` also builds `out/temposlice.syx` with TS11 as its version, and keeps `out/analog-rytm-mk2.lock.json` for the next build.
- **Your own elekloader checkout:** set `ELEKLOADER_DIR=/path/to/elekloader` to build against it instead.
- **Host tests:** `make -C tests test` runs TempoSlice's tests on your computer, with no stock file needed.
- **Never committed:** your stock file, the `.syx` and the `.elemod` files stay out of the repository.

---

## 3. Selecting the machine

- **SMPL MACH row:** in the sound setup menu, set **SMPL MACH** to TEMPO SLC. The value DEFAULT is stock's sample playback.
- **Machine list:** **[TRK]** + **[SMPL]** opens the SMPL page with the sample machine list over it, from any page, the way **[FUNC]** + **[SRC]** opens the SRC machine list. TEMPO SLC is in the SLICE group, marked with a cleaver icon. **[YES]** picks a machine; **[NO]** or a page key closes the list.
- **Per sound:** the machine belongs to the sound, so it is saved with the kit and follows sound locks.
- **A new TEMPO SLC sound** starts with **LEN** +1, and **SLC** on AUTO: on a TRIG track that plays and shows slice 1 ([5](#5-slc-auto)).
- **Switching back to DEFAULT** returns the sound to stock playback at once, also while it plays.
- **Unsliced samples:** picking an unsliced sample for a TEMPO SLC sound asks "SLICE SAMPLE?" ([10.1](#101-opening-and-closing)).

---

## 4. The SMPL page

Page 1 keeps stock's layout and knob order.

| Knob | Label | What it is |
|---|---|---|
| ***DATA ENTRY A*** | **TUN** (**VSP** with varispeed on) | Stock tune, -24 to +24 |
| ***DATA ENTRY B*** | **FIN** | Stock fine tune, -64 to +63 |
| ***DATA ENTRY C*** | **BR** | Stock bit reduction |
| ***DATA ENTRY D*** | **SMP** | Stock sample slot. Shows the slot number, or OFF |
| ***DATA ENTRY E*** | **SLC** (**EUC** on a **EUCLIDEAN MODE** track) | Which slice plays: 1 to the slice count, or AUTO on a **EUCLIDEAN MODE** track |
| ***DATA ENTRY F*** | **LEN** | How many slices play: -63 to +63 |
| ***DATA ENTRY G*** | **LOP** | Stock loop |
| ***DATA ENTRY H*** | **LEV** | Stock level |

**SLC** and **LEN** take the place of stock's **STA** and **END**, so they store with the sound and take parameter locks, slides, scenes, performances, the LFO and MIDI CC like any stock knob. LFO, velocity and aftertouch destination lists name them **SLC** and **LEN** on a TEMPO SLC sound.

### 4.1 SLC

- **Values on a TRIG track:** 1 up to the slot's slice count (at most 64). The trig plays that slice.
- **Values on a EUCLIDEAN MODE track:** AUTO, then 1 up to the cut count ([6](#6-euclidean-mode-tracks)).
- **Past the last slice:** a stored value above the slice count (from a lock, MIDI, or another sample) is kept and plays nothing. The next turn of the knob snaps it into range.
- **Turn feel:** **SLC** turns like stock's **MUL** knobs, 3 encoder counts a step.
- **MIDI CC:** one CC step is one slice. **SMP**, **SLC** and **LEN** skip stock's parameter smoothing, so a CC jump lands at once.

### 4.2 LEN

- **+n** plays n slices forward from **SLC**'s slice. The default is +1.
- **-n** plays n slices backwards, ending at **SLC**'s slice start. **LEN** -1 plays that one slice reversed.
- **0** plays nothing.
- **Range:** minus to plus the slot's slice count, at most 63 either way. A stored value past that plays as the limit and snaps on the next turn.
- **Ends of the sample:** a span never wraps. Forward it stops at **END**, backwards at **STRT**.

### 4.3 LOP

With **LOP** on, the span loops for the trig's length (backwards for a negative **LEN**). While it loops on a TRIG track:

1. **SLC turned:** the new slice takes over at the next loop point.
2. **LEN changed, same sign:** the loop end moves at once. If the playhead is already past it, the loop restarts at once.
3. **LEN sign flipped:** waits for the loop point, then loops the other way.
4. **LEN 0, another SMP, or SLC past the last slice:** waits for the next trig.

With **LOP** off nothing changes mid-note. On **EUCLIDEAN MODE** tracks, changes made mid-note wait for the next trig.

### 4.4 A sample with no saved entry

A TEMPO SLC sound whose sample has no saved entry plays the whole sample as one slice, and **SLC** is ignored. A sample lock onto an unsliced slot therefore still sounds.

### 4.5 Joins and restarts

- **Joins:** when a trig's slice starts where the slice already playing has reached (back-to-back slices, or a slice that starts inside a longer one still playing), playback carries on without stock's end fade, so the slices join without a dip or click. This holds for forward slices of the same sample with **LOP** off.
- **Restarts:** the same slice trigged again, or a trig that jumps elsewhere in the sample, restarts the voice. The old note fades out over stock's usual short ramp before the new slice starts, also when it jumps back (the wrap from the last slice to the first, or a locked earlier slice).
- **Gaps:** if the next trig is muted or missing, the slice stops at its own end.

### 4.6 Page 2 (waveform)

Page 2 is stock's waveform view with TempoSlice's markers:

- **Range shown:** for a sample with a saved entry, only **STRT** to **END**, filling the width. An unsliced sample shows whole.
- **Fixed slice:** a dotted start line at **SLC**'s slice, a dotted end line where **LEN** ends, white bars along the top and bottom between them, and a solid playhead that moves while the voice plays. **LEN** 0 shows no end line and no bars.
- **AUTO:** waveform and moving playhead only, no lines or bars.
- **EUCLIDEAN MODE track with a fixed segment:** that segment's start and end lines and bars.
- **In step with the knobs:** lines and bars move with the **SLC** and **LEN** values, also mid-loop. The playhead shows what is sounding.
- **While samples load:** if page 2 is entered before the sample has loaded, the waveform appears only after a parameter is touched, as on stock.

---

## 5. SLC AUTO

AUTO is only on **EUCLIDEAN MODE** tracks, where it plays the part of the sample that belongs at each event's step ([6](#6-euclidean-mode-tracks)). On a TRIG track a fixed slice per trig, or **PRINT** ([11](#11-print-slices-to-steps)), plays a loop straight through.

- **AUTO is stored as 0** and is the default, so a fresh TEMPO SLC sound starts on AUTO on a **EUCLIDEAN MODE** track.
- **A stored 0 on a TRIG track** (**EUCLIDEAN MODE** turned off, FREEZE TRACK, a copied sound, or a sound saved on AUTO) plays and shows slice 1, and snaps to 1 on the next turn.
- **AUTO's place on the knob:** at the left end, for the knob, MIDI CC and the LFO alike.

---

## 6. EUCLIDEAN MODE tracks

With stock's **EUCLIDEAN MODE** on for a track, TEMPO SLC cuts the sample at the Euclidean pulses in place of the **DIV** grid. There is no extra switch: it follows the stock setting.

- **Cuts:** the union of generator 1's and generator 2's pulses, whatever **OP** is, at most 64. Segment n runs from cut n to cut n+1. The last runs to the track end.
- **Which segments sound:** **OP** decides. A cut that is also a sounding event plays. The others (XOR overlaps, AND and SUB removals) stay silent.
- **Timing:** step 1 is **STRT**. Steps convert to sample time with the saved **TEMPO** and the track's scale. Sample past the track end is never heard. Events past the sample's end are silent.
- **AUTO** (the default): each event plays its own segment, so the loop plays straight through, gated by the Euclidean pattern. It follows **PL1**, **PL2**, **RO**, **TRO**, **OP** and length changes live.
- **Fixed segment n:** plays segment n. The knob's label reads **EUC**. The range is AUTO to the cut count. Higher stored values are silent and snap on the next turn.
- **LEN:** counts segments the way it counts slices elsewhere.
- **Toggling EUCLIDEAN MODE while playing** reaches the next trigs within about 50 ms.
- **Track length:** in NORMAL scale mode the pattern length is used, in ADVANCED the track's own.

### 6.1 FREEZE TRACK

Stock's FREEZE TRACK (holding **[FUNC]** while turning **EUCLIDEAN MODE** off) bakes the Euclidean events into trigs. On a TEMPO SLC track, **SLC** and **LEN** are then rewritten on each baked step so it sounds as close to before as a **DIV** grid allows:

1. **Segment starting on a DIV line:** becomes that **DIV** slice.
2. **Segment starting off a DIV line:** takes the **DIV** slice at or just before its start, with **LEN** running to its end.
3. **Length:** **LEN** is the segment's length in **DIV**s, rounded up, at most 63. The next trig cuts it.
4. **Locks:** **SLC** and **LEN** are written as locks only where they differ from the sound's values.
5. **No lock room:** the freeze is plain stock, with no message.
6. **Past slice 64:** a segment that would need a slice past 64 stays as stock baked it.

An exact match is not always possible, because Euclidean segments can start off the **DIV** grid.

---

## 7. Varispeed

**[FUNC]** + pressing ***DATA ENTRY A*** on the SMPL page toggles varispeed (**VSP**) for a TEMPO SLC sound.

- **What it does:** the sample plays at the tempo in use (pattern or global) divided by the slot's saved **TEMPO**. Pitch and length change together, so printed slices keep filling their steps when the tempo changes.
- **On top of pitch:** every stock pitch source still applies: **TUN**, **FIN**, their locks, the LFO, the trig or MIDI note. **TUN** and **FIN** keep their values when it is toggled.
- **Feedback:** the header shows "VARISPEED ON" or "VARISPEED OFF" while the knob is held and for 0.5 s after. ***DATA ENTRY A***'s label reads **VSP** while it is on. With **[FUNC]** held, ***DATA ENTRY A*** shows VARI, or TUNE while varispeed is on ([8](#8-knob-actions)).
- **Follows tempo live:** a tempo change reaches playing notes within about 50 ms.
- **Per sound:** one setting per sound, saved with the kit. It can't be locked or modulated.
- **No saved entry:** **[FUNC]** + pressing ***DATA ENTRY A*** does nothing on a sample with no saved entry. A sound with **VSP** on whose **SMP** points at an unsliced slot plays at normal pitch, and follows tempo again on a sliced slot.
- **SMP locks:** a trig locked to another sliced slot plays at that slot's ratio.
- **Range:** speed-up is capped at 4x. Track scale is not part of the ratio.
- **With a trig or pad held,** **[FUNC]** + pressing ***DATA ENTRY A*** is stock's.

---

## 8. Knob actions

Four knobs have an action when pressed with **[FUNC]** held. All four work on SMPL pages 1 and 2 with no trig or pad held. ***DATA ENTRY E***, ***DATA ENTRY F*** and ***DATA ENTRY G*** need the track's sound to be on TEMPO SLC.

| Keys | Word with [FUNC] held | Header | Action |
|---|---|---|---|
| **[FUNC]** + press ***DATA ENTRY A*** | VARI (TUNE with varispeed on) | "VARISPEED ON" / "VARISPEED OFF" | Toggles varispeed ([7](#7-varispeed)) |
| **[FUNC]** + press ***DATA ENTRY E*** | EDIT | none | Opens the slice editor |
| **[FUNC]** + press ***DATA ENTRY F*** | TMPO | "TEMPO ALIGNED" | Sets the tempo in use to the slot's saved **TEMPO** |
| **[FUNC]** + press ***DATA ENTRY G*** | PRNT | "PRINT SLICES" | Quick **PRINT** from the saved entry ([11.4](#114-quick-print)) |

- **The words:** while **[FUNC]** is held on SMPL page 1 of a TEMPO SLC sound, ***DATA ENTRY A***, ***DATA ENTRY E***, ***DATA ENTRY F*** and ***DATA ENTRY G*** show their word in place of the knob, centred in the space the knob and its label take, with the label hidden. A knob being turned shows as usual. Page 2 shows no words.
- **"TEMPO ALIGNED"** rounds to 0.1 BPM and asks nothing. With no saved entry, or with the tempo coming from an external clock, it does nothing. If stock's TEMPO menu popup is open, its value updates in place.
- **Headers** stay while the knob is held and clear 0.5 s after release.
- **Other [FUNC] + presses** (***DATA ENTRY B***, ***DATA ENTRY C***, ***DATA ENTRY D***, ***DATA ENTRY H***) are stock's.

---

## 9. The TMPOSLICE menu

The sound setup menu has a **TEMPOSLICE** row below **SMPL MACH**, on every sound. It opens a submenu, the TMPOSLICE menu, with two rows:

1. **SLICE EDITOR:** opens the editor on the sound's **SMP** slot. With no sample it shows "NO SAMPLE / LOADED TO SOUND".
2. **AUTO-DETECT:** a checkbox, ticked by default. When ticked, opening the editor on a sample that has no tempo yet and no kept **DETECT** list runs **DETECT** at once and sets **TEMPO** to its top pick. A sample with a tempo (a saved entry's, or one another mod set, [13](#13-what-is-stored-and-where)) opens on that **TEMPO** and **DETECT** doesn't run: press **[UP]** in the editor to run it. The tick is saved per GLOBAL slot.

---

## 10. The slice editor

A full-screen view, used with the pattern stopped. You set tempo, division, start and end, check slices by ear, then save.

### 10.1 Opening and closing

Ways in:

1. **Menu:** **SLICE EDITOR** in the TMPOSLICE menu.
2. **Knob action:** **[FUNC]** + pressing ***DATA ENTRY E*** on the SMPL page.
3. **Prompt:** **[YES]** to "SLICE SAMPLE?".

"SLICE SAMPLE?" appears when an unsliced sample is picked in the sample list for a TEMPO SLC sound, or when a sound with an unsliced sample is switched to TEMPO SLC. **[YES]** opens the editor, **[NO]** leaves the sample playing as one slice. It appears once the menu closes, with the pattern stopped. Locks, the LFO, MIDI, and kit or pattern changes never raise it. It closes itself as **[NO]** if it stops applying (slot, machine, track or kit changed, the sample got sliced, or the pattern started). While a TempoSlice question is up, knob turns and presses do nothing and **[PLAY]** is ignored, as under stock's own Y/N windows.

- **Pattern playing:** opening asks "STOP THE PATTERN / AND EDIT SLICE? Y/N". **[YES]** stops the pattern and opens the editor.
- **[NO]** closes. With unsaved changes it asks "SAVE CHANGES?", where **[YES]** saves and closes.
- **[FUNC]** + **[NO]** discards and closes.
- **[FUNC]** + pressing ***DATA ENTRY E*** closes like **[NO]**.
- **After closing** you are back on the page the editor was opened from.

### 10.2 Screen

- **Top row:** **TEMPO**, **DIV**, **STRT**, **END** over ***DATA ENTRY A*** to ***DATA ENTRY D***. **TEMPO** and **DIV** show their values beneath. **STRT** and **END** show (C) and (D).
- **Slice fraction:** between **DIV** and **STRT**, the selected slice number over the count of whole slices.
- **Waveform box:** the whole sample. **STRT** to **END** is drawn inverted, outside it is black. Ticks above the box mark each whole slice's start and the last one's end. A line joins the selected slice's two ticks.
- **Leftover:** audio between the last whole slice and **END** is inverted but has no tick. It belongs to no slice.
- **Hints:** "DETECT" with "[UP]" or "(E)" beneath, "ALIGN" with "(F)" beneath, "Y: SAVE" or "Y: PRINT", "N: CLOSE", "Fn+Y: PREVIEW". On screen, square brackets mean a key and round brackets a knob.
- **TEMPO display:** one decimal, or two when the tempo is off a 0.1 step (after **DETECT** or **ALIGN**).

### 10.3 Knobs

| Knob | Parameter | Behaviour |
|---|---|---|
| ***DATA ENTRY A*** | **TEMPO** | 1 BPM a step, 0.1 with **[FUNC]** held. 30.0 to 300.0 |
| ***DATA ENTRY B*** | **DIV** | 1/1, 1/2, 1/4, 1/8, 1/16, 1/32 and 1/1T, 1/2T, 1/4T, 1/8T, 1/16T. Default 1/1. Turns like **MUL** |
| ***DATA ENTRY C*** | **STRT** | Where slice 1 starts. 1/128 of the sample a step. With **[FUNC]**, one slice length a step |
| ***DATA ENTRY D*** | **END** | Where playback stops. 1/128 of the sample a step. With **[FUNC]**, one slice boundary a step, counted from **STRT** |
| ***DATA ENTRY E*** | **DETECT** list | With a **DETECT** list kept, steps through its tempos in tempo order. With none, works like ***DATA ENTRY A***. Pressed, works like **[UP]** |
| ***DATA ENTRY F*** | **ALIGN** | Steps to the next tempo above or below that makes **STRT** to **END** a whole number of 4/4 bars, 30 to 300 BPM |
| ***DATA ENTRY G***, ***DATA ENTRY H*** | none | Nothing |

- **STRT and END limits:** **STRT** starts at the sample's start, **END** at its end. **END** always stays after **STRT**, and neither pushes the other. **TEMPO** and **DIV** never move them.
- **[FUNC] on END from a leftover:** the first step back lands on the last whole slice's end, trimming the leftover.
- **Slice count:** the whole slices from **STRT** that fit before **END**, at most 64 (64 x 1/16 is 4 bars). A last slice that overruns **END** by under 2 % of a slice still counts and plays to **END**.
- **No whole slice:** the fraction shows 0 over 0, there are no ticks, the preview keys do nothing, and **[YES]** refuses with "NO WHOLE / SLICES".
- **Selection:** if the count drops below the selected slice, the selection moves to the new last slice.

### 10.4 Keys

| Key | Action |
|---|---|
| **[YES]** | **SAVE**. Once the screen matches the saved entry, **PRINT** ([11](#11-print-slices-to-steps)) |
| **[FUNC]** + **[YES]** | Preview the selected slice |
| **[LEFT]**, **[RIGHT]** | Select the previous or next slice, silently. Held, they scroll and stop at the first and last slice |
| **[TRIG 1–16]** | Select and preview that slice on the current page of 16 |
| **[PAGE]** | Next page of 16 slices, selecting its first slice. Wraps after the last page |
| **[UP]** | **DETECT**. With a list kept, sets **TEMPO** to its top pick |
| **[DOWN]** | Nothing |
| **[NO]** | Close ("SAVE CHANGES?" if unsaved). During **DETECT**, cancels it |
| **[FUNC]** + **[NO]** | Discard and close |
| **[PLAY]**, **[REC]** | Ignored |
| **[STOP]** | Works as on stock, only when no other key is down |

- **SAVE** writes the slot's entry, shows "SAVED" for 1.5 s and keeps the editor open. Any change to **TEMPO**, **DIV**, **STRT** or **END** flips **[YES]** back to **SAVE**. Turning back to the saved values shows **PRINT** again.
- **Preview** plays the slice through the current track's own sound (filter, amp, FX). A solid playhead moves through the slice. Another **[TRIG]** key cuts the first and plays its own.
- **<PATTERN PAGE> LEDs** follow the slice pages: the selected slice's page bright, other pages that hold slices dim, pages past the last slice dark.
- **[TRIG] keys never toggle TRIG MUTES** or step trigs while the editor is open. GRID and STEP RECORDING are switched off while it is open and restored on close.
- **Info boxes** ("SAVED", "PRINTED" and so on) clear on any key press, and the key then acts.
- **MIDI start** while the editor is open closes it with "PATTERN STARTED / EDITOR CLOSED". Unsaved edits are lost.

### 10.5 DETECT

**DETECT** estimates the sample's tempo.

- **What it analyses:** the whole sample (up to its first 41 s), wherever **STRT** and **END** are, in the range 60 to 200 BPM.
- **While it runs:** a "DETECTING TEMPO" box with progress. **[NO]** cancels and changes nothing.
- **Result:** **TEMPO** is set to the top pick. A list of other likely tempos is kept (halves, doubles and other strong candidates).
- **Bar lengths first:** a candidate that makes the sample a whole 1, 2, 4, 8, 16 or 32 bars goes first.
- **Stepping the list:** ***DATA ENTRY E*** steps through the candidates in tempo order. **[UP]** or a press of ***DATA ENTRY E*** jumps back to the top pick.
- **Kept with the project:** each slot's list is saved with the project, so **DETECT** runs once per sample. A new file in the slot drops it.
- **Failures:** "TOO SHORT / TO DETECT", or "NO TEMPO FOUND".
- **Half or double:** like any tempo detector it can't always tell 80 from 160 BPM. That is what the candidate list is for.

### 10.6 ALIGN

**ALIGN** treats **STRT** to **END** as a loop of whole 4/4 bars and sets **TEMPO** to fit. ***DATA ENTRY F*** steps to the nearest fitting tempo above or below the current one, between 30 and 300 BPM, and stops at the ends. It needs no **DETECT**.

---

## 11. PRINT: slices to steps

**PRINT** writes the saved slices onto the current track so the loop plays straight through at the slice tempo. It works with the pattern stopped or playing.

### 11.1 On a TRIG track

1. **Machine check:** if the track's sound isn't on TEMPO SLC, it asks "SET SMPL MACHINE / TO TEMPO SLC? Y/N". **[YES]** sets it and carries on.
2. **Division check:** if **DIV** is finer than one step at the track's scale, it refuses with "DIV FINER / THAN SCALE".
3. **Lock room check:** if the pattern has no lock room, it refuses with "LOCKS FULL".
4. **Question:** "PRINT SLICES TO STEPS? Y/N". When not every slice fits, a line ("n OF m SLICES") is added.
5. **Clear:** the track's trigs and locks are cleared from step 1 to the track length or the last step written, whichever is later. Later steps are left alone.
6. **Write:** one note trig per slice at the step where the slice starts, from step 1, at the track's scale. Each carries an **SLC** lock only. Triplet **DIV**s land on the nearest step plus micro timing.
7. **Trig length:** the TRIG MENU's **LEN** is set to **DIV**'s length in steps.
8. **Tempo:** "CHANGE TEMPO?" offers to set the tempo in use (pattern or global) to the slice **TEMPO**, rounded to 0.1 BPM. It is skipped when they already match or the tempo comes from an external clock.
9. **Done:** "PRINTED" shows. When it clears, the editor closes back to where it was opened from.

- **Track length** is not changed and is not a limit: slices are written up to step 64, and those past the track's end play once the track is lengthened. Only slices past step 64 are dropped.
- **Every refusal** leaves the pattern untouched.
- **Printed locks start at the slice point,** so swing shifts them.

### 11.2 On a EUCLIDEAN MODE track

1. **Event check:** with no sounding trig events (**PL1** and **PL2** both 0, or **OP** removing everything), it refuses with "NO TRIG EVENTS TO / PRINT LOCKS ONTO".
2. **Question:** "PRINT SLICES / TO PULSES? Y/N". **[NO]** cancels.
3. **Write:** each sounding event gets an **SLC** lock for the segment AUTO would play there. **SLC** locks on later steps up to 64 are cleared. Trigs, other locks and the sound's own **SLC** are untouched.
4. **Tempo and done:** "CHANGE TEMPO?" and "PRINTED", as on a TRIG track.

- **PL values are never changed.**
- **The locks keep their numbers** if **PL1**, **PL2**, **RO** or the length change later, so print again after changing the pattern.

### 11.3 What PRINT never does

It doesn't change track length, **PL1** or **PL2**, or any lock other than **SLC**. Lengthening a printed track later copies pages as stock does; there is no "extend print".

### 11.4 Quick PRINT

On the SMPL page, **[FUNC]** + pressing ***DATA ENTRY G*** runs **PRINT** from the slot's saved entry with the same questions, shown when the knob is released.

- **Header:** "PRINT SLICES" on every press.
- **No saved entry:** "NO SAVED SLICE / TO PRINT".
- **Already printed:** if the track already holds exactly what **PRINT** would write, nothing is rewritten. If only the tempo differs, it goes straight to "CHANGE TEMPO?". If both match, nothing happens.

---

## 12. Messages and questions

| Text | When |
|---|---|
| "SLICE SAMPLE?" | An unsliced sample reached a TEMPO SLC sound |
| "STOP THE PATTERN / AND EDIT SLICE? Y/N" | Editor opened while playing |
| "SAVE CHANGES?" | **[NO]** with unsaved changes |
| "PRINT SLICES TO STEPS?" | **PRINT** on a TRIG track |
| "PRINT SLICES / TO PULSES? Y/N" | **PRINT** on a **EUCLIDEAN MODE** track |
| "SET SMPL MACHINE / TO TEMPO SLC? Y/N" | **PRINT** on a sound not on TEMPO SLC |
| "CHANGE TEMPO?" | After **PRINT**, when tempos differ |
| "SAVED", "PRINTED" | Done |
| "SAVE FAILED" | The entry could not be written |
| "NO SAMPLE / LOADED TO SOUND" | Editor opened with **SMP** empty |
| "NO WHOLE / SLICES" | **[YES]** with less than one slice between **STRT** and **END** |
| "NO SAVED SLICE / TO PRINT" | Quick **PRINT** with no saved entry |
| "DIV FINER / THAN SCALE" | **PRINT** with **DIV** shorter than a step |
| "LOCKS FULL" | **PRINT** with no lock room |
| "NO TRIG EVENTS TO / PRINT LOCKS ONTO" | Euclidean **PRINT** with nothing sounding |
| "DETECTING TEMPO" | **DETECT** running |
| "TOO SHORT / TO DETECT", "NO TEMPO FOUND" | **DETECT** failed |
| "NO TRACK" | Preview found no active track |
| "PATTERN STARTED / EDITOR CLOSED" | MIDI start with the editor open |
| "TEMPO ALIGNED", "PRINT SLICES", "VARISPEED ON", "VARISPEED OFF" | Knob action headers |

---

## 13. What is stored, and where

| Data | Kept per | Notes |
|---|---|---|
| **TEMPO** | Project sample slot | Kept by smpl-machines as the sample's tempo, shared with other mods |
| Saved entry: **DIV**, **STRT**, **END** | Project sample slot | Also keeps the sample's length as a check |
| **DETECT** list | Project sample slot | Saved with the project |
| Machine choice and varispeed | Sound | Saved with the kit |
| **AUTO-DETECT** tick | GLOBAL slot | Each GLOBAL slot has its own |

- **The tempo is shared.** smpl-machines keeps one tempo per sample slot, and TempoSlice saves its **TEMPO** there, so other sample machines can read it. Another mod can also set it: the saved entry then follows the new tempo. A sample whose tempo another mod set, with no saved entry of TempoSlice's, still plays as one slice, and the slice editor opens on that tempo.
- **Slices belong to the sample slot,** not the sound. Every sound that plays the slot shares them. +Drive samples are covered once loaded into a slot.
- **Removing slices:** a slot that is cleared or gets a different sample loses its entry. There is no separate un-slice action.
- **Printed patterns** are ordinary trigs and **SLC** locks, stored by stock.
- **Not in dumps:** TempoSlice's data is kept by the mod, beside the project. It does not travel in SysEx or Transfer dumps or the +Drive sound library, and a project saved on stock OS loses it.
- **Samples changed outside TempoSlice:** a slot changed while running stock OS, or a build without TempoSlice, keeps its old entry if the new sample has the same length.

### 13.1 Projects saved with TempoSlice 1.0

TempoSlice 1.0 kept the **TEMPO** itself. TempoSlice 1.1 copies it into smpl-machines' tempo when a project loads, for each sample whose 1.0 entry still matches it and that has no tempo there yet. Nothing else changes: the project is not marked as changed, and 1.0's copy stays in the project. Save the project once to keep the copied tempos; until then the copy is simply made again at each load. A later version stops reading 1.0's copy.

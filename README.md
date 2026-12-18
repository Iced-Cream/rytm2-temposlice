# TempoSlice

![TEMPO SLC's SMPL page 2: the sample's waveform with the played span](docs/images/smpl-page-2.png)

TempoSlice is an elekloader mod for the Elektron Analog Rytm MKII. It adds TEMPO SLC, a sample machine that cuts a sample into equal slices on a tempo grid.

- **Slice by tempo:** set the sample's tempo and a division (1/1 to 1/32, triplets included) and the sample is cut into up to 64 slices.
- **Lock any slice:** **SLC** and **LEN** are ordinary parameters, so they take parameter locks, slides, scenes, performances, the LFO and MIDI CC.
- **Slice editor:** a full-screen editor with tempo detection, bar alignment and slice preview.
- **Print:** writes the slices onto a track as locked trigs, or onto a **EUCLIDEAN MODE** track's pulses.
- **Varispeed mode:** pitch and length follow the tempo, so slices keep filling their steps when you change it.

Version 1.0. Needs Analog Rytm MKII OS 1.74, core-ar2 0.34 or later and smpl-machines 0.6 or later.

## A quick look

**TEMPO SLC.** Reached via smpl-machines' machine menu, by pressing **[TRK]** + **[SMPL]** from any page.

![TEMPO SLC in smpl-machines' machine menu](docs/images/machine-list.png)

**The SMPL page.** **SLC** picks the slice and **LEN** sets how many slices play from it (negative plays backwards). **LOP** loops the played span for the trig's length.

![SMPL page 1 of a TEMPO SLC sound](docs/images/smpl-page.png)

**The slice editor.** Set **TEMPO** and **DIV** by hand, or let **DETECT** find the tempo and **ALIGN** fit it to whole bars. **STRT** trims the start, **END** keeps fewer slices, and the **[TRIG]** keys or **[FUNC]** + **[YES]** preview slices.

![The slice editor after DETECT](docs/images/slice-editor.png)

**Print.** Once the slices are saved, **PRINT** writes one locked trig per slice onto the track.

!["PRINT SLICES TO STEPS?" popup](docs/images/print.png)

## Knob actions

Hold **[FUNC]** on SMPL page 1 of a TEMPO SLC sound and the knobs with actions show their names. Press the knob with **[FUNC]** held to use it.

![SMPL page 1 with [FUNC] held](docs/images/func-shortcuts.png)

- ***DATA ENTRY A***, **VARI:** turns varispeed on, so pitch and length follow the tempo. Pressing it again turns it off.
- ***DATA ENTRY E***, **EDIT:** opens the slice editor for the sound's sample.
- ***DATA ENTRY F***, **TMPO:** sets the tempo in use (pattern or global) to the sample's saved **TEMPO** and shows "TEMPO ALIGNED". Does nothing when tempo is externally synced.
- ***DATA ENTRY G***, **PRNT:** prints the saved slices onto the track.

## Euclidean Mode

Turn on stock's **EUCLIDEAN MODE** on a track and TEMPO SLC cuts the sample at the euclidean pulses instead of by **DIV**.

![EUC set to AUTO on a Euclidean track](docs/images/euc-auto.png)

- **EUC** (replaces **SLC**) selects which sample segment plays.
- AUTO (the default) plays the part of the sample that belongs at each event's step. It follows **PL1**, **PL2**, **RO**, **TRO**, **OP** and the track length live.
- **PRINT** asks "PRINT SLICES TO PULSES?" and writes one **EUC** lock per event.
- Pulses that don't produce events (due to the XOR, AND and SUB operators) don't produce any sound.

## No ready-made firmware

This repository does not distribute firmware. You build your own from Elektron's stock OS file, which never leaves your computer. The [manual](docs/manual.md#2-install) covers building in the web builder and on the command line, installing with TELOS, and building the `.elemod` files from source.

Flashing a modified OS is at your own risk. The bootloader is never changed, so the stock OS file always puts the unit back.

## Documentation

- [Manual](docs/manual.md): install, every feature, every message.

## Reporting a problem

Open an issue with the OS version your unit shows, the mods in your build, and what you did just before it happened.

## License

GPL-2.0-or-later (it builds against elekloader's SDK headers). See [LICENSE](LICENSE).

**DETECT** is built from published methods: E. D. Scheirer, "Tempo and beat analysis of acoustic musical signals" (1998), and D. P. W. Ellis, "Beat tracking by dynamic programming" (2007).

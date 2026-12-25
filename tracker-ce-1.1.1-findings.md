# Tracker CE 1.1.1 (original Tracker): review findings

Reviewed: the 1.1.1 source, tag `v1.1.1`, commit `767e39f`. The supplied `.ptf` contains the same build ID, so this is the code in that file. Most of `core/` is shared, so many findings also apply to Tracker+ and Mini.

**How sure is each finding?**

- **Reproduced**: the real function was compiled on a PC and gave the wrong result.
- **Read**: follows directly from the code, not executed.
- **Likely**: needs a hardware test to confirm.

Nothing here was run on a Tracker. Coverage: project saving, importers, WAV conversion, sequencer timing, MIDI, sample playback. Items 29 onward cover the screens and workflow. Not reviewed in depth: granular engine, reverb/delay, USB audio, sample-editor effects, performance mode.

---

## Priority 1: can lose work

### 1. A failed pattern copy is reported as a successful save (Read)
`core/FileManager/ProjectSave.cpp:227-230`

`copyPaterns()` returns `true` for errors. The old pattern file is deleted before the copy starts, so a full or failing card can lose a pattern while the save reports success.

**Fix:** call `operationError()` on `fileTransferError` and above, as the instrument copy does.

### 2. After a failed save, the project counts as saved (Read)
`core/FileManager/WorkspaceProjectSave.cpp:171`

The "not saved" flag is cleared before files are copied to the project folder, and an error does not restore it. Choosing New or Open then skips the "save first?" prompt, and New wipes the workspace.

**Fix:** clear the flag only in `saveProjectFinish()`; set it again in `operationError()`.

### 3. Streamed samples can be silently cut short on save (Read)
`core/FileManager/ProjectSave.cpp:472-494`

A read or write error leaves the copy loop, and the function still returns success. It then points the stream at the damaged copy.

**Fix:** if `remaining > 0` after the loop, delete the partial file and report the error.

### 4. Saves delete the good file before writing the new one (Read)
`fileTransfer.cpp` (`copyFile`, `saveMemoryToFile`), `fileManagerPattern.cpp:303`

Losing power in between leaves a missing or empty file. A comment in `fileManagerPattern.cpp` acknowledges this case.

**Fix:** write to a temporary name, sync, rename the old file to `.bak`, rename the new one, delete `.bak`. Recover `.bak` files at boot.

### 5. Save As over an existing project keeps its old patterns (Read)
`core/FileManager/ProjectSave.cpp:116-172, 191-233`

The old `instruments` folder is emptied but `patterns` is not. Pattern numbers absent from the new project survive from the old one and load with it.

**Fix:** on a non-incremental save, remove target patterns that have no source file.

### 6. A failed pattern write is not retried (Read)
`core/FileManager/fileManagerPattern.cpp:269`

The "changed" flag is cleared before the write and stays cleared if it fails.

### 7. Checksums are written but do not protect anything (Read)
Pattern checksums are never checked on load. The project checksum is compared only for a debug log line (`fileManagerProject.cpp:70-86`).

**Fix:** warn on mismatch and offer the backup from item 4.

---

## Priority 2: sound quality

### 8. The import resampler has a formula error (Reproduced)
`core/source/mtAudioUtil.h:7-17`

Affects every WAV that is not 44.1 kHz, including 48 kHz files, plus browser preview. The slope at each sample is twice what it should be (`a2 = x2 - x0`, without the half).

Signal-to-error ratio for a 2 kHz sine, higher is better:

| Source rate | Firmware | Plain linear | Correct cubic |
|---|---|---|---|
| 22.05 kHz | 35 dB | 34 dB | 58 dB |
| 32 kHz | 32 dB | 45 dB | 63 dB |
| 48 kHz | 35 dB | 52 dB | 73 dB |
| 96 kHz | 41 dB | 64 dB | 87 dB |

**Fix:** use Catmull-Rom, at about the same cost:

```c
float out = x1 + 0.5f * t * ((x2 - x0)
          + t * ((2.f*x0 - 5.f*x1 + 4.f*x2 - x3)
          + t * (3.f*(x1 - x2) + x3 - x0)));
```

**Until then:** convert samples to 44.1 kHz on a computer first.

### 9. 32-bit float WAVs above 0 dBFS wrap around (Reproduced)
`core/FileManager/AudioDataUtilities.cpp:32`

A sample at +1.05 becomes -31131 instead of 32767, which is heard as harsh crackle.

**Fix:** clamp before converting to `int16_t`.

### 10. No low-pass filter when reducing sample rate (Reproduced)
`AudioDataUtilities.cpp`, `convertChannel`

An inaudible 30 kHz tone in a 96 kHz file came out at 14.1 kHz at nearly full level. Matters mostly for 88.2/96 kHz material.

### 11. Short loops lose interpolation (Reproduced)
`core/libs/Audio/play_memory_loop_forward.cpp:161`; the same test appears in the backward-loop and granular code

Interpolation is switched off for a whole 128-sample block if the block might reach the end of the sample. Single-cycle waveforms are nearly always in that state.

| Test | Blocks without interpolation | Now | If always on |
|---|---|---|---|
| 256-sample cycle, +7 semitones | 75% | 42 dB | 67 dB |
| 256-sample cycle, +14 semitones | 100% | 43 dB | 82 dB |
| 168-sample cycle, +4 semitones | 96% | 39 dB | 79 dB |

**Fix:** decide per sample, and use the loop-start sample as the neighbour at the loop end.
**Workaround (untested):** repeat the cycle many times in the sample.

---

## Priority 3: MOD and IT import

### 12. IT: cells inherit notes from the neighbouring channel (Reproduced)
`core/FileManager/fileManagerImportIt.cpp`, `importItFile_ProcessPattern`

`note` and `instrument` are not reset per cell. A volume-only cell on channel 2 became channel 1's C-5 with the same instrument.

### 13. IT: note-off and note-cut become note 127 (Reproduced)
Same function. Values 255 and 254 are clamped to 127 instead of mapped to the Tracker's off/cut values.

### 14. IT: compressed samples are loaded as raw data (Read)
`fileManagerImportIt.cpp:467`. The flag is read, then used only for debug output. Expect loud noise. Refuse the sample or add an IT214/IT215 decoder.

### 15. IT: other problems (Read)

- Unsigned samples are not converted.
- 8-bit samples come out an octave high compared with 16-bit ones (22050 is used as the reference rate instead of 44100).
- All effect-column commands are dropped.
- The "skip" order marker (254) becomes pattern 255.
- Instruments without a sample can reuse the previous instrument's sample.
- Files that use samples without instruments are not handled.
- If one sample does not fit in memory, all later ones are skipped without a message.
- The order count from the file sizes a stack buffer directly (line 179), and a crafted sample length can overflow the memory check. Validate both.

### 16. MOD: half of every sample is discarded (Reproduced)
`fileManagerImportMod.cpp:616`. 8-bit data is loaded as if it were 16-bit, so each pair of samples becomes one. Expand 8-bit to 16-bit and adjust length and tuning.

### 17. MOD: other problems (Read)

- Song length is ignored: all 128 order slots are filled, so songs run past their end (line 419).
- Only `M.K.` files are recognised; `4CHN`, `FLT4`, `M!K!`, `6CHN` and `8CHN` are misread as the old 15-sample format.
- True 15-sample files are read 4 bytes off.
- Files with one pattern have sample data read from the wrong place (`patternsMax` starts at 1).
- Notes match only exact period values, so slightly different periods are dropped.

---

## Priority 4: timing and sync

### 18. Swing does nothing on external clock (Read)
`core/source/mtSequencer.cpp:92-131`. Swing only changes the internal clock period.

### 19. Fine timing is coarse on external clock (Read)
Same code. All 8 micro-steps belonging to a MIDI clock pulse run at once, so micro-timing and fast rolls have 6 positions per step instead of 48.

**Fix for both:** estimate the pulse interval and spread micro-steps across it.

### 20. Notes start on audio-block boundaries (Read)
The exact offset inside each 2.9 ms block is calculated, but only MIDI clock output uses it. Notes can therefore sit up to 2.9 ms away from the clock.

### 21. Song Position does not select the song slot (Read)
`mtSequencer.cpp:3873`. The position wraps within the current pattern, so jumping around in a DAW does not follow in song mode.

### 22. MIDI input updates the editor from the audio interrupt (Likely)
`core/source/Tracker.cpp:192` calls `midiUpdate()` there, which reaches instrument-editor and pattern-screen code also used by the main loop. Possible source of rare glitches under heavy MIDI CC.

**Fix:** queue the messages; do only clock and notes in the interrupt.

---

## Priority 5: smaller items

### 23. WAV compatibility (Read)
Rejected: `WAVE_FORMAT_EXTENSIBLE` (used by some software for 24-bit), files whose header size is larger than the file, and files missing a final padding byte.

### 24. Every save rewrites every pattern (Read)
Only instruments are saved incrementally. Each existing pattern (16 KB) is deleted and copied every time. Tracking changed patterns would shorten saves and reduce card wear.

### 25. Slow IT import (Read)
One byte is read per file open/close, up to 120 times per instrument. Read the header once.

### 26. Latent bugs (Read)

- `mtPadBoard.cpp:16`: pad index 48 is allowed on a 48-entry table.
- `AudioStream.cpp:266`: `disconnect()` can return with interrupts disabled, and does not unlink a connection that is not first in the list.
- `fileManagerImportIt.cpp:292`: `sizeof(varSize)` is always 1.

### 27. No automated tests (Read)
googletest is bundled, but no project tests were found. The importers, WAV conversion and save logic can all be tested on a PC.

### 28. exFAT is off on the original Tracker (Read)
`FF_FS_EXFAT 0`. Larger cards normally ship as exFAT and need reformatting to FAT32.

---

# Part 2: screens and workflow

All items here are **Read** unless marked otherwise.

## Priority 1: can lose or damage work

### 29. File errors are not shown on screen
The File, Pattern, Sample Loader, Sample Editor, Recorder and Config screens all handle a failed file operation the same way: clear the error and unlock the buttons. When a project save, open, import or export fails, the progress window just closes.

`fProjEdit.cpp:187`, `fPatternEdit.cpp:204`, `fSampleImport.cpp:207`, `fSampleEdit.cpp:488`, `fSampleRec.cpp:252`, `fConfigEdit.cpp:89`

The new File Manager does report errors ("Write error (SD full?)"), so the pattern to copy already exists.

**Fix:** one shared message naming the operation and cause, shown until dismissed. This makes items 1 to 3 visible too.

### 30. If the last session cannot be loaded at start-up, it is erased
`core/interface/core/interfaceMisc.cpp:26-51`, `core/FileManager/fileManagerWorkspace.cpp:10-15`

A load error at power-on creates a new project, which deletes the whole Workspace folder without a message. Work saved only by autosave is lost.

**Fix:** rename Workspace to a recovery folder and offer to open it.

### 31. Undo history survives opening another project
`core/FileManager/fileManagerUndo.cpp`

Nothing in the code resets the undo counters. After opening project B, Undo can put a pattern from project A into it. Song undo is worse: it writes straight to a pattern file, possibly not the one on screen.

**Fix:** reset both histories whenever a project is opened or created.

### 32. Undo can move you to another pattern
`fileManagerUndo.cpp:219-243`

The history is shared by all patterns. Undoing past the first edit in the current pattern replaces it with another pattern and switches number, without saving the current one first.

**Fix:** keep history per pattern, or save before switching and show a message.

---

## Priority 2: slows down normal work

### 33. Partial paste erases the rest of the step
`core/source/mtSequencer_patternEdit.cpp:1548`

Holding Note, Instrument or an FX button pastes just that part, but the target step is cleared first. Pasting only notes removes the effects already there.

**Fix:** clear the step only for a full paste.

### 34. Copy uses up undo and removes redo
`fPatternEdit.cpp:3138`. An undo step is stored before checking whether the action is Copy or Paste. The next Undo appears to do nothing, and Redo is gone.

### 35. Turning the wheel fills the undo history
`mtSequencer_patternEdit.cpp`, all `changeSelection...` functions. Each wheel update stores a full copy, even if nothing changed. Only 19 steps are kept, so one long turn can push out everything earlier. Holding Delete does the same.

**Fix:** merge changes made to the same cell within about a second.

### 36. Copy does nothing outside edit mode, and gives no feedback
`fPatternEdit.cpp:3136`, `fSongEdit.cpp:1700`. Copying is harmless and could always be allowed. Add a short "Copied" / "Pasted" message. There is no Cut.

### 37. Notes cannot be pasted from sample tracks to MIDI tracks
`mtSequencer_patternEdit.cpp:1581-1589`. This is deliberate: the note is blanked because its instrument is a sample. Keeping the note and assigning the last used MIDI instrument would be more useful. Also reported on the Polyend forum.

### 38. Song paste changes patterns, not the arrangement
`fSongEdit.cpp:1564-1590`. Pasting overwrites the contents of the target patterns, so every other slot using them changes too. Song undo restores one pattern per press, keeps 10, and has no redo (marked TODO).

**Fix:** offer "paste pattern numbers" and "paste contents" as separate actions.

### 39. Play means different things on different screens

| Screen | Play | Shift + Play |
|---|---|---|
| Pattern | Pattern | From cursor, or loop selection |
| Song | Song | Pattern |
| Performance, stopped | Pattern | Song |
| Most others | Pattern | Song |

Pattern and Song each make sense alone, but there is no single "play song" combination that works everywhere. A Config option would keep existing habits intact.

### 40. Limited undo outside patterns
No undo was found for instrument settings, the mixer, song slot changes or deleted instruments. Delete resets an instrument setting immediately.

---

## Priority 3: improvements worth considering

### 41. Different track lengths (polymeter)
Pattern files already store a length for each track, but the code forces all of them to match track 1 (`mtSequencer.cpp:3363`). Performance mode already supports separate track lengths. Needs playback and screen work, but the file format should not have to change. Requested on the forum.

### 42. Lower minimum tempo
The limit is 40 BPM (`mtSequencer.cpp:50`). Requested on the forum.

### 43. Reach all patterns by MIDI
Program Change reaches patterns 1-128 only, while the Tracker supports 255. Bank Select would cover the rest.

### 44. Assignable MIDI CC numbers
CC numbers for mixer, performance and instrument settings are fixed in code. A mapping file in `/System/` would be a contained first step.

### 45. Clearer help text
The firmware update help says to create a new project afterwards so Config is set up correctly. The firmware should handle that itself.

### 46. Song screen says nothing when no empty pattern is left
`fSongEdit.cpp:462`. The code has a comment asking whether to show a message.

Forum threads used for comparison:

- https://backstage.polyend.com/t/tracker-bugs-and-suggestions/9761
- https://backstage.polyend.com/t/any-news-on-getting-polyrhythms-trig-conditions-and-fixing-the-numerous-bugs/23971

---

## Suggested order of work

1. Items 1, 2, 3, 6, 29 and 31: contained changes that protect data and make failures visible.
2. Item 30: keep the old Workspace instead of deleting it.
3. Items 8 and 9: a few lines each, clearly audible.
4. Items 33, 34 and 36: small changes to everyday editing.
5. Item 11, then 35.
6. Items 12, 13, 14 and 16, with test files.
7. Items 4, 5 and 32: larger, need power-loss and undo testing.
8. Items 18 and 19, then 41: the largest changes.

One fix per branch, tested on hardware, with projects backed up from the card first.

Changes to existing button behaviour (37, 38, 39) should be discussed with Polyend first: the project README asks for this.

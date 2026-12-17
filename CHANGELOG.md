# Changelog

## 1.0.0 (2026-12-17)

The first version: a universal macOS VST3 (and Standalone), signed ad hoc, not notarized.

### Added

- **The stream:** an endless run of notes picked from a *mood*, following Live's transport. Time
  has 8 rhythmic values (1-16 over 1 to 32, triplets, quintuplets and septuplets) with weights and
  a Ratio that scales them all. Pitch has 16 note slots with weights, or the notes held on
  UnzTable's track (Keys Input, with Latch). Bichords add a second note at one of two intervals.
  Process covers Velocity and its variation, Less (skipped onsets), Delay (with an echo), and Length.
- **Memory:** a buffer of the last 1-16 bars that Liv-Mem blends back in: at 100 % the stream
  freezes into a loop.
- **Moods:** Init and twelve factory moods (Sparse Ambient, Broken Techno Hats, Five Against
  Four, Triplet Trap Rolls, Slow Ratio Drift, Drum Slice Shuffle, Glass Arpeggio, Dub Stabs, Low
  Wander, Odd Tuplets, Rain on Glass, Two-Note Comping). You can also save your own moods to
  `~/Music/UnzTable/Moods`. Loading a mood leaves Play, Thru, Keys Input, Latch, the Memory
  section and the buffer alone, so a frozen loop plays on. The mood bar marks a changed mood with
  a star, and the set remembers which mood was loaded.
- **Export:** drag the handle into a clip slot or the Arrangement for 1-32 bars of a new
  variation of the current settings, or of the memory, looped. The file and clip are named after
  the mood.
- **Thru** passes UnzTable's MIDI input on, alongside the stream.
- **The window:** weight bars you can draw across, Fill (scales), dark and light skins, a trace
  of the last 4 bars (live and memory notes), and an Info View strip that explains whatever is
  under the mouse. It resizes from 720 × 480 to 1800 × 1200, and the set saves the size and skin.
- 76 automatable parameters. Live's device panel shows only the first 64; use the plug-in
  window, or *Configure*.

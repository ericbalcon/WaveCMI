# WaveCMI

A computer musical instrument in the spirit of the early-1980s sampling workstations, by Eric Tripper
(TripperMusic). VST3 / AU / Standalone, built with JUCE 8; the interface is the green monitor with
light pen, the mainframe, the music keyboard and the left-hand controls.

- 8 registers, 8-bit variable-rate playback, tracking filters, Series I / Series II character
- Time synthesis: harmonic profiles (Page 4), waveform generation and FFT analysis (Page 5),
  waveform drawing (Page 6)
- Page R pattern sequencer (follows the host tempo and transport), Page C text composer
- Effects page: drive, chorus, delay (tempo sync), reverb, EQ, per-register FX send
- Every sound parameter automatable; projects keep their samples

`ui/index.html` also runs on its own in a browser. See `CLAUDE.md` for the architecture and
`INSTALL.md` for installation.

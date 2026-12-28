# Installing WaveCMI

## macOS (10.13 or later, Intel and Apple Silicon)
1. Open `WaveCMI-x.y.z-macOS.pkg`.
   - macOS 14 or earlier: right-click the .pkg > Open > Open.
   - macOS 15 or later: if it is blocked, System Settings > Privacy & Security > Open Anyway.
2. The installer puts the Audio Unit in `/Library/Audio/Plug-Ins/Components`, the VST3 in
   `/Library/Audio/Plug-Ins/VST3` and the app in `/Applications`.
3. In Logic, WaveCMI appears under AU Instruments > Eric Tripper. If it does not show up:
   Logic > Settings > Plug-in Manager > select WaveCMI > Reset & Rescan Selection.
   (Do not reset the whole Audio Unit cache: only WaveCMI needs rescanning.)
4. Manual copy instead of the installer: `xattr -dr com.apple.quarantine <path to the plugin>`.

## Windows
Copy `WaveCMI.vst3` (the whole folder) to `C:\Program Files\Common Files\VST3`.
`WaveCMI.exe` is the standalone application.

## Your files
Sample library: `Documents/TripperMusic/WaveCMI/Library`. On Page 2 > LIBRARY, click [ IMPORT FOLDER ]
and choose a folder of samples once: each sub-folder becomes a category, and the sounds are then
available in every project.
Presets: `Documents/TripperMusic/WaveCMI/Presets`. If the interface shows a red error bar, the
message is also written to `Documents/TripperMusic/WaveCMI/ui-errors.txt`.

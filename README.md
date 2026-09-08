# Deadlock MVM

A cinematic camera and recording tool for Deadlock replays.

Frame a shot, place camera keyframes, and turn replay moments into smooth camera moves. Edit inside the game with control over timing, field of view, roll, and presentation.

## Features

- **Free camera** — mouse look, adjustable movement speed, FOV, and roll, including while the replay is paused.
- **Camera paths** — linear and smooth interpolation, keyframe editing, undo/redo, and saved shots.
- **Replay controls** — precise seeking, tick stepping, pause, and playback speed.
- **Clean presentation** — hide the editor and game HUD, with controls for health bars, outlines, and near-camera fading.
- **Movie Setup** — selectable capture rates, AVI and image-sequence output, depth passes, fog, and green-screen controls in the development build.

## Status

The camera and replay workflow is working. Recording is still in development: audio and synchronized green-screen passes need further validation before they can be relied on for a finished edit.

The tagged release is **v1.0.0**. A downloadable binary release has not been published yet.

## Requirements

Windows x64, Deadlock running with Direct3D 11, the .NET 8 Desktop Runtime, and the Visual C++ x64 runtime.

Made for local replay editing using the launcher's insecure mode.

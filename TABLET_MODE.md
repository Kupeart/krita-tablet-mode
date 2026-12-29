# Krita Tablet Mode (unofficial)

A touch-first layout for **Krita on Android tablets**: big buttons, gestures, a simple layers panel, a gallery, and
animation tools you can use with a pen and your fingers.

> **Unofficial.** This is a community fork. It is not made, endorsed or supported by the Krita Foundation or KDE.
> Please do not report problems with this build to the Krita team; open an issue here instead.
> Everything that makes Krita great is their work: <https://krita.org>.

**Status: alpha (v0.1.0-alpha).** Expect bugs. Save often.

## Screenshots

![Drawing a portrait on the tablet, with the references panel (blurred here) on the left and the layers panel on the right](pics/tablet-mode/drawing.jpg)

*Drawing with the references and layers panels open. The reference photos are blurred for this picture.*

![The brushes panel, with brush categories on the left and stroke previews on the right](pics/tablet-mode/brushes.jpg)

*The brushes panel: categories and stroke previews.*

## Install

1. Download the APK from the [Releases](../../releases) page (`arm64-v8a`, for most Android tablets from the last
   few years).
2. On the tablet, open the file and allow installing from this source when Android asks.
3. It installs as its own app, **next to** the official Krita, so both can be installed at the same time.

Needs Android 7 or newer. Developed and tested on a Wacom MovinkPad.

## What is in it

**Layout**
- A top bar with the brush, eraser, selection, layers and colour, and a side strip with size, opacity or flow,
  undo and redo, and the eyedropper.
- A tool column grouped by kind of tool; hold a group to see all its tools.
- Left-handed layout, panels that can be pinned, moved and grouped.

**Gestures** (change them in Settings → Gestures)
- Two fingers: move, zoom and turn the canvas. Two-finger tap: undo. Three-finger tap: redo.
- Three fingers up or down: brush size. Three fingers sideways: opacity (or flow).
- Hold one finger: eyedropper. Hold two or three fingers: rapid undo / redo. Quick pinch: fit to screen.

**Selection**
- Select button: tap = the last selection tool, hold = all of them, double tap = deselect and go back to the
  previous tool.
- Lasso by taps or by drawing; an unfinished shape closes by itself.
- Drag inside a selection to move it; drop a colour into it to fill it; select the content of one or more layers;
  paint a selection with a brush.

**Layers**
- A layers panel made for fingers: drag to reorder, swipe to mark several, double tap the thumbnail to select the
  layer's drawing, drag sideways on the eye to change opacity, blend modes with favourites.

**Animation**
- A timeline with green (start) and red (end) flags you can drag, and numbers you drag left and right like in
  Blender (tap to type).
- A flip wheel for flipping through drawings, with a light vibration on each frame.
- A fast onion skin; play once, loop, or forward and back; copy and paste a drawing to another frame.

**Gallery**
- Big thumbnails of your pictures; stack them, duplicate, delete.

**More**
- Colour wheel with history, references collected from the web, time-lapse recording, and a "?" page with all the
  gestures.

## Known issues (alpha)

- On some tablets the lasso may select the whole canvas instead of the drawn shape (being investigated).
- The first time the gallery opens it makes the thumbnails, which takes a moment; later it is fast.
- Very large canvases can make flipping and the onion skin slower.

Please report problems with steps to reproduce in [Issues](../../issues).

## Where the code is

- The Tablet Mode itself is a Krita plugin written in C++:
  [`plugins/extensions/tabletmode`](plugins/extensions/tabletmode).
- Its automatic tests run inside a desktop Krita build: `plugins/extensions/tabletmode/tests`.
- The rest is Krita's own source, with small changes for the Android package (app id `org.krita.tabletmode`,
  name, icon).

## Building

Build Krita for Android as described in Krita's own documentation
(<https://docs.krita.org/en/untranslatable_pages/building_krita.html>, Android section), from the `tabletmode`
branch. The plugin is built with the rest of Krita; no extra steps are needed.

## License

Like Krita, this is free software under the GNU General Public License (see [`LICENSES`](LICENSES)); the Tablet
Mode plugin is GPL-2.0-or-later. "Krita" is a trademark of the Krita Foundation; the name is used here only to say
what this fork is based on.

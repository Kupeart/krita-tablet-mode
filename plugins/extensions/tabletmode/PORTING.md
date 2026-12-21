# Tablet Mode: Python → C++ porting notes

Source of truth for behaviour: the Python plugin in
`~/.var/app/org.kde.krita/data/krita/pykrita/tablet_mode/` (18,072 lines, 37 files).

## Conventions

- One C++ file pair per Python module: `foo.py` → `TmFoo.h/.cpp`, namespace `Tm`, same class names.
  Exceptions: `mode.py` → `TmController.*` (class `Tm::Controller`), `common.py` → `TmTheme.*`,
  `extension.py` → `TabletModePlugin.*`.
- Python `snake_case` → C++ `camelCase`. Python `pyqtSignal` → Qt signal with the same name.
- Widgets take `Controller *c` first (Python `ctrl` / `m`), then the parent.
- The panels are public `QPointer` members of `Controller` with the Python names
  (`c->top`, `c->strip`, `c->layers`, `c->row`, ...). Python `w._placed` → `Tm::placed(w)` /
  `Tm::setPlaced(w, on)` (a dynamic property).
- Settings: same kritarc group `tablet_mode` and the same keys as Python (`TmSettings.h`).
  JSON settings stay JSON (QJsonDocument), so a user's Python settings keep working.
- Python `kapi.*` → `TmKapi.h` (namespace `Tm`): `act`, `has`, `checked`, `action`, `actionIcon`,
  `menubarMenu`, `canvasWidgets`, `sendKey`, `presetTags`, `presets`, `preset`, `presetEngine`,
  `brushHas`, `walkNodes`, `blockedReason`, `opaqueAt`, ...

## Krita access (libkis View/Document/Node → Krita internals)

| Python (libkis)                     | C++                                                        |
|-------------------------------------|------------------------------------------------------------|
| `ctrl.view()`                       | `c->view()` → `KisView*` (window's active view with a doc)  |
| `ctrl.doc()`                        | `c->doc()` → `KisDocument*`                                |
| `v.brushSize()/setBrushSize`        | `c->rp()->size()/setSize()`                                |
| `v.paintingOpacity()/Flow`          | `c->rp()->opacity()/flow()`                                |
| `v.currentBrushPreset()`            | `c->rp()->currentPreset()` (`KisPaintOpPresetSP`)          |
| `v.activateResource(r)`             | `Tm::activatePreset(vm, preset)` → `paintOpBox()->resourceSelected` |
| `kapi.fg_qcolor(v)` / `set_fg`      | `Tm::fgColor(c)` / `Tm::setFg(c, QColor)`                   |
| `doc.activeNode()`                  | `c->activeNode()` (`KisNodeSP`)                            |
| `doc.setActiveNode(n)`              | `c->setActiveNode(n)` (node manager)                       |
| `node.uniqueId()`                   | `node->uuid()`                                             |
| `doc.rootNode().uniqueId()`         | `Tm::docKey(doc)` (root uuid)                              |
| `kapi.current_tool` (toolbox scan)  | `KoToolManager::instance()->activeToolId()`                |
| preset XML regex for engine         | `preset->paintOp().id()`                                   |
| sqlite3 on resourcecache.sqlite     | `QSqlQuery` on Krita's own connection, same SQL            |
| `doc.pixelData` / sample            | `image->projection()->pixel(x, y)` → `KoColor::toQColor`   |

## Status (2026-12-21)

All seven rounds are ported (Smart Cutout stays Python-only, by decision). One Tm*.h/.cpp per Python file, except:
settings.py -> TmSettingsPanel (TmSettings is the kritarc helper), dialogs.py -> TmDialogs, mode.py -> TmController.

Tests (desktop, `~/persistent/run-tests.sh [module]` in krita-dev):
- tm_stage1 (47 checks): F9, layout save/restore, sliders by finger/mouse, pen pressure, undo/redo, exit, start_on.
- tm_stage3 (41 checks): every panel from its button and with its panel background, Krita dialogs in the tablet
  look + number pad, timeline on an animated picture, new canvas (drawn whole; old picture auto-saved into the
  gallery folder and closed), gallery (opaque; a canvas made from it is not left behind it), clean exit.
- tm_diag: which step leaves the pen without input after leaving the mode (kept as a regression check).

Differences from the Python version, on purpose:
- Leaving the mode gives the canvas the keyboard focus back (the panel button that had it is gone; Krita's
  canvas input only came back when the pointer entered the canvas).
- "One picture at a time" closes the other pictures by their own MDI window (bringing a view to the front does
  not always make its window the current one).
- Keyframe moves / deletes are one undo step each; previews never touch the user's brush.
- A canvas made from the gallery hides the gallery (Python left it open behind a see-through gallery).

Android notes (checked in the emulator):
- Panels style themselves by the property `tmPanel`, not by object name: most panels rename themselves, and a
  `#tmPanel` rule left them without a background (invisible on desktop over a dark UI, obvious on Android).
- Roboto has none of ✓ ▸ ▾ ★ ☆ ⌫ ↳ ↻ →, and Qt on Android does not fall back to a symbols font (substitutions
  and font family lists did not help). UI marks are icons (`setDropMark`, star icons, rotate icon), lines drawn
  with `drawMark`, or characters Roboto has (› • ×). Keep new UI text inside Roboto's range.
- New images built with direct `addNode` / `removeNode` need `initialRefreshGraph()`, or the canvas shows only
  the painted areas.

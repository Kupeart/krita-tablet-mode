"""Stage 3 tests for the C++ Tablet Mode plugin (the full port): every panel opens from its own button, Krita's
dialogs get the tablet look and the number pad, a new canvas and the gallery work, an animated picture gets the
timeline, and leaving the mode puts everything back. Runs like tm_stage1 (see ~/persistent/run-tests.sh)."""
import os
import shutil
import traceback

from tm_stage1 import (QApplication, QDockWidget, QEvent, QScrollArea, QTest, QWidget, Qt, RESULTS, W, H, Krita,
                       bridge, by_class, check, layout_snapshot, painted, wait)
from PyQt5.QtCore import QPoint, QTimer
from PyQt5.QtWidgets import QAbstractSpinBox, QDialog, QLineEdit, QSpinBox, QDoubleSpinBox, QToolButton

GALLERY = "/tmp/tm-test-gallery"


def shown(host, name):
    return next((w for w in host.findChildren(QWidget, name) if w.isVisible()), None)


def named(host, prop):
    return next((w for w in host.findChildren(QWidget) if w.property("tmName") == prop and w.isVisible()), None)


def tap(name, how="mouse"):
    if how == "touch":
        return bridge("touchTap", name, 10, 10)
    return bridge("mouseClick", name, -1, -1)


def action_row(host, text):
    """A row of the Actions panel by its text (they have no names): it gets a name for the test bridge."""
    panel = shown(host, "tmActions")
    if panel is None:
        return None
    for b in panel.findChildren(QToolButton):
        if b.isVisible() and b.text().strip().startswith(text):
            area = b.parentWidget()
            while area is not None and not isinstance(area, QScrollArea):
                area = area.parentWidget()
            if area is not None:
                area.ensureWidgetVisible(b)
                wait(200)
            b.setObjectName("tmTestRow")
            return b
    return None


def run_action(host, tab, text):
    if shown(host, "tmActions") is None:
        tap("tmActionsBtn")
        wait(600)
    tap("tmActionsTab_" + tab)
    wait(400)
    row = action_row(host, text)
    if row is None:
        return False
    tap("tmTestRow")
    wait(900)
    return True


def section(name, fn):
    try:
        fn()
    except Exception:
        check(name + " (no Python error)", False, traceback.format_exc().strip().splitlines()[-1])
        traceback.print_exc()


def __main__(args):
    k = Krita.instance()
    shutil.rmtree(GALLERY, ignore_errors=True)
    os.makedirs(GALLERY)
    for key, value in (("start_on", "false"), ("active", "false"), ("fullscreen", "true"), ("gallery_dir", GALLERY),
                       ("gallery_start", "false"), ("info_toasts", "false")):
        k.writeSetting("tablet_mode", key, value)
    win = k.activeWindow() or k.windows()[0]
    q = win.qwindow()
    q.showNormal()
    q.resize(1600, 1000)
    q.show()
    wait(1500)
    doc = k.createDocument(W, H, "stage3", "RGBA", "U8", "", 120.0)
    view = win.addView(doc)
    wait(1500)
    layer = doc.createNode("Ink", "paintlayer")
    doc.rootNode().addChildNode(layer, None)
    doc.setActiveNode(layer)
    k.action("KritaShape/KisToolBrush").trigger()
    view.setBrushSize(12.0)
    wait(500)
    before = layout_snapshot(q)
    act = k.action("tablet_mode_toggle")
    act.setChecked(True)
    wait(1500)
    host = q.centralWidget()
    check("Tablet Mode on", act.isChecked() and q.menuBar().isHidden())

    # ---------------------------------------------------------------- every panel is built
    def built():
        names = ["tmLayers", "tmWheel", "tmPuck", "tmLibrary", "tmTimeline", "tmFlipBox", "tmReference",
                 "tmDockPicker", "tmSettings", "tmActions", "tmDPad", "tmNumberPad", "tmGallery", "tmNewDoc",
                 "tmBrushEditor", "tmActionRow", "tmTools"]
        missing = [n for n in names if not host.findChildren(QWidget, n)]
        check("all panels are built", not missing, "missing %s" % missing if missing else len(names))
        bare = [w.objectName() for w in host.findChildren(QWidget) if w.inherits("Tm::Panel") and not w.property("tmPanel")]
        check("every panel keeps the panel style", not bare, bare)
    section("panels built", built)

    # ---------------------------------------------------------------- layers
    def layers():
        tap("tmLayersBtn")
        wait(800)
        panel = shown(host, "tmLayers")
        check("Layers button opens the layers panel", panel is not None)
        if panel is not None:
            texts = [w.property("text") or "" for w in panel.findChildren(QWidget)] + \
                    [getattr(w, "text", lambda: "")() for w in panel.findChildren(QWidget) if hasattr(w, "text")]
            lst = shown(host, "tmLayerList")
            check("layers panel lists the picture's layers", lst is not None and lst.height() > 20,
                  lst.geometry() if lst else None)
        tap("tmLayersBtn")
        wait(600)
        check("Layers button closes it again", shown(host, "tmLayers") is None)
    section("layers", layers)

    # ---------------------------------------------------------------- brush library
    def library():
        tap("tmBrushBtn")
        wait(500)
        if shown(host, "tmLibrary") is None:
            tap("tmBrushBtn")              # first tap picks the brush tool, a second opens the brushes
            wait(1200)
        lib = shown(host, "tmLibrary")
        check("Brush button opens the brush library", lib is not None)
        lst = shown(host, "tmLibraryList")
        rows = lst.model().rowCount() if lst is not None and lst.model() is not None else 0
        check("brush library lists brushes", rows > 0, rows)
        if lib is not None:
            tap("tmLibraryClose")
            wait(600)
        check("library closes", shown(host, "tmLibrary") is None)
    section("library", library)

    # ---------------------------------------------------------------- colour window
    def colour():
        tap("tmColorBtn")
        wait(800)
        check("colour button opens the colour window", named(host, "tmColorPanel") is not None)
        tap("tmColorBtn")
        wait(500)
        check("colour button closes it", named(host, "tmColorPanel") is None)
    section("colour", colour)

    # ---------------------------------------------------------------- reference window
    def reference():
        tap("tmRefBtn")
        wait(700)
        check("reference button opens the reference window", shown(host, "tmReference") is not None)
        tap("tmRefBtn")
        wait(500)
        check("reference button closes it", shown(host, "tmReference") is None)
    section("reference", reference)

    # ---------------------------------------------------------------- tool column
    def tools():
        was = shown(host, "tmTools") is not None
        tap("tmToolsSwitch")
        wait(700)
        check("tools switch shows / hides the tool column", (shown(host, "tmTools") is not None) != was)
        if shown(host, "tmTools") is None:
            tap("tmToolsSwitch")
            wait(500)
        groups = [w for w in host.findChildren(QWidget) if w.objectName().startswith("tmToolGroup_") and w.isVisible()]
        check("tool column has tool groups", len(groups) >= 4, len(groups))
    section("tools", tools)

    # ---------------------------------------------------------------- settings, dockers
    def settings():
        ok = run_action(host, "settings", "Tablet Mode settings")
        check("Actions > Settings opens the settings panel", ok and shown(host, "tmSettings") is not None)
        st = shown(host, "tmSettings")
        if st is not None:
            # every row fits the panel: a long check-box text once made the page wider (cut off on Android)
            areas = [a for a in st.findChildren(QScrollArea) if a.isVisible() and a.widget() is not None]
            wide = [(a.widget().width(), a.viewport().width()) for a in areas if a.widget().width() > a.viewport().width() + 1]
            check("settings page fits the panel width", areas and not wide, str(wide))
            box, text = shown(host, "tmSetBox_performance"), shown(host, "tmSetText_performance")
            if box is not None and text is not None:
                for a in areas:
                    a.ensureWidgetVisible(text)
                wait(200)
                before = box.isChecked()
                tap("tmSetText_performance")
                wait(300)
                flipped = box.isChecked() != before
                tap("tmSetText_performance")
                wait(300)
                check("a tap on a setting's text ticks its box (and again unticks it)",
                      flipped and box.isChecked() == before)
            else:
                check("a tap on a setting's text ticks its box (and again unticks it)", False, "row not found")
            st.hide()
            wait(300)
        ok = run_action(host, "settings", "Panels")
        picker = shown(host, "tmDockPicker")
        check("Actions > Panels opens the docker picker", ok and picker is not None)
        if picker is not None:
            tiles = [w for w in picker.findChildren(QWidget) if w.objectName().startswith("tmPick_")]
            check("docker picker lists Krita's dockers", len(tiles) >= 5, len(tiles))
            picker.hide()
            wait(300)
    section("settings", settings)

    # ---------------------------------------------------------------- a Krita dialog in the tablet look
    def dialog():
        seen = {}

        def look():
            d = QApplication.activeModalWidget()
            seen["dialog"] = d is not None
            if d is None:
                return
            seen["class"] = d.metaObject().className()
            seen["frameless"] = bool(int(d.windowFlags()) & int(Qt.FramelessWindowHint))
            seen["header"] = len(d.findChildren(QWidget, "tmHeader")) > 0
            spins = [s for s in d.findChildren(QAbstractSpinBox) if s.isVisible()
                     and isinstance(s, (QSpinBox, QDoubleSpinBox)) and s.property("tmStep") in (True, "true")]
            seen["steppers"] = len(spins)
            if spins:
                s = spins[0]
                edit = s.findChild(QLineEdit)
                QTest.mouseClick(edit, Qt.LeftButton, Qt.NoModifier, edit.mapFrom(s, QPoint(s.width() // 2, s.height() // 2)))
                wait(500)
                pad = next((w for w in QApplication.topLevelWidgets()
                            if w.metaObject().className() == "Tm::DialogPad" and w.isVisible()), None)
                seen["pad"] = pad is not None
                if pad is not None:
                    pad.close()
                    wait(200)
            d.reject()

        QTimer.singleShot(1500, look)
        k.action("imagesize").trigger()       # modal: returns when look() closed it
        wait(500)
        check("Krita's Image Size dialog opens", seen.get("dialog"), seen.get("class"))
        check("dialog has no desktop frame", seen.get("frameless"))
        check("dialog has the tablet header (grip, title, close)", seen.get("header"))
        check("number fields get [-] value [+]", seen.get("steppers", 0) > 0, seen.get("steppers"))
        check("tap on a number opens the number pad", seen.get("pad"))
    section("dialog", dialog)

    # ---------------------------------------------------------------- animation: timeline
    def animation():
        doc.setActiveNode(layer)
        k.action("add_blank_frame").trigger()
        wait(400)
        doc.setCurrentTime(3)
        wait(300)
        k.action("add_blank_frame").trigger()
        wait(2500)
        check("an animated picture gets the timeline", shown(host, "tmTimeline") is not None
              and shown(host, "tmFlipBox") is not None)
        strip = shown(host, "tmFrameStrip")
        check("timeline shows the frames", strip is not None and strip.width() > 100)
        doc.setCurrentTime(0)
        wait(300)
    section("animation", animation)

    # ---------------------------------------------------------------- pen still paints in the mode
    def pen():
        canvas = next((w for w in q.findChildren(QWidget)
                       if w.metaObject().className() == "KisOpenGLCanvas2" and w.isVisible()), None)
        n0, _ = painted(doc, layer)
        bridge("penStroke", canvas.metaObject().className(), 0.3, 0.5, 0.7, 0.5, 0.8, 0, 0, 20)
        wait(600)
        n1, _ = painted(doc, layer)
        check("pen paints with all panels built", n1 > n0, "%d -> %d" % (n0, n1))
    section("pen", pen)

    # ---------------------------------------------------------------- new canvas: the old picture is saved and closed
    def newdoc():
        ok = run_action(host, "file", "New canvas")
        nd = shown(host, "tmNewDoc")
        check("Actions > New canvas opens the new-canvas panel", ok and nd is not None)
        if nd is None:
            return
        tile = next((w for w in nd.findChildren(QWidget) if w.objectName().startswith("tmCanvasTile_")
                     and w.isVisible()), None)
        check("new-canvas panel shows canvas sizes", tile is not None)
        if tile is None:
            return
        tile.setObjectName("tmTestTile")
        tap("tmTestTile")
        wait(3000)
        names = [d.name() for d in k.documents()]
        active = k.activeDocument()
        check("a new canvas is created and shown", active is not None and active.name() != "stage3", names)
        check("the old picture is closed (one picture at a time)", "stage3" not in names, names)
        if active is not None:
            # the new canvas is drawn whole: a white background shows up in the projection, not only where painted
            has_bg = any(n.name() == "Background" for n in active.rootNode().childNodes())
            img = active.projection(0, 0, 8, 8)
            px = img.pixelColor(2, 2)
            check("the new canvas is drawn whole (background in the projection)",
                  not has_bg or (px.alpha() == 255 and px.lightness() > 240),
                  "bg %s, pixel %s" % (has_bg, (px.red(), px.green(), px.blue(), px.alpha())))
        saved = [f for f in os.listdir(GALLERY) if f.endswith(".kra")]
        check("the changed old picture was saved into the gallery folder", len(saved) == 1, saved)
    section("new canvas", newdoc)

    # ---------------------------------------------------------------- gallery
    def gallery():
        tap("tmGalleryBtn")
        wait(1500)
        g = shown(host, "tmGallery")
        check("gallery button opens the gallery", g is not None)
        if g is not None:
            # the gallery covers the whole window: it must paint its own background (blank spot in the header row)
            img = g.grab().toImage()
            px = img.pixelColor(img.width() // 2, 14)
            check("gallery paints an opaque panel background", px.alpha() == 255 and px.lightness() < 120,
                  str((px.red(), px.green(), px.blue(), px.alpha())))
        grid = shown(host, "tmGalleryGrid")
        check("gallery shows the saved picture", grid is not None and grid.height() > 50)
        if g is not None:
            # a new canvas made from the gallery must not stay hidden behind it
            tap("tmGalleryNew")
            wait(800)
            nd = shown(host, "tmNewDoc")
            tile = next((w for w in nd.findChildren(QWidget) if w.objectName().startswith("tmCanvasTile_")
                         and w.isVisible()), None) if nd is not None else None
            check("gallery's New button opens the new-canvas panel", tile is not None)
            if tile is not None:
                tile.setObjectName("tmTestTile2")
                tap("tmTestTile2")
                wait(3000)
            else:
                tap("tmGalleryClose")
                wait(600)
        check("the gallery is out of the way after making a canvas from it", shown(host, "tmGallery") is None)
    section("gallery", gallery)

    # ---------------------------------------------------------------- leave
    def leave():
        q.activateWindow()
        wait(200)
        QTest.keyClick(q, Qt.Key_F9)
        wait(1500)
        check("F9 leaves Tablet Mode", not act.isChecked())
        after = layout_snapshot(q)
        check("layout back as before", after == before, after)
        left = [w.objectName() for w in host.findChildren(QWidget)
                if w.objectName().startswith("tm") and w.isVisible()]
        check("no Tablet Mode widget left on screen", not left, left)
        seen = {}

        def look():
            d = QApplication.activeModalWidget()
            seen["header"] = d is not None and any(h.isVisible() for h in d.findChildren(QWidget, "tmHeader"))
            seen["frameless"] = d is not None and bool(int(d.windowFlags()) & int(Qt.FramelessWindowHint))
            if d is not None:
                d.reject()
        QTimer.singleShot(1500, look)
        k.action("imagesize").trigger()
        wait(500)
        check("dialogs have their normal look again", not seen.get("header") and not seen.get("frameless"), seen)
    section("leave", leave)

    passed = sum(1 for _, ok in RESULTS if ok)
    print("\nRESULT: %d of %d passed" % (passed, len(RESULTS)), flush=True)

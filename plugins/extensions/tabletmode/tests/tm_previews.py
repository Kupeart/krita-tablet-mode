"""Brush stroke previews: the library paints a stroke for the brushes on screen (cache of PNGs)."""
import glob
import os
import shutil
from tm_stage1 import QApplication, RESULTS, W, H, Krita, bridge, check, wait
from tm_stage3 import shown, tap
from PyQt5.QtCore import QStandardPaths


def __main__(args):
    k = Krita.instance()
    for key, value in (("start_on", "false"), ("active", "false"), ("fullscreen", "true"),
                       ("gallery_start", "false"), ("info_toasts", "false")):
        k.writeSetting("tablet_mode", key, value)
    win = k.activeWindow() or k.windows()[0]
    q = win.qwindow()
    q.showNormal(); q.resize(1600, 1000); q.show(); wait(1500)
    doc = k.createDocument(W, H, "previews", "RGBA", "U8", "", 120.0)
    win.addView(doc); wait(1500)
    k.action("KritaShape/KisToolBrush").trigger()
    k.action("tablet_mode_toggle").setChecked(True); wait(1500)
    host = q.centralWidget()
    d = QStandardPaths.writableLocation(QStandardPaths.AppDataLocation) + "/tablet_mode_previews"
    tap("tmBrushBtn"); wait(800)
    if shown(host, "tmLibrary") is None:
        tap("tmBrushBtn"); wait(800)
    check("library open", shown(host, "tmLibrary") is not None)
    wait(10000)
    pngs = glob.glob(d + "/*.png")
    check("previews painted", len(pngs) > 0, "%d PNG in %s" % (len(pngs), d))
    for p in pngs[:2]:
        shutil.copy(p, "/home/appimage/persistent/" + os.path.basename(p))
    passed = sum(1 for _, ok in RESULTS if ok)
    print("\nRESULT: %d of %d passed" % (passed, len(RESULTS)), flush=True)

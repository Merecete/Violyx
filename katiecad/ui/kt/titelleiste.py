# -*- coding: utf-8 -*-
"""
katiecad/ui/kt/titelleiste.py - own title bar of the main window (BSD-3-Clause).

With Kivy's custom_titlebar the system title bar disappears and this one is drawn in the
style of the dialogs (colours follow the main window), the same on Windows, Linux and macOS.
Moving the window, snapping to screen edges and double click to maximise stay with the
operating system (the bar is the "drag area"); only the buttons are ours. On Windows the
native frame stays: resizing at the edges, shadow and rounded corners as usual.

macOS: close / minimise / zoom as the three coloured dots on the left, title centred.
Windows / Linux: minimise / maximise / close on the right, close turns red on hover.
With more than one monitor (Windows, Linux with the X Window System) a fourth button spreads the
window over all monitors - the systems themselves can only maximise on one; a second click
restores it. Not on macOS and not on Wayland (applications may not place their windows there).

KATIECAD_TITELLEISTE=system keeps the title bar of the operating system.
"""

import os
import sys
import time

from kivy.core.window import Window
from kivy.graphics import Color, Rectangle, Line, Ellipse, InstructionGroup
from kivy.uix.widget import Widget

from katiecad.ui.kt import fontmod

HOEHE = 32
KNOPF_B = 46                          # Windows: width of one button
MAC = sys.platform == "darwin"


def gewuenscht():
    """Own title bar? Default: yes on every system; KATIECAD_TITELLEISTE=system uses the one of
    the operating system."""
    return os.environ.get("KATIECAD_TITELLEISTE", "").strip().lower() != "system"


_monitor_cache = [0.0, []]


def _x11():
    """True when the window lives on an X server (also XWayland); native Wayland: False."""
    if not sys.platform.startswith("linux") or not os.environ.get("DISPLAY"):
        return False
    treiber = os.environ.get("SDL_VIDEODRIVER", "").lower()
    if treiber:
        return treiber == "x11"
    return os.environ.get("XDG_SESSION_TYPE", "").lower() != "wayland" or not os.environ.get("WAYLAND_DISPLAY")


def _monitore_x11():
    """Monitor rectangles (left, top, right, bottom) from `xrandr --query`; [] if not possible."""
    import re
    import shutil
    import subprocess
    if not shutil.which("xrandr"):
        return []
    try:
        text = subprocess.run(["xrandr", "--query"], capture_output=True, text=True, timeout=3).stdout
    except (OSError, subprocess.SubprocessError):
        return []
    erg = []
    for zeile in text.splitlines():
        m = re.match(r"^\S+ connected (?:primary )?(\d+)x(\d+)\+(-?\d+)\+(-?\d+)", zeile)
        if m:
            w, h, x, y = (int(v) for v in m.groups())
            if w > 0 and h > 0:
                erg.append((x, y, x + w, y + h))
    return erg


def monitore():
    """Rectangles (left, top, right, bottom) of all monitors: the work areas without the task
    bar on Windows, the whole monitors on X11. Elsewhere: [] -> no button; cached for two seconds."""
    win = sys.platform.startswith("win")
    if not win and not _x11():
        return []
    jetzt = time.monotonic()
    if jetzt - _monitor_cache[0] < 2.0:
        return _monitor_cache[1]
    if not win:
        erg = _monitore_x11()
        _monitor_cache[0], _monitor_cache[1] = jetzt, erg
        return erg
    erg = []
    try:
        import ctypes
        from ctypes import wintypes

        class _MI(ctypes.Structure):
            _fields_ = [("cbSize", wintypes.DWORD), ("rcMonitor", wintypes.RECT),
                        ("rcWork", wintypes.RECT), ("dwFlags", wintypes.DWORD)]
        # an own instance: other modules set argtypes on the shared windll.user32
        u32 = ctypes.WinDLL("user32")
        CB = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HMONITOR, wintypes.HDC,
                                ctypes.POINTER(wintypes.RECT), wintypes.LPARAM)

        def cb(h, _dc, _r, _l):
            mi = _MI()
            mi.cbSize = ctypes.sizeof(_MI)
            if u32.GetMonitorInfoW(h, ctypes.byref(mi)):
                w = mi.rcWork
                erg.append((w.left, w.top, w.right, w.bottom))
            return True
        u32.EnumDisplayMonitors(None, None, CB(cb), 0)
    except Exception:
        erg = []
    _monitor_cache[0], _monitor_cache[1] = jetzt, erg
    return erg


def alle_monitore():
    """Bounding box of the work areas of all monitors."""
    m = monitore()
    if not m:
        return None
    return (min(a[0] for a in m), min(a[1] for a in m), max(a[2] for a in m), max(a[3] for a in m))


def _fenster_rechteck(neu=None):
    """Window rectangle (left, top, right, bottom) in screen pixels; with `neu` it is set
    exactly (SetWindowPos: Kivy's left/top/size add the hidden system frame).
    X11: Kivy's own left / top / size (SDL moves the borderless window directly)."""
    if not sys.platform.startswith("win"):
        try:
            if neu is not None:
                x0, y0, x1, y1 = (int(v) for v in neu)
                Window.size = (max(1, x1 - x0), max(1, y1 - y0))
                Window.left, Window.top = x0, y0
            w, h = Window.size
            return Window.left, Window.top, Window.left + w, Window.top + h
        except Exception:
            return None
    try:
        import ctypes
        from ctypes import wintypes
        hwnd = Window.get_window_info().window
        u = ctypes.windll.user32
        if neu is not None:
            if neu is None or len(neu) != 4 or None in neu:
                return None
            x0, y0, x1, y1 = (int(v) for v in neu)
            u.SetWindowPos(hwnd, 0, x0, y0, x1 - x0, y1 - y0, 0x0004 | 0x0010)   # NOZORDER|NOACTIVATE
        r = wintypes.RECT()
        u.GetWindowRect(hwnd, ctypes.byref(r))
        return r.left, r.top, r.right, r.bottom
    except Exception:
        return None


def _base_logisch(v):
    from katiecad.ui.kt import _base
    return _base.logisch(v)


def _base_ui_skala():
    from katiecad.ui.kt import _base
    return _base.ui_skala()


def _monitor_voll():
    """Rectangle (left, top, right, bottom) of the WHOLE monitor the window is on (with task bar
    and so on): Windows via the monitor info, X11 via xrandr. None elsewhere (Wayland, macOS)."""
    rect = _fenster_rechteck()
    if rect is None:
        return None
    cx, cy = (rect[0] + rect[2]) / 2.0, (rect[1] + rect[3]) / 2.0
    if sys.platform.startswith("win"):
        try:
            import ctypes
            from ctypes import wintypes
            u = ctypes.windll.user32
            hwnd = Window.get_window_info().window

            class _MI(ctypes.Structure):
                _fields_ = [("cbSize", wintypes.DWORD), ("rcMonitor", wintypes.RECT),
                            ("rcWork", wintypes.RECT), ("dwFlags", wintypes.DWORD)]
            u.MonitorFromWindow.restype = wintypes.HANDLE
            hm = u.MonitorFromWindow(hwnd, 2)                      # MONITOR_DEFAULTTONEAREST
            mi = _MI()
            mi.cbSize = ctypes.sizeof(_MI)
            if hm and u.GetMonitorInfoW(hm, ctypes.byref(mi)):
                r = mi.rcMonitor
                return r.left, r.top, r.right, r.bottom
        except Exception:
            return None
        return None
    if _x11():
        try:
            for m in monitore():
                if m[0] <= cx < m[2] and m[1] <= cy < m[3]:
                    return tuple(m)
        except Exception:
            pass
    return None


def _arbeitsbereich(rect):
    """Work area (without task bar) of the monitor on which most of `rect` lies; None if unknown."""
    cx, cy = (rect[0] + rect[2]) / 2.0, (rect[1] + rect[3]) / 2.0
    liste = monitore()
    if not liste:
        return None
    for m in liste:
        if m[0] <= cx < m[2] and m[1] <= cy < m[3]:
            return m
    return liste[0]


def _monitor_voll_aktiv(win):
    """True while the SDL full screen mode of Kivy is on (not our borderless variant)."""
    try:
        return win.fullscreen in (True, "auto", "1", 1)
    except Exception:
        return False


def _heller(f, faktor):
    return tuple(min(1.0, c * faktor) for c in f[:3]) + (1.0,)


class Titelleiste(Widget):
    def __init__(self, root, **kw):
        super().__init__(size_hint=(None, None), **kw)
        self.root_tk = root
        self.hover = None             # "min" / "max" / "zu" under the pointer
        self.mac_zug = None           # macOS: (x, y) while the bar is dragged by hand
        self.gedrueckt = None
        self.aktiv = True
        self.maximiert = False
        self.man_max = None            # rectangle before a maximising done by hand
        self.max_zaehler = 0           # counts the maximise / restore events of the system
        self.versteckt = False         # full screen: no title bar
        self.voll = False
        self._voll_vorher = None       # (rect, maximised) before the full screen
        self.gespannt = False          # spread over all monitors
        self._vorher = None            # (left, top, width, height, maximised) before that
        self._g = InstructionGroup()
        self.canvas.add(self._g)
        self._symbol = None

    # ---------------------------------------------------- geometry (Tk coordinates: y down)
    def knoepfe(self):
        """-> [(name, x0, x1)] in window x coordinates."""
        l, _t, r, _b = self.root_tk._kt_rand
        w = int(self.root_tk._kt_fenster_w) - r
        if MAC:
            return [("zu", l + 8, l + 28), ("min", l + 28, l + 48), ("max", l + 48, l + 68)]
        k = [("min", w - 3 * KNOPF_B, w - 2 * KNOPF_B), ("max", w - 2 * KNOPF_B, w - KNOPF_B),
             ("zu", w - KNOPF_B, w)]
        if len(monitore()) > 1 or self.gespannt:
            k.insert(0, ("alle", w - 4 * KNOPF_B, w - 3 * KNOPF_B))
        return k

    def knopf_bei(self, x, y):
        if self.versteckt:
            return None
        y -= self.root_tk._kt_rand[1]
        if y < 0 or y >= HOEHE:
            return None
        for name, x0, x1 in self.knoepfe():
            if x0 <= x < x1:
                return name
        return None

    def in_drag_area(self, x, y):
        """Called by Kivy/SDL for the system hit test (Kivy coordinates, y from the bottom):
        True = this point moves the window (the bar outside of our buttons)."""
        if self.versteckt:
            return False
        x, y = _base_logisch(x), _base_logisch(y)          # SDL gives device pixels (UI zoom)
        ty = self.root_tk._kt_fenster_h - y
        return 0 <= ty - self.root_tk._kt_rand[1] < HOEHE and self.knopf_bei(x, ty) is None

    # ---------------------------------------------------- state
    def setze_hover(self, name):
        if name != self.hover:
            self.hover = name
            self.zeichnen()

    def runter(self, x, y):
        self.gedrueckt = self.knopf_bei(x, y)
        self.zeichnen()
        if self.gedrueckt is None and MAC and 0 <= y - self.root_tk._kt_rand[1] < HOEHE:
            # If the system hit test already moves the window, this click never arrives here;
            # if it does not, the window is moved by hand (see zug()).
            self.mac_zug = (x, y)
            return True
        return self.gedrueckt is not None

    def zug(self, x, y):
        """macOS: mouse moved with the button held on the bar -> moves the window by the
        difference (the window moves with the pointer, so every step is a small correction)."""
        if self.mac_zug is None:
            return False
        dx, dy = x - self.mac_zug[0], y - self.mac_zug[1]
        if dx or dy:
            try:
                Window.left += dx * _base_ui_skala()
                Window.top += dy * _base_ui_skala()
            except Exception:
                pass
        return True

    def los(self, x, y):
        """Mouse button released at (x, y): runs the button only if the release is on the same
        button the press was on (like a normal button).
        """
        name, self.gedrueckt = self.gedrueckt, None
        self.zeichnen()
        if name is None or name != self.knopf_bei(x, y):
            return
        try:
            if name == "min":
                Window.minimize()
            elif name == "max":
                self.max_umschalten()
            elif name == "alle":
                self.alle_umschalten()
            elif name == "zu":
                self.root_tk._kt_k_schliessen()     # asks about unsaved changes like Alt+F4
        except Exception:
            pass

    def max_umschalten(self):
        """Maximise / restore. Some systems ignore the SDL request silently (no window event
        comes, the size stays): then the window is spread over the work area of its monitor
        by hand and restored from the remembered rectangle."""
        from kivy.clock import Clock
        self.gespannt = False
        if self.man_max is not None:                     # was maximised by hand
            rect, self.man_max = self.man_max, None
            _fenster_rechteck(rect)
            self.maximiert = False
            self.root_tk._kt_rand_setzen(False)
            self.zeichnen()
            return
        vor_zaehler = self.max_zaehler
        vor_rect = _fenster_rechteck()
        war_max = self.maximiert
        try:
            Window.restore() if war_max else Window.maximize()
        except Exception:
            pass

        def pruefen(_dt):
            if self.max_zaehler != vor_zaehler or war_max or self.versteckt:
                return                                   # the system did it (event arrived)
            jetzt = _fenster_rechteck()
            if vor_rect is None or jetzt is None:
                return
            if abs((jetzt[2] - jetzt[0]) - (vor_rect[2] - vor_rect[0])) > 40 or \
                    abs((jetzt[3] - jetzt[1]) - (vor_rect[3] - vor_rect[1])) > 40:
                return                                   # size changed: it worked
            flaeche = _arbeitsbereich(jetzt)
            if flaeche is None:
                return
            self.man_max = vor_rect
            _fenster_rechteck(flaeche)
            self.maximiert = True
            self.root_tk._kt_rand_setzen(False)
            self.zeichnen()
        Clock.schedule_once(pruefen, 0.6)

    def _bar_zeigen(self, an):
        """Full screen: bar and its space off / on; the content area grows to the whole window."""
        self.versteckt = not an
        self.root_tk._kt_titel_h = HOEHE if an else 0
        if not an:
            self.root_tk._kt_rand = (0, 0, 0, 0)
        self.zeichnen()
        try:
            self.root_tk._kt_k_groesse(Window, self.root_tk._kt_fenster_w,
                                       self.root_tk._kt_fenster_h, erzwingen=True)
        except Exception:
            pass

    def vollbild(self, an):
        """Full screen on / off. Windows and X11: the borderless window is spread over the whole
        monitor (also over the task bar); elsewhere (Wayland, macOS) the SDL full screen. The
        title bar disappears and comes back; the earlier window state is restored."""
        from kivy.clock import Clock
        an = bool(an)
        if an == self.voll:
            return
        if an:
            if self.gespannt:                      # spread over all monitors: first back
                self.alle_umschalten()
            rect = _monitor_voll()
            self._voll_vorher = (_fenster_rechteck(), self.maximiert)
            self.voll = True
            if rect is not None:
                def jetzt(_dt=None):
                    self._bar_zeigen(False)
                    _fenster_rechteck(rect)
                    self._bar_zeigen(False)
                if self.maximiert:
                    Window.restore()
                    Clock.schedule_once(jetzt, 0.1)
                else:
                    jetzt()
            else:
                self._bar_zeigen(False)
                Window.fullscreen = "auto"
            return
        self.voll = False
        rect, maxi = self._voll_vorher or (None, False)
        self._voll_vorher = None
        if _monitor_voll_aktiv(Window):
            Window.fullscreen = False

        def zurueck(_dt=None):
            self._bar_zeigen(True)
            if rect is not None:
                _fenster_rechteck(rect)
            if maxi:
                Clock.schedule_once(lambda dt: Window.maximize(), 0.05)
        Clock.schedule_once(zurueck, 0.05)

    def alle_umschalten(self):
        """Spreads the window over all monitors / restores the size it had before."""
        from kivy.clock import Clock
        if self.gespannt:
            self.gespannt = False
            vorher, self._vorher = self._vorher, None
            if vorher:
                rect, maxi = vorher
                _fenster_rechteck(rect)
                if maxi:
                    Clock.schedule_once(lambda dt: Window.maximize(), 0.05)
            self.zeichnen()
            return
        flaeche = alle_monitore()
        rect = _fenster_rechteck()
        if not flaeche or rect is None:
            return
        self.gespannt = True

        def jetzt(_dt=None):
            _fenster_rechteck(flaeche)
            self.zeichnen()
        if self.maximiert:                       # first back to a normal window
            self._vorher = (None, True)
            Window.restore()

            def merken_und_spannen(_dt):
                self._vorher = (_fenster_rechteck(), True)
                jetzt()
            Clock.schedule_once(merken_und_spannen, 0.1)
        else:
            self._vorher = (rect, False)
            jetzt()

    # ---------------------------------------------------- drawing
    def _farben(self):
        bg = self.root_tk._kt_farbe_opt("background", (0.94, 0.94, 0.94, 1))
        dunkel = sum(bg[:3]) < 1.2
        leiste = bg if dunkel else _heller(bg, 0.92)
        rand = _heller(bg, 1.9) if dunkel else _heller(bg, 0.6)
        text = (0.95, 0.95, 0.95, 1) if dunkel else (0.1, 0.1, 0.1, 1)
        if not self.aktiv:
            text = tuple(c * 0.55 + b * 0.45 for c, b in zip(text[:3], leiste[:3])) + (1,)
        hover = _heller(leiste, 2.2) if dunkel else _heller(leiste, 0.85)
        return leiste, rand, text, hover

    def _symbol_textur(self):
        """The KatieCAD symbol (16x16) as texture for the left end of the bar; None if it cannot be
        loaded (then the bar has no symbol).
        """
        if self._symbol is None:
            self._symbol = False
            try:
                from katiecad.ui.app import _symbol_datei
                from PIL import Image
                from kivy.graphics.texture import Texture
                pfad = _symbol_datei("KatieCAD.png")
                if pfad:
                    im = Image.open(pfad).convert("RGBA").resize((16, 16), Image.Resampling.LANCZOS)
                    t = Texture.create(size=(16, 16), colorfmt="rgba")
                    t.blit_buffer(im.tobytes(), colorfmt="rgba", bufferfmt="ubyte")
                    t.flip_vertical()
                    self._symbol = t
            except Exception:
                self._symbol = False
        return self._symbol or None

    def zeichnen(self, *_a):
        """Draws the title bar: background, line at the bottom, title, symbol and the buttons with
        their hover state. macOS: three coloured dots on the left and the title centred; Windows
        / Linux: symbol and title left, buttons right. When maximised Windows puts the window
        frame partly off screen - the bar is drawn below that strip (`_kt_rand`).
        """
        if self.versteckt:                               # full screen: nothing to draw
            self._g.clear()
            self.size = (1, 1)
            return
        W, H = int(self.root_tk._kt_fenster_w), int(self.root_tk._kt_fenster_h)   # (Kivy lags)
        l, t, r, _b = self.root_tk._kt_rand
        H -= t                                           # maximised: frame strip above the bar
        self.pos, self.size = (0, H - HOEHE), (W, HOEHE)
        g = self._g
        g.clear()
        leiste, rand, text, hover = self._farben()
        y0 = H - HOEHE                                   # Kivy: bottom of the bar
        g.add(Color(*leiste))
        g.add(Rectangle(pos=(0, y0), size=(W, HOEHE + t)))   # incl. the strip above (maximised)
        g.add(Color(*rand))
        g.add(Rectangle(pos=(0, y0), size=(W, 1)))
        titel = self.root_tk._kt_titel or "KatieCAD"
        tex = fontmod.text_textur(titel, "TkDefaultFont")
        if MAC:
            farben = {"zu": (1.0, 0.37, 0.34, 1), "min": (1.0, 0.74, 0.18, 1), "max": (0.16, 0.79, 0.25, 1)}
            for name, x0, x1 in self.knoepfe():
                c = farben[name] if self.aktiv else (0.45, 0.45, 0.45, 1)
                g.add(Color(*c))
                g.add(Ellipse(pos=((x0 + x1) / 2 - 6, y0 + HOEHE / 2 - 6), size=(12, 12), segments=24))
                if self.hover in ("zu", "min", "max"):                # symbols on hover, like macOS
                    g.add(Color(0.3, 0.1, 0.1, 0.8))
                    cx, cy = (x0 + x1) / 2, y0 + HOEHE / 2
                    if name == "zu":
                        g.add(Line(points=[cx - 3, cy - 3, cx + 3, cy + 3], width=1))
                        g.add(Line(points=[cx - 3, cy + 3, cx + 3, cy - 3], width=1))
                    elif name == "min":
                        g.add(Line(points=[cx - 3.5, cy, cx + 3.5, cy], width=1))
                    else:
                        g.add(Line(points=[cx - 3, cy, cx + 3, cy], width=1))
                        g.add(Line(points=[cx, cy - 3, cx, cy + 3], width=1))
            if tex is not None:
                fontmod.text_zeichnen(g, tex, text, (int(W / 2 - tex.size[0] / 2),
                                                     int(y0 + HOEHE / 2 - tex.size[1] / 2)), tex.size)
            return
        x = 10 + l
        sym = self._symbol_textur()
        if sym is not None:
            g.add(Color(1, 1, 1, 1 if self.aktiv else 0.6))
            g.add(Rectangle(texture=sym, pos=(x, y0 + (HOEHE - 16) // 2), size=(16, 16)))
            x += 24
        if tex is not None:
            fontmod.text_zeichnen(g, tex, text, (x, int(y0 + HOEHE / 2 - tex.size[1] / 2)), tex.size)
        for name, x0, x1 in self.knoepfe():
            aktiv = self.hover == name or self.gedrueckt == name
            if aktiv:
                g.add(Color(*((0.77, 0.17, 0.11, 1) if name == "zu" else hover)))
                g.add(Rectangle(pos=(x0, y0 + 1), size=(x1 - x0, HOEHE - 1)))
            g.add(Color(*((1, 1, 1, 1) if aktiv and name == "zu" else text)))
            cx, cy = int((x0 + x1) / 2) + 0.5, int(y0 + HOEHE / 2) + 0.5
            if name == "alle":
                for dx in (-7, 1):                         # two screens side by side
                    g.add(Line(rectangle=(cx + dx, cy - 3, 6, 6), width=1))
                if self.gespannt:                          # filled while spread
                    g.add(Rectangle(pos=(cx - 7, cy - 3), size=(6, 6)))
                    g.add(Rectangle(pos=(cx + 1, cy - 3), size=(6, 6)))
            elif name == "min":
                g.add(Line(points=[cx - 5, cy, cx + 5, cy], width=1))
            elif name == "max":
                if self.maximiert:                        # restore: two overlapping squares
                    g.add(Line(rectangle=(cx - 5, cy - 5, 8, 8), width=1))
                    g.add(Line(points=[cx - 3, cy + 3, cx - 3, cy + 5, cx + 5, cy + 5, cx + 5, cy - 3,
                                       cx + 3, cy - 3], width=1))
                else:
                    g.add(Line(rectangle=(cx - 5, cy - 5, 10, 10), width=1))
            else:
                # close: both diagonals pixel by pixel (like Windows) - two 1-pixel GL lines
                # are rasterised differently and the X looks uneven
                px, py = int(cx) - 5, int(cy) - 5
                for i in range(11):
                    g.add(Rectangle(pos=(px + i, py + i), size=(1, 1)))
                    if i != 5:
                        g.add(Rectangle(pos=(px + i, py + 10 - i), size=(1, 1)))


def einrichten(root):
    """-> Titelleiste or None (system title bar)."""
    if not gewuenscht() or not getattr(Window, "custom_titlebar", False):
        return None
    leiste = Titelleiste(root)
    Window.add_widget(leiste)
    try:
        if not Window.set_custom_titlebar(leiste):
            Window.remove_widget(leiste)
            return None
    except Exception:
        Window.remove_widget(leiste)
        return None

    def maximiert(an):
        leiste.maximiert = an
        leiste.max_zaehler += 1
        leiste.man_max = None
        root._kt_rand_setzen(an)
        leiste.zeichnen()

    Window.bind(on_maximize=lambda *_a: maximiert(True), on_restore=lambda *_a: maximiert(False),
                on_minimize=lambda *_a: None, size=leiste.zeichnen)
    leiste.zeichnen()
    return leiste

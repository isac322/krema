# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""The pictures of single features in the release notes, after local.py in the same session.

See branding/screenshots/NOTES.md. `dock_pictures()` needs a session of 1920x1080,
`settings_pictures()` one of 2880x1800; both take names to retake only those. Each picture
is one grab of KWin's output, cropped to 1600x1000 (liquid-glass: the whole screen), in
the session's `features/`. Needs Plasma's additional wallpapers, and for `language`
Korean fonts, the locale ko_KR.UTF-8 and Krema's translations.
"""

from PIL import Image

HOME = Path("/home/alex")  # Kate shows the path
FEATURES = OUT / "features"
BROWSER = next((a for a in ("firefox", "org.mozilla.firefox") if Path(f"/usr/share/applications/{a}.desktop").exists()), "firefox")
PINS = [BROWSER if a == "firefox" else a for a in APPS]
SERVER = settings.__globals__  # server.py's own names, which its helpers read
SETTINGS_WINDOW = window


def pins(*apps):
    return ",".join(f"applications:{a}.desktop" for a in apps)


def desktop():
    """What every picture starts from; once per session."""
    if FEATURES.exists():
        return
    FEATURES.mkdir()
    # Keeps the recent files of the menu.
    service = Path("/usr/share/dbus-1/services/org.kde.ActivityManager.service")
    if service.exists() and sp.run(["pgrep", "-f", "kactivitymanagerd"], capture_output=True).returncode:
        quiet(re.search(r"^Exec=(.*)$", service.read_text(), re.M).group(1).split())
    setup(scale=1)
    if SERVER["_backdrop"]:
        SERVER["_backdrop"].terminate()
    files()


def scale(factor):
    global W, H
    sp.run(["kscreen-doctor", f"output.Virtual-0.scale.{factor}"], check=True, capture_output=True)
    W, H = round(WIDTH / factor), round(HEIGHT / factor)
    SERVER["WIDTH"], SERVER["HEIGHT"] = W, H  # settings() finds the dock with them
    time.sleep(2)


def start(factor, apps=PINS, **config):
    """An empty desktop at a scale of FACTOR, with Krema on CONFIG."""
    kwin_js("workspace.windowList().filter(w => w.normalWindow).forEach(w => w.closeWindow());")
    time.sleep(1.5)
    scale(factor)
    dock(**{"IconSize": 48, "PreviewEnabled": "true", "PinnedLaunchers": pins(*apps), **config})
    d.glide(W - 1, 1)
    time.sleep(1.5)


def grab(name, x=160, y=80, size=(1600, 1000)):
    """Save the screen, cropped at X, Y in pixels of the output."""
    still(name)
    Image.open(OUT / f"stills/{name}.png").crop((x, y, x + size[0], y + size[1])).save(FEATURES / f"{name}.png")
    print(name)


def files():
    """Made-up documents, and pictures from Plasma's wallpapers."""
    art = Path("/usr/share/wallpapers")
    for name in ("Pictures", "Documents", "Downloads/Invoices"):
        (HOME / name).mkdir(parents=True, exist_ok=True)
    for source, name in (("Altai", "Mountain lake"), ("ScarletTree", "Red tree"), ("ColorfulCups", "Paper cups")):
        largest = max((art / source / "contents/images").iterdir(), key=lambda p: p.stat().st_size)
        image = Image.open(largest).convert("RGB")
        w, h = image.size
        side = min(w, round(h * 1.6))
        image = image.crop(((w - side) // 2, 0, (w + side) // 2, round(side / 1.6)))
        image.resize((1920, 1200), Image.LANCZOS).save(HOME / f"Pictures/{name}.jpg", quality=92)
    shutil.copy(art / "Canopee/contents/images/3840x2160.png", HOME / "Pictures/Canopee.png")
    for name, text in {
        "Garden plan.md": "# Garden plan\n\n- Tomatoes by the south wall\n- Herbs next to the kitchen door\n- Two apple trees\n",
        "Travel notes.md": "# Travel notes\n\n1. Night train to Vienna\n2. Coffee at the market\n3. Boat on Thursday\n",
        "Shopping list.txt": "Flour\nEggs\nButter\nCinnamon\nApples\n",
    }.items():
        (HOME / "Documents" / name).write_text(text)
    downloads = HOME / "Downloads"
    shutil.copy(HOME / "Pictures/Mountain lake.jpg", downloads)
    Image.new("RGB", (1240, 1754), "white").save(downloads / "City guide.pdf")
    for name in ("Budget.ods", "Birdsong.wav"):
        (downloads / name).write_bytes(b"")


def in_dock(name):
    """Extents in its window of the first button of Krema with NAME in its name."""
    code = """
import json, sys
import gi
gi.require_version("Atspi", "2.0")
from gi.repository import Atspi
def walk(node, depth=0):
    if node is None or depth > 14:
        return
    if node.get_role_name() == "button" and sys.argv[1] in (node.get_name() or ""):
        r = node.get_extents(Atspi.CoordType.WINDOW)
        print(json.dumps([r.x, r.y, r.width, r.height]))
        sys.exit()
    for i in range(node.get_child_count()):
        walk(node.get_child_at_index(i), depth + 1)
root = Atspi.get_desktop(0)
for i in range(root.get_child_count()):
    app = root.get_child_at_index(i)
    if app and "krema" in (app.get_name() or "").lower():
        walk(app)
"""
    # A process per call: a client in this one would keep stale caches.
    found = sp.run(["python3", "-c", code, name], capture_output=True, text=True, timeout=60).stdout
    if not found:
        raise RuntimeError(f"no button {name!r} in the dock")
    return json.loads(found)


def surface(low, high):
    """Top of Krema's surface that is between LOW and HIGH logical pixels high."""
    return next(w["y"] for w in windows() if w["title"] == "" and low < w["h"] < high)


def point_at(name):
    """Glide to the middle of an item in the dock."""
    x, y, w, h = in_dock(name)
    point = x + w / 2, surface(100, 200) + y + h / 2
    d.glide(*point, steps=30, step_ms=10)
    return point


def okular(name, x, y, w, h):
    for config in (*Path.home().glob(".config/okular*rc"), *Path.home().glob(".local/s*/okular*rc")):
        config.unlink()  # every window starts with the side panel, which F7 hides
    quiet(["okular", str(HOME / f"Pictures/{name}.jpg")])
    wait_windows(name, 1)
    time.sleep(3)
    d.tap(0xFFC4)
    kwin_js(f"named('okular').forEach(w => {{ w.frameGeometry = {{x: {x}, y: {y}, width: {w}, height: {h}}}; }});")
    time.sleep(1)


def kate(name):
    quiet(["kate", "-n", str(HOME / "Documents" / name)])
    wait_windows(name, 1)
    time.sleep(3)


def minimize():
    kwin_js("workspace.windowList().filter(w => w.normalWindow).forEach(w => w.minimized = true);")
    time.sleep(2.5)


# --- The dock: a session of 1920x1080 ------------------------------------------


def pic_liquid_glass():
    # Not Gwenview: Plasma takes its windows for those of its importer, so it would be there twice.
    apps = [*PINS[:5], "org.kde.spectacle", *PINS[6:]]
    start(2.5, apps, IconSpacing=12, BackgroundStyle=4, ShadowEnabled="true")
    quiet(["gwenview", str(HOME / "Pictures/Canopee.png")])
    wait_windows("Gwenview", 1)
    time.sleep(5)
    # Below the end of the screen, so that the picture and not the status bar is behind the dock.
    place("gwenview", (46, 14, 676, 488))
    d.glide(W - 1, H - 1)
    time.sleep(2)
    grab("liquid-glass", 0, 0, (1920, 1080))


def pic_previews():
    start(2.25, [*PINS[:3], PINS[OKULAR], PINS[KATE], PINS[KCALC], PINS[SYSTEM]], ShadowEnabled="true")
    for name in ("Mountain lake", "Red tree", "Paper cups"):
        okular(name, 150, 10, 480, 340)
    minimize()
    x, _ = point_at("Okular")
    time.sleep(2)
    left, top, w, h = in_dock("Paper")
    top += surface(300, H - 5)
    move(x, top + h / 2, 0.6)  # straight up, so that Okular's icon stays large
    move(left + w - 30, top + h / 2, 0.5)
    move(left + w - 13, top + 16, 0.4)
    time.sleep(1.2)
    grab("previews")


def pic_folders():
    start(2.3, [*PINS[:3], PINS[SYSTEM]], ShadowEnabled="true", DockFolders=f"file://{HOME}/Downloads view=fan")
    click(*point_at("Downloads"))
    time.sleep(3)
    grab("folders")


def pic_minimized():
    start(3.4, [PINS[DOLPHIN], PINS[KATE], PINS[OKULAR]], IconSize=64, ShadowEnabled="true", ShowMinimizedWindows="true", SeparateRest="true")
    for name in ("Red tree", "Mountain lake"):
        okular(name, 60, 5, 320, 250)
    kate("Garden plan.md")
    place("kate", (60, 5, 320, 250))
    minimize()
    d.glide(W - 1, 1)
    time.sleep(1.2)
    grab("minimized")


def pic_floating_icons():
    start(3.4, [PINS[DOLPHIN], PINS[FIREFOX], PINS[KATE], PINS[SYSTEM]], IconSize=96, IconSpacing=14, ShadowEnabled="true",
          ShadowIconElevation=26, ShadowElevation=20, ShadowLightX=-180, ShadowLightY=-250, ShadowLightZ=500,
          ShadowLightRadius=6, ShadowIntensity=0.5)  # fmt: skip
    grab("floating-icons")


def pic_app_menu():
    start(1.8, ShadowEnabled="true", MenuRecentCount=3)
    kate("Shopping list.txt")
    close("kate")
    kate("Travel notes.md")
    kate("Garden plan.md")
    place("kate", (100, 80, 540, 340), (160, 110, 540, 340))
    rclick(*point_at("Kate"))
    time.sleep(2)
    grab("app-menu")
    key("esc")


# --- The Settings window: a session of 2880x1800 -------------------------------


def put_settings(x, y, w, h):
    kwin_js("workspace.windowList().filter(w => w.normalWindow && w.caption.endsWith('Krema')).forEach(w => {"
            f" w.frameGeometry = {{x: {x}, y: {y}, width: {w}, height: {h}}}; workspace.activeWindow = w; }});")  # fmt: skip
    time.sleep(1.5)


def open_settings(page, rect, factor=2, park=(1430, 890), **config):
    start(factor, **config)
    settings()
    put_settings(*rect)
    nav(page)
    d.glide(*park)
    time.sleep(1.2)


def pic_dock_items():
    open_settings("Dock Items", (180, 10, 1080, 655), ShowTrash="true", AppMenuEnabled="true", SeparateLaunchers="true", SeparateRest="true")
    grab("dock-items", 874, 232)


def pic_right_click_menu():
    order = [PINS[i] for i in (DOLPHIN, FIREFOX, KATE, OKULAR, KONSOLE, GWENVIEW, KCALC, SYSTEM)]
    open_settings("Right-Click Menu", (180, 10, 1080, 800), apps=order)
    group = find("Window")
    click(group["x"] + 100, group["y"] + 30, 1.2)
    grab("right-click-menu", 874, 232)


def pic_corners():
    open_settings("Look", (180, 10, 1080, 640), CornerRadius=20)
    handle = find("Corner radius")
    x, y = handle["x"] + 18, handle["y"] + 18
    d.glide(x, y)
    press()
    d.glide(x - 40, y + 40, steps=30)
    time.sleep(5)  # the hint on the handle fades
    grab("corners", 874, 224)
    release()


def pic_zoom_curve():
    open_settings("Size & Zoom", (270, 10, 1260, 1020), 1.6, (1790, 500), ZoomShape=3, ZoomCurve="25,95,45,5", MaxZoomFactor=1.8, ZoomSpreadFactor=1.8)
    for _ in range(2):
        d.glide(1500, 800)
        d.wheel(15)
        time.sleep(0.9)
    d.glide(1790, 500)
    time.sleep(0.8)
    grab("zoom-curve", 822, 550)


def pic_language():
    before = {k: os.environ.pop(k, None) for k in ("LC_ALL", "LANG", "LANGUAGE")}
    os.environ["LANG"] = "ko_KR.UTF-8"
    try:
        start(2, VisibilityMode=1, Language="ko")
        # settings() looks for the English title.
        SERVER["window"] = lambda name=None: next((w for w in windows() if w["title"].endswith("Krema") and w["w"] > 700), None)
        settings()
        put_settings(180, 10, 830, 850)
        put_settings(180, 10, 830, 850)  # its smallest size comes with the first
        here = SERVER["window"]()
        click(here["x"] + 100, here["y"] + 452, 1.5)  # About
        click(here["x"] + here["w"] - 70, 522, 1.2)  # the list of languages
        d.glide(900, 213)
        time.sleep(0.6)
        grab("language", 366, 80)
        key("esc")
    finally:
        SERVER["window"] = SETTINGS_WINDOW
        os.environ.pop("LANG")
        os.environ.update({k: v for k, v in before.items() if v is not None})


def take(names, known):
    desktop()
    for name in names or known:
        globals()[f"pic_{name.replace('-', '_')}"]()


def dock_pictures(*names):
    take(names, ("liquid-glass", "previews", "folders", "minimized", "floating-icons", "app-menu"))


def settings_pictures(*names):
    take(names, ("dock-items", "right-click-menu", "corners", "zoom-curve", "language"))

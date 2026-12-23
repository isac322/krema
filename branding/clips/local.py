# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Clips and stills from tools/qa-session (no Docker, no Rockchip board).

Usage, from the repository root; see NOTES.md, "Local session":

    tools/qa-session/qa-session up shoot --nvenc --size 2560x1440 --bin build/release/bin/krema
    (cat branding/clips/local.py; echo 'setup(); clip("zoom")') | tools/qa-session/qa-session run shoot

Runs inside the session: every helper of `help()` there is available. Points
are logical pixels of the 1280x720 screen (scale 2). Raw recordings and their
trim points go to the session's `raw/` directory for encode.sh.
"""

import shutil
import signal
import subprocess as sp
import threading

CLIPS = REPO / "branding/clips"
WALLPAPER = f"file://{REPO}/branding/wallpaper/latte-contours.png"
RAW = OUT / "raw"
TOOL = Path("/tmp/sessiontool")
W, H, BAND = 1280, 720, 640  # the screen, and the recorded bottom part of it
APPS = ["org.kde.dolphin", "firefox", "org.kde.konsole", "org.kde.kate", "org.kde.okular", "org.kde.gwenview",
        "org.kde.kcalc", "systemsettings"]  # fmt: skip
DOLPHIN, FIREFOX, KONSOLE, KATE, OKULAR, GWENVIEW, KCALC, SYSTEM = range(8)
BASE = {
    "IconSize": 72, "AttentionAnimationDuration": 3, "PreviewEnabled": "false",
    "PinnedLaunchers": ",".join(f"applications:{a}.desktop" for a in APPS),
}  # fmt: skip


def quiet(cmd, **kwargs):
    return sp.Popen(cmd, stdout=sp.DEVNULL, stderr=sp.DEVNULL, shell=isinstance(cmd, str), **kwargs)


def shell_js(code):
    sp.run(["gdbus", "call", "--session", "--dest", "org.kde.plasmashell", "--object-path", "/PlasmaShell",
            "--method", "org.kde.PlasmaShell.evaluateScript", code], check=True, capture_output=True)  # fmt: skip


def kwin_js(code, keep=False):
    """Run a KWin script; `named(cls)` in it lists the windows of an app. KEEP leaves it loaded."""
    path = OUT / "clip.js"
    path.write_text("const named = c => workspace.windowList().filter(w => w.normalWindow"
                    " && (w.resourceClass + w.resourceName).toLowerCase().includes(c));\n" + code)  # fmt: skip
    base = ["gdbus", "call", "--session", "--dest", "org.kde.KWin", "--object-path"]
    name = f"clip{time.time_ns()}"
    number = re.search(r"\d+", sp.run([*base, "/Scripting", "--method", "org.kde.kwin.Scripting.loadScript",
                                       str(path), name], check=True, capture_output=True, text=True).stdout).group()  # fmt: skip
    sp.run([*base, f"/Scripting/Script{number}", "--method", "org.kde.kwin.Script.run"], check=True, capture_output=True)
    time.sleep(0.15)
    if not keep:
        sp.run([*base, "/Scripting", "--method", "org.kde.kwin.Scripting.unloadScript", name], capture_output=True)


def setup(scale=2):
    """PipeWire, output scale, Plasma's desktop with the brand wallpaper, a neutral home."""
    global W, H
    RAW.mkdir(exist_ok=True)
    quiet("pipewire & sleep 1; wireplumber &")
    time.sleep(2.5)
    if scale != 1:
        sp.run(["kscreen-doctor", f"output.Virtual-0.scale.{scale}"], check=True, capture_output=True)
    W, H = round(WIDTH / scale), round(HEIGHT / scale)
    xml = "/usr/share/plasma-wayland-protocols/zkde-screencast-unstable-v1.xml"
    header = "zkde-screencast-unstable-v1.h"
    sp.run(f"wayland-scanner client-header {xml} {header} && wayland-scanner private-code {xml} zk.c"
           f" && cc -O2 -I. {CLIPS}/sessiontool.c zk.c -o {TOOL} -lwayland-client -lm",
           shell=True, check=True, cwd="/tmp")  # fmt: skip
    home = Path.home()
    for name in ("Desktop", "Documents", "Downloads", "Music", "Pictures", "Videos", "Projects/krema/src"):
        (home / name).mkdir(parents=True, exist_ok=True)
    for name in ("README.md", "CHANGELOG.md", "LICENSE", "CMakeLists.txt"):
        (home / "Projects/krema" / name).write_text(name + "\n")
    for name in ("Meeting notes.md", "Budget.ods", "Travel plan.odt", "Invoices/2026.pdf"):
        (home / "Documents" / name).parent.mkdir(exist_ok=True)
        (home / "Documents" / name).write_text(name)
    for name in ("krema-0.13.1.tar.gz", "Manual.pdf", "Photos.zip"):
        (home / "Downloads" / name).write_text(name)
    for name in ("roast-contours.png", "latte-contours.png"):
        shutil.copy(REPO / "branding/wallpaper" / name, home / "Pictures")
    (home / "Pictures/Screenshots").mkdir(exist_ok=True)
    (home / ".hidden").write_text("share\n")  # the sandbox's own folder
    # No real user or host name in the pictures.
    (home / ".bashrc").write_text("PS1='[alex@plasma \\W]$ '\nalias ls='ls --color=auto'\n")
    quiet(["plasmashell", "--no-respawn"])
    time.sleep(8)
    shell_js("panels().forEach(p => p.remove()); desktops().forEach(d => { d.wallpaperPlugin = 'org.kde.image';"
             " d.currentConfigGroup = ['Wallpaper', 'org.kde.image', 'General'];"
             f" d.writeConfig('Image', '{WALLPAPER}'); d.writeConfig('FillMode', 2); }});")  # fmt: skip
    time.sleep(2)


def dock(**config):
    """(Re)start Krema with the clip settings plus CONFIG."""
    RC.write_text("[General]\n" + "".join(f"{k}={v}\n" for k, v in {**BASE, **config}.items()))
    krema()


def icon(i, count=8):
    """Centre of launcher I at rest; the dock is centred on the bottom edge."""
    x, y, w, h = map(int, re.findall(r"updateRegionGeometry: QRect\((\d+),(\d+) (\d+)x(\d+)\)", log(0))[-1])
    return W / 2 + (i - (count - 1) / 2) * 76, y + h / 2


def move(x, y, seconds=0.8):
    """Glide the pointer at about 120 Hz."""
    d.glide(x, y, steps=max(2, round(seconds * 120)), step_ms=8.33)


def wait_windows(cls, count, timeout=20):
    end = time.time() + timeout
    while time.time() < end:
        found = [w for w in windows() if cls.lower() in w["title"].lower()]
        if len(found) >= count if count else not found:
            return found
        time.sleep(0.2)
    raise RuntimeError(f"{cls}: {len(found)} windows, expected {count}: {[w['title'] for w in windows()]}")


def place(cls, *rects):
    """Put the windows of an app at (x, y, w, h); the last one is active."""
    kwin_js(f"const r = {json.dumps(rects)}; named('{cls}').forEach((w, i) => {{ if (!r[i]) return;"
            " w.frameGeometry = {x: r[i][0], y: r[i][1], width: r[i][2], height: r[i][3]}; workspace.activeWindow = w; });")  # fmt: skip
    time.sleep(0.6)


def close(cls):
    kwin_js(f"named('{cls}').forEach(w => w.closeWindow());")
    time.sleep(1.2)


def record(name, action):
    """Record the bottom band of the screen while ACTION runs."""
    region = ["region", "0", str(H - BAND), str(W), str(BAND), "2"]
    tool = sp.Popen([str(TOOL), *region], stdout=sp.PIPE, stderr=sp.STDOUT, text=True)
    serial = None
    while serial is None:
        line = tool.stdout.readline()
        if not line:
            raise RuntimeError("no screencast")
        if found := re.search(r"serial (\d+)", line):
            serial = found.group(1)
    ready = Path("/tmp/rec.ready")
    ready.unlink(missing_ok=True)
    source = sp.Popen(["python3", str(CLIPS / "record.py"), serial, "-", "--ready", str(ready), "--trim",
                       str(RAW / f"{name}.trim")], stdout=sp.PIPE, stderr=(OUT / "record.log").open("w"))  # fmt: skip
    sink = sp.Popen(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-i", "-", "-c:v", "h264_nvenc", "-preset",
                     "p1", "-rc", "constqp", "-qp", "8", "-fps_mode", "passthrough", str(RAW / f"{name}.mkv")], stdin=source.stdout)  # fmt: skip
    source.stdout.close()
    # KWin sends the first frame on the first repaint.
    while not ready.exists():
        d.move(d.x + 1, d.y)
        time.sleep(0.05)
        d.move(d.x - 1, d.y)
        time.sleep(0.05)
    time.sleep(0.6)
    source.send_signal(signal.SIGUSR1)
    try:
        action()
    finally:
        source.send_signal(signal.SIGUSR1)
        time.sleep(0.3)
        source.send_signal(signal.SIGINT)
        source.wait(30)
        sink.wait(60)
        tool.terminate()
    print(name, (RAW / f"{name}.trim").read_text().strip(), (OUT / "record.log").read_text().strip()[-160:])


def clip(*names):
    for name in names:
        globals()[f"clip_{name}"]()


REST = 1000, 300  # where the pointer waits between clips


def clip_zoom():
    dock()
    d.move(*REST)
    time.sleep(1)
    first, last = icon(DOLPHIN), icon(SYSTEM)

    def action():
        time.sleep(0.4)
        move(*first, 1.1)
        move(*last, 2.6)
        move(*first, 2.6)
        move(*icon(KATE), 1.2)
        time.sleep(0.5)
        move(*REST, 0.9)
        time.sleep(0.7)

    record("zoom", action)


def clip_launch():
    dock()
    # KCalc reopens at the size it was closed with.
    quiet(["kcalc"])
    wait_windows("KCalc", 1)
    place("kcalc", (430, 130, 420, 430))
    close("kcalc")
    d.move(*REST)
    time.sleep(1)

    def action():
        time.sleep(0.4)
        move(*icon(KCALC), 0.9)
        time.sleep(0.4)
        d.click()
        time.sleep(0.15)
        move(*REST, 0.8)
        wait_windows("KCalc", 1)
        time.sleep(1.8)
        close("kcalc")
        time.sleep(0.8)

    record("launch", action)


def notify(count):
    """COUNT notifications of Konsole in turn; returns their ids."""
    ids = []
    for i in range(1, count + 1):
        ids.append(sp.run(["notify-send", "-p", "-t", "60000", "-a", "Konsole", "-i", "utilities-terminal",
                           "--hint=string:desktop-entry:org.kde.konsole", f"Build {i} of {count} finished",
                           "krema: ninja done"], check=True, capture_output=True, text=True).stdout.strip())  # fmt: skip
        time.sleep(1.0)
    return ids


def clip_attention():
    dock()
    # The popups come without a panel to sit next to: stack them in the picture.
    kwin_js("let y = 96; workspace.windowAdded.connect(w => { if (!w.notification"
            " && !w.criticalNotification) return; const g = w.frameGeometry;"
            " w.frameGeometry = {x: workspace.activeScreen.geometry.width - g.width - 16, y: y,"
            " width: g.width, height: g.height}; y += g.height + 8; });", keep=True)  # fmt: skip
    d.move(W / 2, 20)
    time.sleep(1)

    def action():
        time.sleep(0.6)
        ids = notify(3)
        time.sleep(2.4)
        for number in ids:
            sp.run(["gdbus", "call", "--session", "--dest", "org.freedesktop.Notifications", "--object-path",
                    "/org/freedesktop/Notifications", "--method",
                    "org.freedesktop.Notifications.CloseNotification", number], capture_output=True)  # fmt: skip
        time.sleep(1.2)

    record("attention", action)


def clip_progress():
    dock()
    d.move(W / 2, 20)
    unity = sp.Popen(["python3", str(CLIPS / "unity.py"), "org.kde.dolphin.desktop"], stdin=sp.PIPE, text=True,
                     stderr=sp.DEVNULL)  # fmt: skip

    def send(line):
        unity.stdin.write(line + "\n")
        unity.stdin.flush()

    send("progress-visible=false")
    time.sleep(1)

    def action():
        time.sleep(0.6)
        send("count=3 count-visible=true progress=0 progress-visible=true ramp=0:0.333:1.2")
        send("count=2 ramp=0.333:0.667:1.2")
        send("count=1 ramp=0.667:1:1.2")
        time.sleep(4.4)
        send("count=0 count-visible=false progress-visible=false")
        time.sleep(1.2)

    record("progress", action)
    unity.stdin.close()


def clip_wheel():
    dock()
    home = Path.home()
    for i, folder in enumerate(("Documents", "Downloads", "Pictures")):
        quiet(["dolphin", "--new-window", str(home / folder)])
        wait_windows("Dolphin", i + 1)
        time.sleep(0.8)
    place("dolphin", (250, 105, 600, 400), (340, 141, 600, 400), (430, 177, 600, 400))
    d.move(*REST)

    def action():
        time.sleep(0.4)
        move(*icon(DOLPHIN), 1.0)
        time.sleep(0.6)
        for _ in range(3):
            d.wheel(15)
            time.sleep(1.1)
        move(*REST, 1.0)
        time.sleep(0.5)

    record("wheel", action)
    close("dolphin")


def clip_reorder():
    dock()
    d.move(*REST)
    a, b = icon(KATE), icon(GWENVIEW)

    def carry(start, end):
        press()
        time.sleep(0.45)
        move(*end, 1.2)
        time.sleep(0.3)
        release(0.6)

    def action():
        time.sleep(0.4)
        move(*a, 1.0)
        time.sleep(0.3)
        carry(a, (b[0] + 10, b[1]))
        move(b[0] + 4, b[1], 0.15)
        carry(b, (a[0] - 10, a[1]))
        time.sleep(0.2)
        move(*REST, 1.0)
        time.sleep(0.5)

    record("reorder", action)


def clip_dodge():
    dock(VisibilityMode=2)
    quiet(["kate", "-n"])
    wait_windows("Kate", 1)
    time.sleep(1.5)
    place("kate", (330, 100, 620, 440))
    d.move(*REST)

    def action():
        time.sleep(0.4)
        move(640, 114, 0.9)
        press()
        move(640, 270, 1.3)
        release(1.4)
        press()
        move(640, 114, 1.3)
        release(0.3)
        move(*REST, 0.8)
        time.sleep(1.2)

    record("dodge", action)
    close("kate")


def clip_autohide():
    dock(VisibilityMode=1)
    d.move(640, 380)
    time.sleep(2.5)

    def action():
        time.sleep(0.6)
        move(600, H - 1, 0.8)
        time.sleep(1.1)
        move(*icon(GWENVIEW), 1.0)
        time.sleep(0.4)
        move(640, 380, 0.8)
        time.sleep(2.0)

    record("autohide", action)


def clip_keyboard():
    dock()
    d.move(W / 2, 20)
    time.sleep(1)

    def action():
        time.sleep(0.5)
        # What Meta+Alt+D is bound to.
        sp.run(["gdbus", "call", "--session", "--dest", "org.kde.kglobalaccel", "--object-path", "/component/krema",
                "--method", "org.kde.kglobalaccel.Component.invokeShortcut", "focus-dock"], capture_output=True)  # fmt: skip
        time.sleep(0.9)
        for name in ("right",) * 4 + ("left",) * 2:
            key(name, wait=0.55)
        time.sleep(0.4)
        key("esc")
        time.sleep(1.0)

    record("keyboard", action)


BUILD = r"""i=100; while :; do printf '\e[1;3%dm%s\e[0m  [%d/412] Building CXX object src/CMakeFiles/krema.dir\n' $((i%6+1)) "$(date +%T)" $i; i=$((i+1)); sleep 0.5; done"""
FILES = r"""cd ~/Projects/krema; while :; do for f in src README.md CHANGELOG.md LICENSE CMakeLists.txt; do printf '\e[32mformatting\e[0m %s\n' "$f"; sleep 0.5; done; done"""
WATCH = r"""while :; do for s in unit integration qml kwin e2e; do printf '\e[36m%-12s\e[0m \e[32mpassed\e[0m\n' $s; sleep 0.5; done; done"""


def konsole(*scripts):
    for i, script in enumerate(scripts):
        quiet(["konsole", "--separate", "--hide-menubar", "--hide-tabbar", "-e", "bash", "-c", script])
        wait_windows("Konsole", i + 1)
        time.sleep(0.6)


def thumbnail(index, count):
    """Centre of thumbnail INDEX in the open preview popup over Konsole."""
    x, y = icon(KONSOLE)
    return x + (index - (count - 1) / 2) * 212, y - 180


def clip_previews():
    dock(PreviewEnabled="true")
    konsole(BUILD)
    place("konsole", (360, 110, 560, 340))
    d.move(*REST)

    def action():
        time.sleep(0.4)
        move(*icon(KONSOLE), 1.0)
        time.sleep(2.2)
        move(*thumbnail(0, 1), 0.6)
        time.sleep(1.8)
        move(*REST, 0.9)
        time.sleep(1.2)

    record("previews", action)
    close("konsole")


def clip_groups():
    dock(PreviewEnabled="true")
    konsole(BUILD, FILES, WATCH)
    place("konsole", (130, 100, 500, 300), (380, 130, 500, 300), (640, 160, 500, 300))
    d.move(1200, 200)

    def action():
        time.sleep(0.4)
        move(*icon(KONSOLE), 0.9)
        time.sleep(1.4)
        move(*thumbnail(1, 3), 0.6)
        time.sleep(0.4)
        d.click()
        time.sleep(0.9)
        move(*icon(KONSOLE), 0.5)
        time.sleep(1.5)
        move(*thumbnail(2, 3), 0.6)
        time.sleep(0.4)
        d.click()
        time.sleep(0.8)
        move(1200, 200, 0.8)
        time.sleep(0.8)

    record("groups", action)
    close("konsole")


# --- The settings window ---------------------------------------------------

PARK = 1240, 130


def open_page(page, **config):
    """Settings on PAGE, in the middle of the band; returns its controls by name."""
    dock(**{"IconSize": 40, **config})
    settings()
    for _ in range(5):
        kwin_js("workspace.windowList().filter(w => w.caption.startsWith('Settings')).forEach(w =>"
                " { w.frameGeometry = {x: 140, y: 86, width: 1000, height: 526}; workspace.activeWindow = w; });")  # fmt: skip
        time.sleep(1)
        if window()["h"] < 526:
            break
    nav(page)
    d.move(*PARK)
    time.sleep(1.2)
    return handles()


def handles():
    return {c["name"]: (c["x"] + c["w"] / 2, c["y"] + c["h"] / 2) for c in reversed(_page_controls())}


def hold(end, seconds=1.0):
    press()
    time.sleep(0.15)
    move(*end, seconds)
    time.sleep(0.25)
    release(0.5)


def undo(times):
    for _ in range(times):
        key("ctrl", "z", wait=0.55)


def clip_settings():
    # Without reserved space KWin leaves the window alone while the dock grows.
    at = open_page("Size & Zoom", ReserveScreenSpace="false")

    def action():
        time.sleep(0.4)
        x, y = at["Icon size"]
        move(x, y, 0.8)
        hold((x + 44, y - 32), 1.3)
        time.sleep(0.4)
        x, y = handles()["Icon spacing"]
        move(x, y, 0.6)
        hold((x + 30, y), 1.0)
        time.sleep(0.5)
        undo(2)
        move(*PARK, 0.8)
        time.sleep(0.5)

    record("settings", action)


def clip_light():
    at = open_page("Light & Shadow", ShadowEnabled="true", ShadowIntensity=0.45)
    # The stage stays in place while the page scrolls to the moods.
    d.move(640, 560)
    for _ in range(12):
        d.wheel(15)
        time.sleep(0.05)
    d.move(*PARK)
    time.sleep(1)
    at = handles()

    def action():
        time.sleep(0.4)
        x, y = at["Light X"]
        move(x, y, 0.8)
        press()
        time.sleep(0.15)
        move(x - 130, y + 8, 1.1)
        move(x + 130, y + 8, 1.7)
        move(x + 20, y - 14, 0.9)
        release(0.4)
        move(*at["Evening"], 0.7)
        d.click()
        time.sleep(1.2)
        move(*at["Night"], 0.5)
        d.click()
        time.sleep(1.2)
        undo(3)
        move(*PARK, 0.8)
        time.sleep(0.5)

    record("light", action)


def clip_styles():
    at = open_page("Look")

    def action():
        time.sleep(0.4)
        for name in ("Transparent", "Tinted", "Acrylic", "Match Plasma"):
            move(*at[name], 0.6)
            d.click()
            time.sleep(1.1)
        move(*PARK, 0.8)
        time.sleep(0.5)

    record("styles", action)


# --- Stills: a session of 1920x1080, setup(scale=1) -------------------------


def still(name):
    """The whole screen with its real cursor, as stills/NAME.png."""
    from gi.repository import Gio, GLib
    from PIL import Image

    read, write = os.pipe()
    data = bytearray()

    def drain():
        while chunk := os.read(read, 1 << 20):
            data.extend(chunk)

    reader = threading.Thread(target=drain)
    reader.start()
    fds = Gio.UnixFDList.new()
    index = fds.append(write)
    os.close(write)
    options = {"include-cursor": GLib.Variant("b", True), "native-resolution": GLib.Variant("b", True)}
    reply = Gio.bus_get_sync(Gio.BusType.SESSION, None).call_with_unix_fd_list_sync(
        "org.kde.KWin", "/org/kde/KWin/ScreenShot2", "org.kde.KWin.ScreenShot2", "CaptureActiveScreen",
        GLib.Variant("(a{sv}h)", (options, index)), GLib.VariantType("(a{sv})"), 0, 5000, fds, None)  # fmt: skip
    del fds
    reader.join()
    os.close(read)
    meta = reply[0].unpack()[0]
    order = _driver.SCREENSHOT_BYTE_ORDER[meta["format"]]
    (OUT / "stills").mkdir(exist_ok=True)
    image = Image.frombuffer("RGBA", (meta["width"], meta["height"]), bytes(data), "raw", order, meta["stride"], 1)
    image.convert("RGB").save(OUT / f"stills/{name}.png")


def stills():
    apps = [*APPS[:6], "org.kde.spectacle", *APPS[6:7], "org.kde.plasma-systemmonitor", APPS[7]]
    pinned = ",".join(f"applications:{a}.desktop" for a in apps)
    dock(IconSize=56, PinnedLaunchers=pinned, ShadowEnabled="true")
    quiet(["kate", "-n"])
    wait_windows("Kate", 1)
    quiet(["dolphin", str(Path.home())])
    wait_windows("Dolphin", 1)
    quiet(["konsole", "--workdir", str(Path.home() / "Projects/krema"), "-e", "bash"])
    wait_windows("Konsole", 1)
    time.sleep(2)
    place("dolphin", (170, 100, 1000, 620))
    place("konsole", (1010, 350, 760, 470))
    kwin_js("named('kate').forEach(w => w.minimized = true);")
    type_text("ls")
    key("enter", wait=1)
    d.glide(960, 20)
    time.sleep(1.5)
    still("dock-overview")
    x, y, w, h = map(int, re.findall(r"updateRegionGeometry: QRect\((\d+),(\d+) (\d+)x(\d+)\)", log(0))[-1])
    move(x + 40, y + h / 2, 0.6)
    move(W / 2 - 30, y + h / 2, 0.8)  # Okular
    time.sleep(1.5)
    still("dock-zoom")
    d.glide(960, 20)
    kwin_js("for (const c of ['dolphin', 'konsole']) named(c).forEach(w => w.minimized = true);")
    settings()
    kwin_js("workspace.windowList().filter(w => w.caption.startsWith('Settings')).forEach(w =>"
            " { w.frameGeometry = {x: 380, y: 70, width: 1160, height: 850}; workspace.activeWindow = w; });")  # fmt: skip
    nav("Light & Shadow")
    light = handles()["Light X"]
    move(*light, 0.5)
    press()
    move(light[0] - 210, light[1] + 6, 0.8)
    release(0.6)
    d.glide(960, 20)
    time.sleep(1.5)
    still("settings")

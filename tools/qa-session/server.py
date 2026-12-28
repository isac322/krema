# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""In-sandbox half of qa-session: runs Python snippets in one namespace.

State persists between snippets. Everything public here is a helper for them;
`help()` lists the helpers. Coordinates are logical pixels: at `up --scale S`
a screenshot has S times as many. `backdrop()` changes what is behind the dock,
`renderer()`, `effects()` and `gpu_time()` tell what KWin and the GPU do.
"""

import contextlib
import importlib.util
import io
import json
import os
import re
import shutil
import socket
import subprocess
import sys
import time
import traceback
from pathlib import Path

REPO = Path(os.environ["KREMA_QA_REPO"])
OUT = Path.home() / "share" / os.environ["QA_NAME"]
RC = Path.home() / ".config/kremarc"
WIDTH, HEIGHT = int(os.environ["QA_WIDTH"]), int(os.environ["QA_HEIGHT"])
SCALE = float(os.environ["QA_SCALE"])
_GPU = os.environ["QA_GPU"]
_NODE = os.environ["KREMA_QA_RENDER_NODE"]

_spec = importlib.util.spec_from_file_location("driver", REPO / "tools/qa-wayland-driver.py")
_driver = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_driver)
d = _driver.SessionDriver()
_recorder = _driver.FrameRecorder(d, OUT / "frames")
_krema = None
_backdrop = None

KEYS = {
    "backspace": 0xFF08, "tab": 0xFF09, "enter": 0xFF0D, "esc": 0xFF1B, "home": 0xFF50, "left": 0xFF51,
    "up": 0xFF52, "right": 0xFF53, "down": 0xFF54, "pgup": 0xFF55, "pgdn": 0xFF56, "end": 0xFF57,
    "shift": 0xFFE1, "ctrl": 0xFFE3, "alt": 0xFFE9, "meta": 0xFFEB, "space": 0x20,
}  # fmt: skip


# --- Input ---------------------------------------------------------------


def click(x, y, wait=0.5, button=0x110):
    """Glide to a point and click it."""
    d.glide(x, y, steps=8, step_ms=12)
    time.sleep(0.08)
    d.click(button)
    time.sleep(wait)


def rclick(x, y, wait=0.8):
    """Right-click a point."""
    click(x, y, wait, 0x111)


def press():
    """Hold the left button down; pair with release() to look at a drag midway."""
    d._cmd("button 0x110 1")
    d.pressed = True
    time.sleep(0.08)


def release(wait=0.5):
    """Let the left button go."""
    time.sleep(0.08)
    d._cmd("button 0x110 0")
    d.pressed = False
    time.sleep(wait)


def drag(x0, y0, x1, y1, steps=24, step_ms=16, wait=0.5):
    """Drag from one point to another along an eased path."""
    d.glide(x0, y0, steps=8, step_ms=12)
    press()
    d.glide(x1, y1, steps=steps, step_ms=step_ms)
    release(wait)


def key(*names, wait=0.15):
    """Press a key or chord: key("tab"), key("ctrl", "z")."""
    d.combo(*[KEYS[n] if n in KEYS else ord(n) for n in names])
    time.sleep(wait)


def type_text(text):
    """Type ASCII text."""
    for char in text:
        d.tap(ord(char))
        time.sleep(0.03)


# --- Capture -------------------------------------------------------------


def shot(name, crop=None, scale=None):
    """Save the screen, or crop=(x0, y0, x1, y1), to NAME.png."""
    from PIL import Image

    path = OUT / f"{name}.png"
    if not _recorder.capture_frame(path):
        raise RuntimeError("KWin returned no screenshot")
    if crop or scale:
        image = Image.open(path)
        if crop:
            image = image.crop([round(edge * SCALE) for edge in crop])
        if scale:
            image = image.resize((round(image.width * scale), round(image.height * scale)))
        image.save(path)


def sheet(names, out, cols=2, scale=1.0):
    """Paste saved screenshots into one contact sheet, OUT.png."""
    from PIL import Image

    images = [Image.open(OUT / f"{name}.png") for name in names]
    width, height = images[0].size
    result = Image.new("RGB", (width * cols, height * -(-len(images) // cols)))
    for i, image in enumerate(images):
        result.paste(image, (i % cols * width, i // cols * height))
    result.resize((round(result.width * scale), round(result.height * scale))).save(OUT / f"{out}.png")


def video(action, name, interval=0.05):
    """Record NAME.mp4 while action() runs; returns the number of frames."""
    shutil.rmtree(OUT / "frames", ignore_errors=True)
    (OUT / "frames").mkdir()
    _recorder.interval_s = interval
    _recorder.start()
    try:
        action()
    finally:
        frames = _recorder.stop()
    _driver.FrameRecorder.encode_mp4(frames, OUT / f"{name}.mp4")
    return len(frames)


# --- KWin and the GPU ------------------------------------------------------


def _kwin(path, method, *args):
    return subprocess.run(
        ["gdbus", "call", "--session", "--dest", "org.kde.KWin", "--object-path", path, "--method", method, *args],
        check=True, capture_output=True, text=True,
    ).stdout  # fmt: skip


def renderer():
    """KWin's OpenGL renderer string; None if it does not render with OpenGL."""
    found = re.search(r"OpenGL renderer string: (.*?)\\n", _kwin("/KWin", "org.kde.KWin.supportInformation"))
    return found and found[1]


def effects():
    """Names of the effects KWin has loaded."""
    reply = _kwin("/Effects", "org.freedesktop.DBus.Properties.Get", "org.kde.kwin.Effects", "loadedEffects")
    return re.findall(r"'([^']*)'", reply)


def gpu_time(seconds):
    """Mean busy percent of the session's GPU over SECONDS; includes what the host does on it.

    To measure an animation, run it in a threading.Thread meanwhile.
    """
    device = Path("/sys/class/drm", Path(_NODE).name, "device").resolve()
    if (device / "vendor").read_text().strip() == "0x10de":
        result = subprocess.run(
            ["timeout", str(seconds), "nvidia-smi", "-i", device.name, "--query-gpu=utilization.gpu",
             "--format=csv,noheader,nounits", "-lms", "100"],
            capture_output=True, text=True,
        )  # fmt: skip
        samples = [int(line) for line in result.stdout.splitlines() if line.isdigit()]
        if not samples:
            raise RuntimeError(f"nvidia-smi gave no sample: {result.stdout}{result.stderr}")
    else:
        samples, end = [], time.monotonic() + seconds
        while not samples or time.monotonic() < end:
            samples.append(int((device / "gpu_busy_percent").read_text()))
            time.sleep(0.1)
    return round(sum(samples) / len(samples), 1)


def _check_renderer():
    for _ in range(100):
        with contextlib.suppress(subprocess.CalledProcessError):
            if name := renderer():
                break
        time.sleep(0.2)
    else:
        sys.exit(f"KWin reports no renderer; see {OUT}/kwin.log")
    if re.search("llvmpipe|softpipe|swrast", name):
        sys.exit(f"KWin renders in software: {name}")
    if not re.search({"amd": "AMD|Radeon", "nvidia": "NVIDIA", "auto": ""}[_GPU], name):
        sys.exit(f"KWin renders on {name}, not on the {_GPU} GPU")


# --- Krema and its windows -------------------------------------------------


def backdrop(what="/usr/share/wallpapers/Next/contents/images/5120x2880.png"):
    """Show an image (a path in the sandbox) or a colour ("#204060", "white") behind the dock."""
    global _backdrop
    path = Path(what).absolute()
    if "/" in str(what) and not path.is_file():
        raise FileNotFoundError(path)
    log_file = OUT / "backdrop.log"
    with log_file.open("w") as out:
        new = subprocess.Popen(
            ["qml6", str(REPO / "tools/qa-session/backdrop.qml"), "--", path.as_uri() if path.is_file() else what],
            stdout=out, stderr=subprocess.STDOUT,
        )  # fmt: skip
    for _ in range(150):
        if "backdrop shown" in log_file.read_text() or new.poll() is not None:
            break
        time.sleep(0.1)
    if new.poll() is not None or "backdrop shown" not in log_file.read_text():
        new.kill()
        raise RuntimeError(f"no backdrop {what!r}:\n{log_file.read_text()}")
    # The old one goes last, so that the screen never turns black.
    if _backdrop:
        _backdrop.terminate()
        _backdrop.wait(10)
    _backdrop = new
    time.sleep(0.3)


def krema():
    """(Re)start Krema with the current kremarc."""
    global _krema
    if alive():
        _krema.terminate()
        _krema.wait(10)
    # Debug messages are off by default; settings() reads the dock geometry from them.
    env = {**os.environ, "QT_LOGGING_RULES": "krema.*=true"}
    with (OUT / "krema.log").open("w") as out:
        _krema = subprocess.Popen([os.environ["QA_KREMA"]], env=env, stdout=out, stderr=subprocess.STDOUT)
    for _ in range(60):
        time.sleep(0.5)
        if "updateRegionGeometry" in log(0):
            time.sleep(1.5)
            return
    raise RuntimeError(f"Krema showed no dock:\n{log(20)}")


def alive():
    """Whether the Krema started by krema() still runs."""
    return _krema is not None and _krema.poll() is None


def log(lines=30):
    """The last lines of Krema's log; 0 for all of it."""
    return "\n".join((OUT / "krema.log").read_text(errors="replace").splitlines()[-lines:])


def warnings():
    """QML warnings and errors Krema logged since it started."""
    return sorted({line for line in log(0).splitlines() if "qrc:/" in line and "NOTIF-TRACE" not in line})


def cfg(*keys):
    """kremarc as a dict (General keys bare, others "Group.Key"), or just KEYS; None = default."""
    values, section = {}, ""
    for line in RC.read_text().splitlines() if RC.exists() else []:
        if line.startswith("["):
            section = line.strip("[]")
        elif "=" in line:
            name, value = line.split("=", 1)
            values[name if section == "General" else f"{section}.{name}"] = value
    return {k: values.get(k) for k in keys} if keys else values


def windows():
    """KWin's window list: dicts with title, x, y, w, h (client area), active, minimized."""
    script = OUT / "windows.js"
    script.write_text(
        "for (const w of workspace.windowList()) { const g = w.clientGeometry;"
        " console.info('WIN' + JSON.stringify({title: w.caption, x: g.x, y: g.y, w: g.width, h: g.height,"
        " active: w.active, minimized: w.minimized})); } console.info('WINEND');"
    )
    kwin_log = OUT / "kwin.log"
    offset = kwin_log.stat().st_size
    number = re.search(
        r"\d+", _kwin("/Scripting", "org.kde.kwin.Scripting.loadScript", str(script), f"qa{time.time_ns()}")
    ).group()
    _kwin(f"/Scripting/Script{number}", "org.kde.kwin.Script.run")
    for _ in range(40):
        time.sleep(0.15)
        text = kwin_log.read_bytes()[offset:].decode(errors="replace")
        if "WINEND" in text:
            _kwin(f"/Scripting/Script{number}", "org.kde.kwin.Script.stop")
            return [json.loads(line.split("WIN", 1)[1]) for line in text.splitlines() if "WIN{" in line]
    raise RuntimeError("KWin did not answer the window list script")


def window(name=None):
    """The settings window, None if closed; with NAME also saves a picture of its content."""
    found = next((w for w in windows() if w["title"].startswith("Settings")), None)
    if found and name:
        x, y = round(found["x"]), round(found["y"])
        shot(name, crop=(x, y, x + round(found["w"]), y + round(found["h"])))
    return found


def settings():
    """Open the settings window from the dock's context menu, as a user would."""
    if found := window():
        return found
    # Touch the dock's screen edge first: the dock may be hidden.
    edge = int(cfg("Edge")["Edge"] or 1)
    middle = WIDTH // 2, HEIGHT // 2
    d.glide(*middle, steps=4)
    d.glide(*{0: (middle[0], 0), 1: (middle[0], HEIGHT - 1), 2: (0, middle[1]), 3: (WIDTH - 1, middle[1])}[edge])
    time.sleep(1.2)
    x, y, w, h = map(int, re.findall(r"updateRegionGeometry: QRect\((\d+),(\d+) (\d+)x(\d+)\)", log(0))[-1])
    rclick(*((x + 4, y + h // 2) if w > h else (x + w // 2, y + 4)), wait=1.0)
    key("down")
    key("enter", wait=1.5)
    for _ in range(20):
        if found := window():
            time.sleep(1)
            return found
        time.sleep(0.5)
    raise RuntimeError("the settings window did not open")


def fresh(**config):
    """Start over: default settings plus CONFIG (e.g. Edge=2), wallpaper, Krema, settings window."""
    if alive():
        _krema.terminate()
        _krema.wait(10)
    RC.unlink(missing_ok=True)
    if config:
        RC.write_text("[General]\n" + "".join(f"{k}={v}\n" for k, v in config.items()))
    if _backdrop is None:
        backdrop()
    krema()
    return settings()


# --- Controls of the settings window ---------------------------------------

_ROLES = {"slider", "radio button", "check box", "switch", "toggle button", "push button", "button", "spin button",
          "combo box", "list item"}  # fmt: skip


def controls():
    """Accessible controls: dicts with name, role, value, checked, enabled and x, y, w, h."""
    origin = window()
    if not origin:
        raise RuntimeError("the settings window is closed")
    # A process per call: a client in this one would keep stale caches.
    result = subprocess.run(
        ["python3", str(REPO / "tools/qa-session/controls.py"), json.dumps(sorted(_ROLES))],
        capture_output=True, text=True, timeout=90,
    )  # fmt: skip
    if result.returncode:
        raise RuntimeError(result.stderr[-1000:])
    found = json.loads(result.stdout)
    for item in found:
        item["x"] += round(origin["x"])
        item["y"] += round(origin["y"])
    return found


def _is_page(item):
    return item["role"] == "list item" and item["description"].startswith("Settings page")


def pages():
    """Names of the settings pages, in sidebar order."""
    return [c["name"] for c in controls() if _is_page(c)]


def nav(page, wait=1.6):
    """Open a settings page by its name."""
    item = next((c for c in controls() if _is_page(c) and c["name"] == page), None)
    if not item:
        raise RuntimeError(f"no page {page!r}; there are {pages()}")
    click(item["x"] + item["w"] // 2, item["y"] + item["h"] // 2, wait)


def _page_controls():
    return [c for c in controls() if c["role"] != "list item"]


def find(name, role=None, index=0):
    """A control of the page, scrolled into view; None if it is not there."""
    area = window()
    top, bottom = area["y"], area["y"] + area["h"]
    last_y = None
    for _ in range(40):
        same = [c for c in _page_controls() if c["name"] == name and role in (None, c["role"])]
        if len(same) <= index:
            return None
        item = same[index]
        center = item["y"] + item["h"] / 2
        # Low in the window it is clear of a preview that stays on top.
        if top + area["h"] * 0.6 <= center <= bottom - area["h"] * 0.06:
            return item
        if item["y"] == last_y:  # Pinned, or scrolled as far as it goes.
            return item if top <= item["y"] and item["y"] + item["h"] <= bottom else None
        last_y = item["y"]
        d.glide(area["x"] + area["w"] - 24, bottom - 40, steps=2)
        d.wheel(15 if center > bottom - area["h"] * 0.06 else -15)
        time.sleep(0.45)
    return None


def _changes(before):
    after = cfg()
    return {k: after.get(k) for k in before.keys() | after.keys() if before.get(k) != after.get(k)}


def poke(name, role=None, index=0):
    """Operate one control with the pointer; returns the kremarc keys it changed, None if out of reach."""
    item = find(name, role, index)
    if not item:
        return None
    before = cfg()
    if item["role"] != "slider":
        click(item["x"] + item["w"] / 2, item["y"] + item["h"] / 2, 0.8)
        return _changes(before)
    # On a track the click sets a value; a round handle only takes focus.
    click(item["x"] + item["w"] * (0.62 if item["w"] > 100 else 0.5), item["y"] + item["h"] / 2)
    for name_ in ("right", "up", "left", "down"):
        same = [c for c in _page_controls() if c["name"] == name and c["role"] == "slider"]
        # Without focus the keys would change some other setting.
        if _changes(before) or len(same) <= index or not same[index]["focused"]:
            break
        key(name_, wait=0.4)
    return _changes(before)


def _checked():
    seen, result = {}, []
    for item in _page_controls():
        spot = item["name"], item["role"]
        index = seen[spot] = seen.get(spot, -1) + 1
        if item["checked"]:
            result.append((*spot, index))
    return result


def sweep(page, skip=()):
    """Operate every slider, option and switch of a page and print what each saved.

    Options and switches are put back, so that one does not hide the next.
    Returns the controls that need a look by hand: those that saved nothing,
    did not go back, or could not be reached. Controls that depend on another
    setting appear only if fresh(...) turned it on.
    """
    nav(page)
    suspicious, count = [], {}
    for item in _page_controls():
        name, role = item["name"], item["role"]
        if role not in ("slider", "radio button", "check box", "switch") or name in skip:
            continue
        index = count[name, role] = count.get((name, role), -1) + 1
        before, checked = cfg(), _checked()
        if not item["enabled"]:
            result = "disabled"
        elif role == "radio button" and (name, role, index) in checked:
            result = "already selected"
        elif (changed := poke(name, role, index)) is None:
            result = "NOT REACHABLE"
        else:
            result = ", ".join(f"{k}={'default' if v is None else v}" for k, v in changed.items()) or "NOTHING SAVED"
            if role != "slider":
                now = _checked()
                undo = [c for c in checked if c not in now] if role == "radio button" else [(name, role, index)]
                if now != checked:
                    for other in undo:
                        poke(*other)
                    if left := _changes(before):
                        result += f"; DID NOT GO BACK: {left}"
        if any(word in result for word in ("NOT REACHABLE", "NOTHING SAVED", "DID NOT GO BACK")):
            suspicious.append((name, role, result))
        print(f"  {name} [{role}] -> {result}")
    if not alive():
        raise RuntimeError(f"Krema died:\n{log(20)}")
    return suspicious


def help():  # noqa: A001 - shadowed on purpose for the snippets
    """List these helpers."""
    print("d: qa-wayland-driver SessionDriver (d.glide, d.wheel, ...); OUT, WIDTH, HEIGHT, SCALE")
    for name, value in globals().items():
        if not name.startswith("_") and getattr(value, "__module__", None) == __name__ and value.__doc__:
            print(f"{name}: {value.__doc__.splitlines()[0]}")


def _serve():
    os.chdir(OUT)
    Path("sock").unlink(missing_ok=True)
    server = socket.socket(socket.AF_UNIX)
    server.bind("sock")
    server.listen(4)
    namespace = dict(globals())
    while True:
        connection, _ = server.accept()
        data = b""
        while chunk := connection.recv(65536):
            data += chunk
        output, status = io.StringIO(), 0
        with contextlib.redirect_stdout(output):
            try:
                exec(compile(data.decode(), "<snippet>", "exec"), namespace)
            except BaseException:
                traceback.print_exc(file=output)
                status = 1
        with contextlib.suppress(OSError):
            connection.sendall(bytes([status]) + output.getvalue().encode())
        connection.close()


if __name__ == "__main__":
    _check_renderer()
    _serve()

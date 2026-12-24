#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Persistent Wayland fake-input driver and cursor-composited recorder for Krema QA.

On ``kwin_wayland --virtual`` (no physical mouse), ``wl_seat`` advertises
``WL_SEAT_CAPABILITY_POINTER`` only while an ``org_kde_kwin_fake_input`` client
remains connected. One-shot injectors that disconnect after each command cause
Qt clients to destroy ``wl_pointer`` between calls and drop clicks/leaves.

This helper compiles a tiny C Wayland client on demand into
``$XDG_CACHE_HOME/krema-qa/`` and exposes:

- ``probe``  Check current ``wl_seat`` capabilities (exits 0 only if pointer=1 & keyboard=1).
- ``hold``   Keep one ``org_kde_kwin_fake_input`` device open until terminated.
- ``daemon`` Run a persistent line-protocol input daemon on stdin (one connection,
             smoothstep ``glide``, clicks, keys, combos, wheel).

Import ``SessionDriver`` and ``FrameRecorder`` from Python scripts to drive
smooth eased pointer paths and record cursor-composited H.264 MP4 clips.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

_C_SOURCE = r"""
#define _POSIX_C_SOURCE 200809L
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>

static const struct wl_interface *no_types[] = {NULL, NULL, NULL};
static const struct wl_message fake_requests[] = {
    {"authenticate", "ss", no_types},
    {"pointer_motion", "ff", no_types},
    {"button", "uu", no_types},
    {"axis", "uf", no_types},
    {"touch_down", "2uff", no_types},
    {"touch_motion", "2uff", no_types},
    {"touch_up", "2u", no_types},
    {"touch_cancel", "2", no_types},
    {"touch_frame", "2", no_types},
    {"pointer_motion_absolute", "3ff", no_types},
    {"keyboard_key", "4uu", no_types},
    {"destroy", "5", no_types},
    {"keyboard_keysym", "6uu", no_types},
};
static const struct wl_interface fake_iface = {
    "org_kde_kwin_fake_input", 6,
    (int)(sizeof(fake_requests) / sizeof(fake_requests[0])), fake_requests, 0, NULL};

enum {
    OP_AUTH = 0,
    OP_BUTTON = 2,
    OP_AXIS = 3,
    OP_MOVE = 9,
    OP_KEYSYM = 12,
};

static struct wl_display *g_display = NULL;
static struct wl_proxy *g_fake = NULL;
static int g_probe_mode = 0;
static int g_fake_available = 0;
static struct wl_seat *g_seat = NULL;
static uint32_t g_seat_caps = 0;

static void seat_caps(void *data, struct wl_seat *seat, uint32_t caps) {
    (void)data; (void)seat;
    g_seat_caps = caps;
}
static void seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data; (void)seat; (void)name;
}
static const struct wl_seat_listener seat_listener = {seat_caps, seat_name};

static void on_global(void *data, struct wl_registry *reg, uint32_t name,
                      const char *iface, uint32_t version) {
    (void)data;
    if (strcmp(iface, "org_kde_kwin_fake_input") == 0 && version >= 6) {
        g_fake_available = 1;
        if (!g_probe_mode && !g_fake) {
            g_fake = wl_registry_bind(reg, name, &fake_iface, 6);
        }
    } else if (!g_seat && strcmp(iface, wl_seat_interface.name) == 0) {
        uint32_t v = version < 5 ? version : 5;
        g_seat = wl_registry_bind(reg, name, &wl_seat_interface, v);
        wl_seat_add_listener(g_seat, &seat_listener, NULL);
    }
}
static void on_remove(void *d, struct wl_registry *r, uint32_t n) {
    (void)d; (void)r; (void)n;
}
static const struct wl_registry_listener reg_listener = {on_global, on_remove};

static void flush_wl(void) {
    if (wl_display_roundtrip(g_display) < 0) {
        fprintf(stderr, "wayland connection lost\n");
        exit(1);
    }
}

static void do_move(double x, double y) {
    wl_proxy_marshal_flags(g_fake, OP_MOVE, NULL, 6, 0,
                           wl_fixed_from_double(x), wl_fixed_from_double(y));
    flush_wl();
}

static void do_button(unsigned code, unsigned state) {
    wl_proxy_marshal_flags(g_fake, OP_BUTTON, NULL, 6, 0, code, state);
    flush_wl();
}

static void do_keysym(unsigned sym, unsigned state) {
    wl_proxy_marshal_flags(g_fake, OP_KEYSYM, NULL, 6, 0, sym, state);
    flush_wl();
}

static void do_axis(double val) {
    wl_proxy_marshal_flags(g_fake, OP_AXIS, NULL, 6, 0, 0u, wl_fixed_from_double(val));
    flush_wl();
}

static void sleep_ms(int ms) {
    if (ms <= 0) return;
    struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&ts, NULL);
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: qa-fake-input probe | hold | daemon\n");
        return 2;
    }
    g_probe_mode = (strcmp(argv[1], "probe") == 0);
    g_display = wl_display_connect(NULL);
    if (!g_display) {
        fprintf(stderr, "no wayland display (WAYLAND_DISPLAY=%s)\n",
                getenv("WAYLAND_DISPLAY") ? getenv("WAYLAND_DISPLAY") : "(unset)");
        return 1;
    }
    struct wl_registry *reg = wl_display_get_registry(g_display);
    wl_registry_add_listener(reg, &reg_listener, NULL);
    wl_display_roundtrip(g_display);
    wl_display_roundtrip(g_display);
    wl_registry_destroy(reg);

    if (g_probe_mode) {
        int ptr = (g_seat_caps & WL_SEAT_CAPABILITY_POINTER) ? 1 : 0;
        int kbd = (g_seat_caps & WL_SEAT_CAPABILITY_KEYBOARD) ? 1 : 0;
        int tch = (g_seat_caps & WL_SEAT_CAPABILITY_TOUCH) ? 1 : 0;
        printf("caps=0x%x pointer=%d keyboard=%d touch=%d fake_input=%d\n",
               g_seat_caps, ptr, kbd, tch, g_fake_available);
        wl_display_disconnect(g_display);
        return (ptr && kbd) ? 0 : 1;
    }

    if (!g_fake) {
        fprintf(stderr, "org_kde_kwin_fake_input v6 unavailable\n");
        wl_display_disconnect(g_display);
        return 1;
    }

    wl_proxy_marshal_flags(g_fake, OP_AUTH, NULL, 6, 0, "krema-qa",
                           "persistent QA pointer and keyboard");
    flush_wl();

    if (strcmp(argv[1], "hold") == 0) {
        printf("READY\n");
        fflush(stdout);
        while (wl_display_dispatch(g_display) != -1) {
            /* keep fake_input connection alive */
        }
        wl_display_disconnect(g_display);
        return 0;
    }

    if (strcmp(argv[1], "daemon") == 0) {
        printf("READY\n");
        fflush(stdout);
        char line[512];
        while (fgets(line, sizeof(line), stdin)) {
            char *tok = strtok(line, " \t\r\n");
            if (!tok || tok[0] == '#') continue;
            if (strcmp(tok, "quit") == 0) {
                printf("OK\n");
                fflush(stdout);
                break;
            } else if (strcmp(tok, "ping") == 0) {
                flush_wl();
                printf("OK\n");
            } else if (strcmp(tok, "move") == 0) {
                char *sx = strtok(NULL, " \t\r\n"), *sy = strtok(NULL, " \t\r\n");
                if (sx && sy) { do_move(atof(sx), atof(sy)); printf("OK\n"); }
                else printf("ERR args\n");
            } else if (strcmp(tok, "glide") == 0) {
                char *sx1 = strtok(NULL, " \t\r\n"), *sy1 = strtok(NULL, " \t\r\n");
                char *sx2 = strtok(NULL, " \t\r\n"), *sy2 = strtok(NULL, " \t\r\n");
                char *sn = strtok(NULL, " \t\r\n"), *sms = strtok(NULL, " \t\r\n");
                if (sx1 && sy1 && sx2 && sy2) {
                    double x1 = atof(sx1), y1 = atof(sy1), x2 = atof(sx2), y2 = atof(sy2);
                    int steps = sn ? atoi(sn) : 18;
                    int step_ms = sms ? atoi(sms) : 25;
                    if (steps < 1) steps = 1;
                    for (int i = 1; i <= steps; ++i) {
                        double t = (double)i / (double)steps;
                        double e = t * t * (3.0 - 2.0 * t); /* smoothstep */
                        do_move(x1 + (x2 - x1) * e, y1 + (y2 - y1) * e);
                        sleep_ms(step_ms);
                    }
                    printf("OK\n");
                } else printf("ERR args\n");
            } else if (strcmp(tok, "button") == 0) {
                char *sb = strtok(NULL, " \t\r\n"), *ss = strtok(NULL, " \t\r\n");
                if (sb && ss) {
                    do_button((unsigned)strtoul(sb, NULL, 0), (unsigned)atoi(ss));
                    printf("OK\n");
                } else printf("ERR args\n");
            } else if (strcmp(tok, "click") == 0) {
                char *sb = strtok(NULL, " \t\r\n");
                unsigned b = sb ? (unsigned)strtoul(sb, NULL, 0) : 0x110u;
                do_button(b, 1);
                sleep_ms(40);
                do_button(b, 0);
                printf("OK\n");
            } else if (strcmp(tok, "key") == 0) {
                char *sk = strtok(NULL, " \t\r\n"), *ss = strtok(NULL, " \t\r\n");
                if (sk && ss) {
                    do_keysym((unsigned)strtoul(sk, NULL, 0), (unsigned)atoi(ss));
                    printf("OK\n");
                } else printf("ERR args\n");
            } else if (strcmp(tok, "tap") == 0) {
                char *sk = strtok(NULL, " \t\r\n");
                if (sk) {
                    unsigned s = (unsigned)strtoul(sk, NULL, 0);
                    do_keysym(s, 1);
                    sleep_ms(20);
                    do_keysym(s, 0);
                    printf("OK\n");
                } else printf("ERR args\n");
            } else if (strcmp(tok, "combo") == 0) {
                unsigned syms[16];
                int n = 0;
                char *sk;
                while (n < 16 && (sk = strtok(NULL, " \t\r\n")) != NULL) {
                    syms[n++] = (unsigned)strtoul(sk, NULL, 0);
                }
                for (int i = 0; i < n; ++i) do_keysym(syms[i], 1);
                sleep_ms(30);
                for (int i = n - 1; i >= 0; --i) do_keysym(syms[i], 0);
                printf("OK\n");
            } else if (strcmp(tok, "wheel") == 0) {
                char *sv = strtok(NULL, " \t\r\n");
                if (sv) { do_axis(atof(sv)); printf("OK\n"); }
                else printf("ERR args\n");
            } else {
                printf("ERR unknown %s\n", tok);
            }
            fflush(stdout);
        }
        wl_display_disconnect(g_display);
        return 0;
    }

    fprintf(stderr, "unknown command: %s\n", argv[1]);
    wl_display_disconnect(g_display);
    return 2;
}
"""


def _ensure_binary() -> Path:
    cache_base = Path(os.environ.get("XDG_CACHE_HOME", Path.home() / ".cache")) / "krema-qa"
    cache_base.mkdir(parents=True, exist_ok=True)
    digest = hashlib.sha256(_C_SOURCE.encode()).hexdigest()[:12]
    binary = cache_base / f"qa-fake-input-{digest}"
    if binary.exists() and os.access(binary, os.X_OK):
        return binary
    cc = shutil.which("cc") or shutil.which("gcc") or shutil.which("clang")
    if not cc:
        raise RuntimeError("No C compiler found to build qa-fake-input helper")
    # Sandboxes share this cache but not their pids, so those are no unique names.
    with tempfile.TemporaryDirectory(dir=cache_base) as tmp:
        src = Path(tmp) / "qa-fake-input.c"
        src.write_text(_C_SOURCE)
        tmp_bin = Path(tmp) / "qa-fake-input"
        subprocess.run(
            [cc, "-O2", "-Wall", "-Wextra", str(src), "-o", str(tmp_bin), "-lwayland-client", "-lm"],
            check=True,
        )
        tmp_bin.replace(binary)
    return binary


class SessionDriver:
    """Long-lived persistent ``org_kde_kwin_fake_input`` v6 driver.

    Keeps one Wayland connection open for the entire session so ``wl_seat``
    never drops ``WL_SEAT_CAPABILITY_POINTER``.
    """

    def __init__(self) -> None:
        self._bin = _ensure_binary()
        self._proc = subprocess.Popen(
            [str(self._bin), "daemon"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        assert self._proc.stdout is not None
        ready = self._proc.stdout.readline().strip()
        if ready != "READY":
            raise RuntimeError(f"qa-fake-input daemon failed to start: {ready!r}")
        self.x: float = 0.0
        self.y: float = 0.0
        self.pressed: bool = False
        self.last_click_time: float = 0.0
        self.hud_label: str = ""

    def _cmd(self, line: str) -> None:
        assert self._proc.stdin is not None and self._proc.stdout is not None
        self._proc.stdin.write(line + "\n")
        self._proc.stdin.flush()
        reply = self._proc.stdout.readline().strip()
        if not reply.startswith("OK"):
            raise RuntimeError(f"daemon command {line!r} failed: {reply!r}")

    def move(self, x: float, y: float) -> None:
        self._cmd(f"move {x:.1f} {y:.1f}")
        self.x, self.y = float(x), float(y)

    def glide(self, x: float, y: float, steps: int = 18, step_ms: int = 25, label: str = "") -> None:
        """Move smoothly along a smoothstep curve from the current position."""
        if label:
            self.hud_label = label
        x0, y0 = self.x, self.y
        for i in range(1, max(1, steps) + 1):
            t = i / max(1, steps)
            e = t * t * (3.0 - 2.0 * t)
            nx = x0 + (x - x0) * e
            ny = y0 + (y - y0) * e
            self.move(nx, ny)
            time.sleep(step_ms / 1000.0)

    def click(self, button: int = 0x110, hold_s: float = 0.04, label: str = "") -> None:
        if label:
            self.hud_label = label
        self.pressed = True
        self.last_click_time = time.monotonic()
        self._cmd(f"button {hex(button)} 1")
        time.sleep(hold_s)
        self._cmd(f"button {hex(button)} 0")
        self.pressed = False

    def tap(self, keysym: int, label: str = "") -> None:
        if label:
            self.hud_label = label
        self._cmd(f"tap {hex(keysym)}")

    def combo(self, *keysyms: int, label: str = "") -> None:
        if label:
            self.hud_label = label
        args = " ".join(hex(k) for k in keysyms)
        self._cmd(f"combo {args}")

    def wheel(self, delta: float, label: str = "") -> None:
        if label:
            self.hud_label = label
        self._cmd(f"wheel {delta:.1f}")

    def close(self) -> None:
        if self._proc.poll() is None:
            try:
                self._cmd("quit")
            except Exception:
                self._proc.terminate()
            self._proc.wait(timeout=3)

    def __enter__(self) -> "SessionDriver":
        return self

    def __exit__(self, *_: object) -> None:
        self.close()


# Byte order of the 32-bit QImage::Format values KWin ScreenShot2 reports.
SCREENSHOT_BYTE_ORDER = {4: "BGRA", 5: "BGRA", 6: "BGRA", 16: "RGBA", 17: "RGBA", 18: "RGBA"}


class FrameRecorder:
    """Capture KWin ScreenShot2 frames and composite cursor + click ripple + HUD."""

    def __init__(self, driver: SessionDriver, out_dir: Path, interval_s: float = 0.08) -> None:
        self.driver = driver
        self.out_dir = Path(out_dir)
        self.out_dir.mkdir(parents=True, exist_ok=True)
        self.interval_s = interval_s
        self._stop = threading.Event()
        self._thread: threading.Thread | None = None
        self.frames: list[tuple[Path, float]] = []

    def capture_frame(self, dest: Path) -> bool:
        """Grab one frame via KWin ScreenShot2, composite cursor + HUD, and save PNG."""
        from gi.repository import Gio, GLib
        from PIL import Image

        r_fd, w_fd = os.pipe()
        raw = bytearray()

        def _drain() -> None:
            while chunk := os.read(r_fd, 65536):
                raw.extend(chunk)

        reader = threading.Thread(target=_drain, daemon=True)
        reader.start()
        try:
            bus = Gio.bus_get_sync(Gio.BusType.SESSION, None)
            fd_list = Gio.UnixFDList.new()
            idx = fd_list.append(w_fd)
            os.close(w_fd)
            w_fd = -1
            reply = bus.call_with_unix_fd_list_sync(
                "org.kde.KWin.ScreenShot2",
                "/org/kde/KWin/ScreenShot2",
                "org.kde.KWin.ScreenShot2",
                "CaptureActiveScreen",
                GLib.Variant("(a{sv}h)", ({"native-resolution": GLib.Variant("b", True)}, idx)),
                GLib.VariantType("(a{sv})"),
                Gio.DBusCallFlags.NONE,
                5000,
                fd_list,
                None,
            )
            del fd_list
            reader.join(timeout=5)
            meta = reply[0].unpack()[0]
            width = int(meta["width"])
            height = int(meta["height"])
            stride = int(meta.get("stride", width * 4))
            byte_order = SCREENSHOT_BYTE_ORDER[int(meta["format"])]
            origin_x = float(meta.get("x", 0.0))
            origin_y = float(meta.get("y", 0.0))
            scale = float(meta.get("scale", 1.0))
        finally:
            if w_fd >= 0:
                os.close(w_fd)
            reader.join(timeout=1)
            os.close(r_fd)
        if len(raw) < stride * height:
            return False
        img = Image.frombuffer("RGBA", (width, height), bytes(raw), "raw", byte_order, stride, 1).copy()
        click_age = time.monotonic() - self.driver.last_click_time if self.driver.last_click_time > 0 else -1.0
        px = (self.driver.x - origin_x) * scale
        py = (self.driver.y - origin_y) * scale
        self.composite_cursor(img, px, py, self.driver.pressed, click_age, self.driver.hud_label)
        img.convert("RGB").save(dest)
        return True

    def start(self) -> None:
        if self._thread is not None and self._thread.is_alive():
            raise RuntimeError("FrameRecorder is already running")
        self._stop.clear()
        self.frames.clear()

        def _loop() -> None:
            idx = 0
            while not self._stop.is_set():
                t0 = time.monotonic()
                frame_path = self.out_dir / f"frame-{idx:05d}.png"
                if self.capture_frame(frame_path):
                    self.frames.append((frame_path, t0))
                    idx += 1
                remaining = self.interval_s - (time.monotonic() - t0)
                if remaining > 0:
                    self._stop.wait(remaining)

        self._thread = threading.Thread(target=_loop, daemon=True)
        self._thread.start()

    def stop(self) -> list[tuple[Path, float]]:
        self._stop.set()
        if self._thread is not None:
            self._thread.join(timeout=5)
            if self._thread.is_alive():
                raise RuntimeError("FrameRecorder capture thread did not exit within 5s")
            self._thread = None
        return list(self.frames)

    @staticmethod
    def composite_cursor(image, x: float, y: float, pressed: bool, click_age_s: float, hud: str = "") -> None:
        """Overlay a crisp arrow cursor, click ripple, and optional HUD pill onto a PIL Image."""
        from PIL import ImageDraw

        draw = ImageDraw.Draw(image, "RGBA")
        ix, iy = int(round(x)), int(round(y))
        if pressed:
            r = 16
            draw.ellipse((ix - r, iy - r, ix + r, iy + r), outline=(214, 154, 94, 235), width=3)
        elif 0.0 <= click_age_s < 0.35:
            r = int(10 + click_age_s * 60)
            alpha = max(0, int(220 * (1.0 - click_age_s / 0.35)))
            draw.ellipse((ix - r, iy - r, ix + r, iy + r), outline=(214, 154, 94, alpha), width=3)
        arrow = [
            (ix, iy),
            (ix, iy + 22),
            (ix + 5, iy + 17),
            (ix + 10, iy + 25),
            (ix + 13, iy + 23),
            (ix + 8, iy + 15),
            (ix + 15, iy + 15),
        ]
        draw.polygon(arrow, fill=(255, 255, 255, 255), outline=(17, 12, 9, 255))
        if hud:
            bbox = draw.textbbox((0, 0), hud)
            tw, th = bbox[2] - bbox[0], bbox[3] - bbox[1]
            pad_x, pad_y = 12, 7
            draw.rounded_rectangle(
                (16, 16, 16 + tw + pad_x * 2, 16 + th + pad_y * 2),
                radius=10,
                fill=(17, 12, 9, 210),
                outline=(214, 154, 94, 160),
                width=1,
            )
            draw.text((16 + pad_x, 16 + pad_y), hud, fill=(244, 236, 224, 255))

    @staticmethod
    def encode_mp4(frames: list[tuple[Path, float]], output_mp4: Path, ffmpeg: str = "ffmpeg") -> None:
        """Encode timestamped PNG frames to a browser-playable H.264 MP4."""
        if not frames:
            raise ValueError("No frames to encode")
        def _esc(p: Path) -> str:
            return str(p.resolve()).replace("'", "'\\''")

        with tempfile.NamedTemporaryFile("w", suffix=".ffconcat", delete=False) as f:
            concat_path = Path(f.name)
            f.write("ffconcat version 1.0\n")
            for i, (path, ts) in enumerate(frames):
                f.write(f"file '{_esc(path)}'\n")
                if i + 1 < len(frames):
                    dur = max(0.02, frames[i + 1][1] - ts)
                    f.write(f"duration {dur:.4f}\n")
            f.write(f"file '{_esc(frames[-1][0])}'\n")
        try:
            subprocess.run(
                [
                    ffmpeg, "-y", "-f", "concat", "-safe", "0", "-i", str(concat_path),
                    "-fps_mode", "vfr", "-an",
                    "-c:v", "libx264", "-pix_fmt", "yuv420p", "-crf", "23",
                    "-movflags", "+faststart", str(output_mp4),
                ],
                check=True,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.PIPE,
            )
        finally:
            concat_path.unlink(missing_ok=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Persistent Wayland fake-input helper for Krema QA")
    parser.add_argument("command", choices=["probe", "hold", "daemon"], help="Mode to run")
    args = parser.parse_args(argv)
    binary = _ensure_binary()
    os.execv(str(binary), [str(binary), args.command])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

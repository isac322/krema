#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Runs a command in a directory of its own, $KREMA_TEST_SESSION. Afterwards ends
everything that the command left running, then removes the directory: with a
process that still writes there, that would fail.

Usage: subreaper.py <command> [argument...]

Services and KIO workers detach: they leave the process group and lose their
parent. This process is a child subreaper, so it becomes their parent, and the
kernel tells when no descendant is left, whatever they start meanwhile.

Exits with the status of the command, or 128 + n when signal n ended it. SIGINT
and SIGTERM end the command early.
"""

import ctypes
import os
import signal
import sys
import tempfile
import time

PR_SET_CHILD_SUBREAPER = 36  # linux/prctl.h
# Seconds that processes get to end after SIGTERM, and again after SIGKILL. Not
# SIGKILL at once: xdg-document-portal has to unmount its directory.
GRACE = 5


def children() -> list[int]:
    with open("/proc/thread-self/children", encoding="ascii") as file:
        return [int(pid) for pid in file.read().split()]


def name(pid: int) -> str:
    with open(f"/proc/{pid}/comm", encoding="utf-8", errors="replace") as file:
        return f"{file.read().strip()} ({pid})"


def run(command: list[str]) -> int:
    if ctypes.CDLL(None).prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0) != 0:
        sys.exit("subreaper.py: cannot become a child subreaper")
    signals = {signal.SIGCHLD, signal.SIGINT, signal.SIGTERM}
    mask = signal.pthread_sigmask(signal.SIG_BLOCK, signals)
    with tempfile.TemporaryDirectory(prefix="krema-") as directory:
        env = {**os.environ, "KREMA_TEST_SESSION": directory}
        # Python ignores SIGPIPE and SIGXFSZ. The command should not.
        default = [signal.SIGPIPE, signal.SIGXFSZ]
        command_pid = os.posix_spawnp(command[0], command, env, setsigmask=mask, setsigdef=default)
        return end(command_pid, signals)


def end(command_pid: int, signals: set[signal.Signals]) -> int:
    """Waits for the command, then ends what is left. Returns the exit status."""
    status = 1
    told_to_end = set()
    deadline = None  # for SIGTERM. Set when the command has ended or has to.
    while True:
        try:
            while (ended := os.waitpid(-1, os.WNOHANG))[0] != 0:
                told_to_end.discard(ended[0])
                if ended[0] == command_pid and deadline is None:
                    status = os.waitstatus_to_exitcode(ended[1])
                    if status < 0:
                        status = 128 - status
                    deadline = time.monotonic() + GRACE
        except ChildProcessError:  # nothing is left
            return status

        if deadline is None:
            received = signal.sigwait(signals)
            if received != signal.SIGCHLD:
                status = 128 + received
                deadline = time.monotonic() + GRACE
            continue

        now = time.monotonic()
        if now >= deadline + GRACE:
            left = ", ".join(name(pid) for pid in children())
            print(f"subreaper.py: still running {GRACE} s after SIGKILL: {left}", file=sys.stderr)
            return 1
        for pid in children():
            if now >= deadline:
                os.kill(pid, signal.SIGKILL)
            elif pid not in told_to_end:
                os.kill(pid, signal.SIGTERM)
                told_to_end.add(pid)
        # No signal tells that a child has left one of its own behind: look again.
        signal.sigtimedwait({signal.SIGCHLD}, 0.05)


if __name__ == "__main__":
    sys.exit(run(sys.argv[1:]))

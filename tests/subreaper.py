#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Runs a command, then ends everything that it left running.

Usage: subreaper.py <command> [argument...]

Services and KIO workers detach: they leave the process group and lose their
parent. This process is a child subreaper, so it becomes their parent, and the
kernel tells when no descendant is left, whatever they start meanwhile.

Exits with the status of the command, or 128 + n when signal n ended it.
SIGINT and SIGTERM end the command early.
"""

import ctypes
import os
import signal
import sys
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


def main() -> int:
    if ctypes.CDLL(None).prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0) != 0:
        sys.exit("subreaper.py: cannot become a child subreaper")
    signals = {signal.SIGCHLD, signal.SIGINT, signal.SIGTERM}
    mask = signal.pthread_sigmask(signal.SIG_BLOCK, signals)
    # Python ignores SIGPIPE and SIGXFSZ. The command should not.
    command = os.posix_spawnp(
        sys.argv[1], sys.argv[1:], os.environ, setsigmask=mask, setsigdef=[signal.SIGPIPE, signal.SIGXFSZ]
    )
    status = 1
    told_to_end = set()
    deadline = None  # for SIGTERM. Set when the command has ended or has to.
    while True:
        try:
            while (ended := os.waitpid(-1, os.WNOHANG))[0] != 0:
                told_to_end.discard(ended[0])
                if ended[0] == command:
                    status = os.waitstatus_to_exitcode(ended[1])
                    deadline = deadline or time.monotonic() + GRACE
        except ChildProcessError:  # nothing is left
            return status if status >= 0 else 128 - status

        if deadline is None:
            if signal.sigwait(signals) != signal.SIGCHLD:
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
    sys.exit(main())

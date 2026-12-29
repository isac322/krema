# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Condition-based waiting. Never assert on a fixed sleep."""

from __future__ import annotations

import time
from typing import Callable, TypeVar

T = TypeVar("T")

#: Poll interval for predicates that only ask KWin (one scripting round trip,
#: a few ms): window mapped/unmapped. AT-SPI predicates cost tens of ms per
#: poll and keep the default.
KWIN_POLL_INTERVAL = 0.02


#: Pause between the two times that krema has to be at rest.
REST_INTERVAL = 0.02


#: Only ends a wait for something that never comes. It says nothing about
#: speed: on a busy machine Krema can take many times longer than usual. The
#: C++ tests use the same limit (tests/waitlimit.h). pytest ends a test after
#: 300 s.
#:
#: Not for a wait whose length is what the test checks, or that expects
#: something not to happen: pass those a ``timeout``.
WAIT_LIMIT = 60.0


class WaitTimeout(AssertionError):
    """A wait_until() condition did not become truthy in time.

    Subclasses AssertionError so pytest reports it as a test failure, not an
    error, and shows the last observed value.
    """


def wait_until(
    predicate: Callable[[], T],
    timeout: float = WAIT_LIMIT,
    interval: float = 0.05,
    message: str | Callable[[], str] | None = None,
    *,
    deadline: float | None = None,
) -> T:
    """Poll ``predicate`` until it returns a truthy value and return that value.

    Exceptions raised by the predicate count as "not yet" (the element may not
    exist yet, D-Bus may be starting); the last one is chained into the
    WaitTimeout raised after ``timeout`` seconds. The first pauses are shorter
    than ``interval``: most conditions come true within a few ms. When
    ``deadline`` is provided, it is the absolute monotonic time shared with
    another staged wait, and ``timeout`` remains the label in a failure.
    """
    end = time.monotonic() + timeout if deadline is None else deadline
    pause = min(interval, 0.005)
    last_value: object = None
    last_error: BaseException | None = None
    while True:
        try:
            last_value = predicate()
            last_error = None
            if last_value:
                return last_value  # type: ignore[return-value]
        except Exception as e:  # noqa: BLE001 - "not yet" by contract
            last_error = e
        if time.monotonic() >= end:
            break
        time.sleep(min(pause, end - time.monotonic()))
        pause = min(interval, 2 * pause)
    text = message() if callable(message) else message
    detail = f"last value: {last_value!r}"
    if last_error is not None:
        detail += f"; last error: {last_error!r}"
    raise WaitTimeout(f"{text or 'condition not met'} within {timeout}s ({detail})") from last_error


def wait_stable(
    getter: Callable[[], T],
    duration: float = 0.5,
    timeout: float = WAIT_LIMIT,
    interval: float = 0.05,
    *,
    accept: Callable[[T], bool] | None = None,
    first: tuple[T, float] | None = None,
    at_rest: Callable[[], bool] | None = None,
) -> T:
    """Wait until ``getter()`` returns the same value for ``duration`` seconds.

    For settling animations (zoom, show/hide) before measuring geometry.
    Samples are at most ``interval`` apart (plus the getter's own time); the
    last pause is shortened so the sample that completes ``duration`` is
    taken as soon as the window has elapsed.

    With ``accept``, only accepted observations count toward stability. A
    rejected sample restarts the interval, even if its value is unchanged.
    This keeps a temporarily stable but incomplete layout from being ready.
    ``first`` is a sample the caller took itself, as (value, time.monotonic()
    after reading it), so that its other lookups run inside the window.

    ``at_rest`` (Krema.at_rest, for values that krema animates or lays out)
    ends the wait early: a value that is the same before and after krema said
    twice that nothing moves has settled. While an endless animation runs, e.g.
    in a Settings preview, ``duration`` decides as before, less the time that
    krema was too busy to answer: nothing moves while it is stalled.
    """
    deadline = time.monotonic() + timeout
    value, read_at = first or (getter(), time.monotonic())
    since = read_at if accept is None or accept(value) else None
    rests = 0
    sampled_at = read_at
    while time.monotonic() < deadline:
        resting = at_rest is not None and since is not None and at_rest()
        remaining = duration - (time.monotonic() - since) if since is not None else duration
        time.sleep(min(REST_INTERVAL if resting else interval, max(0.0, remaining)))
        current = getter()
        if at_rest is not None and since is not None:
            now = time.monotonic()
            since += max(0.0, now - sampled_at - 2 * interval)
            sampled_at = now
        accepted = accept is None or accept(current)
        rests = rests + 1 if resting and accepted and current == value else 0
        if rests == 2:
            return value
        if not accepted:
            value = current
            since = None
        elif current != value or since is None:
            value = current
            since = sampled_at = time.monotonic()
        elif time.monotonic() - since >= duration:
            return value
    raise WaitTimeout(f"value did not settle for {duration}s within {timeout}s (last: {value!r})")

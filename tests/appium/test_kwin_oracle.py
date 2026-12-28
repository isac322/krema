# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Public KWin oracle contracts exercised against the private compositor."""

from __future__ import annotations

import json
import re
from pathlib import Path
from typing import Any
from uuid import uuid4

import pytest

from krema_e2e import dbus, kwin
from krema_e2e.waits import wait_until
from krema_e2e.windows import TestWindows


@pytest.mark.parametrize("value", [None, False, True, 42, 1.25, "KWin \"query\"\nλ", [1, None, False], {"nested": [True, {"value": 3}]}])
def test_evaluate_returns_json_values(value: object) -> None:
    assert kwin.evaluate(f"report({json.dumps(value)});") == value


def test_evaluate_reports_after_lower_script_id_is_unloaded(tmp_path: Path) -> None:
    """A live higher ID must not swallow a subsequent query's callback, not even
    when KWin gives that ID to a new oracle too."""
    nonce = uuid4().hex
    other = f"krema_e2e_other_{nonce}"
    path = tmp_path / "other.js"
    path.write_text("void 0;\n", encoding="utf-8")

    def scripting(method: str, *args: str) -> Any:
        return dbus.call("org.kde.KWin", "/Scripting", "org.kde.kwin.Scripting", method, "s" * len(args), *args)

    def query(phase: str) -> None:
        value = {"query": nonce, "phase": phase}
        assert kwin.evaluate(f"report({json.dumps(value)});", timeout=5) == value

    query("before")
    try:
        assert scripting("loadScript", str(path), other) >= 0
        # The ID is the number of scripts that are loaded: with the old oracle
        # gone, the new one gets that of the script loaded after the old one.
        kwin._close_oracle()
        query("restarted")
        assert scripting("isScriptLoaded", other)

        assert scripting("unloadScript", other)
        wait_until(lambda: not scripting("isScriptLoaded", other), timeout=5, message="owned lower-ID KWin script to be unloaded")
        query("after")
    finally:
        scripting("unloadScript", other)


def test_evaluate_isolates_query_const_declarations() -> None:
    first = {"query": uuid4().hex, "value": 1}
    second = {"query": uuid4().hex, "value": 2}
    assert kwin.evaluate(f"const queryValue = {json.dumps(first)}; report(queryValue);") == first
    assert kwin.evaluate(f"const queryValue = {json.dumps(second)}; report(queryValue);") == second


def test_evaluate_recovers_after_javascript_exception() -> None:
    message = f"oracle query failed {uuid4().hex}"
    with pytest.raises(RuntimeError, match=re.escape(message)):
        kwin.evaluate(f"throw new Error({json.dumps(message)});")

    expected = {"recovered": uuid4().hex, "after": "exception"}
    assert kwin.evaluate(f"report({json.dumps(expected)});") == expected


def test_evaluate_recovers_after_body_does_not_report() -> None:
    with pytest.raises(TimeoutError):
        kwin.evaluate("const queryValue = 'no callback';", timeout=0.25)

    expected = {"recovered": uuid4().hex, "after": "timeout"}
    assert kwin.evaluate(f"const queryValue = {json.dumps(expected)}; report(queryValue);") == expected


def test_window_consumers_observe_fixture_creation_and_removal(apps: TestWindows) -> None:
    title = f"Oracle lifecycle {uuid4().hex}"
    assert all(w.title != title for w in kwin.windows())
    assert all(w.title != title for w in kwin.app_windows())

    fixture = apps.open(title)
    internal_id = fixture.internal_id
    try:
        for snapshot in (kwin.windows(), kwin.app_windows()):
            matches = [w for w in snapshot if w.internal_id == internal_id]
            assert len(matches) == 1
            observed = matches[0]
            assert (observed.pid, observed.title, observed.app_id) == (fixture.pid, title, fixture.app_id)
    finally:
        apps.close(fixture)

    assert all(w.internal_id != internal_id for w in kwin.windows())
    assert all(w.internal_id != internal_id for w in kwin.app_windows())

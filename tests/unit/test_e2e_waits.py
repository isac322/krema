# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Waiting contracts without an AT-SPI session or wall-clock delays."""

import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location(
    "e2e_waits", Path(__file__).parents[1] / "appium/krema_e2e/waits.py"
)
waits = importlib.util.module_from_spec(spec)
spec.loader.exec_module(waits)


class Clock:
    def __init__(self):
        self.now = 0.0

    def monotonic(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class StableWaitTests(unittest.TestCase):
    def setUp(self):
        self.clock = Clock()
        self.monotonic = patch.object(waits.time, "monotonic", self.clock.monotonic)
        self.sleep = patch.object(waits.time, "sleep", self.clock.sleep)
        self.monotonic.start()
        self.sleep.start()
        self.addCleanup(self.monotonic.stop)
        self.addCleanup(self.sleep.stop)

    def test_stable_invalid_observation_is_not_ready(self):
        result = waits.wait_stable(
            lambda: self.clock.now >= 1.0, duration=0.5, timeout=2, accept=bool
        )
        self.assertTrue(result)
        self.assertGreaterEqual(self.clock.now, 1.5)

    def test_rejection_restarts_stability_even_when_value_is_unchanged(self):
        result = waits.wait_stable(
            lambda: "same geometry",
            duration=0.5,
            timeout=2,
            accept=lambda _: self.clock.now < 0.2 or self.clock.now >= 1.0,
        )
        self.assertEqual(result, "same geometry")
        self.assertGreaterEqual(self.clock.now, 1.5)

    def test_invalid_observation_times_out_with_last_value(self):
        with self.assertRaisesRegex(waits.WaitTimeout, "last: False"):
            waits.wait_stable(lambda: False, duration=0.5, timeout=1, accept=bool)
        self.assertAlmostEqual(self.clock.now, 1.0)

    def test_changed_valid_observation_restarts_stability(self):
        result = waits.wait_stable(
            lambda: 1 if self.clock.now < 0.3 else 2,
            duration=0.5,
            timeout=2,
            accept=lambda value: value > 0,
        )
        self.assertEqual(result, 2)
        self.assertGreaterEqual(self.clock.now, 0.8)

    def test_default_still_returns_a_stable_false_value(self):
        self.assertFalse(waits.wait_stable(lambda: False, duration=0.5, timeout=1))
        self.assertAlmostEqual(self.clock.now, 0.5)

    def test_rest_ends_the_wait_after_two_looks(self):
        self.assertEqual(waits.wait_stable(lambda: 1, duration=0.5, at_rest=lambda: True), 1)
        self.assertAlmostEqual(self.clock.now, 2 * waits.REST_INTERVAL)

    def test_motion_between_two_looks_is_not_rest(self):
        looks = iter([True, False])
        waits.wait_stable(lambda: 1, duration=0.5, at_rest=lambda: next(looks, True))
        self.assertAlmostEqual(self.clock.now, 3 * waits.REST_INTERVAL + 0.05)

    def test_a_value_that_changes_at_rest_is_not_settled(self):
        result = waits.wait_stable(lambda: self.clock.now >= 0.03, duration=0.5, at_rest=lambda: True)
        self.assertTrue(result)

    def test_without_rest_the_duration_decides(self):
        waits.wait_stable(lambda: 1, duration=0.5, at_rest=lambda: False)
        self.assertAlmostEqual(self.clock.now, 0.5)

    def test_a_stall_does_not_count_as_stable_time(self):
        stalls = iter([0.0, 0.0, 0.8])

        def value():
            self.clock.now += next(stalls, 0.0)
            return 1 if self.clock.now < 1.0 else 2

        self.assertEqual(waits.wait_stable(value, duration=0.3, at_rest=lambda: False), 2)

    def test_acceptance_errors_are_not_hidden(self):
        def broken(_):
            raise ValueError("invalid observation")

        with self.assertRaisesRegex(ValueError, "invalid observation"):
            waits.wait_stable(lambda: 1, accept=broken)

    def test_shared_deadline_allows_a_slow_settings_window(self):
        deadline = self.clock.now + waits.WAIT_LIMIT
        ready_at = 16.0  # Reproduces the former 15-second Settings limit.

        self.assertTrue(
            waits.wait_until(
                lambda: self.clock.now >= ready_at,
                deadline=deadline,
                message="Settings window",
            )
        )
        self.assertLessEqual(self.clock.now, deadline)

    def test_shared_deadline_bounds_mapping_and_activation(self):
        deadline = self.clock.now + waits.WAIT_LIMIT

        # The mapping stage succeeds late, while activation never does. Both
        # stages must share the one budget used by Krema.open_settings().
        self.assertTrue(waits.wait_until(lambda: self.clock.now >= 16.0, deadline=deadline))
        with self.assertRaisesRegex(waits.WaitTimeout, "Settings window"):
            waits.wait_until(lambda: False, deadline=deadline, message="Settings window activation")
        self.assertAlmostEqual(self.clock.now, deadline)


if __name__ == "__main__":
    unittest.main()

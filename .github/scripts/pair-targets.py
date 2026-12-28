#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors
"""Pair the distro E2E targets so that the jobs take about the same time.

    pair-targets.py TARGET... [--runs N]

Prints a JSON list of one or two targets per job, as many jobs as pairs. The
slowest target goes with the fastest; with an odd number the slowest is alone.
How long a target takes is the median of its step in the last N successful
runs of distro-e2e.yml on master, which run every test. A target without a run
counts as average; without any data the order given decides.

Reads GitHub through `gh` (GH_TOKEN, GH_REPO). When that fails, the pairs are
only less even.
"""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from datetime import datetime
from statistics import median


def api(path: str) -> dict:
    result = subprocess.run(["gh", "api", f"repos/{{owner}}/{{repo}}/actions/{path}"], capture_output=True, text=True, timeout=60)
    if result.returncode != 0:
        raise OSError(result.stderr.strip())
    return json.loads(result.stdout)


def step_seconds(jobs: list[dict], targets: set[str]) -> dict[str, float]:
    """Seconds of each target's step, which is named after the target."""
    return {
        step["name"]: (datetime.fromisoformat(step["completed_at"]) - datetime.fromisoformat(step["started_at"])).total_seconds()
        for job in jobs
        for step in job.get("steps", [])
        if step["name"] in targets and step.get("conclusion") == "success"
    }


def pairs(targets: list[str], seconds: dict[str, float]) -> list[list[str]]:
    average = median(seconds.values()) if seconds else 0.0
    ranked = sorted(targets, key=lambda target: -seconds.get(target, average))
    odd = len(ranked) % 2
    alone, ranked = [ranked[:1]] * odd, ranked[odd:]
    return alone + [[slow, fast] for slow, fast in zip(ranked[: len(ranked) // 2], reversed(ranked))]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("targets", nargs="+")
    parser.add_argument("--runs", type=int, default=3)
    args = parser.parse_args()
    samples: dict[str, list[float]] = {}
    try:
        runs = api(f"workflows/distro-e2e.yml/runs?branch=master&status=success&per_page={args.runs}")["workflow_runs"]
        for run in runs:
            for target, taken in step_seconds(api(f"runs/{run['id']}/jobs?per_page=100")["jobs"], set(args.targets)).items():
                samples.setdefault(target, []).append(taken)
    except (OSError, subprocess.TimeoutExpired, ValueError, KeyError) as error:
        print(f"::warning::no earlier durations: {error}", file=sys.stderr)
    seconds = {target: median(taken) for target, taken in samples.items()}
    for target in args.targets:
        print(f"{target}: {seconds.get(target, 'no earlier run')}", file=sys.stderr)
    print(json.dumps(pairs(args.targets, seconds)))
    return 0


if __name__ == "__main__":
    sys.exit(main())

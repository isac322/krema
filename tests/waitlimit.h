// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

#pragma once

namespace krema::test
{

/// Only ends a wait for something that never comes. It says nothing about speed:
/// on a busy machine without a GPU one frame can take seconds. Shorter than the
/// limit of CTest, which ends the program without saying what was missing.
///
/// Not for a wait whose length is what the test checks.
inline constexpr int kTimeoutMs = 60000;

} // namespace krema::test

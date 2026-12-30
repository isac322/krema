// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

.pragma library

// The motions of the window preview. PreviewPopup.qml moves by them and the
// pictures in the settings show them.

// PreviewOpenMotion
const SLIDE = 0, GROW = 1, FADE = 2, AT_ONCE = 3
// PreviewSwitchMotion, PreviewWindowMotion, PreviewPickMotion
const MOVE = 0, DISSOLVE = 1, NONE = 2

// Milliseconds at Plasma's normal speed.
const openTime = 160, closeTime = 100, switchTime = 180, windowTime = 180, pickTime = 240

/// A popup that is there by \a presence (0..1): how much of its way out of the
/// dock is left, and its size.
function way(motion, presence) { return motion === SLIDE ? 1 - presence : 0 }
function size(motion, presence) { return motion === GROW ? 0.6 + 0.4 * presence : 1 }

/// Size of a window that is there by \a share.
function windowSize(motion, share) { return motion === MOVE ? 0.75 + 0.25 * share : 1 }
/// Size of the chosen window while the popup is still there by \a presence.
function chosenSize(motion, presence) { return motion === MOVE ? 1 + 0.3 * (1 - presence) : 1 }
/// How much of it is there. The rest of the popup is gone first.
function chosenShare(motion, presence) { return motion === MOVE ? Math.min(1, 2.5 * presence) : presence }
function restShare(motion, presence) { return motion === MOVE ? Math.max(0, 2 * presence - 1) : presence }

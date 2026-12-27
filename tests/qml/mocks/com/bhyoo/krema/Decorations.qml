// SPDX-License-Identifier: GPL-3.0-or-later
// SPDX-FileCopyrightText: 2026 Krema Contributors

// The production DecorationSet, without the KremaSettings behind it.
pragma Singleton
import com.bhyoo.krema

DecorationSet {
    function reset() {
        for (let kind = 0; kind < 5; ++kind) at(kind).spec = ""
    }
}

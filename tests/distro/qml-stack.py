# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 Krema Contributors

"""gdb command `qml-stack [<engine address>]`: the QML and JavaScript functions that were
running, read from the memory of a core dump (crashes.sh). The stack of gdb ends at the first
one that Qt compiled to machine code.

Without an address, the engine is the first QV4::ExecutionEngine that a stack frame has in an
argument or a variable. Needs the debug info of libQt6Qml.
"""

import gdb


def runs_qml():
    frame = gdb.newest_frame()
    while frame:
        if "libQt6Qml.so" in (gdb.solib_name(frame.pc()) or ""):
            return True
        frame = frame.older()
    return False


def find_engine():
    frame = gdb.newest_frame()
    while frame:
        try:
            block = frame.block()
        except RuntimeError:  # no debug info
            block = None
        while block and not block.is_global and not block.is_static:
            for symbol in block:
                kind = symbol.type.strip_typedefs() if symbol.type else None
                if not kind or kind.code != gdb.TYPE_CODE_PTR:
                    continue
                if kind.target().unqualified().strip_typedefs().name != "QV4::ExecutionEngine":
                    continue
                value = symbol.value(frame) if symbol.needs_frame else symbol.value()
                if not value.is_optimized_out and value:
                    return value
            block = block.superblock
        frame = frame.older()
    raise gdb.error("no engine in the C++ stack; pass its address")


def read(address, size):
    return bytes(gdb.selected_inferior().read_memory(address, size))


def number(value):
    """An integer of the compiled data, whose fields are classes such as quint32_le."""
    return int.from_bytes(read(int(value.address), value.type.sizeof), "little")


def string(unit, index):
    start = int(unit.address)
    text = start + int.from_bytes(read(start + number(unit["offsetToStringTable"]) + 4 * index, 4), "little")
    size = int.from_bytes(read(text, 4), "little")
    return read(text + 4, 2 * size).decode("utf-16-le", "replace") if size else ""


def describe(frame):
    function = frame["v4Function"]["compiledFunction"].dereference()
    address = int(function.address)
    start = address & ~7  # The function is in a unit, which starts with this magic.
    while read(start, 8) != b"qv4cdata":
        start -= 8
    unit = gdb.Value(start).cast(gdb.lookup_type("QV4::CompiledData::Unit").pointer()).dereference()
    entry = gdb.lookup_type("QV4::CompiledData::CodeOffsetToLineAndStatement").pointer()
    lines = gdb.Value(address + number(function["localsOffset"]) + 4 * number(function["nLocals"])).cast(entry)
    line = 0
    for i in range(number(function["nLineAndStatementNumbers"])):  # as in CppStackFrame::lineNumber()
        if number(lines[i]["codeOffset"]) >= int(frame["instructionPointer"]):
            break
        line = number(lines[i]["line"])
    name = string(unit, number(function["nameIndex"])) or "(anonymous)"
    return f"{name} at {string(unit, number(unit['sourceFileIndex']))}:{line}"


class QmlStack(gdb.Command):
    def __init__(self):
        super().__init__("qml-stack", gdb.COMMAND_STACK)

    def invoke(self, argument, from_tty):
        if not argument and not runs_qml():
            print("no QML in the stack of this thread")
            return
        try:
            self.print_stack(argument)
        except gdb.error as error:  # e.g. no debug info of libQt6Qml
            raise gdb.GdbError(f"no QML stack: {error}") from error

    def print_stack(self, argument):
        kind = gdb.lookup_type("QV4::ExecutionEngine").pointer()
        engine = gdb.parse_and_eval(argument).cast(kind) if argument else find_engine()
        base = gdb.lookup_type("QV4::CppStackFrameBase").pointer()
        frame, n = engine["currentStackFrame"], 0
        while frame:
            frame = frame.cast(base)
            print(f"QML #{n}  {describe(frame) if frame['v4Function'] else '(no function)'}")
            frame, n = frame["parent"], n + 1


QmlStack()

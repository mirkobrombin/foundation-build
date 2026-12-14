import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def elf_header(kind, machine, segments):
    ident = b"\x7fELF\x02\x01\x01" + bytes(9)
    return struct.pack("<16sHHIQQQIHHHHHH", ident, kind, machine, 1, 0,
                       64, 0, 0, 64, 56, segments, 0, 0, 0)


def program_header(kind, offset, address, size):
    return struct.pack("<IIQQQQQQ", kind, 6, offset, address, 0, size, size, 1)


def note(kind, description):
    padding = bytes((-len(description)) % 4)
    return struct.pack("<III", 5, len(description), kind) + b"CORE\0\0\0\0" + description + padding


def thread(machine, tid, stack, pc):
    description = bytearray(336 if machine == 62 else 392)
    struct.pack_into("<I", description, 32, tid)
    stack_register, pc_register = (19, 16) if machine == 62 else (31, 32)
    struct.pack_into("<Q", description, 112 + 8 * stack_register, stack)
    struct.pack_into("<Q", description, 112 + 8 * pc_register, pc)
    return note(1, description)


def make_fixture(directory, machine):
    base = 0x400000
    stack_base = 0x700000
    executable = directory / "stripped fixture"
    core = directory / "core fixture"
    metadata = b"example.app\0innermost\0main\0src/fixture.fn\0"
    prefix = elf_header(3, machine, 1) + program_header(1, 0, base, 256)
    executable.write_bytes(prefix.ljust(160, b"\0") + metadata)
    package, innermost, main, source = base + 160, base + 172, base + 182, base + 187
    frame = "<QQQQIIB7x"
    stack = bytearray(512)
    struct.pack_into(frame, stack, 32, stack_base + 96, package, innermost, source, 17, 9, 0)
    struct.pack_into(frame, stack, 96, 0, package, main, source, 24, 5, 0)
    notes = note(0x46494C45, struct.pack("<QQQQQ", 1, 4096, base, base + 256, 0)
                 + b"/opt/application/stripped fixture (deleted)\0")
    notes += thread(machine, 501, stack_base, 0x1234)
    notes += thread(machine, 502, stack_base + 256, 0x4321)
    note_offset = 64 + 2 * 56
    stack_offset = note_offset + len(notes)
    headers = elf_header(4, machine, 2)
    headers += program_header(4, note_offset, 0, len(notes))
    headers += program_header(1, stack_offset, stack_base, len(stack))
    core.write_bytes(headers + notes + stack)
    return core, executable


foundation = str(Path(sys.argv[1]).resolve())
expected = """== thread 501 pc 0x1234
  at example.app.innermost (src/fixture.fn:17:9)
  at example.app.main (src/fixture.fn:24:5)
== thread 502 pc 0x4321
  no Foundation frames
"""
with tempfile.TemporaryDirectory(prefix="foundation-core-trace-") as directory:
    for machine in (62, 183):
        core, executable = make_fixture(Path(directory), machine)
        traced = subprocess.run([foundation, "core-trace", core, executable], text=True, capture_output=True)
        assert traced.returncode == 0, (traced.returncode, traced.stdout, traced.stderr)
        assert traced.stdout == expected, traced.stdout
    core.write_bytes(b"truncated")
    rejected = subprocess.run([foundation, "core-trace", core, executable], text=True, capture_output=True)
    assert rejected.returncode == 1, rejected
    assert "expected a Linux x86-64 or AArch64 core" in rejected.stderr, rejected.stderr

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""A PC section in LBP3's own Settings screen (CUSA00473 1.28), drawn by the game itself.

The Settings screen is a script, ModalOverlayStateSettings (patch_001.farc). Each of its sections
(Display, Audio...) is a function that draws a heading (DoSectionHeading: the title comes from
LAMS.Translate, the section opens and closes like the game's own) and then one line per option.
Here the Display section's function gets a PC section in front of it: a heading and one button per
setting, built from the same calls the Display section makes for its own buttons
(Gooey.StartFrame / SetFrameSizing / SetFrameLayout / DoSpaceButtonNamed / EndFrame).

Every text and every press goes through LAMS.Translate with keys of LBPPC's own, which the runtime
answers (probe.c, quit_menu_translate, and bbgpu_settings_menu_text in the graphics layer):
TITLE is the section's name, LABEL + n line n's text ("Frame generation: FSR 3.1"), ACTION + n a
press of line n (the setting changes and is saved; the screen redraws). The lines themselves are
listed in gpu/shim/bbport_game_menu.cpp; LINES here must match its count.

How the script changes: the new code is added after the script's bytecode, followed by a copy of
the Display section's own code, and the Display function is pointed at it. No other function
moves, and the original code is unchanged (its branches are relative). Line numbers are added to
match. The edited script reaches the game as Quit Game's does (quit_menu.py: out/file_edits.bin).

Script format: ennuo's cwlib (RScript, the instruction classes), revision 0x3f9.
"""
import struct

SCRIPT_PATH = b'gamedata/scripts/modaloverlaystatesettings.ff'
FUNCTION = 'DoDisplaySettings__Q5Gooeyi'
TITLE, LABEL, ACTION = 0x4C425053, 0x4C424C00, 0x4C424100  # 'LBPS', 'LBL' + n, 'LBA' + n: the runtime's
LINES = 7
FIRST_ID = 4000  # Gooey node IDs of the heading and the lines: unused by the game's own Settings screen

# Instructions (cwlib InstructionType): the low byte; registers and constants in fixed fields.
LCi, LCf, BIT_ANDi, ARG, CALL, RETURN, B, BEZ, BOOLi, CALLVo = 0x03, 0x04, 0x35, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xb1, 0xc0
T_BOOL, T_INT, T_FLOAT, T_OBJECT = 1, 3, 4, 11  # argument machine types


def op(bits):
    return bits & 0xff


def lci(dest, value):
    return LCi | (dest & 0xffff) << 16 | (value & 0xffffffff) << 32


def lcf(dest, value):
    return LCf | (dest & 0xffff) << 16 | struct.unpack('<I', struct.pack('<f', value))[0] << 32


def arg(offset, source, kind):
    return ARG | kind << 8 | (source & 0xffff) << 16 | (offset & 0xffff) << 32


def with_dest(call_bits, dest):
    """A call as the game encodes it (function reference, return type), its result in `dest`."""
    return (call_bits & ~(0xffff << 16)) | (dest & 0xffff) << 16


def branch(kind, source, offset):
    return kind | (source & 0xffff) << 16 | (offset & 0xffffffff) << 32


def bit_and(dest, a, b):
    return BIT_ANDi | (dest & 0xffff) << 16 | ((a & 0xffff) | (b & 0xffff) << 16) << 32


def to_bool(dest, a):
    return BOOLi | (dest & 0xffff) << 16 | (a & 0xffff) << 32


def calls_by_name(code, begin, end, names):
    """The first CALL / CALLVo of each named function in code[begin:end], as encoded there."""
    found = {}
    for bits in code[begin:end]:
        if op(bits) in (CALL, CALLVo):
            name = names[(bits >> 32) & 0xffff]
            found.setdefault(name, bits)
    return found


def pc_section(calls):
    """The PC section's code: a heading, LINES buttons, the section's end. Registers as the Display
    section uses them (its frame holds them all). Falls through to what follows."""
    need = ['ModalOverlayStateSettings.DoSectionHeading__Q5GooeyiiQ35ModalOverlayStateSettings.EInfoPanei',
            'Gooey.StartFrame__', 'Gooey.SetFrameSizing__ff', 'Gooey.SetFrameLayout__ii', 'LAMS.Translate__i',
            'Gooey.DoSpaceButtonNamed__iQ6StringQ21Gooey.EGooeyTextStyleQ23Gooey.EGooeyButtonStateif',
            'Gooey.EndFrame__', 'ModalOverlayStateSettings.SetNeedsUpdate__', 'ModalOverlayStateSettings.DoSectionEnd__Q5Gooey']
    missing = [n for n in need if n not in calls]
    if missing:
        raise ValueError(f'calls not found: {", ".join(missing)}')
    heading, start, sizing, layout, translate, button, end_frame, update, section_end = (calls[n] for n in need)
    code, fixups = [], []  # fixups: (index of a branch, label it jumps to)

    def emit(*bits):
        code.extend(bits)

    # Heading: DoSectionHeading(this, gooey, id, TITLE, info pane 22 (Display's), r8); closed: to the end.
    emit(lci(32, FIRST_ID), lci(36, TITLE), lci(40, 22),
         arg(0, 0, T_OBJECT), arg(4, 4, T_OBJECT), arg(8, 32, T_INT), arg(12, 36, T_INT), arg(16, 40, T_INT),
         arg(20, 8, T_INT), with_dest(heading, 244))
    fixups.append((len(code), 'end'))
    emit(branch(BEZ, 244, 0))
    for n in range(LINES):
        # A frame as the Display section's buttons have (StartFrame false: not drawn now, skip it).
        emit(arg(0, 4, T_OBJECT), with_dest(start, 246))
        fixups.append((len(code), f'next{n}'))
        emit(branch(BEZ, 246, 0))
        emit(lcf(76, -1.0), lcf(80, 0.0), arg(0, 4, T_OBJECT), arg(4, 76, T_FLOAT), arg(8, 80, T_FLOAT), sizing,
             lci(84, 3), arg(0, 4, T_OBJECT), arg(4, 84, T_INT), arg(8, 84, T_INT), layout)
        # The line: DoSpaceButtonNamed(gooey, id, Translate(LABEL + n), style 4, state 0, r8, 0f).
        emit(lci(88, LABEL + n), arg(0, 88, T_INT), with_dest(translate, 92),
             lci(96, FIRST_ID + 1 + n), lci(100, 4), lci(104, 0),
             arg(0, 4, T_OBJECT), arg(4, 96, T_INT), arg(8, 92, T_OBJECT), arg(12, 100, T_INT), arg(16, 104, T_INT),
             arg(20, 8, T_INT), arg(24, 80, T_FLOAT), with_dest(button, 108),
             lci(116, 256), bit_and(120, 108, 116), to_bool(248, 120))
        fixups.append((len(code), f'frame_end{n}'))
        emit(branch(BEZ, 248, 0))
        # Pressed: Translate(ACTION + n) changes the setting; the screen redraws.
        emit(lci(88, ACTION + n), arg(0, 88, T_INT), with_dest(translate, 92), arg(0, 0, T_OBJECT), update)
        labels = {f'frame_end{n}': len(code)}
        emit(arg(0, 4, T_OBJECT), end_frame)
        labels[f'next{n}'] = len(code)
        for at, label in [f for f in fixups if f[1] in labels]:
            code[at] = (code[at] & 0xffffffff) | ((labels[label] - at) & 0xffffffff) << 32
        fixups = [f for f in fixups if f[1] not in labels]
    end = len(code)
    emit(arg(0, 0, T_OBJECT), arg(4, 4, T_OBJECT), with_dest(section_end, -1))
    for at, label in fixups:
        assert label == 'end'
        code[at] = (code[at] & 0xffffffff) | ((end - at) & 0xffffffff) << 32
    return code


def edit(body, uleb, code_of_full):
    """The Settings script with the PC section, or None when it isn't the script this was made for.
    code_of_full(body) -> dict: code, code range, line numbers (range, values), function names and
    each function's ranges and their position in body, function reference names."""
    s = code_of_full(body)
    function = next((f for f in s['functions'] if f['name'] == FUNCTION), None)
    if not function:
        return None
    begin, count = function['ranges'][1]
    original = s['code'][begin:begin + count]
    # The 1.28 Display section: 276 instructions, its heading called at 9, its one RETURN at 25 (after
    # DoSectionEnd; the code below it branches back there).
    if count != 276 or op(original[9]) != CALL or op(original[25]) != RETURN:
        return None
    calls = calls_by_name(s['code'], 0, len(s['code']), s['call_names'])
    section = pc_section(calls)
    new_begin = len(s['code'])
    code = s['code'] + section + original
    if len(code) >= 0x10000:
        return None
    # Line numbers (2 bytes each, for the game's script errors): the new code shows the section's first.
    line_begin, line_count = function['ranges'][2]
    first_line = s['lines'][line_begin] if line_count else b'\0\0'
    lines = s['lines'] + [first_line] * len(section) + s['lines'][line_begin:line_begin + line_count] + \
        [first_line] * (count - line_count)
    new_line_begin = len(s['lines'])
    out = bytearray(body[:s['code_start']])
    out += uleb(len(code)) + b''.join(uleb(c) for c in code)
    out += uleb(len(lines)) + b''.join(lines)
    out += body[s['lines_end']:]
    # The Display function now runs the new code (the ranges sit before the code: same offset).
    at = function['ranges_at']
    out[at + 4:at + 8] = struct.pack('>HH', new_begin, len(section) + count)
    out[at + 8:at + 12] = struct.pack('>HH', new_line_begin, len(section) + count)
    return bytes(out)

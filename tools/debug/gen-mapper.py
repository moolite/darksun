#!/usr/bin/env python3
"""gen-mapper.py — write tools/debug/ds1.map.

The passthrough table below is DOSBox-X's `DefaultKeys` (src/gui/sdl_mapper.cpp)
mapped to SDL scancodes; the action binds are ours (no function keys).
Keep the two lists in sync with upstream when DOSBox-X adds keys.
"""
import os

KEYS = [('f1', 58), ('f2', 59), ('f3', 60), ('f4', 61), ('f5', 62), ('f6', 63), ('f7', 64), ('f8', 65), ('f9', 66), ('f10', 67), ('f11', 68), ('f12', 69), ('1', 30), ('2', 31), ('3', 32), ('4', 33), ('5', 34), ('6', 35), ('7', 36), ('8', 37), ('9', 38), ('0', 39), ('a', 4), ('b', 5), ('c', 6), ('d', 7), ('e', 8), ('f', 9), ('g', 10), ('h', 11), ('i', 12), ('j', 13), ('k', 14), ('l', 15), ('m', 16), ('n', 17), ('o', 18), ('p', 19), ('q', 20), ('r', 21), ('s', 22), ('t', 23), ('u', 24), ('v', 25), ('w', 26), ('x', 27), ('y', 28), ('z', 29), ('space', 44), ('esc', 41), ('equals', 46), ('grave', 53), ('tab', 43), ('enter', 40), ('bspace', 42), ('lbracket', 47), ('rbracket', 48), ('minus', 45), ('capslock', 57), ('semicolon', 51), ('quote', 52), ('backslash', 49), ('lshift', 225), ('rshift', 229), ('lalt', 226), ('ralt', 230), ('lctrl', 224), ('rctrl', 228), ('comma', 54), ('period', 55), ('slash', 56), ('printscreen', 70), ('scrolllock', 71), ('pause', 72), ('pagedown', 78), ('pageup', 75), ('insert', 73), ('home', 74), ('delete', 76), ('end', 77), ('up', 82), ('left', 80), ('down', 81), ('right', 79), ('kp_0', 98), ('kp_1', 89), ('kp_2', 90), ('kp_3', 91), ('kp_4', 92), ('kp_5', 93), ('kp_6', 94), ('kp_7', 95), ('kp_8', 96), ('kp_9', 97), ('numlock', 83), ('kp_divide', 84), ('kp_multiply', 85), ('kp_minus', 86), ('kp_plus', 87), ('kp_period', 99), ('kp_enter', 88), ('kp_equals', 103), ('kp_comma', 133), ('lessthan', 100), ('jp_bckslash', 135), ('jp_yen', 137), ('jp_bckslash', 135), ('jp_yen', 137), ('jp_muhenkan', 139), ('jp_henkan', 138), ('jp_hiragana', 136)]

ACTIONS = [('savestate', 'mod1 mod2 key 22'), ('loadstate', 'mod1 mod2 key 15'), ('nextslot', 'mod1 mod2 key 17'), ('prevslot', 'mod1 mod2 key 19'), ('mapper', 'mod1 mod2 key 16'), ('togmenu', 'mod1 mod2 key 23'), ('fullscr', 'mod1 mod2 key 9'), ('pause', 'mod1 mod2 key 44'), ('scrshot', 'mod1 mod2 key 27'), ('debugger', 'mod1 mod2 key 7'), ('shutdown', 'mod1 mod2 key 20'), ('reset', 'mod1 mod2 key 21')]

# The mapper parser treats *every* line outside a section as a bind, so the
# file carries no comments; the chord list lives here instead:
#
#   Ctrl+Alt+S  save state        Ctrl+Alt+L  load state
#   Ctrl+Alt+N  next slot          Ctrl+Alt+P  previous slot
#   Ctrl+Alt+M  mapper editor      Ctrl+Alt+T  toggle menu bar
#   Ctrl+Alt+F  fullscreen         Ctrl+Alt+Space pause
#   Ctrl+Alt+X  screenshot         Ctrl+Alt+D  debugger
#   Ctrl+Alt+Q  quit               Ctrl+Alt+R  reset
HEADER = ""

def main():
    out = [HEADER, "[sdl]"]
    out += [f'key_{name} "key {code}"' for name, code in KEYS]
    out += ['# modifiers: mod1 = Ctrl, mod2 = Alt, mod3 = Shift',
            'mod_1 "key 224"', 'mod_1 "key 228"',
            'mod_2 "key 226"', 'mod_2 "key 230"',
            'mod_3 "key 225"', 'mod_3 "key 229"',
            'host "key 99"', '']
    out += [f'{ev} "{bind}"' for ev, bind in ACTIONS]
    target = os.path.join(os.path.dirname(os.path.abspath(__file__)), "ds1.map")
    with open(target, "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"wrote {target}")

if __name__ == "__main__":
    main()

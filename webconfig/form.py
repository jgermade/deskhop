#!/usr/bin/python3

"""Settings shown on the config page, grouped in sections.

Each field is one entry of api_field_map in src/protocol.c: `offset` is its index there for
common settings, or the offset from the output's base (A = 10, B = 40) for per-output ones.
Screen count and screen position are not here: the display layout editor sets them.
"""

from dataclasses import dataclass, field

OUTPUT_BASE = {"A": 10, "B": 40}


@dataclass
class FormField:
    offset: int
    name: str
    data_type: str = "uint8"
    elem: str = "number"  # checkbox, range, select, number, fw_version, hex_info
    values: dict = field(default_factory=dict)
    help: str = ""
    per_output: bool = False
    readonly: bool = False
    advanced: bool = False
    # How many of the units the device stores go into one of the units the form shows.
    scale: int = 1


def common(*args, **kwargs):
    return FormField(*args, **kwargs)


def per_output(*args, **kwargs):
    return FormField(*args, per_output=True, **kwargs)


@dataclass
class Section:
    id: str
    title: str
    intro: str
    fields: list


SECTIONS = [
    Section("mouse", "Mouse", "How the pointer moves and crosses from one computer to the other.", [
        per_output(2, "Speed, horizontal", "int32", "range", {"min": 1, "max": 100},
                   "How far the cursor moves for each step of the mouse, left and right."),
        per_output(3, "Speed, vertical", "int32", "range", {"min": 1, "max": 100},
                   "The same, up and down. Wide displays usually want a higher value here."),
        common(75, "Acceleration", elem="checkbox",
               help="Moves the cursor further when you move the mouse fast."),
        common(77, "Push to cross", "uint16", "range", {"min": 0, "max": 3000},
               "How hard you push against the edge before the cursor crosses to the other computer. "
               "0 crosses right away, about 500 needs a nudge, 1000 or more avoids accidental crossings."),
        per_output(8, "After switching with a shortcut", elem="select",
                   values={0: "Cursor at the top", 1: "Cursor at the bottom", 3: "Where it was"},
                   help="Where the cursor appears when you switch computers with the keyboard."),
        common(83, "Gaming mode when starting", elem="checkbox",
               help="Gaming mode sends the mouse's movement as it is and keeps it on one computer. "
                    "It can be toggled from the keyboard at any time."),
        common(71, "Simple mouse protocol", elem="checkbox",
               help="Use the basic boot protocol for mice that don't work otherwise. Extra buttons may stop working."),
        per_output(4, "Border top", "int32", advanced=True,
                   help="Set by calibrating the edge (Right Shift + F12 + Y). The display layout will replace it."),
        per_output(5, "Border bottom", "int32", advanced=True),
    ]),
    Section("keyboard", "Keyboard", "", [
        common(73, "Caps Lock light shows the computer", elem="checkbox",
               help="The keyboard's Caps Lock light shows which computer is active, instead of Caps Lock."),
        common(72, "Simple keyboard protocol", elem="checkbox",
               help="Use the basic boot protocol for keyboards that don't work otherwise."),
    ]),
    Section("screensaver", "Screensaver", "Keeps the computer awake by moving the cursor when nobody is using it.", [
        per_output(9, "Mode", elem="select", values={0: "Off", 1: "Pong", 2: "Jitter"},
                   help="Pong bounces the cursor around; Jitter moves it a tiny bit."),
        per_output(10, "Only when not in use", elem="checkbox",
                   help="Only while that computer is not the active one."),
        per_output(11, "Start after (seconds)", "uint64", scale=1000000),
        per_output(12, "Stop after (seconds)", "uint64", scale=1000000, help="0 keeps it going."),
    ]),
    Section("device", "Device", "", [
        common(84, "Light on the DeskHop", elem="select", values={
            0: "Shows the active computer",
            1: "Turns off after 1 second idle",
            2: "Turns off after 2 minutes idle",
            3: "Only blinks for status",
            4: "Off",
        }),
        common(76, "Keyboard in port A, mouse in port B", elem="checkbox",
               help="Fixes some devices that are not recognised otherwise."),
        common(78, "Firmware version", "uint16", "fw_version", readonly=True),
        common(79, "Firmware checksum", "uint32", "hex_info", readonly=True),
    ]),
]


def field_dict(f, output=None):
    key = f.offset + OUTPUT_BASE[output] if output else f.offset
    return {
        "key": key,
        "name": f.name,
        "type": f.data_type,
        "elem": f.elem,
        "values": f.values,
        "help": f.help,
        "readonly": f.readonly,
        "scale": f.scale,
        "output": output,
    }


def sections():
    """For the template: per field, one input (common) or one per output."""
    return [
        {
            "id": s.id,
            "title": s.title,
            "intro": s.intro,
            "fields": [
                {
                    "name": f.name,
                    "help": f.help,
                    "advanced": f.advanced,
                    "per_output": f.per_output,
                    "inputs": [field_dict(f, o) for o in OUTPUT_BASE] if f.per_output else [field_dict(f)],
                }
                for f in s.fields
            ],
        }
        for s in SECTIONS
    ]

#!/usr/bin/python3

from dataclasses import dataclass, field

@dataclass
class FormField:
    offset: int
    name: str
    default: int | None = None
    values: dict[int, str] = field(default_factory=dict)
    data_type: str = "int32"
    elem: str | None = None
    # How many of the units the device stores go into one of the units the form shows.
    # 1 where they are the same thing, which is everything but the screensaver timers.
    scale: int = 1
    help: str = ""
    css: str = ""

SHORTCUTS = {
    0x73: "None",
    0x2A: "Backspace",
    0x39: "Caps Lock",
    0x2B: "Tab",
    0x46: "Print Screen",
    0x47: "Scroll Lock",
    0x53: "Num Lock",
    }

STATUS_ = [
    FormField(78, "Running FW version", None, {}, "uint16", elem="fw_version"),
    FormField(79, "Running FW checksum", None, {}, "uint32", elem="hex_info"),
]

INERTIA = "only-with-inertia"

MOUSE_ = [
    FormField(77, "Jump Threshold", 0, {"min": 0, "max": 3000}, "uint16", "range",
              help="How hard to push against the edge to cross to the other computer, 0 crosses right away."),
    FormField(75, "Enable Acceleration", None, {}, "uint8", "checkbox",
              help="Fast movements take the cursor further."),
    FormField(83, "Gaming Mode Default ON", None, {}, "uint8", "checkbox",
              help="Start in gaming mode: the cursor doesn't cross to the other computer."),
    FormField(71, "Force Mouse Boot Mode", None, {}, "uint8", "checkbox",
              help="A simpler protocol, only for mice that don't work otherwise."),

    FormField(1004, "Scroll Inertia", elem="heading"),
    FormField(89, "Duration", 0, {"min": 0, "max": 10}, "uint8", "range", css="inertia-duration",
              help="How long it keeps on scrolling after a quick flick of the wheel, 0 turns it off."),
    FormField(90, "Detection", 5, {"min": 1, "max": 10}, "uint8", "range", css=INERTIA,
              help="How easily it starts. Lower it if it starts when you don't want to."),
    FormField(91, "Speed", 5, {"min": 1, "max": 10}, "uint8", "range", css=INERTIA,
              help="How fast it starts, 5 is as fast as you turned the wheel."),
    FormField(92, "A Click Only Stops It", None, {}, "uint8", "checkbox", css=INERTIA + " wide",
              help="While it scrolls on its own, the click that stops it doesn't reach the page. Otherwise it stops and clicks."),
    FormField(1005, "Try it", elem="wheel_test"),
]

KEYBOARD_ = [
    FormField(73, "KBD LED as Indicator", None, {}, "uint8", "checkbox",
              help="The Caps Lock light shows which computer is active instead: on for board B, off for board A."),
    FormField(72, "Force KBD Boot Protocol", None, {}, "uint8", "checkbox",
              help="A simpler protocol, only for keyboards that don't work otherwise."),
]

DEVICE_ = [
    FormField(84, "Onboard LED", 0, {
        0: "Active output",
        1: "Short idle (1 second)",
        2: "Long idle (2 minutes)",
        3: "Status blinks only",
        4: "Disabled",
    }, "uint8", help="What the light on the boards shows."),
    FormField(76, "Enforce Ports", None, {}, "uint8", "checkbox",
              help="Only accept a keyboard on board A and a mouse on board B."),
]

# The layout replaces these, they only matter without one
NO_LAYOUT = "only-without-layout"
SCREENSAVER = "only-with-screensaver"

OUTPUT_ = [
    # Stored as speed X and speed Y, the page keeps them in proportion
    FormField(2, "Speed", 16, {"min": 1, "max": 100}, "int32", "speed",
              help="How fast the cursor moves on this computer."),
    FormField(6, "Operating System", 1, {1: "Linux", 2: "MacOS", 3: "Windows", 4: "Android", 255: "Other"}, "uint8",
              help="How to cross between its displays, and which keys lock it when you lock both computers."),
    FormField(8, "Cursor Park Position", 0, {0: "Top", 1: "Bottom", 3: "Previous"}, "uint8",
              help="Where the cursor waits, on the right edge, while you use the other computer. Previous keeps its height."),

    FormField(1, "Screen Count", 1, {1: "1", 2: "2", 3: "3"}, "uint32", css=NO_LAYOUT,
              help="How many displays it has, all in a row."),
    FormField(7, "Screen Position", 1, {1: "Left", 2: "Right"}, "uint8", css=NO_LAYOUT,
              help="Which side of the other computer it is on."),
    FormField(4, "Border Top", None, {}, "int32", css=NO_LAYOUT,
              help="Where the other computer's display starts, from 0 (top) to 32767 (bottom)."),
    FormField(5, "Border Bottom", None, {}, "int32", css=NO_LAYOUT,
              help="Where the other computer's display ends, from 0 (top) to 32767 (bottom)."),

    FormField(1003, "Screensaver", elem="heading"),
    FormField(9, "Mode", 0, {0: "Disabled", 1: "Pong", 2: "Jitter"}, "uint8", css="screensaver-mode",
              help="Moves the cursor when you stop using this computer. Pong bounces around, Jitter moves a bit every 10 seconds."),
    FormField(10, "Only If Inactive", None, {}, "uint8", "checkbox", css=SCREENSAVER,
              help="Never on the computer you are using."),
    FormField(11, "Idle Time (sec)", None, {}, "uint64", scale=1000000, css=SCREENSAVER,
              help="How long without using it before it starts."),
    FormField(12, "Max Time (sec)", None, {}, "uint64", scale=1000000, css=SCREENSAVER,
              help="How long it runs, 0 for no limit."),
]

def generate_output(base, data):
    output = [
        {
            "name": field.name,
            "key": base + field.offset,
            "default": field.default,
            "values": field.values,
            "type": field.data_type,
            "elem": field.elem,
            "scale": field.scale,
            "help": field.help,
            "css": field.css,
        }
        for field in data
    ]
    return output

def output_A(base=10):
    return generate_output(base, data=OUTPUT_)

def output_B(base=40):
    return generate_output(base, data=OUTPUT_)

def output_status():
    return generate_output(0, data=STATUS_)

def mouse_config():
    return generate_output(0, data=MOUSE_)

def keyboard_config():
    return generate_output(0, data=KEYBOARD_)

def device_config():
    return generate_output(0, data=DEVICE_)

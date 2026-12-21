"""Takes the functions that copy the firmware between boards out of src/, so copy.c can run them."""
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[2] / "src"
FUNCTIONS = {
    "utils.c": ["is_flash_busy", "is_copying_firmware", "request_byte"],
    "handlers.c": ["handle_request_byte_msg", "handle_response_byte_msg", "handle_heartbeat_msg",
                   "set_config_mode", "config_enable_hotkey_handler", "handle_config_mode_msg"],
    "tasks.c": ["firmware_upgrade_task"],
}

for filename, names in FUNCTIONS.items():
    source = (SRC / filename).read_text()
    for name in names:
        start = re.search(rf"^(static )?\w+ \*?{name}\([^;]*?\) \{{", source, re.M).start()
        code = source[start:source.index("\n}", start) + 3]
        # Pointers don't fit in 32 bits here
        sys.stdout.write(code.replace("(uint32_t)ADDR_FW_RUNNING", "(uint32_t)(uintptr_t)ADDR_FW_RUNNING") + "\n")

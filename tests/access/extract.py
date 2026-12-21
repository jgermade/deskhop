"""Takes out of src/ what access.c needs from files that don't compile on a computer."""
import re
import sys
from pathlib import Path

SRC = Path(__file__).resolve().parents[2] / "src"
OUT = Path(sys.argv[1])

structs = (SRC / "include/structs.h").read_text()
end = structs.index("} access_state_t;")
(OUT / "access_state.inc").write_text(structs[structs.rindex("typedef struct {", 0, end):end] + "} access_state_t;\n")

utils = (SRC / "utils.c").read_text()
start = utils.index("bool validate_packet(")
(OUT / "validate.inc").write_text(utils[start:utils.index("\n}", start) + 3])

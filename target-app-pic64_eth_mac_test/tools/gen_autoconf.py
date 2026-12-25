#!/usr/bin/env python3
"""Convert a Kconfig proj.conf file into a C autoconf.h header."""

import os
import re
import sys

# Default values for HAL/Kconfig macros when omitted from proj.conf
DEFAULTS = {
    "CONFIG_IMAGE_LOADED_BY_BOOTLOADER": "0",
    "CONFIG_PIC64GX_HAL_FIRST_HART": "0",
    "CONFIG_PIC64GX_HAL_LAST_HART": "4",
    "CONFIG_BEU_ENABLE": "0",
    "CONFIG_BEU_PLIC_INT": "0",
    "CONFIG_BEU_LOCAL_INT": "0",
    "CONFIG_MARCH": '""',
    "CONFIG_MABI": '""',
    "CONFIG_SYSTEM_PROCESSOR": '""',
}

NOT_SET_RE = re.compile(r"^#\s*(CONFIG_[A-Za-z0-9_]+)\s+is not set\s*$")


def parse_conf(path: str) -> dict[str, str]:
    values = dict(DEFAULTS)
    with open(path, "r", encoding="utf-8") as f:
        for raw_line in f:
            line = raw_line.strip()
            if not line:
                continue

            m = NOT_SET_RE.match(line)
            if m:
                values[m.group(1)] = "0"
                continue

            if line.startswith("#") or "=" not in line:
                continue

            key, val = line.split("=", 1)
            key = key.strip()
            val = val.strip()

            # Strip trailing comments outside quotes
            if not (val.startswith('"') and val.endswith('"')) and "#" in val:
                val = val.split("#", 1)[0].strip()

            if val == "y":
                val = "1"
            elif val == "n":
                val = "0"

            values[key] = val
    return values


def write_header(values: dict[str, str], out_path: str) -> None:
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    lines = [
        "/*",
        " * Auto-generated from proj.conf — do not edit manually.",
        " */",
        "#ifndef AUTOCONF_H",
        "#define AUTOCONF_H",
        "",
    ]
    for key, val in values.items():
        lines.append(f"#define {key} {val}")
    lines.extend(["", "#endif /* AUTOCONF_H */", ""])

    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))


def main() -> int:
    if len(sys.argv) != 3:
        print(f"Usage: {sys.argv[0]} <proj.conf> <out/autoconf.h>", file=sys.stderr)
        return 1

    conf_path, out_path = sys.argv[1], sys.argv[2]
    values = parse_conf(conf_path)
    write_header(values, out_path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
#!/usr/bin/env python3
# Copyright (c) 2026 jrvrc
# SPDX-License-Identifier: Apache-2.0
"""Extract selected pages of a datasheet PDF to a text file for the datasheet2timing agent.

usage: extract_pages.py datasheet.pdf first last output.txt

Pages are 1-based PDF page numbers (not the printed page numbers). Each page is
preceded by a marker line "=====PDF PAGE n=====", which the agent cites in its
source quotations. Needs pypdf (installed in venv/ by scripts/setup.sh).

Example (Cortex-M3 TRM, section 3.3 "Instruction set summary"):
    venv/bin/python scripts/extract_pages.py DDI0337H_cortex_m3_r2p0_trm.pdf 32 37 \
        datasheets/DDI0337H_section_3_3.txt
"""
import os
import sys

import pypdf


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    pdf, first, last, out = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]
    reader = pypdf.PdfReader(pdf)
    if not 1 <= first <= last <= len(reader.pages):
        sys.exit(f"pages must satisfy 1 <= first <= last <= {len(reader.pages)}")
    parts = []
    for i in range(first - 1, last):
        parts.append(f"=====PDF PAGE {i + 1}=====\n" + (reader.pages[i].extract_text() or ""))
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(parts))
    print(f"wrote {out}: pages {first}-{last}, {sum(len(p) for p in parts)} characters")


if __name__ == "__main__":
    main()

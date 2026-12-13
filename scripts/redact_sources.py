#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 jrvrc
"""Replace verbatim datasheet quotations in a timing description by hashed page references.

usage: redact_sources.py model.toml datasheet.txt output.toml

The datasheet2timing agent writes verbatim quotations in its sources so that they can be
checked against the datasheet text. To distribute a description without reproducing the
vendor's text, every quoted fragment in a `source` / `default_source` line is replaced by

    [p.<PDF page> #<hash> ...]

where each hash identifies one piece of the quotation (pieces are separated by "..."), and
<PDF page> is the page of the datasheet text on which the piece was found (the cited page if
the source names one, otherwise the first page containing it). scripts/check_sources.py
verifies such references against the datasheet text. The rest of the source string (page
citations, the agent's own explanations) is kept. Exits with status 1 if a quotation cannot be
found, and writes nothing in that case.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_sources import QUOTE_RE, norm, piece_hash, pieces, split_pages  # noqa: E402

CITE_RE = re.compile(r"PDF PAGE (\d+)", re.I)


def locate(piece, npages, cited):
    """Page on which `piece` occurs: the cited one if it matches, else the first match."""
    if cited in npages and piece in npages[cited]:
        return cited
    for n in sorted(npages):
        if piece in npages[n]:
            return n
    return None


def redact_line(line, npages):
    """`line` is `key = "<string>"`; only the string content is searched for quotations."""
    key, _, value = line.partition("=")
    value = value.strip()
    if len(value) < 2 or value[0] != '"' or value[-1] != '"':
        return line, []
    inner = value[1:-1]
    cited_m = CITE_RE.search(inner)
    cited = int(cited_m.group(1)) if cited_m else None
    failures = []

    def repl(m):
        frag = m.group(1) or m.group(2)
        found = {}
        for piece in pieces(frag):
            page = locate(piece, npages, cited)
            if page is None:
                failures.append(piece)
                return m.group(0)
            found.setdefault(page, []).append(piece_hash(piece))
        return " ".join(f"[p.{p} " + " ".join("#" + h for h in hs) + "]" for p, hs in sorted(found.items()))

    return f'{key.rstrip()} = "{QUOTE_RE.sub(repl, inner)}"', failures


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    model_path, ds_path, out_path = sys.argv[1:]
    npages = {n: norm(t) for n, t in split_pages(open(ds_path, encoding="utf-8").read()).items()}
    out, bad, n_quotes = [], [], 0
    for line in open(model_path, encoding="utf-8").read().split("\n"):
        if re.match(r"\s*(default_)?source\s*=", line):
            n_quotes += len(QUOTE_RE.findall(line.partition("=")[2].strip()[1:-1]))
            line, failures = redact_line(line, npages)
            bad += failures
        out.append(line)
    if bad:
        for piece in bad:
            print(f"cannot locate quoted piece in the datasheet text: {piece!r}", file=sys.stderr)
        sys.exit(1)
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(out))
    print(f"redact_sources: {n_quotes} quotations replaced by page references -> {out_path}")


if __name__ == "__main__":
    main()

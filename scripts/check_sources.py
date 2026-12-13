#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright (c) 2026 jrvrc
"""Check that the sources of a timing description are backed by the datasheet text.

usage: check_sources.py model.toml datasheet.txt

Two forms of evidence in a `source` string (of a rule, [[param]], [[pair]] or
`default_source`) are checked:

1. Verbatim quotations in single or double quotes: every piece must occur in the
   datasheet text (case-insensitive, whitespace collapsed; "..." splits a quotation
   into pieces). This is what the datasheet2timing agent writes in its working copy.
2. Hashed page references `[p.<page> #<hash> ...]`, as produced by
   scripts/redact_sources.py for distribution without datasheet text: every hash
   must be the hash of some word sequence on the cited PDF page of the datasheet text.

The datasheet text is the output of scripts/extract_pages.py (page markers
"=====PDF PAGE n====="). Exit status 1 if anything is not found. Sources with
neither form are listed as warnings (acceptable only for entries marked assumed).
"""
import hashlib
import re
import sys
import tomllib

QUOTE_RE = re.compile(r"'([^']{6,}?)'(?=[\s,.;:)\]]|$)|\"([^\"]{6,}?)\"")
REF_RE = re.compile(r"\[p\.(\d+)((?: #[0-9a-f]{12})+)\]")
PAGE_RE = re.compile(r"=====PDF PAGE (\d+)=====")
MAX_WORDS = 60


def norm(s):
    s = s.replace("\u2019", "'").replace("\u2018", "'").replace("\u201c", '"').replace("\u201d", '"')
    s = s.replace("\u2026", "...").replace("\u2013", "-").replace("\u2014", "-")
    s = re.sub(r"\s+", " ", s)
    return s.strip().lower()


def clean(piece):
    return norm(piece).strip(" .,;:")


def pieces(fragment):
    return [p for p in (clean(x) for x in re.split(r"\.\.\.", fragment)) if len(p) >= 4]


def piece_hash(piece):
    return hashlib.sha256(piece.encode("utf-8")).hexdigest()[:12]


def split_pages(text):
    """Return {page number: raw page text}."""
    parts = PAGE_RE.split(text)
    return {int(parts[i]): parts[i + 1] for i in range(1, len(parts) - 1, 2)}


def page_hashes(page_text):
    """Hashes of every word sequence (up to MAX_WORDS words) of a page."""
    words = norm(page_text).split(" ")
    out = set()
    for i in range(len(words)):
        for n in range(1, min(MAX_WORDS, len(words) - i) + 1):
            out.add(piece_hash(" ".join(words[i:i + n]).strip(" .,;:")))
    return out


def collect_entries(model):
    entries = []
    if "default_source" in model:
        entries.append(("default", model["default_source"], model.get("default_assumed", False)))
    for kind in ("param", "rule", "pair"):
        for e in model.get(kind, []):
            if "source" in e:
                entries.append((f"{kind} {e.get('name', '?')}", e["source"], e.get("assumed", False)))
    return entries


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    model = tomllib.load(open(sys.argv[1], "rb"))
    raw = open(sys.argv[2], encoding="utf-8").read()
    text = norm(raw)
    pages = split_pages(raw)
    cache = {}

    missing = checked_pieces = checked_refs = 0
    unevidenced = []
    entries = collect_entries(model)
    for label, source, assumed in entries:
        refs = REF_RE.findall(source)
        stripped = REF_RE.sub("", source)
        frags = [a or b for a, b in QUOTE_RE.findall(stripped)]
        if not frags and not refs:
            unevidenced.append((label, assumed))
            continue
        for frag in frags:
            for piece in pieces(frag):
                checked_pieces += 1
                if piece not in text:
                    missing += 1
                    print(f"MISSING in {label}: {piece!r}")
        for page, hashes in refs:
            page = int(page)
            if page not in pages:
                print(f"MISSING in {label}: page {page} is not in the datasheet text")
                missing += len(hashes.split())
                continue
            if page not in cache:
                cache[page] = page_hashes(pages[page])
            for h in hashes.split():
                checked_refs += 1
                if h[1:] not in cache[page]:
                    missing += 1
                    print(f"MISSING in {label}: reference {h} not found on page {page}")
    for label, assumed in unevidenced:
        print(f"warning: {label}: source has no quotation or page reference" + (" (marked assumed)" if assumed else ""))
    print(f"check_sources: {len(entries)} sources, {checked_pieces} quoted pieces and {checked_refs} hashed references "
          f"checked, {missing} not found in the datasheet text")
    sys.exit(1 if missing else 0)


if __name__ == "__main__":
    main()

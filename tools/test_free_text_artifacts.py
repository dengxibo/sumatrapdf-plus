"""Validate saved Free Text artifacts after the GUI regression workflow.

Requires pypdf. This checks output files, not source-code strings. GUI actions
are intentionally separate; see docs/free-text-special-2026-10-09.md.
"""
import argparse
import io
import json
import math
from pathlib import Path
import re
from pypdf import PdfReader
from pypdf.generic import read_object


def check_xref_chain(path, reader):
    data = Path(path).read_bytes()
    starts = list(re.finditer(rb"startxref\s+(\d+)", data))
    assert starts, "missing startxref"
    offset = int(starts[-1][1])
    visited = set()
    # Parse trailer dictionaries with a known-good PDF context. Do not open the
    # candidate with PdfReader before checking /Prev: a cyclic chain can hang
    # a reader before the regression assertion is reached. No indirect trailer
    # references are resolved here.
    while offset:
        assert offset not in visited, f"circular xref /Prev at {offset}"
        assert 0 < offset < len(data), "xref offset outside file"
        visited.add(offset)
        stream = io.BytesIO(data)
        stream.seek(offset)
        if data[offset:offset + 4] == b"xref":
            trailer = data.find(b"trailer", offset)
            assert trailer >= 0, "missing xref trailer"
            stream.seek(trailer + len(b"trailer"))
        else:
            header = re.match(rb"\d+\s+\d+\s+obj\s*", data[offset:])
            assert header, "invalid xref stream object"
            stream.seek(offset + header.end())
        while data[stream.tell():stream.tell() + 1] in (b" ", b"\r", b"\n", b"\t"):
            stream.seek(1, 1)
        dictionary = read_object(stream, reader)
        offset = int(dictionary.get('/Prev', 0))
    return len(visited)


def free_text(path):
    reader = PdfReader(path, strict=True)
    result = {}
    for page_no, page in enumerate(reader.pages, 1):
        for ref in page.get('/Annots', []):
            annot = ref.get_object()
            if annot.get('/Subtype') == '/FreeText':
                result[(page_no, ref.idnum)] = annot
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pdf-before', required=True)
    parser.add_argument('--pdf-after', required=True)
    parser.add_argument('--expected-suffix', required=True)
    parser.add_argument('--ebook-sidecar', required=True)
    args = parser.parse_args()
    revisions = check_xref_chain(args.pdf_after, PdfReader(args.pdf_before, strict=True))
    before, after = free_text(args.pdf_before), free_text(args.pdf_after)
    assert before and before.keys() == after.keys(), 'annotation identity changed'
    for key, original in before.items():
        saved = after[key]
        assert all(abs(float(a) - float(b)) < .01 for a, b in zip(original['/Rect'], saved['/Rect'])), 'fixed box drift'
        assert str(saved['/Contents']).endswith(args.expected_suffix), 'text commit not persisted'
    sidecar = json.loads(Path(args.ebook_sidecar).read_text(encoding='utf-8-sig'))
    assert sidecar['version'] == 1 and sidecar['sourcePath'].lower().endswith('.epub')
    annotations = [a for a in sidecar['annotations'] if a['type'] == 'freeText']
    assert annotations, 'missing persisted EPUB free text'
    for a in annotations:
        assert a['chapter'] >= 0 and a['end'] > a['start'] >= 0
        assert a['exact'] and a['note'], 'missing text anchor or note'
        assert a['width'] > 0 and a['height'] > 0
        assert all(math.isfinite(a[k]) for k in ('offsetX', 'offsetY', 'width', 'height'))
        assert a['textSize'] > 0 and 0 <= a['textAlignment'] <= 2
    print(f'PASS: {len(after)} PDF annotation(s), {revisions} acyclic xref revisions, fixed geometry, committed text; {len(annotations)} persisted EPUB annotation(s).')


if __name__ == '__main__':
    main()



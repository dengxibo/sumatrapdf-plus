"""Generate the small PDF fixtures used by macOS core tests."""

from pathlib import Path

import pikepdf

ROOT = Path(__file__).resolve().parent / "fixtures"


def pdf_escape(text: str) -> str:
    return text.replace("\\", "\\\\").replace("(", "\\(").replace(")", "\\)")


def write_pdf(path: Path, objects: list[bytes]) -> None:
    out = bytearray(b"%PDF-1.4\n")
    offsets = [0]
    for i, body in enumerate(objects, start=1):
        offsets.append(len(out))
        out.extend(f"{i} 0 obj\n".encode("ascii"))
        out.extend(body)
        if not body.endswith(b"\n"):
            out.extend(b"\n")
        out.extend(b"endobj\n")
    xref = len(out)
    out.extend(f"xref\n0 {len(objects) + 1}\n".encode("ascii"))
    out.extend(b"0000000000 65535 f \n")
    for off in offsets[1:]:
        out.extend(f"{off:010d} 00000 n \n".encode("ascii"))
    out.extend(
        f"trailer\n<< /Size {len(objects) + 1} /Root 1 0 R >>\nstartxref\n{xref}\n%%EOF\n".encode("ascii")
    )
    path.write_bytes(out)


def stream_obj(data: bytes) -> bytes:
    return f"<< /Length {len(data)} >>\nstream\n".encode("ascii") + data + b"\nendstream\n"


def write_text_book(path: Path) -> None:
    pages = [
        "Hello Sumatra Page One",
        "Second page",
        "Third page",
    ]
    # 1 catalog, 2 pages, 3-5 page objs, 6-8 contents, 9 font, 10 outlines, 11-12 items
    objects: list[bytes] = [
        b"<< /Type /Catalog /Pages 2 0 R /Outlines 10 0 R >>\n",
        b"<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 >>\n",
    ]
    for i in range(3):
        objects.append(
            f"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 300 400] /Contents {6 + i} 0 R /Resources << /Font << /F1 9 0 R >> >> >>\n".encode(
                "ascii"
            )
        )
    for text in pages:
        content = f"BT /F1 18 Tf 40 320 Td ({pdf_escape(text)}) Tj ET\n".encode("ascii")
        objects.append(stream_obj(content))
    objects.append(b"<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>\n")
    objects.append(b"<< /Type /Outlines /First 11 0 R /Last 12 0 R /Count 2 >>\n")
    objects.append(b"<< /Title (Chapter 1) /Parent 10 0 R /Dest [3 0 R /Fit] /Next 12 0 R >>\n")
    objects.append(b"<< /Title (Chapter 2) /Parent 10 0 R /Dest [4 0 R /Fit] /Prev 11 0 R >>\n")
    write_pdf(path, objects)


def write_three_pages(path: Path) -> None:
    objects: list[bytes] = [
        b"<< /Type /Catalog /Pages 2 0 R >>\n",
        b"<< /Type /Pages /Kids [3 0 R 4 0 R 5 0 R] /Count 3 >>\n",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 6 0 R >>\n",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 6 0 R >>\n",
        b"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 200] /Contents 6 0 R >>\n",
        stream_obj(b"\n"),
    ]
    write_pdf(path, objects)


def write_encrypted(src: Path, dest: Path) -> None:
    with pikepdf.open(src) as pdf:
        pdf.save(
            dest,
            encryption=pikepdf.Encryption(user="userpass", owner="ownerpass", R=4),
        )


def main() -> None:
    ROOT.mkdir(parents=True, exist_ok=True)
    text_book = ROOT / "text-book.pdf"
    three_pages = ROOT / "three-pages.pdf"
    encrypted = ROOT / "encrypted-book.pdf"
    corrupt = ROOT / "corrupt.pdf"

    write_text_book(text_book)
    write_three_pages(three_pages)
    write_encrypted(text_book, encrypted)
    corrupt.write_bytes(b"this is not a pdf\n")

    with pikepdf.open(text_book) as book:
        if len(book.pages) != 3:
            raise SystemExit("text-book.pdf must have 3 pages")
        box = book.pages[0].mediabox
        if float(box[2]) != 300 or float(box[3]) != 400:
            raise SystemExit("text-book.pdf page size must be 300x400")
        outlines = book.Root.get("/Outlines")
        if outlines is None or int(outlines.get("/Count", 0)) != 2:
            raise SystemExit("text-book.pdf must have 2 outline items")

    with pikepdf.open(three_pages) as blank:
        if len(blank.pages) != 3:
            raise SystemExit("three-pages.pdf must have 3 pages")
        box = blank.pages[0].mediabox
        if float(box[2]) != 200 or float(box[3]) != 200:
            raise SystemExit("three-pages.pdf page size must be 200x200")

    with pikepdf.open(encrypted, password="userpass") as locked:
        if len(locked.pages) != 3:
            raise SystemExit("encrypted-book.pdf must open with userpass and have 3 pages")

    print(f"wrote fixtures in {ROOT}")


if __name__ == "__main__":
    main()

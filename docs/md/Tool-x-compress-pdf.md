# Compress a PDF

## In application

To compress a PDF in SumatraPDF:
- open PDF document
- `File` > `Compress PDF...`

Or:
- open PDF document
- `Ctrl + k` for [command palette](Command-Palette.md)
- `Compress PDF`

The dialog can:
- fit the file under a size limit, 100 MB by default
- recompress scanned images at a standard or smaller setting
- rewrite only the file structure, without changing images

Scanned pages are usually what makes a PDF exceed an upload limit. Structure-only compression does little for those files.

## From command-line

To rewrite a PDF using SumatraPDF from command-line:

`SumatraPDF clean -gggg -e 100 -f -i -t -Z foo.pdf foo-compressed.pdf`

This uses structural compression flags. Image downsampling uses the `clean` image options; see [SumatraPDF clean](Tool-clean.md).

You can also [decompress](Tool-x-decompress-pdf.md) PDF.

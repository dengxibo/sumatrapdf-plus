# Remove PDF permissions

**Available in [pre-release 3.7](https://www.sumatrapdfreader.org/prerelease)**

Some PDFs open without a password and still restrict printing, copying, or editing. Permission decryption writes a copy without those restrictions.

## In application

To remove PDF permissions in SumatraPDF:
- open the restricted PDF
- `File` > `Remove PDF Permissions...`
- or `Ctrl + k` for [command palette](Command-Palette.md)
- `Remove PDF Permissions`

Choose where to save the unrestricted copy. SumatraPDF opens that copy when it finishes.

A PDF that asks for a password when opened still uses [Decrypt PDF](Tool-x-decrypt-pdf.md). After the file is open, permission decryption can also write an unrestricted copy.

## From command-line

If the PDF opens without a password:

`SumatraPDF clean -D foo-restricted.pdf foo-unrestricted.pdf`

If the PDF needs a password to open:

`SumatraPDF clean -D -p pwd foo-encrypted.pdf foo-decrypted.pdf`

Flags:

- `-D` : decrypt and drop permission restrictions
- `-p <pwd>` : provide password

You can see [all flags](Tool-clean.md).

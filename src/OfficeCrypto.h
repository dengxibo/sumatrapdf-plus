/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#pragma once

#include "utils/BaseUtil.h"

// Password-protected OOXML (.docx / .xlsx / .hwpx) is an OLE compound file
// with EncryptionInfo and EncryptedPackage, not a ZIP. MuPDF only opens the ZIP.

bool OfficeCryptoIsEncryptedPackage(const u8* data, size_t size);

// On success, plainOut is a malloc'ed ZIP package (caller frees with free()).
// Returns false when the password is wrong or the encryption format is unsupported.
bool OfficeCryptoDecrypt(const u8* data, size_t size, const char* passwordUtf8, ByteSlice& plainOut);

// 1 = standard encryption, 2 = agile encryption, 0 = not an encrypted package.
int OfficeCryptoEncryptionKind(const u8* data, size_t size);

// kind 1 writes standard AES encryption, kind 2 writes agile AES encryption.
// kind 0 writes agile encryption. encryptedOut is malloc'ed (caller frees with free()).
bool OfficeCryptoEncrypt(const u8* plain, size_t plainSize, const char* passwordUtf8, int kind,
                         ByteSlice& encryptedOut);

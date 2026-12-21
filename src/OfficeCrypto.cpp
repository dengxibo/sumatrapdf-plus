/* Copyright 2026 the SumatraPDF project authors (see AUTHORS file).
   License: GPLv3 */

#include "utils/BaseUtil.h"
#include "OfficeCrypto.h"

#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

static const u8 kOleMagic[8] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
static const u32 kEndOfChain = 0xFFFFFFFEu;
static const u32 kDifSect = 0xFFFFFFFCu;
static const size_t kMaxPackageBytes = 256u * 1024u * 1024u;

static u16 ReadU16(const u8* p) {
    return (u16)(p[0] | (p[1] << 8));
}

static u32 ReadU32(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u64 ReadU64(const u8* p) {
    return (u64)ReadU32(p) | ((u64)ReadU32(p + 4) << 32);
}

struct OleDoc {
    const u8* data = nullptr;
    size_t size = 0;
    u32 sectorSize = 0;
    u32 miniSectorSize = 0;
    u32 miniCutoff = 4096;
    Vec<u32> fat;
    Vec<u32> miniFat;
    Vec<u8> miniStream;
    Vec<u8> dir;
};

static bool SectorOffset(const OleDoc* ole, u32 sector, size_t* offOut) {
    if (ole->sectorSize == 0) {
        return false;
    }
    u64 off = (u64)ole->sectorSize + (u64)sector * (u64)ole->sectorSize;
    if (off + ole->sectorSize > ole->size) {
        return false;
    }
    *offOut = (size_t)off;
    return true;
}

static bool ReadFatChain(const OleDoc* ole, u32 start, size_t want, Vec<u8>& out) {
    out.Reset();
    if (start >= kDifSect) {
        return want == 0;
    }
    u32 sector = start;
    size_t guard = 0;
    size_t maxSectors = ole->size / ole->sectorSize + 2;
    while (sector < kDifSect) {
        if (guard++ > maxSectors || sector >= ole->fat.size()) {
            return false;
        }
        size_t off = 0;
        if (!SectorOffset(ole, sector, &off)) {
            return false;
        }
        size_t take = ole->sectorSize;
        if (want > 0 && out.size() + take > want) {
            take = want - out.size();
        }
        if (!out.Append(ole->data + off, take)) {
            return false;
        }
        if (want > 0 && out.size() >= want) {
            return true;
        }
        sector = ole->fat[(int)sector];
    }
    return sector == kEndOfChain && (want == 0 || out.size() >= want);
}

static bool ReadMiniChain(const OleDoc* ole, u32 start, size_t want, Vec<u8>& out) {
    out.Reset();
    if (start >= kDifSect) {
        return want == 0;
    }
    u32 sector = start;
    size_t guard = 0;
    size_t maxSectors = ole->miniFat.size() + 2;
    while (sector < kDifSect) {
        if (guard++ > maxSectors || sector >= ole->miniFat.size()) {
            return false;
        }
        size_t off = (size_t)sector * ole->miniSectorSize;
        if (off + ole->miniSectorSize > ole->miniStream.size()) {
            return false;
        }
        size_t take = ole->miniSectorSize;
        if (want > 0 && out.size() + take > want) {
            take = want - out.size();
        }
        if (!out.Append(ole->miniStream.LendData() + off, take)) {
            return false;
        }
        if (want > 0 && out.size() >= want) {
            return true;
        }
        sector = ole->miniFat[(int)sector];
    }
    return sector == kEndOfChain && (want == 0 || out.size() >= want);
}

static bool LoadFat(OleDoc* ole, u32 fatSectorCount, u32 firstDifat, u32 difatCount) {
    Vec<u32> fatSectors;
    const u8* hdr = ole->data;
    for (int i = 0; i < 109; i++) {
        u32 s = ReadU32(hdr + 0x4C + i * 4);
        if (s < kDifSect) {
            fatSectors.Append(s);
        }
    }
    u32 difat = firstDifat;
    u32 seen = 0;
    while (difat < kDifSect && seen < difatCount + 1) {
        size_t off = 0;
        if (!SectorOffset(ole, difat, &off)) {
            return false;
        }
        u32 entries = ole->sectorSize / 4;
        for (u32 i = 0; i + 1 < entries; i++) {
            u32 s = ReadU32(ole->data + off + i * 4);
            if (s < kDifSect) {
                fatSectors.Append(s);
            }
        }
        difat = ReadU32(ole->data + off + (entries - 1) * 4);
        seen++;
    }
    if (fatSectors.size() < fatSectorCount) {
        return false;
    }
    for (size_t i = 0; i < fatSectors.size(); i++) {
        size_t off = 0;
        if (!SectorOffset(ole, fatSectors.at(i), &off)) {
            return false;
        }
        u32 n = ole->sectorSize / 4;
        for (u32 k = 0; k < n; k++) {
            ole->fat.Append(ReadU32(ole->data + off + k * 4));
        }
    }
    return ole->fat.size() > 0;
}

static bool OleOpen(OleDoc* ole, const u8* data, size_t size) {
    if (!data || size < 512 || memcmp(data, kOleMagic, 8) != 0) {
        return false;
    }
    u16 sectorShift = ReadU16(data + 0x1E);
    u16 miniShift = ReadU16(data + 0x20);
    if ((sectorShift != 9 && sectorShift != 12) || miniShift != 6) {
        return false;
    }
    ole->data = data;
    ole->size = size;
    ole->sectorSize = 1u << sectorShift;
    ole->miniSectorSize = 1u << miniShift;
    if (size < ole->sectorSize) {
        return false;
    }
    u32 fatCount = ReadU32(data + 0x2C);
    u32 dirStart = ReadU32(data + 0x30);
    ole->miniCutoff = ReadU32(data + 0x38);
    u32 miniFatStart = ReadU32(data + 0x3C);
    u32 miniFatCount = ReadU32(data + 0x40);
    u32 difatStart = ReadU32(data + 0x44);
    u32 difatCount = ReadU32(data + 0x48);
    if (ole->miniCutoff == 0) {
        ole->miniCutoff = 4096;
    }
    if (!LoadFat(ole, fatCount, difatStart, difatCount)) {
        return false;
    }
    if (!ReadFatChain(ole, dirStart, 0, ole->dir) || ole->dir.size() < 128) {
        return false;
    }
    // Root entry holds the mini stream.
    const u8* root = ole->dir.LendData();
    if (root[66] != 5) {
        return false;
    }
    u32 miniStart = ReadU32(root + 116);
    u64 miniSize = ReadU64(root + 120);
    if (ole->sectorSize == 512) {
        miniSize = ReadU32(root + 120);
    }
    if (miniSize > kMaxPackageBytes) {
        return false;
    }
    Vec<u8> mini;
    if (miniSize > 0 && !ReadFatChain(ole, miniStart, (size_t)miniSize, mini)) {
        return false;
    }
    ole->miniStream.Append(mini.LendData(), mini.size());
    if (miniFatCount > 0 && miniFatStart < kDifSect) {
        Vec<u8> miniFatBytes;
        if (!ReadFatChain(ole, miniFatStart, (size_t)miniFatCount * ole->sectorSize, miniFatBytes)) {
            return false;
        }
        for (size_t i = 0; i + 4 <= miniFatBytes.size(); i += 4) {
            ole->miniFat.Append(ReadU32(miniFatBytes.LendData() + i));
        }
    }
    return true;
}

static bool OleStreamNameEq(const u8* entry, const char* name) {
    u16 nameBytes = ReadU16(entry + 64);
    if (nameBytes < 2 || nameBytes > 64) {
        return false;
    }
    size_t chars = (nameBytes / 2) - 1;
    size_t want = strlen(name);
    if (chars != want) {
        return false;
    }
    for (size_t i = 0; i < chars; i++) {
        WCHAR c = (WCHAR)ReadU16(entry + i * 2);
        if (c != (WCHAR)name[i]) {
            return false;
        }
    }
    return true;
}

static bool OleReadStream(const OleDoc* ole, const char* name, Vec<u8>& out) {
    out.Reset();
    size_t n = ole->dir.size() / 128;
    for (size_t i = 0; i < n; i++) {
        const u8* entry = ole->dir.LendData() + i * 128;
        if (entry[66] != 2 || !OleStreamNameEq(entry, name)) {
            continue;
        }
        u32 start = ReadU32(entry + 116);
        u64 size = ReadU64(entry + 120);
        if (ole->sectorSize == 512) {
            size = ReadU32(entry + 120);
        }
        if (size == 0 || size > kMaxPackageBytes) {
            return false;
        }
        if (size < ole->miniCutoff) {
            return ReadMiniChain(ole, start, (size_t)size, out);
        }
        return ReadFatChain(ole, start, (size_t)size, out);
    }
    return false;
}

static bool OleHasEncryptedStreams(const u8* data, size_t size) {
    OleDoc ole;
    if (!OleOpen(&ole, data, size)) {
        return false;
    }
    Vec<u8> info;
    Vec<u8> package;
    return OleReadStream(&ole, "EncryptionInfo", info) && OleReadStream(&ole, "EncryptedPackage", package);
}

bool OfficeCryptoIsEncryptedPackage(const u8* data, size_t size) {
    return OleHasEncryptedStreams(data, size);
}

static LPCWSTR HashAlgName(const char* name) {
    if (str::EqI(name, "SHA1") || str::EqI(name, "SHA-1")) {
        return BCRYPT_SHA1_ALGORITHM;
    }
    if (str::EqI(name, "SHA256") || str::EqI(name, "SHA-256")) {
        return BCRYPT_SHA256_ALGORITHM;
    }
    if (str::EqI(name, "SHA384") || str::EqI(name, "SHA-384")) {
        return BCRYPT_SHA384_ALGORITHM;
    }
    if (str::EqI(name, "SHA512") || str::EqI(name, "SHA-512")) {
        return BCRYPT_SHA512_ALGORITHM;
    }
    return nullptr;
}

static bool HashInit(BCRYPT_ALG_HANDLE* alg, LPCWSTR name, ULONG* hashLen) {
    if (BCryptOpenAlgorithmProvider(alg, name, nullptr, 0) < 0) {
        return false;
    }
    ULONG cb = 0;
    ULONG got = 0;
    if (BCryptGetProperty(*alg, BCRYPT_HASH_LENGTH, (PUCHAR)&cb, sizeof(cb), &got, 0) < 0 || cb == 0 || cb > 64) {
        BCryptCloseAlgorithmProvider(*alg, 0);
        *alg = nullptr;
        return false;
    }
    *hashLen = cb;
    return true;
}

static bool HashOnce(BCRYPT_ALG_HANDLE alg, ULONG hashLen, const u8* a, size_t na, const u8* b, size_t nb, u8* out) {
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) < 0) {
        return false;
    }
    bool ok = true;
    if (na > 0 && BCryptHashData(hash, (PUCHAR)a, (ULONG)na, 0) < 0) {
        ok = false;
    }
    if (ok && nb > 0 && BCryptHashData(hash, (PUCHAR)b, (ULONG)nb, 0) < 0) {
        ok = false;
    }
    if (ok && BCryptFinishHash(hash, out, hashLen, 0) < 0) {
        ok = false;
    }
    BCryptDestroyHash(hash);
    return ok;
}

static bool AesCrypt(bool encrypt, bool cbc, const u8* key, ULONG keyLen, const u8* iv, u8* data, ULONG len) {
    if (keyLen != 16 && keyLen != 24 && keyLen != 32) {
        return false;
    }
    if (len == 0 || (len % 16) != 0) {
        return false;
    }
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_KEY_HANDLE keyHandle = nullptr;
    PUCHAR obj = nullptr;
    bool ok = false;
    ULONG objLen = 0;
    ULONG got = 0;
    u8 ivBuf[16]{};
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) < 0) {
        return false;
    }
    LPCWSTR mode = cbc ? BCRYPT_CHAIN_MODE_CBC : BCRYPT_CHAIN_MODE_ECB;
    if (BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, (PUCHAR)mode, (ULONG)((wcslen(mode) + 1) * sizeof(WCHAR)), 0) <
        0) {
        goto Exit;
    }
    if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &got, 0) < 0 || objLen == 0) {
        goto Exit;
    }
    obj = (PUCHAR)malloc(objLen);
    if (!obj) {
        goto Exit;
    }
    if (BCryptGenerateSymmetricKey(alg, &keyHandle, obj, objLen, (PUCHAR)key, keyLen, 0) < 0) {
        goto Exit;
    }
    if (cbc) {
        if (!iv) {
            goto Exit;
        }
        memcpy(ivBuf, iv, 16);
    }
    {
        ULONG written = 0;
        NTSTATUS st = encrypt ? BCryptEncrypt(keyHandle, data, len, nullptr, cbc ? ivBuf : nullptr, cbc ? 16 : 0, data,
                                              len, &written, 0)
                              : BCryptDecrypt(keyHandle, data, len, nullptr, cbc ? ivBuf : nullptr, cbc ? 16 : 0, data,
                                              len, &written, 0);
        ok = st >= 0 && written == len;
    }
Exit:
    if (keyHandle) {
        BCryptDestroyKey(keyHandle);
    }
    free(obj);
    if (alg) {
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    return ok;
}

static bool PasswordUtf16(const char* passwordUtf8, Vec<u8>& out) {
    out.Reset();
    if (!passwordUtf8) {
        passwordUtf8 = "";
    }
    TempWStr wide = ToWStrTemp(passwordUtf8);
    if (!wide) {
        return false;
    }
    size_t n = wcslen(wide);
    return out.Append((const u8*)wide, n * sizeof(WCHAR));
}

static void PutU32LE(u8* p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static bool DeriveStandardKey(const u8* salt, size_t saltLen, const u8* pwd, size_t pwdLen, ULONG keyLen, u8* keyOut) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    ULONG hashLen = 0;
    if (!HashInit(&alg, BCRYPT_SHA1_ALGORITHM, &hashLen) || hashLen != 20) {
        return false;
    }
    u8 h[20];
    bool ok = HashOnce(alg, hashLen, salt, saltLen, pwd, pwdLen, h);
    u8 iterBuf[24];
    for (u32 i = 0; ok && i < 50000; i++) {
        PutU32LE(iterBuf, i);
        memcpy(iterBuf + 4, h, 20);
        ok = HashOnce(alg, hashLen, iterBuf, 24, nullptr, 0, h);
    }
    u8 block0[4] = {0, 0, 0, 0};
    u8 hfinal[20];
    if (ok) {
        ok = HashOnce(alg, hashLen, h, 20, block0, 4, hfinal);
    }
    u8 x1[64];
    u8 x2[64];
    u8 d1[20];
    u8 d2[20];
    if (ok) {
        for (int i = 0; i < 64; i++) {
            u8 b = i < 20 ? hfinal[i] : 0;
            x1[i] = (u8)(b ^ 0x36);
            x2[i] = (u8)(b ^ 0x5C);
        }
        ok = HashOnce(alg, hashLen, x1, 64, nullptr, 0, d1) && HashOnce(alg, hashLen, x2, 64, nullptr, 0, d2);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!ok || keyLen > 40) {
        return false;
    }
    u8 both[40];
    memcpy(both, d1, 20);
    memcpy(both + 20, d2, 20);
    memcpy(keyOut, both, keyLen);
    SecureZeroMemory(h, sizeof(h));
    SecureZeroMemory(both, sizeof(both));
    return true;
}

static bool DecryptStandard(const Vec<u8>& info, const Vec<u8>& package, const char* password, ByteSlice& plainOut) {
    if (info.size() < 32 || package.size() < 24) {
        return false;
    }
    const u8* p = info.LendData();
    u16 major = ReadU16(p);
    u16 minor = ReadU16(p + 2);
    if (minor != 2 || major < 2 || major > 4) {
        return false;
    }
    u32 headerSize = ReadU32(p + 8);
    if (headerSize < 32 || 12 + headerSize + 36 > info.size()) {
        return false;
    }
    const u8* hdr = p + 12;
    u32 algId = ReadU32(hdr + 8);
    u32 algHash = ReadU32(hdr + 12);
    u32 keyBits = ReadU32(hdr + 16);
    if (algHash != 0x8004) {
        return false;
    }
    ULONG keyLen = keyBits / 8;
    if (keyLen == 0) {
        if (algId == 0x660E) {
            keyLen = 16;
        } else if (algId == 0x660F) {
            keyLen = 24;
        } else if (algId == 0x6610) {
            keyLen = 32;
        }
    }
    if (algId != 0x660E && algId != 0x660F && algId != 0x6610) {
        return false;
    }
    if (keyLen != 16 && keyLen != 24 && keyLen != 32) {
        return false;
    }
    const u8* verifier = p + 12 + headerSize;
    size_t verifierAvail = info.size() - (12 + headerSize);
    if (verifierAvail < 4) {
        return false;
    }
    u32 saltSize = ReadU32(verifier);
    if (saltSize < 16 || saltSize > 64 || 4 + saltSize + 16 + 4 > verifierAvail) {
        return false;
    }
    const u8* salt = verifier + 4;
    const u8* encVerifier = salt + saltSize;
    u32 hashSize = ReadU32(encVerifier + 16);
    const u8* encHash = encVerifier + 20;
    size_t encHashLen = verifierAvail - (4 + saltSize + 20);
    if (hashSize != 20 || encHashLen < 32 || (encHashLen % 16) != 0) {
        return false;
    }

    Vec<u8> pwd;
    if (!PasswordUtf16(password, pwd)) {
        return false;
    }
    u8 key[32]{};
    if (!DeriveStandardKey(salt, saltSize, pwd.LendData(), pwd.size(), keyLen, key)) {
        return false;
    }

    u8 verifierBuf[16];
    memcpy(verifierBuf, encVerifier, 16);
    if (!AesCrypt(false, false, key, keyLen, nullptr, verifierBuf, 16)) {
        return false;
    }
    Vec<u8> hashBuf;
    if (!hashBuf.Append(encHash, encHashLen)) {
        return false;
    }
    if (!AesCrypt(false, false, key, keyLen, nullptr, hashBuf.LendData(), (ULONG)encHashLen)) {
        return false;
    }
    BCRYPT_ALG_HANDLE alg = nullptr;
    ULONG shaLen = 0;
    u8 digest[20];
    bool hashOk =
        HashInit(&alg, BCRYPT_SHA1_ALGORITHM, &shaLen) && HashOnce(alg, shaLen, verifierBuf, 16, nullptr, 0, digest);
    if (alg) {
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    if (!hashOk || memcmp(digest, hashBuf.LendData(), 20) != 0) {
        SecureZeroMemory(key, sizeof(key));
        return false;
    }

    u64 plainSize = ReadU64(package.LendData());
    size_t cipherLen = package.size() - 8;
    if (plainSize == 0 || plainSize > kMaxPackageBytes || cipherLen < 16 || (cipherLen % 16) != 0 ||
        plainSize > cipherLen) {
        SecureZeroMemory(key, sizeof(key));
        return false;
    }
    u8* plain = (u8*)malloc((size_t)cipherLen);
    if (!plain) {
        SecureZeroMemory(key, sizeof(key));
        return false;
    }
    memcpy(plain, package.LendData() + 8, cipherLen);
    bool decOk = AesCrypt(false, false, key, keyLen, nullptr, plain, (ULONG)cipherLen);
    SecureZeroMemory(key, sizeof(key));
    if (!decOk || plain[0] != 'P' || plain[1] != 'K') {
        free(plain);
        return false;
    }
    plainOut.Set(plain, (size_t)plainSize);
    return true;
}

static int B64Value(char c) {
    if (c >= 'A' && c <= 'Z') {
        return c - 'A';
    }
    if (c >= 'a' && c <= 'z') {
        return c - 'a' + 26;
    }
    if (c >= '0' && c <= '9') {
        return c - '0' + 52;
    }
    if (c == '+') {
        return 62;
    }
    if (c == '/') {
        return 63;
    }
    return -1;
}

static bool B64Decode(const char* s, Vec<u8>& out) {
    out.Reset();
    int val = 0;
    int bits = 0;
    for (const char* p = s; *p; p++) {
        if (*p == '=' || *p == '\r' || *p == '\n' || *p == ' ' || *p == '\t') {
            continue;
        }
        int d = B64Value(*p);
        if (d < 0) {
            return false;
        }
        val = (val << 6) | d;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            if (!out.Append((u8)((val >> bits) & 0xFF))) {
                return false;
            }
        }
    }
    return out.size() > 0;
}

static bool XmlAttr(const char* xml, const char* elem, const char* attr, char* out, int outLen) {
    const char* p = xml;
    size_t elemLen = strlen(elem);
    while ((p = strstr(p, elem)) != nullptr) {
        if (p > xml) {
            char prev = p[-1];
            if (prev != '<' && prev != ':') {
                p += elemLen;
                continue;
            }
        }
        const char* tagEnd = strchr(p, '>');
        if (!tagEnd) {
            return false;
        }
        char pattern[64];
        if (strlen(attr) + 3 >= sizeof(pattern)) {
            return false;
        }
        sprintf_s(pattern, "%s=\"", attr);
        const char* a = strstr(p, pattern);
        if (a && a < tagEnd) {
            a += strlen(pattern);
            const char* end = strchr(a, '"');
            if (!end || end > tagEnd) {
                return false;
            }
            int n = (int)(end - a);
            if (n <= 0 || n >= outLen) {
                return false;
            }
            memcpy(out, a, (size_t)n);
            out[n] = 0;
            return true;
        }
        p = tagEnd + 1;
    }
    return false;
}

static void MakeIv(const u8* hash, ULONG hashLen, ULONG blockSize, u8* iv) {
    ULONG n = hashLen < blockSize ? hashLen : blockSize;
    memcpy(iv, hash, n);
    for (ULONG i = n; i < blockSize; i++) {
        iv[i] = 0x36;
    }
}

static bool AgileDeriveKey(BCRYPT_ALG_HANDLE alg, ULONG hashLen, const u8* salt, size_t saltLen, const u8* pwd,
                           size_t pwdLen, u32 spinCount, const u8 blockKey[8], ULONG keyLen, u8* keyOut) {
    if (spinCount > 10000000 || keyLen == 0 || keyLen > 64) {
        return false;
    }
    u8 h[64];
    if (!HashOnce(alg, hashLen, salt, saltLen, pwd, pwdLen, h)) {
        return false;
    }
    u8 iterBuf[68];
    for (u32 i = 0; i < spinCount; i++) {
        PutU32LE(iterBuf, i);
        memcpy(iterBuf + 4, h, hashLen);
        if (!HashOnce(alg, hashLen, iterBuf, 4 + hashLen, nullptr, 0, h)) {
            return false;
        }
    }
    u8 finalHash[64];
    if (!HashOnce(alg, hashLen, h, hashLen, blockKey, 8, finalHash)) {
        return false;
    }
    ULONG n = hashLen < keyLen ? hashLen : keyLen;
    memcpy(keyOut, finalHash, n);
    for (ULONG i = n; i < keyLen; i++) {
        keyOut[i] = 0x36;
    }
    SecureZeroMemory(h, sizeof(h));
    SecureZeroMemory(finalHash, sizeof(finalHash));
    return true;
}

static bool DecryptAgile(const Vec<u8>& info, const Vec<u8>& package, const char* password, ByteSlice& plainOut) {
    if (info.size() < 16 || package.size() < 24) {
        return false;
    }
    const u8* raw = info.LendData();
    if (ReadU16(raw) != 4 || ReadU16(raw + 2) != 4) {
        return false;
    }
    const char* xml = (const char*)(raw + 8);
    size_t xmlLen = info.size() - 8;
    if (xmlLen < 16 || xmlLen > 1024 * 1024) {
        return false;
    }
    char* xmlCopy = (char*)malloc(xmlLen + 1);
    if (!xmlCopy) {
        return false;
    }
    memcpy(xmlCopy, xml, xmlLen);
    xmlCopy[xmlLen] = 0;

    char hashName[32]{};
    char cipher[32]{};
    char chaining[40]{};
    char saltB64[128]{};
    char keyBitsText[16]{};
    char blockSizeText[16]{};
    char spinText[16]{};
    char encVerifierB64[256]{};
    char encHashB64[256]{};
    char encKeyB64[256]{};
    char keySaltB64[128]{};
    char keyHashName[32]{};
    char keyCipher[32]{};
    char keyChaining[40]{};
    char keyBitsKeyText[16]{};
    char blockSizeKeyText[16]{};
    char keySaltSizeText[16]{};

    bool parsed =
        XmlAttr(xmlCopy, "keyData", "hashAlgorithm", hashName, dimof(hashName)) &&
        XmlAttr(xmlCopy, "keyData", "cipherAlgorithm", cipher, dimof(cipher)) &&
        XmlAttr(xmlCopy, "keyData", "cipherChaining", chaining, dimof(chaining)) &&
        XmlAttr(xmlCopy, "keyData", "saltValue", saltB64, dimof(saltB64)) &&
        XmlAttr(xmlCopy, "keyData", "keyBits", keyBitsText, dimof(keyBitsText)) &&
        XmlAttr(xmlCopy, "keyData", "blockSize", blockSizeText, dimof(blockSizeText)) &&
        XmlAttr(xmlCopy, "encryptedKey", "spinCount", spinText, dimof(spinText)) &&
        XmlAttr(xmlCopy, "encryptedKey", "saltValue", keySaltB64, dimof(keySaltB64)) &&
        XmlAttr(xmlCopy, "encryptedKey", "hashAlgorithm", keyHashName, dimof(keyHashName)) &&
        XmlAttr(xmlCopy, "encryptedKey", "cipherAlgorithm", keyCipher, dimof(keyCipher)) &&
        XmlAttr(xmlCopy, "encryptedKey", "cipherChaining", keyChaining, dimof(keyChaining)) &&
        XmlAttr(xmlCopy, "encryptedKey", "keyBits", keyBitsKeyText, dimof(keyBitsKeyText)) &&
        XmlAttr(xmlCopy, "encryptedKey", "blockSize", blockSizeKeyText, dimof(blockSizeKeyText)) &&
        XmlAttr(xmlCopy, "encryptedKey", "saltSize", keySaltSizeText, dimof(keySaltSizeText)) &&
        XmlAttr(xmlCopy, "encryptedKey", "encryptedVerifierHashInput", encVerifierB64, dimof(encVerifierB64)) &&
        XmlAttr(xmlCopy, "encryptedKey", "encryptedVerifierHashValue", encHashB64, dimof(encHashB64)) &&
        XmlAttr(xmlCopy, "encryptedKey", "encryptedKeyValue", encKeyB64, dimof(encKeyB64));
    free(xmlCopy);
    if (!parsed || !str::EqI(cipher, "AES") || !str::EqI(keyCipher, "AES")) {
        return false;
    }
    if (!str::EqI(chaining, "ChainingModeCBC") || !str::EqI(keyChaining, "ChainingModeCBC")) {
        return false;
    }
    LPCWSTR dataHashAlg = HashAlgName(hashName);
    LPCWSTR keyHashAlg = HashAlgName(keyHashName);
    if (!dataHashAlg || !keyHashAlg) {
        return false;
    }
    ULONG blockSize = (ULONG)atoi(blockSizeText);
    ULONG keyBlock = (ULONG)atoi(blockSizeKeyText);
    ULONG keyBits = (ULONG)atoi(keyBitsText);
    ULONG encKeyBits = (ULONG)atoi(keyBitsKeyText);
    u32 spinCount = (u32)atoi(spinText);
    u32 verifierSaltSize = (u32)atoi(keySaltSizeText);
    if (blockSize != 16 || keyBlock != 16 || verifierSaltSize == 0 || verifierSaltSize > 64) {
        return false;
    }
    if (keyBits != 128 && keyBits != 192 && keyBits != 256) {
        return false;
    }
    if (encKeyBits != 128 && encKeyBits != 192 && encKeyBits != 256) {
        return false;
    }

    Vec<u8> dataSalt;
    Vec<u8> keySalt;
    Vec<u8> encVerifier;
    Vec<u8> encHash;
    Vec<u8> encKey;
    if (!B64Decode(saltB64, dataSalt) || !B64Decode(keySaltB64, keySalt) || !B64Decode(encVerifierB64, encVerifier) ||
        !B64Decode(encHashB64, encHash) || !B64Decode(encKeyB64, encKey)) {
        return false;
    }
    if ((encVerifier.size() % 16) != 0 || (encHash.size() % 16) != 0 || (encKey.size() % 16) != 0) {
        return false;
    }

    Vec<u8> pwd;
    if (!PasswordUtf16(password, pwd)) {
        return false;
    }

    BCRYPT_ALG_HANDLE keyAlg = nullptr;
    ULONG keyHashLen = 0;
    if (!HashInit(&keyAlg, keyHashAlg, &keyHashLen)) {
        return false;
    }
    static const u8 kVerifierInput[8] = {0xfe, 0xa7, 0xd2, 0x76, 0x3b, 0x4b, 0x9e, 0x79};
    static const u8 kVerifierValue[8] = {0xd7, 0xaa, 0x0f, 0x6d, 0x30, 0x61, 0x34, 0x4e};
    static const u8 kKeyValue[8] = {0x14, 0x6e, 0x0b, 0xe7, 0xab, 0xac, 0xd0, 0xd6};
    u8 verifierKey[32]{};
    u8 hashKey[32]{};
    u8 packageWrapKey[32]{};
    ULONG wrapLen = encKeyBits / 8;
    bool derived = AgileDeriveKey(keyAlg, keyHashLen, keySalt.LendData(), keySalt.size(), pwd.LendData(), pwd.size(),
                                  spinCount, kVerifierInput, wrapLen, verifierKey) &&
                   AgileDeriveKey(keyAlg, keyHashLen, keySalt.LendData(), keySalt.size(), pwd.LendData(), pwd.size(),
                                  spinCount, kVerifierValue, wrapLen, hashKey) &&
                   AgileDeriveKey(keyAlg, keyHashLen, keySalt.LendData(), keySalt.size(), pwd.LendData(), pwd.size(),
                                  spinCount, kKeyValue, wrapLen, packageWrapKey);
    u8 iv[16];
    u8 saltHash[64];
    bool ivOk = derived && HashOnce(keyAlg, keyHashLen, keySalt.LendData(), keySalt.size(), nullptr, 0, saltHash);
    if (!ivOk) {
        BCryptCloseAlgorithmProvider(keyAlg, 0);
        return false;
    }
    MakeIv(saltHash, keyHashLen, 16, iv);

    if (!AesCrypt(false, true, verifierKey, wrapLen, iv, encVerifier.LendData(), (ULONG)encVerifier.size()) ||
        !AesCrypt(false, true, hashKey, wrapLen, iv, encHash.LendData(), (ULONG)encHash.size()) ||
        !AesCrypt(false, true, packageWrapKey, wrapLen, iv, encKey.LendData(), (ULONG)encKey.size())) {
        BCryptCloseAlgorithmProvider(keyAlg, 0);
        return false;
    }

    u8 verifierDigest[64];
    bool verified =
        verifierSaltSize <= encVerifier.size() &&
        HashOnce(keyAlg, keyHashLen, encVerifier.LendData(), verifierSaltSize, nullptr, 0, verifierDigest) &&
        keyHashLen <= encHash.size() && memcmp(verifierDigest, encHash.LendData(), keyHashLen) == 0;
    BCryptCloseAlgorithmProvider(keyAlg, 0);
    if (!verified) {
        return false;
    }

    BCRYPT_ALG_HANDLE dataAlg = nullptr;
    ULONG dataHashLen = 0;
    if (!HashInit(&dataAlg, dataHashAlg, &dataHashLen)) {
        return false;
    }

    ULONG packageKeyLen = keyBits / 8;
    if (encKey.size() < packageKeyLen) {
        BCryptCloseAlgorithmProvider(dataAlg, 0);
        return false;
    }
    u8 packageKey[32];
    memcpy(packageKey, encKey.LendData(), packageKeyLen);

    u64 plainSize = ReadU64(package.LendData());
    size_t cipherLen = package.size() - 8;
    if (plainSize == 0 || plainSize > kMaxPackageBytes || cipherLen < 16 || plainSize > cipherLen) {
        BCryptCloseAlgorithmProvider(dataAlg, 0);
        SecureZeroMemory(packageKey, sizeof(packageKey));
        return false;
    }
    u8* plain = (u8*)malloc(cipherLen);
    if (!plain) {
        BCryptCloseAlgorithmProvider(dataAlg, 0);
        SecureZeroMemory(packageKey, sizeof(packageKey));
        return false;
    }
    memcpy(plain, package.LendData() + 8, cipherLen);
    bool ok = true;
    size_t offset = 0;
    u32 segment = 0;
    while (offset < cipherLen) {
        size_t segLen = cipherLen - offset;
        if (segLen > 4096) {
            segLen = 4096;
        }
        if ((segLen % 16) != 0) {
            ok = false;
            break;
        }
        u8 block[4];
        PutU32LE(block, segment);
        u8 segHash[64];
        u8 segIv[16];
        if (!HashOnce(dataAlg, dataHashLen, dataSalt.LendData(), dataSalt.size(), block, 4, segHash)) {
            ok = false;
            break;
        }
        MakeIv(segHash, dataHashLen, 16, segIv);
        if (!AesCrypt(false, true, packageKey, packageKeyLen, segIv, plain + offset, (ULONG)segLen)) {
            ok = false;
            break;
        }
        offset += segLen;
        segment++;
    }
    BCryptCloseAlgorithmProvider(dataAlg, 0);
    SecureZeroMemory(packageKey, sizeof(packageKey));
    if (!ok || plainSize < 2 || plain[0] != 'P' || plain[1] != 'K') {
        free(plain);
        return false;
    }
    plainOut.Set(plain, (size_t)plainSize);
    return true;
}

bool OfficeCryptoDecrypt(const u8* data, size_t size, const char* passwordUtf8, ByteSlice& plainOut) {
    plainOut = {};
    OleDoc ole;
    if (!OleOpen(&ole, data, size)) {
        return false;
    }
    Vec<u8> info;
    Vec<u8> package;
    if (!OleReadStream(&ole, "EncryptionInfo", info) || !OleReadStream(&ole, "EncryptedPackage", package)) {
        return false;
    }
    if (info.size() < 8) {
        return false;
    }
    u16 major = ReadU16(info.LendData());
    u16 minor = ReadU16(info.LendData() + 2);
    if (major == 4 && minor == 4) {
        return DecryptAgile(info, package, passwordUtf8, plainOut);
    }
    return DecryptStandard(info, package, passwordUtf8, plainOut);
}

int OfficeCryptoEncryptionKind(const u8* data, size_t size) {
    OleDoc ole;
    if (!OleOpen(&ole, data, size)) {
        return 0;
    }
    Vec<u8> info;
    Vec<u8> package;
    if (!OleReadStream(&ole, "EncryptionInfo", info) || !OleReadStream(&ole, "EncryptedPackage", package) ||
        info.size() < 4) {
        return 0;
    }
    u16 major = ReadU16(info.LendData());
    u16 minor = ReadU16(info.LendData() + 2);
    if (major == 4 && minor == 4) {
        return 2;
    }
    if (minor == 2 && major >= 2 && major <= 4) {
        return 1;
    }
    return 0;
}

static bool RandomBytes(u8* out, ULONG len) {
    return BCryptGenRandom(nullptr, out, len, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
}

static void B64Encode(const u8* data, size_t len, char* out, size_t outLen) {
    static const char* kTbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0;
    for (size_t i = 0; i < len && o + 4 < outLen; i += 3) {
        u32 n = (u32)data[i] << 16;
        if (i + 1 < len) {
            n |= (u32)data[i + 1] << 8;
        }
        if (i + 2 < len) {
            n |= data[i + 2];
        }
        out[o++] = kTbl[(n >> 18) & 63];
        out[o++] = kTbl[(n >> 12) & 63];
        out[o++] = (i + 1 < len) ? kTbl[(n >> 6) & 63] : '=';
        out[o++] = (i + 2 < len) ? kTbl[n & 63] : '=';
    }
    out[o] = 0;
}

static void WriteU16(u8* p, u16 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
}

static void WriteU32(u8* p, u32 v) {
    PutU32LE(p, v);
}

static void WriteU64(u8* p, u64 v) {
    WriteU32(p, (u32)v);
    WriteU32(p + 4, (u32)(v >> 32));
}

static bool PadAppend(Vec<u8>& out, const u8* data, size_t len, size_t align) {
    if (len > 0 && !out.Append(data, len)) {
        return false;
    }
    size_t pad = (align - (out.size() % align)) % align;
    for (size_t i = 0; i < pad; i++) {
        if (!out.Append((u8)0)) {
            return false;
        }
    }
    return true;
}

static void WriteDirEntry(u8* e, const WCHAR* name, u8 type, u8 color, u32 left, u32 right, u32 child, u32 start,
                          u64 size) {
    memset(e, 0, 128);
    size_t n = wcslen(name);
    for (size_t i = 0; i < n; i++) {
        WriteU16(e + i * 2, (u16)name[i]);
    }
    WriteU16(e + 64, (u16)((n + 1) * 2));
    e[66] = type;
    e[67] = color;
    WriteU32(e + 68, left);
    WriteU32(e + 72, right);
    WriteU32(e + 76, child);
    WriteU32(e + 116, start);
    WriteU32(e + 120, (u32)size);
    WriteU32(e + 124, (u32)(size >> 32));
}

static bool BuildOlePackage(const u8* info, size_t infoLen, const u8* package, size_t packageLen, ByteSlice& out) {
    const u32 kFree = 0xFFFFFFFFu;
    const u32 kFatMark = 0xFFFFFFFDu;
    const u32 kNoStream = 0xFFFFFFFFu;
    bool infoMini = infoLen < 4096;
    bool pkgMini = packageLen < 4096;

    Vec<u8> mini;
    Vec<u32> miniFat;
    u32 infoStart = kEndOfChain;
    u32 pkgStart = kEndOfChain;

    auto addMini = [&](const u8* data, size_t len, u32* startOut) -> bool {
        if (len == 0) {
            *startOut = kEndOfChain;
            return true;
        }
        u32 start = (u32)(mini.size() / 64);
        *startOut = start;
        size_t sectors = (len + 63) / 64;
        for (size_t i = 0; i < sectors; i++) {
            u32 id = start + (u32)i;
            u32 next = (i + 1 < sectors) ? id + 1 : kEndOfChain;
            if (miniFat.size() != id || !miniFat.Append(next)) {
                return false;
            }
            size_t off = i * 64;
            size_t take = len - off;
            if (take > 64) {
                take = 64;
            }
            if (!mini.Append(data + off, take)) {
                return false;
            }
            for (size_t p = take; p < 64; p++) {
                if (!mini.Append((u8)0)) {
                    return false;
                }
            }
        }
        return true;
    };

    if (infoMini && !addMini(info, infoLen, &infoStart)) {
        return false;
    }
    if (pkgMini && !addMini(package, packageLen, &pkgStart)) {
        return false;
    }

    Vec<u8> sectors;
    Vec<u32> fat;
    auto addChain = [&](const u8* data, size_t len, u32* startOut) -> bool {
        if (len == 0) {
            *startOut = kEndOfChain;
            return true;
        }
        u32 start = (u32)(sectors.size() / 512);
        *startOut = start;
        size_t nsec = (len + 511) / 512;
        for (size_t i = 0; i < nsec; i++) {
            u32 id = start + (u32)i;
            u32 next = (i + 1 < nsec) ? id + 1 : kEndOfChain;
            if (fat.size() != id || !fat.Append(next)) {
                return false;
            }
            size_t off = i * 512;
            size_t take = len - off;
            if (take > 512) {
                take = 512;
            }
            if (!sectors.Append(data + off, take)) {
                return false;
            }
            for (size_t p = take; p < 512; p++) {
                if (!sectors.Append((u8)0)) {
                    return false;
                }
            }
        }
        return true;
    };

    if (!infoMini && !addChain(info, infoLen, &infoStart)) {
        return false;
    }
    if (!pkgMini && !addChain(package, packageLen, &pkgStart)) {
        return false;
    }

    u32 miniStart = kEndOfChain;
    if (mini.size() > 0 && !addChain(mini.LendData(), mini.size(), &miniStart)) {
        return false;
    }
    u32 miniFatStart = kEndOfChain;
    u32 miniFatSectors = 0;
    if (miniFat.size() > 0) {
        Vec<u8> miniFatBytes;
        for (size_t i = 0; i < miniFat.size(); i++) {
            u8 b[4];
            WriteU32(b, miniFat.at((size_t)i));
            if (!miniFatBytes.Append(b, 4)) {
                return false;
            }
        }
        if (!PadAppend(miniFatBytes, nullptr, 0, 512)) {
            return false;
        }
        // PadAppend aligns current size; miniFatBytes may already be aligned.
        miniFatSectors = (u32)(miniFatBytes.size() / 512);
        if (!addChain(miniFatBytes.LendData(), miniFatBytes.size(), &miniFatStart)) {
            return false;
        }
    }

    u8 dir[512]{};
    WriteDirEntry(dir, L"Root Entry", 5, 1, kNoStream, kNoStream, 1, miniStart, mini.size());
    WriteDirEntry(dir + 128, L"EncryptionInfo", 2, 1, kNoStream, 2, kNoStream, infoStart, infoLen);
    WriteDirEntry(dir + 256, L"EncryptedPackage", 2, 0, kNoStream, kNoStream, kNoStream, pkgStart, packageLen);
    u32 dirStart = 0;
    if (!addChain(dir, 512, &dirStart)) {
        return false;
    }

    u32 dataSectors = (u32)(sectors.size() / 512);
    u32 fatSectors = 1;
    for (;;) {
        u32 need = (dataSectors + fatSectors + 127) / 128;
        if (need == fatSectors) {
            break;
        }
        fatSectors = need;
    }
    u32 fatStart = dataSectors;
    for (u32 i = 0; i < fatSectors; i++) {
        if (!fat.Append(kFatMark)) {
            return false;
        }
        for (int p = 0; p < 512; p++) {
            if (!sectors.Append((u8)0)) {
                return false;
            }
        }
    }
    while (fat.size() < (size_t)(fatSectors * 128)) {
        if (!fat.Append(kFree)) {
            return false;
        }
    }

    u8* file = (u8*)malloc(512 + sectors.size());
    if (!file) {
        return false;
    }
    memset(file, 0, 512);
    memcpy(file, kOleMagic, 8);
    WriteU16(file + 0x18, 0x003E);
    WriteU16(file + 0x1A, 3);
    WriteU16(file + 0x1C, 0xFFFE);
    WriteU16(file + 0x1E, 9);
    WriteU16(file + 0x20, 6);
    WriteU32(file + 0x2C, fatSectors);
    WriteU32(file + 0x30, dirStart);
    WriteU32(file + 0x38, 4096);
    WriteU32(file + 0x3C, miniFatStart);
    WriteU32(file + 0x40, miniFatSectors);
    WriteU32(file + 0x44, kEndOfChain);
    WriteU32(file + 0x48, 0);
    for (int i = 0; i < 109; i++) {
        u32 v = (i < (int)fatSectors) ? fatStart + (u32)i : kFree;
        WriteU32(file + 0x4C + i * 4, v);
    }
    memcpy(file + 512, sectors.LendData(), sectors.size());
    for (u32 i = 0; i < fatSectors; i++) {
        u8* fatSec = file + 512 + (fatStart + i) * 512;
        for (u32 k = 0; k < 128; k++) {
            WriteU32(fatSec + k * 4, fat.at((size_t)i * 128 + k));
        }
    }
    out.Set(file, 512 + sectors.size());
    return true;
}

static bool EncryptStandardPackage(const u8* plain, size_t plainSize, const char* password, Vec<u8>& infoOut,
                                   Vec<u8>& pkgOut) {
    u8 salt[16];
    u8 verifier[16];
    if (!RandomBytes(salt, 16) || !RandomBytes(verifier, 16)) {
        return false;
    }
    Vec<u8> pwd;
    if (!PasswordUtf16(password, pwd)) {
        return false;
    }
    u8 key[16]{};
    if (!DeriveStandardKey(salt, 16, pwd.LendData(), pwd.size(), 16, key)) {
        return false;
    }

    u8 encVerifier[16];
    memcpy(encVerifier, verifier, 16);
    if (!AesCrypt(true, false, key, 16, nullptr, encVerifier, 16)) {
        return false;
    }
    BCRYPT_ALG_HANDLE alg = nullptr;
    ULONG shaLen = 0;
    u8 digest[32]{};
    bool hashOk =
        HashInit(&alg, BCRYPT_SHA1_ALGORITHM, &shaLen) && HashOnce(alg, shaLen, verifier, 16, nullptr, 0, digest);
    if (alg) {
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    if (!hashOk || !AesCrypt(true, false, key, 16, nullptr, digest, 32)) {
        SecureZeroMemory(key, sizeof(key));
        return false;
    }

    const WCHAR* csp = L"Microsoft Enhanced RSA and AES Cryptographic Provider";
    size_t cspBytes = (wcslen(csp) + 1) * sizeof(WCHAR);
    u32 headerSize = (u32)(32 + cspBytes);
    infoOut.Reset();
    u8 ver[12]{};
    WriteU16(ver, 4);
    WriteU16(ver + 2, 2);
    WriteU32(ver + 4, 0x24);
    WriteU32(ver + 8, headerSize);
    if (!infoOut.Append(ver, 12)) {
        return false;
    }
    u8 hdr[32]{};
    WriteU32(hdr, 0x24);
    WriteU32(hdr + 8, 0x660E);
    WriteU32(hdr + 12, 0x8004);
    WriteU32(hdr + 16, 128);
    WriteU32(hdr + 20, 0x18);
    if (!infoOut.Append(hdr, 32) || !infoOut.Append((const u8*)csp, cspBytes)) {
        return false;
    }
    u8 saltSize[4];
    WriteU32(saltSize, 16);
    u8 hashSize[4];
    WriteU32(hashSize, 20);
    if (!infoOut.Append(saltSize, 4) || !infoOut.Append(salt, 16) || !infoOut.Append(encVerifier, 16) ||
        !infoOut.Append(hashSize, 4) || !infoOut.Append(digest, 32)) {
        SecureZeroMemory(key, sizeof(key));
        return false;
    }

    size_t cipherLen = (plainSize + 15) & ~(size_t)15;
    u8* cipher = (u8*)malloc(cipherLen);
    if (!cipher) {
        SecureZeroMemory(key, sizeof(key));
        return false;
    }
    memset(cipher, 0, cipherLen);
    memcpy(cipher, plain, plainSize);
    bool encOk = AesCrypt(true, false, key, 16, nullptr, cipher, (ULONG)cipherLen);
    SecureZeroMemory(key, sizeof(key));
    if (!encOk) {
        free(cipher);
        return false;
    }
    pkgOut.Reset();
    u8 sizeBuf[8];
    WriteU64(sizeBuf, plainSize);
    bool ok = pkgOut.Append(sizeBuf, 8) && pkgOut.Append(cipher, cipherLen);
    free(cipher);
    SecureZeroMemory(verifier, sizeof(verifier));
    return ok;
}

static bool HmacSha512(const u8* key, size_t keyLen, const u8* data, size_t dataLen, u8* out) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA512_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) < 0) {
        return false;
    }
    bool ok = BCryptCreateHash(alg, &hash, nullptr, 0, (PUCHAR)key, (ULONG)keyLen, 0) >= 0 &&
              BCryptHashData(hash, (PUCHAR)data, (ULONG)dataLen, 0) >= 0 && BCryptFinishHash(hash, out, 64, 0) >= 0;
    if (hash) {
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

static bool EncryptAgilePackage(const u8* plain, size_t plainSize, const char* password, Vec<u8>& infoOut,
                                Vec<u8>& pkgOut) {
    u8 dataSalt[16];
    u8 keySalt[16];
    u8 verifier[16];
    u8 packageKey[32];
    u8 hmacKey[16];
    if (!RandomBytes(dataSalt, 16) || !RandomBytes(keySalt, 16) || !RandomBytes(verifier, 16) ||
        !RandomBytes(packageKey, 32) || !RandomBytes(hmacKey, 16)) {
        return false;
    }
    Vec<u8> pwd;
    if (!PasswordUtf16(password, pwd)) {
        return false;
    }

    BCRYPT_ALG_HANDLE alg = nullptr;
    ULONG hashLen = 0;
    if (!HashInit(&alg, BCRYPT_SHA512_ALGORITHM, &hashLen)) {
        return false;
    }
    static const u8 kVerifierInput[8] = {0xfe, 0xa7, 0xd2, 0x76, 0x3b, 0x4b, 0x9e, 0x79};
    static const u8 kVerifierValue[8] = {0xd7, 0xaa, 0x0f, 0x6d, 0x30, 0x61, 0x34, 0x4e};
    static const u8 kKeyValue[8] = {0x14, 0x6e, 0x0b, 0xe7, 0xab, 0xac, 0xd0, 0xd6};
    static const u8 kHmacKeyBlock[8] = {0x5f, 0xb2, 0xad, 0x01, 0x0c, 0xb9, 0xe1, 0xf6};
    static const u8 kHmacValueBlock[8] = {0xa0, 0x67, 0x7f, 0x02, 0xb2, 0x2c, 0x84, 0x33};
    const u32 spinCount = 100000;
    u8 verifierKey[32]{};
    u8 hashKey[32]{};
    u8 wrapKey[32]{};
    bool derived =
        AgileDeriveKey(alg, hashLen, keySalt, 16, pwd.LendData(), pwd.size(), spinCount, kVerifierInput, 32,
                       verifierKey) &&
        AgileDeriveKey(alg, hashLen, keySalt, 16, pwd.LendData(), pwd.size(), spinCount, kVerifierValue, 32, hashKey) &&
        AgileDeriveKey(alg, hashLen, keySalt, 16, pwd.LendData(), pwd.size(), spinCount, kKeyValue, 32, wrapKey);
    u8 saltHash[64];
    u8 iv[16];
    bool ivOk = derived && HashOnce(alg, hashLen, keySalt, 16, nullptr, 0, saltHash);
    if (!ivOk) {
        BCryptCloseAlgorithmProvider(alg, 0);
        return false;
    }
    MakeIv(saltHash, hashLen, 16, iv);

    u8 encVerifier[16];
    memcpy(encVerifier, verifier, 16);
    u8 verifierDigest[64];
    u8 encHash[64];
    u8 encPackageKey[32];
    memcpy(encPackageKey, packageKey, 32);
    bool cryptOk = HashOnce(alg, hashLen, verifier, 16, nullptr, 0, verifierDigest);
    memcpy(encHash, verifierDigest, 64);
    cryptOk = cryptOk && AesCrypt(true, true, verifierKey, 32, iv, encVerifier, 16) &&
              AesCrypt(true, true, hashKey, 32, iv, encHash, 64) &&
              AesCrypt(true, true, wrapKey, 32, iv, encPackageKey, 32);
    BCryptCloseAlgorithmProvider(alg, 0);
    if (!cryptOk) {
        return false;
    }

    size_t cipherLen = 0;
    size_t offset = 0;
    while (offset < plainSize) {
        size_t seg = plainSize - offset;
        if (seg > 4096) {
            seg = 4096;
        }
        cipherLen += (seg + 15) & ~(size_t)15;
        offset += seg;
    }
    if (plainSize == 0) {
        return false;
    }
    u8* cipher = (u8*)malloc(8 + cipherLen);
    if (!cipher) {
        return false;
    }
    WriteU64(cipher, plainSize);
    BCRYPT_ALG_HANDLE dataAlg = nullptr;
    ULONG dataHashLen = 0;
    if (!HashInit(&dataAlg, BCRYPT_SHA512_ALGORITHM, &dataHashLen)) {
        free(cipher);
        return false;
    }
    offset = 0;
    size_t written = 8;
    u32 segment = 0;
    bool ok = true;
    while (offset < plainSize) {
        size_t seg = plainSize - offset;
        if (seg > 4096) {
            seg = 4096;
        }
        size_t padded = (seg + 15) & ~(size_t)15;
        memset(cipher + written, 0, padded);
        memcpy(cipher + written, plain + offset, seg);
        u8 block[4];
        PutU32LE(block, segment);
        u8 segHash[64];
        u8 segIv[16];
        if (!HashOnce(dataAlg, dataHashLen, dataSalt, 16, block, 4, segHash)) {
            ok = false;
            break;
        }
        MakeIv(segHash, dataHashLen, 16, segIv);
        if (!AesCrypt(true, true, packageKey, 32, segIv, cipher + written, (ULONG)padded)) {
            ok = false;
            break;
        }
        written += padded;
        offset += seg;
        segment++;
    }
    if (!ok) {
        BCryptCloseAlgorithmProvider(dataAlg, 0);
        free(cipher);
        return false;
    }

    u8 hmac[64];
    ok = HmacSha512(hmacKey, 16, cipher, 8 + cipherLen, hmac);
    u8 encHmacKey[16];
    u8 encHmacVal[64];
    memcpy(encHmacKey, hmacKey, 16);
    memcpy(encHmacVal, hmac, 64);
    u8 hmacIv[16];
    u8 hmacHash[64];
    ok = ok && HashOnce(dataAlg, dataHashLen, dataSalt, 16, kHmacKeyBlock, 8, hmacHash);
    MakeIv(hmacHash, dataHashLen, 16, hmacIv);
    ok = ok && AesCrypt(true, true, packageKey, 32, hmacIv, encHmacKey, 16);
    ok = ok && HashOnce(dataAlg, dataHashLen, dataSalt, 16, kHmacValueBlock, 8, hmacHash);
    MakeIv(hmacHash, dataHashLen, 16, hmacIv);
    ok = ok && AesCrypt(true, true, packageKey, 32, hmacIv, encHmacVal, 64);
    BCryptCloseAlgorithmProvider(dataAlg, 0);
    if (!ok) {
        free(cipher);
        return false;
    }

    char dataSaltB64[32];
    char keySaltB64[32];
    char encVerifierB64[32];
    char encHashB64[96];
    char encKeyB64[64];
    char encHmacKeyB64[32];
    char encHmacValB64[96];
    B64Encode(dataSalt, 16, dataSaltB64, sizeof(dataSaltB64));
    B64Encode(keySalt, 16, keySaltB64, sizeof(keySaltB64));
    B64Encode(encVerifier, 16, encVerifierB64, sizeof(encVerifierB64));
    B64Encode(encHash, 64, encHashB64, sizeof(encHashB64));
    B64Encode(encPackageKey, 32, encKeyB64, sizeof(encKeyB64));
    B64Encode(encHmacKey, 16, encHmacKeyB64, sizeof(encHmacKeyB64));
    B64Encode(encHmacVal, 64, encHmacValB64, sizeof(encHmacValB64));

    char xml[2048];
    int xmlLen =
        sprintf_s(xml,
                  "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\r\n"
                  "<encryption xmlns=\"http://schemas.microsoft.com/office/2006/encryption\" "
                  "xmlns:p=\"http://schemas.microsoft.com/office/2006/keyEncryptor/password\">"
                  "<keyData saltSize=\"16\" blockSize=\"16\" keyBits=\"256\" hashSize=\"64\" "
                  "cipherAlgorithm=\"AES\" cipherChaining=\"ChainingModeCBC\" hashAlgorithm=\"SHA512\" "
                  "saltValue=\"%s\"/>"
                  "<dataIntegrity encryptedHmacKey=\"%s\" encryptedHmacValue=\"%s\"/>"
                  "<keyEncryptors><keyEncryptor "
                  "uri=\"http://schemas.microsoft.com/office/2006/keyEncryptor/password\">"
                  "<p:encryptedKey spinCount=\"100000\" saltSize=\"16\" blockSize=\"16\" keyBits=\"256\" "
                  "hashSize=\"64\" cipherAlgorithm=\"AES\" cipherChaining=\"ChainingModeCBC\" "
                  "hashAlgorithm=\"SHA512\" saltValue=\"%s\" encryptedVerifierHashInput=\"%s\" "
                  "encryptedVerifierHashValue=\"%s\" encryptedKeyValue=\"%s\"/>"
                  "</keyEncryptor></keyEncryptors></encryption>",
                  dataSaltB64, encHmacKeyB64, encHmacValB64, keySaltB64, encVerifierB64, encHashB64, encKeyB64);
    if (xmlLen <= 0) {
        free(cipher);
        return false;
    }
    infoOut.Reset();
    u8 head[8]{};
    WriteU16(head, 4);
    WriteU16(head + 2, 4);
    WriteU32(head + 4, 0x40);
    ok = infoOut.Append(head, 8) && infoOut.Append((const u8*)xml, (size_t)xmlLen);
    pkgOut.Reset();
    ok = ok && pkgOut.Append(cipher, 8 + cipherLen);
    free(cipher);
    SecureZeroMemory(packageKey, sizeof(packageKey));
    return ok;
}

bool OfficeCryptoEncrypt(const u8* plain, size_t plainSize, const char* passwordUtf8, int kind,
                         ByteSlice& encryptedOut) {
    encryptedOut = {};
    if (!plain || plainSize < 4 || plain[0] != 'P' || plain[1] != 'K' || str::IsEmpty(passwordUtf8)) {
        return false;
    }
    Vec<u8> info;
    Vec<u8> package;
    bool ok = false;
    if (kind == 1) {
        ok = EncryptStandardPackage(plain, plainSize, passwordUtf8, info, package);
    } else {
        ok = EncryptAgilePackage(plain, plainSize, passwordUtf8, info, package);
    }
    if (!ok) {
        return false;
    }
    return BuildOlePackage(info.LendData(), info.size(), package.LendData(), package.size(), encryptedOut);
}

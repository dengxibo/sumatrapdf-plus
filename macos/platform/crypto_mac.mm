#include "utils/BaseUtil.h"
#include "utils/CryptoUtil.h"
#include "coretext_shim.h"

void CalcMD5Digest(const void* data, int dataSize, u8 digest[16]) {
    MacShimMD5((const uint8_t*)data, (size_t)dataSize, digest);
}

void CalcSHA1Digest(const void* data, int dataSize, u8 digest[20]) {
    MacShimSHA1((const uint8_t*)data, (size_t)dataSize, digest);
}

void CalcSHA2Digest(const void* data, int dataSize, u8 digest[32]) {
    MacShimSHA256((const uint8_t*)data, (size_t)dataSize, digest);
}

bool VerifySHA1Signature(const void*, size_t, const char*, const void*, size_t) {
    return false;
}

ByteSlice ExtractP7m(ByteSlice d) {
    if (d.empty()) {
        return {};
    }
    uint8_t* out = nullptr;
    size_t outLen = 0;
    if (!MacShimExtractP7m(d.data(), d.size(), &out, &outLen)) {
        return {};
    }
    return ByteSlice(out, outLen);
}

static constexpr const char* kDpapiPrefix = "dpapi:";

bool IsDpapiProtectedString(const char* s) {
    return s && str::StartsWith(s, kDpapiPrefix) && s[str::Len(kDpapiPrefix)] != 0;
}

char* ProtectStringDpapi(const char* plain) {
    if (!plain || !plain[0]) {
        return str::Dup("");
    }
    if (IsDpapiProtectedString(plain)) {
        return str::Dup(plain);
    }
    return str::Dup(plain);
}

char* UnprotectStringDpapi(const char* stored) {
    if (!stored) {
        return str::Dup("");
    }
    if (!IsDpapiProtectedString(stored)) {
        return str::Dup(stored);
    }
    return nullptr;
}

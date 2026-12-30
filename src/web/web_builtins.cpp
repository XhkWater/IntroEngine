// Minimal 128-bit integer builtins needed by libc++/wasi-libc. clang's wasm
// backend lowers i128 multiply/divide to these calls; the compact WASI sysroot
// we use does not ship compiler-rt's builtins archive.

using u128 = unsigned __int128;
using u64 = unsigned long long;

static u128 Make128(u64 high, u64 low) {
    return ((u128)high << 64) | (u128)low;
}

extern "C" u128 __ashlti3(u128 value, int shift) {
    if (shift <= 0) return value;
    const u64 lo = (u64)value;
    const u64 hi = (u64)(value >> 64);
    if (shift < 64) {
        return Make128((hi << shift) | (lo >> (64 - shift)), lo << shift);
    }
    if (shift < 128) return Make128(hi << (shift - 64), 0);
    return 0;
}

extern "C" u128 __lshrti3(u128 value, int shift) {
    if (shift <= 0) return value;
    const u64 lo = (u64)value;
    const u64 hi = (u64)(value >> 64);
    if (shift < 64) {
        return Make128(hi >> shift, (lo >> shift) | (hi << (64 - shift)));
    }
    if (shift < 128) return Make128(0, hi >> (shift - 64));
    return 0;
}

extern "C" __int128 __ashrti3(__int128 value, int shift) {
    if (shift <= 0) return value;
    if (shift >= 128) return value < 0 ? -1 : 0;
    const bool negative = value < 0;
    u128 magnitude = negative ? (u128)(-value) : (u128)value;
    magnitude = __lshrti3(magnitude, shift);
    if (!negative) return (__int128)magnitude;
    return -(__int128)magnitude;
}

extern "C" u128 __multi3(u128 a, u128 b) {
    u128 result = 0;
    for (int i = 0; i < 128; ++i) {
        if ((b & 1) != 0) result += a;
        b >>= 1;
        a <<= 1;
    }
    return result;
}

static u128 Divide128(u128 a, u128 b) {
    if (b == 0) return 0;
    u128 quotient = 0;
    u128 remainder = 0;
    for (int i = 127; i >= 0; --i) {
        remainder = (remainder << 1) | ((a >> i) & 1);
        if (remainder >= b) {
            remainder -= b;
            quotient |= (u128)1 << i;
        }
    }
    return quotient;
}

extern "C" u128 __udivti3(u128 a, u128 b) { return Divide128(a, b); }

extern "C" u128 __umodti3(u128 a, u128 b) {
    if (b == 0) return 0;
    u128 remainder = 0;
    for (int i = 127; i >= 0; --i) {
        remainder = (remainder << 1) | ((a >> i) & 1);
        if (remainder >= b) remainder -= b;
    }
    return remainder;
}

extern "C" __int128 __divti3(__int128 a, __int128 b) {
    return (__int128)Divide128((u128)a, (u128)b);
}

extern "C" __int128 __modti3(__int128 a, __int128 b) {
    if (b == 0) return 0;
    u128 remainder = 0;
    const u128 ua = (u128)a;
    const u128 ub = (u128)b;
    for (int i = 127; i >= 0; --i) {
        remainder = (remainder << 1) | ((ua >> i) & 1);
        if (remainder >= ub) remainder -= ub;
    }
    return (__int128)remainder;
}

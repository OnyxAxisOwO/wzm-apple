#pragma once
// Only return known numeric loading errors, never arbitrary log text.
#include <ctype.h>
#include <stddef.h>
#include <string.h>

static inline int mapFailureCode(const char *s, size_t n) {
    if (!s || n == 0) return 0;
    const char *nul = memchr(s, '\0', n);
    size_t len = nul ? (size_t)(nul - s) : n;
    if (len < 14) return 0;
    for (size_t i = 0; i <= len - 14; i++) {
        if (i > 0) {
            unsigned char p = (unsigned char)s[i - 1];
            if (isalnum(p) || p == '_') continue;
        }
        if (tolower((unsigned char)s[i]) != 'd' ||
            tolower((unsigned char)s[i + 1]) != 'e' ||
            tolower((unsigned char)s[i + 2]) != 'v') continue;
        size_t k = i + 3, sep = k;
        while (k < len && (isspace((unsigned char)s[k]) || s[k] == ':')) k++;
        if (k == sep || len - k < 10) continue;
        const char *err = "error";
        size_t j = 0;
        while (j < 5 && tolower((unsigned char)s[k + j]) == err[j]) j++;
        if (j < 5) continue;
        k += 5;
        sep = k;
        while (k < len && (isspace((unsigned char)s[k]) || s[k] == ':')) k++;
        if (k == sep || len - k < 4) continue;
        int code = 0;
        size_t digits = k;
        while (k<len && k-digits<5 && s[k]>='0' && s[k]<='9') {
            code = code * 10 + (s[k++] - '0');
        }
        if (k<len && (isalnum((unsigned char)s[k]) || s[k]=='_')) continue;
        if (k-digits==5 && code==11358) return code;
        if (k-digits==4 && (code == 7216 || code == 1244 || code == 7222 || code == 7217 || code == 7235)) {
            return code;
        }
    }
    return 0;
}


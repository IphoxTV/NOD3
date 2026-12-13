/* Same shape as the others: build the repeated pattern, uppercase
   in place (C strings are mutable; declared), print len/head/tail. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char** argv) {
    long n = argc > 1 ? atol(argv[1]) : 20000;
    const char* pat = "the quick brown fox jumps over the lazy dog 0123456789 ";
    size_t plen = strlen(pat), len = plen * (size_t)n;
    char* s = malloc(len + 1);
    for (long i = 0; i < n; i++) memcpy(s + i * plen, pat, plen);
    s[len] = 0;
    for (size_t i = 0; i < len; i++) s[i] = toupper((unsigned char)s[i]);
    printf("%zu %.26s %.26s\n", len, s, s + len - 26);
    free(s);
    return 0;
}

// Contract tests for the exact upstream nvn_hmap.h API.
// Build in an nxnative checkout with dm/gfx/nvn on the include path:
//   clang -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined \\
//     -Idm/gfx/nvn engine-patches-next/tests/nvn-hmap-contract.c -o /tmp/t_nvn_hmap
//   /tmp/t_nvn_hmap
#include "nvn_hmap.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>

static unsigned checks;
#define CK(x) do { checks++; if (!(x)) { fprintf(stderr, "FAIL line %d: %s\\n", __LINE__, #x); return 1; } } while (0)

static void *token(uintptr_t n) { return (void *)n; }
static unsigned released;
static void release_token(void *p) { if (p) released++; }

int main(void) {
    nvn_hmap m;
    nvn_hm_init(&m, sizeof(uint64_t));
    CK(m.n == 0 && m.cap == 0);

    // Force a long linear-probe cluster in the initial 64-slot table.
    uint64_t keys[48];
    uintptr_t values[48];
    uint32_t found = 0;
    for (uint64_t k = 1; found < 48; ++k) {
        if (((uint32_t)nvn_hm_hash(&k, 8) & 63u) == 7u) keys[found++] = k;
    }
    for (unsigned i = 0; i < 48; ++i) {
        values[i] = (uintptr_t)(i + 1);
        CK(nvn_hm_put(&m, &keys[i], token(values[i])) == NULL);
    }
    CK(m.n == 48 && m.cap == 64);
    for (unsigned i = 0; i < 48; ++i) CK(nvn_hm_get(&m, &keys[i]) == token(values[i]));

    // Delete from the head and middle of a collision cluster; backward-shift
    // deletion must preserve reachability of every remaining key.
    CK(nvn_hm_del(&m, &keys[0]) == token(values[0]));
    CK(nvn_hm_get(&m, &keys[0]) == NULL);
    for (unsigned i = 1; i < 48; ++i) CK(nvn_hm_get(&m, &keys[i]) == token(values[i]));
    CK(nvn_hm_del(&m, &keys[23]) == token(values[23]));
    for (unsigned i = 1; i < 48; ++i) {
        if (i == 23) CK(nvn_hm_get(&m, &keys[i]) == NULL);
        else CK(nvn_hm_get(&m, &keys[i]) == token(values[i]));
    }
    CK(nvn_hm_del(&m, &keys[0]) == NULL);

    // Replace an existing identity: put returns old value and does not grow n.
    CK(nvn_hm_put(&m, &keys[24], token(9001)) == token(values[24]));
    CK(m.n == 46 && nvn_hm_get(&m, &keys[24]) == token(9001));

    // Insert enough distinct keys to force growth and verify all values survive.
    uint64_t extra[100];
    unsigned extra_n = 0;
    for (uint64_t k = 100000; extra_n < 100; ++k) {
        if (nvn_hm_get(&m, &k) == NULL) {
            extra[extra_n] = k;
            CK(nvn_hm_put(&m, &extra[extra_n], token(10000 + extra_n)) == NULL);
            extra_n++;
        }
    }
    CK(m.cap >= 256 && m.n == 146);
    for (unsigned i = 1; i < 48; ++i) {
        if (i == 23) CK(nvn_hm_get(&m, &keys[i]) == NULL);
        else if (i == 24) CK(nvn_hm_get(&m, &keys[i]) == token(9001));
        else CK(nvn_hm_get(&m, &keys[i]) == token(values[i]));
    }
    for (unsigned i = 0; i < 100; ++i) CK(nvn_hm_get(&m, &extra[i]) == token(10000 + i));

    // Clear calls the release callback exactly once for each live value.
    released = 0;
    nvn_hm_clear(&m, release_token);
    CK(m.n == 0 && released == 146);
    for (unsigned i = 0; i < 48; ++i) CK(nvn_hm_get(&m, &keys[i]) == NULL);
    nvn_hm_clear(&m, release_token);
    CK(released == 146);
    free(m.keys);
    free(m.vals);

    printf("PASS nvn_hmap exact-header contract: %u checks\\n", checks);
    return 0;
}

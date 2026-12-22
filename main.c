#define _POSIX_C_SOURCE 200809L

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "hashmap.h"

#define KEY_STRIDE 64

static double elapsed_sec(struct timespec start, struct timespec end) {
    int64_t ns = (int64_t)(end.tv_sec - start.tv_sec) * 1000000000LL +
                 (int64_t)(end.tv_nsec - start.tv_nsec);
    return (double)ns / 1e9;
}

static uint64_t xorshift64(uint64_t *rng) {
    uint64_t x = *rng;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    *rng = x;
    return x;
}

static void shuffle_indices(size_t *arr, size_t n, uint64_t *rng) {
    if (n < 2) return;
    for (size_t i = n - 1; i > 0; i--) {
        size_t j = (size_t)(xorshift64(rng) % (uint64_t)(i + 1));
        size_t tmp = arr[i];
        arr[i] = arr[j];
        arr[j] = tmp;
    }
}

static data *alloc_payloads(size_t n, uint64_t tag) {
    data *arr = malloc(n * sizeof(data));
    if (!arr) abort();
    for (size_t i = 0; i < n; i++) {
        uint8_t *buf = malloc(8);
        if (!buf) abort();
        uint64_t v = tag ^ (uint64_t)i;
        memcpy(buf, &v, sizeof(v));
        arr[i] = (data){ .data = buf, .size = sizeof(v) };
    }
    return arr;
}

static void print_stat(const char *label, size_t ops, double secs) {
    double mops = ((double)ops / secs) / 1e6;
    double ns_op = (secs * 1e9) / (double)ops;
    printf("  %-26s %7.2f ms | %6.2f Mops/s | %6.1f ns/op\n",
           label, secs * 1000.0, mops, ns_op);
}

static uint64_t run_suite(const char *title, size_t n, size_t lookup_ops,
                          bool long_keys) {
    printf("\n=== %s (N = %zu, Lookups = %zu) ===\n", title, n, lookup_ops);

    // 1. Pre-generate all keys, miss keys, churn keys, and payloads OFF the clock
    char (*keys)[KEY_STRIDE] = malloc(n * sizeof(*keys));
    char (*miss_keys)[KEY_STRIDE] = malloc(n * sizeof(*miss_keys));
    char (*churn_keys)[KEY_STRIDE] = malloc(n * sizeof(*churn_keys));
    size_t *order = malloc(n * sizeof(size_t));
    if (!keys || !miss_keys || !churn_keys || !order) abort();

    for (size_t i = 0; i < n; i++) {
        order[i] = i;
        if (long_keys) {
            // 31+ chars: forces heap allocation in SSO
            snprintf(keys[i], KEY_STRIDE, "long_prefix_key_%015zu", i);
            snprintf(miss_keys[i], KEY_STRIDE, "long_prefix_mis_%015zu", i);
            snprintf(churn_keys[i], KEY_STRIDE, "long_prefix_chn_%015zu", i);
        } else {
            // 9 chars: stays inline in SSO
            snprintf(keys[i], KEY_STRIDE, "k_%07zu", i);
            snprintf(miss_keys[i], KEY_STRIDE, "m_%07zu", i);
            snprintf(churn_keys[i], KEY_STRIDE, "c_%07zu", i);
        }
    }

    uint64_t rng = 0x123456789ABCDEF0ULL;
    shuffle_indices(order, n, &rng);

    data *vals = alloc_payloads(n, 0xAAAA0000ULL);
    data *churn_vals = alloc_payloads(n, 0xBBBB0000ULL);

    hashmap map = new_hashmap(16);
    struct timespec t0, t1;
    uint64_t checksum = 0;

    // 2. Insert benchmark (note: payloads are pre-allocated; measures map insert + key copy + resize)
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (size_t i = 0; i < n; i++) {
        insert_element(&map, keys[i], vals[i]);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    print_stat("Insert (unique)", n, elapsed_sec(t0, t1));

    // 3. Random Lookup - 100% Hits (purest cross-library comparison)
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (size_t i = 0; i < lookup_ops; i++) {
        size_t idx = order[i % n];
        data_view v = get_element(&map, keys[idx]);
        checksum += v.size;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    print_stat("Random Lookup (100% Hit)", lookup_ops, elapsed_sec(t0, t1));

    // 4. Random Lookup - 100% Misses
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (size_t i = 0; i < lookup_ops; i++) {
        size_t idx = order[i % n];
        data_view v = get_element(&map, miss_keys[idx]);
        checksum += (uint64_t)(v.data != NULL);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    print_stat("Random Lookup (100% Miss)", lookup_ops, elapsed_sec(t0, t1));

    // 5. Steady-state Churn (remove + insert pairs; tests tombstones + free/alloc)
    clock_gettime(CLOCK_MONOTONIC, &t0);
    for (size_t i = 0; i < n; i++) {
        remove_element(&map, keys[order[i]]);
        insert_element(&map, churn_keys[i], churn_vals[i]);
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    print_stat("Churn (Remove+Insert)", n, elapsed_sec(t0, t1));

    // 6. Teardown
    clock_gettime(CLOCK_MONOTONIC, &t0);
    free_map(&map);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    print_stat("Free Map", n, elapsed_sec(t0, t1));

    free(keys);
    free(miss_keys);
    free(churn_keys);
    free(order);
    free(vals);
    free(churn_vals);

    return checksum;
}

int main(void) {
    const size_t N = 500000;
    const size_t LOOKUPS = 2000000;

    uint64_t sink = 0;
    sink += run_suite("Short Keys (SSO)", N, LOOKUPS, false);
    sink += run_suite("Long Keys (Heap)", N, LOOKUPS, true);

    printf("\nChecksum: %llu\n", (unsigned long long)sink);
    return 0;
}

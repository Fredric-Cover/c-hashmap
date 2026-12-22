#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <inttypes.h>

uint64_t hash_fnv1a(const char* key, size_t len) {
    uint64_t hash = 14695981039346656037ULL; // FNV offset basis
    for (size_t i = 0; i < len; i++) {
        hash ^= (unsigned char)key[i];
        hash *= 1099511628211ULL;           // FNV prime
    }

    // Avalanche finalizer: mixes high bits down into low bits for bitmasking
    hash ^= hash >> 30;
    hash *= 0xbf58476d1ce4e5b9ULL;
    hash ^= hash >> 27;
    hash *= 0x94d049bb133111ebULL;
    hash ^= hash >> 31;

    return hash;
}

int main() {
    const char *test_str = "Dog";
    uint64_t hash = hash_fnv1a(test_str, strlen(test_str));
    printf("%s as hash: %" PRIu64 "\n", test_str, hash);
}

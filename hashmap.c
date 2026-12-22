#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "hashmap.h"

void resize_map(hashmap *);

// FNV-1a: hash function for binary and text data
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

static inline const char *key_cstr(const key_str *k) {
    return (k->len <= SSO_MAX) ? k->inline_buf : k->heap_ptr;
}

static inline key_str key_strdup(const char *s_k) {
    key_str res = {};
    size_t key_len = strlen(s_k);
    if (key_len <= SSO_MAX) {
        memcpy(res.inline_buf, s_k, key_len + 1);
    } else {
        res.heap_ptr = malloc(key_len + 1);
        if (!res.heap_ptr) {
            fprintf(stderr, "Error allocating key (%zu bytes)\n", key_len + 1);
            abort();
        }
        memcpy(res.heap_ptr, s_k, key_len + 1);
    }
    res.len = key_len;
    return res;
}

static inline bool key_strcmp(key_str key, const char *s_key, size_t s_len) {
    if (key.len == s_len) {
        if (key.len <= SSO_MAX) {
            if (s_len >= 8) {
                return memcmp(key.inline_buf, s_key, 8) == 0 &&
                       memcmp(key.inline_buf + s_len - 8, s_key + s_len - 8, 8) == 0;
            }
            if (s_len >= 4) {
                return memcmp(key.inline_buf, s_key, 4) == 0 &&
                       memcmp(key.inline_buf + s_len - 4, s_key + s_len - 4, 4) == 0;
            }
            if (s_len >= 2) {
                return memcmp(key.inline_buf, s_key, 2) == 0 &&
                       memcmp(key.inline_buf + s_len - 2, s_key + s_len - 2, 2) == 0;
            }
            return s_len == 0 || key.inline_buf[0] == s_key[0];
        } else {
            return strcmp(key.heap_ptr, s_key) == 0;
        }
    }
    return false;
}

static void free_key(key_str key) {
    if (key.len > SSO_MAX) free(key.heap_ptr);
}

// find_index_by_key(): find an element based on s_key and key;
// return the index
size_t find_index_by_key(const hashmap *map, const char *s_key, size_t s_key_size, uint64_t key) {
    if (map->capacity == 0) return NOT_FOUND;

    size_t start = key & (map->capacity - 1);
    size_t pos = start;

    do {
        state st = map->elements[pos].state;

        if (st == Empty) {
            return NOT_FOUND; // Key cannot exist past an Empty slot
        }
        if (st == Active && map->elements[pos].hash == key) {
            if (key_strcmp(map->elements[pos].s_key, s_key, s_key_size))
                return pos;
        }

        pos = (pos + 1) & (map->capacity - 1);
    } while (pos != start);

    return NOT_FOUND; // Scanned the entire table and found nothing
}

static size_t next_pow2(size_t n) {
    if (n == 0) return 64;
    if (n == 1) return 1;
    n--;
    n |= n >> 1;
    n |= n >> 2;
    n |= n >> 4;
    n |= n >> 8;
    n |= n >> 16;
#if SIZE_MAX > 0xFFFFFFFFu
    n |= n >> 32;
#endif
    return n + 1;
}

// new_hashmap: return hasmap with len size;
// if len is 0, create default size
hashmap new_hashmap(size_t len) {
    element *elements;
    size_t num_elements = len ? next_pow2(len) : 64;

    elements = calloc(num_elements, sizeof(element));
    if (!elements) {
        fprintf(stderr, "Error allocating %zu bytes.\n", num_elements * sizeof(element));
        exit(1);
    }

    hashmap map;
    map.elements = elements;
    map.capacity = num_elements;
    map.count = 0;
    return map;
}

// Implementation detail so we can resuse this for resizing
void _insert_element(hashmap *map, element elem) {
    size_t pos = elem.hash & (map->capacity - 1);
    while (map->elements[pos].state == Active) // find the next unoccupied (Tombstone/Empty) element
        pos = (pos + 1) & (map->capacity - 1);

    map->elements[pos].state = Active;
    map->count++;
    map->elements[pos].hash = elem.hash;
    map->elements[pos].s_key = elem.s_key;
    map->elements[pos].value = elem.value;
}

// insert_element(): insert an element into the hashmap.
// IMPORTANT: insert_element takes ownership of the data
// argument's data element. Do not use it after passing it.
void insert_element(hashmap *map, const char *s_key, data value) {
    if (map->count >= map->capacity - (map->capacity / 4))
        resize_map(map);

    size_t key_size = strlen(s_key);
    uint64_t hash = hash_fnv1a(s_key, key_size);
    size_t pos = find_index_by_key(map, s_key, key_size, hash);
    if (pos != NOT_FOUND) { // element already exists
        free(map->elements[pos].value.data); // free old data
        map->elements[pos].value = value;
        return;
    }

    element elem = {
        .s_key = key_strdup(s_key),
        .hash = hash,
        .value = value,
        .state = Active
    };

    _insert_element(map, elem);
}

// remove_element(): remove an element from the hashmap.
void remove_element(hashmap *map, const char *s_key) {
    size_t s_key_size = strlen(s_key);
    uint64_t key = hash_fnv1a(s_key, s_key_size);

    uint64_t pos = find_index_by_key(map, s_key, s_key_size, key);
    if (pos == NOT_FOUND) return;

    map->elements[pos].state = Tombstone;
    map->count--;
    free_key(map->elements[pos].s_key);
    free(map->elements[pos].value.data);

    // don't need to do anything else; the insertation function will simply overwrite what was there
}

data_view get_element(hashmap *map, const char *s_key) {
    size_t s_key_size = strlen(s_key);
    uint64_t key = hash_fnv1a(s_key, s_key_size);

    size_t index = find_index_by_key(map, s_key, s_key_size, key);

    if (index == NOT_FOUND)
        return (data_view){};

    data_view value = {
        .data = map->elements[index].value.data,
        .size = map->elements[index].value.size,
    };
    return value;
}

// As with insert_element(), we take ownership of the data
// argument. Do not touch the data element after this function call.
void set_element(hashmap *map, const char *s_key, data value) {
    size_t s_key_size = strlen(s_key);
    uint64_t key = hash_fnv1a(s_key, s_key_size);

    size_t index = find_index_by_key(map, s_key, s_key_size, key);

    if (index == NOT_FOUND) return; // TODO: insert element if not found?

    free(map->elements[index].value.data); // free old data
    map->elements[index].value = value;

    return;
}

void resize_map(hashmap *map) {
    hashmap new_map = new_hashmap(map->capacity * 2);

    for (size_t i = 0; i < map->capacity; i++) {
        if (map->elements[i].state == Active) {
            // move element from old hashmap to new
            _insert_element(&new_map, map->elements[i]);
        }
    }

    free(map->elements);
    *map = new_map;
}

void free_map(hashmap *map) {
    for (size_t i = 0; i < map->capacity; i++) {
        if (map->elements[i].state == Active) {
            // delete data
            free(map->elements[i].value.data);
            free_key(map->elements[i].s_key);
        }
    }

    free(map->elements);
}

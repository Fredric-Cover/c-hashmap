#ifndef HASHMAP_H
#define HASHMAP_H

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#define NOT_FOUND ((size_t)-1)
#define SSO_MAX 15

typedef enum {
    Empty = 0, // set to 0 so we get this with calloc()
    Tombstone,
    Active
} state;

typedef struct {
    union {
        char inline_buf[SSO_MAX + 1]; // Fits up to 15 chars + '\0' (16 bytes)
        char *heap_ptr;               // Used only if len > 15
    };
    size_t len;
} key_str;

typedef struct {
    uint8_t *data;
    size_t size;
} data;

// Non-owning version of data
typedef struct {
    const uint8_t *data;
    size_t size;
} data_view;

typedef struct {
    key_str s_key;
    uint64_t hash;
    data value;
    state state;
} element;

typedef struct {
    element *elements;
    size_t capacity;
    size_t count;
} hashmap;

hashmap new_hashmap(size_t);
void free_map(hashmap *);

void insert_element(hashmap *, const char *, data);
void remove_element(hashmap *, const char *);

data_view get_element(hashmap *, const char *);
void set_element(hashmap *, const char *, data);

#endif // HASHMAP_H

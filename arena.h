#ifndef ARENA_H
#define ARENA_H

#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

typedef uint64_t u64;
typedef int64_t i64;
typedef uint32_t u32;
typedef int32_t i32;
typedef uint8_t u8;

typedef i32 b32;
typedef u8 b8;

#define KiB(n) ((u64)(n) << 10)
#define MiB(n) ((u64)(n) << 20)
#define GiB(n) ((u64)(n) << 30)

#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#define ALIGN_UP_POW2(n, p) (((u64)(n) + ((u64)(p) - 1)) & (~((u64)(p) - 1)))
#define ARENA_BASE_POS (sizeof(mem_arena))
#define ARENA_ALIGN (sizeof(void *))

typedef struct mem_header mem_header;

struct mem_header {
  mem_header *next;
  u64 pos, size;
};

#define FREE_BIT ((u64)1)
#define SIZE_MASK (~FREE_BIT)

#define HDR_SIZE (sizeof(mem_header))
#define HDR_OF(ptr) (((mem_header *)(ptr)) - 1)

#define HDR_SIZE_OF(h) ((h)->size & SIZE_MASK)
#define HDR_IS_FREE(h) ((h)->size & FREE_BIT)
#define HDR_SET_FREE(h) ((h)->size |= FREE_BIT)
#define HDR_CLEAR_FREE(h) ((h)->size &= SIZE_MASK)

typedef struct {
  u64 size, pos;
  mem_header *head;
} mem_arena;

void *reserve_memory(u64 size);
b32 release_memory(void *ptr, u64 size);

mem_arena *arena_create(u64 size);
void arena_clear(mem_arena *arena);
void arena_destroy(mem_arena *arena);

void *arena_alloc(mem_arena *arena, u64 size);
void arena_dealloc(mem_arena *arena, void *ptr);
void *arena_realloc(mem_arena *arena, void *ptr, u64 new_size);

#define ARRAY_SIZE(ptr, T) (HDR_SIZE_OF(HDR_OF(ptr)) / sizeof(T))
#define ALLOC_STRUCT(arena, T) (T *)arena_alloc((arena), sizeof(T))
#define ALLOC_ARRAY(arena, T, n) (T *)arena_alloc((arena), (n) * sizeof(T))

i64 get_file_size(const char *file);

#ifdef ARENA_IMPLEMENTATION

i64 get_file_size(const char *file) {
  int fd = open(file, O_RDONLY);
  if (fd == -1) {
    fprintf(stderr, "Could not open %s: %s\n", file, strerror(errno));
    return -1;
  }

  struct stat stat_buf;
  if (fstat(fd, &stat_buf) == -1) {
    fprintf(stderr, "Could not get stats for %s: %s\n", file, strerror(errno));
    close(fd);
    return -1;
  }
  close(fd);

  if (!S_ISREG(stat_buf.st_mode)) {
    fprintf(stderr, "%s is not a regular file\n", file);
    return -1;
  }

  return (i64)stat_buf.st_size;
}

void *reserve_memory(u64 size) {
  void *out = mmap(NULL, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (out == MAP_FAILED) {
    fprintf(stderr, "Could not reserve memory\n");
    return NULL;
  }
  return out;
}

b32 release_memory(void *ptr, u64 size) {
  i32 ret = munmap(ptr, size);
  return ret == 0;
}

mem_arena *arena_create(u64 size) {
  // use platform-dependent long instead of custom typdef'd types
  long ps = sysconf(_SC_PAGESIZE);
  if (ps <= 0) {
    fprintf(stderr, "Negative pagesize\n");
    return NULL;
  }
  size = ALIGN_UP_POW2(size, (u64)ps);
  mem_arena *arena = (mem_arena *)reserve_memory(size);
  if (arena == NULL)
    return NULL;
  arena->size = size;
  arena->pos = ARENA_BASE_POS;
  arena->head = NULL;
  return arena;
}

void *arena_alloc(mem_arena *arena, u64 size) {
  if (arena == NULL)
    return malloc(size);
  if (size > UINT64_MAX - HDR_SIZE - 2 * ARENA_ALIGN) {
    fprintf(stderr, "Requested alloc size causes overflow\n");
    return NULL;
  }
  size = ALIGN_UP_POW2(size, ARENA_ALIGN);
  u64 total = size + HDR_SIZE;
  u64 start = ALIGN_UP_POW2(arena->pos, ARENA_ALIGN);
  if (start > arena->size || total > arena->size - start) {
    fprintf(stderr, "Requested alloc size exceeds arena capacity\n");
    return NULL;
  }
  mem_header *h = (mem_header *)((u8 *)arena + start);
  h->pos = start;
  h->size = size;
  h->next = arena->head;
  arena->head = h;
  arena->pos = start + total;
  return (h + 1);
}

void *arena_realloc(mem_arena *arena, void *ptr, u64 new_size) {
  if (arena == NULL)
    return realloc(ptr, new_size);
  if (ptr == NULL)
    return arena_alloc(arena, new_size);

  mem_header *h = HDR_OF(ptr);
  if (HDR_IS_FREE(h)) {
    fprintf(stderr, "Cannot realloc a freed block\n");
    return NULL;
  }

  if (new_size > UINT64_MAX - HDR_SIZE - 2 * ARENA_ALIGN) {
    fprintf(stderr, "Realloc size causes overflow\n");
    return NULL;
  }
  new_size = ALIGN_UP_POW2(new_size, ARENA_ALIGN);

  // Head region: resize in place.
  if (arena->head == h) {
    u64 total = HDR_SIZE + new_size;
    if (total > arena->size - h->pos) {
      fprintf(stderr, "Realloc size exceeds arena capacity\n");
      return NULL;
    }
    h->size = new_size;
    arena->pos = h->pos + total;
    return ptr;
  }

  // Not head: shrinking or same size needs no work.
  u64 old_size = HDR_SIZE_OF(h);
  if (new_size <= old_size)
    return ptr;

  // Not head: allocate new block and copy.
  void *new_ptr = arena_alloc(arena, new_size);
  if (new_ptr == NULL)
    return NULL;
  memcpy(new_ptr, ptr, old_size);
  HDR_SET_FREE(h);
  return new_ptr;
}

void arena_dealloc(mem_arena *arena, void *ptr) {
  if (arena == NULL) {
    free(ptr);
    return;
  }
  if (ptr == NULL)
    return;
  mem_header *h = HDR_OF(ptr);
  if (HDR_IS_FREE(h))
    return; // double free
  HDR_SET_FREE(h);
  // Here we know that h points to head
  while (arena->head && HDR_IS_FREE(arena->head)) {
    arena->pos = arena->head->pos;
    arena->head = arena->head->next;
  }
}

void arena_clear(mem_arena *arena) {
  arena->head = NULL;
  arena->pos = ALIGN_UP_POW2(sizeof(mem_arena), ARENA_ALIGN);
}

void arena_destroy(mem_arena *arena) { release_memory(arena, arena->size); }

#endif
#endif

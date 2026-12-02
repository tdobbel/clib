#ifndef ARENA_H
#define ARENA_H

#include <assert.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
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

#define HDR_SIZE (sizeof(mem_header))
#define HDR_OF(ptr) (((mem_header *)(ptr)) - 1)
#define BYTE_SIZE(ptr) (HDR_OF(ptr)->size)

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

#define ARRAY_SIZE(ptr, T) (BYTE_SIZE(ptr) / sizeof(T))
#define ALLOC_STRUCT(arena, T) (T *)arena_alloc((arena), sizeof(T))
#define ALLOC_ARRAY(arena, T, n) (T *)arena_alloc((arena), (n) * sizeof(T))

i64 get_file_size(char *file);

#ifdef ARENA_IMPLEMENTATION

i64 get_file_size(char *file) {
  int fd = open(file, O_RDONLY);
  if (fd == -1) {
    fprintf(stderr, "Could not read file\n");
    return -1;
  }
  struct stat stat_buf;
  if (fstat(fd, &stat_buf) == -1) {
    fprintf(stderr, "Could not get file stats\n");
    return -1;
  }
  close(fd);

  return stat_buf.st_size;
}

void *reserve_memory(u64 size) {
  void *out = mmap(NULL, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (out == MAP_FAILED) {
    return NULL;
  }
  return out;
}

b32 release_memory(void *ptr, u64 size) {
  i32 ret = munmap(ptr, size);
  return ret == 0;
}

mem_arena *arena_create(u64 size) {
  i32 ps = sysconf(_SC_PAGESIZE);
  if (ps <= 0)
    return NULL;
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
  if (size > UINT64_MAX - HDR_SIZE - ARENA_ALIGN)
    return NULL;
  u64 total = size + HDR_SIZE;
  u64 start = ALIGN_UP_POW2(arena->pos, ARENA_ALIGN);
  if (start > arena->size || total > arena->size - start)
    return NULL;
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
  // Head region: resize in place.
  if (arena->head == h) {
    if (new_size > UINT64_MAX - HDR_SIZE)
      return NULL;
    u64 total = HDR_SIZE + new_size;
    if (total > arena->size - h->pos)
      return NULL;
    h->size = new_size;
    arena->pos = h->pos + total;
    return ptr;
  }

  // Not head: shrinking or same size needs no work.
  if (new_size <= h->size)
    return ptr;

  // Not head: allocate new block and copy.
  void *new_ptr = arena_alloc(arena, new_size);
  if (new_ptr == NULL)
    return NULL;
  memcpy(new_ptr, ptr, h->size);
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
  if (h != arena->head)
    return;
  arena->pos = h->pos;
  arena->head = h->next;
}

void arena_clear(mem_arena *arena) {
  arena->head = NULL;
  arena->pos = ALIGN_UP_POW2(sizeof(mem_arena), ARENA_ALIGN);
}

void arena_destroy(mem_arena *arena) { release_memory(arena, arena->size); }

#endif
#endif

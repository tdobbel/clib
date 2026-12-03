#include <stdio.h>
#define ARENA_IMPLEMENTATION
#include "arena.h"

#define BASE_VEC_CAPACITY 8
#define VECTOR_IMPLEMENTATION
#include "vector.h"

static int tests_run = 0, tests_failed = 0;

#define CHECK(cond)                                                            \
  do {                                                                         \
    tests_run++;                                                               \
    if (!(cond)) {                                                             \
      tests_failed++;                                                          \
      fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
    }                                                                          \
  } while (0)

static void test_get_file_size(void) {
  puts("get_file_size");
  char path[] = "/tmp/arena_test_XXXXXX";
  int fd = mkstemp(path);
  CHECK(fd != -1);
  CHECK(write(fd, "hello", 5) == 5);
  close(fd);
  CHECK(get_file_size(path) == 5);
  unlink(path);
  CHECK(get_file_size(path) == -1);   // missing file
  CHECK(get_file_size("/tmp") == -1); // not a regular file
}

static void test_reserve_release(void) {
  puts("reserve_memory / release_memory");
  u64 size = KiB(64);
  u8 *p = reserve_memory(size);
  CHECK(p != NULL);
  if (p) {
    p[0] = 1;
    p[size - 1] = 2;
    CHECK(p[0] == 1 && p[size - 1] == 2);
    CHECK(release_memory(p, size));
  }
}

static void test_create_destroy(void) {
  puts("arena_create / arena_destroy");
  long ps = sysconf(_SC_PAGESIZE);
  mem_arena *a = arena_create(1);
  CHECK(a != NULL);
  CHECK(a->size == (u64)ps);
  CHECK(a->pos == ARENA_BASE_POS);
  CHECK(a->head == NULL);
  arena_destroy(a);

  a = arena_create(KiB(10));
  CHECK(a != NULL && a->size % (u64)ps == 0 && a->size >= KiB(10));
  arena_destroy(a);
}

static void test_alloc(void) {
  puts("arena_alloc");
  mem_arena *a = arena_create(KiB(4));
  u8 *p1 = arena_alloc(a, 10);
  u8 *p2 = arena_alloc(a, 24);
  CHECK(p1 && p2);
  CHECK((uintptr_t)p1 % ARENA_ALIGN == 0);
  CHECK((uintptr_t)p2 % ARENA_ALIGN == 0);
  CHECK(HDR_SIZE_OF(HDR_OF(p1)) == ALIGN_UP_POW2(10, ARENA_ALIGN));
  CHECK(p2 >= p1 + HDR_SIZE_OF(HDR_OF(p1)) + HDR_SIZE);
  CHECK(a->head == HDR_OF(p2));
  CHECK(a->head->next == HDR_OF(p1));

  memset(p1, 0xAA, 10);
  memset(p2, 0xBB, 24);
  CHECK(p1[9] == 0xAA && p2[0] == 0xBB);

  CHECK(arena_alloc(a, KiB(8)) == NULL);     // exceeds capacity
  CHECK(arena_alloc(a, UINT64_MAX) == NULL); // overflow
  CHECK(arena_alloc(a, UINT64_MAX - 8) == NULL);

  void *m = arena_alloc(NULL, 32); // falls back to malloc
  CHECK(m != NULL);
  arena_dealloc(NULL, m);

  arena_destroy(a);
}

static void test_dealloc(void) {
  puts("arena_dealloc");
  mem_arena *a = arena_create(KiB(4));
  u64 base = a->pos;
  void *p1 = arena_alloc(a, 16);
  u64 pos1 = a->pos;
  void *p2 = arena_alloc(a, 16);
  void *p3 = arena_alloc(a, 16);
  u64 pos3 = a->pos;

  arena_dealloc(a, NULL); // no-op
  CHECK(a->pos == pos3);

  arena_dealloc(a, p2); // middle: deferred
  CHECK(HDR_IS_FREE(HDR_OF(p2)));
  CHECK(a->pos == pos3 && a->head == HDR_OF(p3));

  arena_dealloc(a, p2); // double free: no-op
  CHECK(a->pos == pos3);

  arena_dealloc(a, p3); // cascades through p2
  CHECK(a->head == HDR_OF(p1));
  CHECK(a->pos == pos1);

  arena_dealloc(a, p1);
  CHECK(a->head == NULL);
  CHECK(a->pos == base);

  void *p4 = arena_alloc(a, 16); // space is reusable
  CHECK(p4 == p1);
  arena_destroy(a);
}

static void test_realloc(void) {
  puts("arena_realloc");
  mem_arena *a = arena_create(KiB(4));

  u8 *p = arena_realloc(a, NULL, 16); // NULL ptr == alloc
  CHECK(p != NULL && HDR_SIZE_OF(HDR_OF(p)) == 16);

  for (int i = 0; i < 16; i++)
    p[i] = (u8)i;
  u8 *g = arena_realloc(a, p, 64); // head: grows in place
  CHECK(g == p);
  CHECK(HDR_SIZE_OF(HDR_OF(g)) == 64);
  CHECK(a->pos == HDR_OF(g)->pos + HDR_SIZE + 64);
  CHECK(g[15] == 15);

  u8 *s = arena_realloc(a, g, 8); // head: shrinks in place
  CHECK(s == g && HDR_SIZE_OF(HDR_OF(s)) == 8);

  u8 *q = arena_alloc(a, 16); // p is no longer head
  CHECK(q != NULL);
  CHECK(arena_realloc(a, p, 4) == p); // non-head shrink: same ptr
  u8 *n = arena_realloc(a, p, 128);   // non-head grow: moves
  CHECK(n != NULL && n != p);
  CHECK(HDR_IS_FREE(HDR_OF(p)));
  for (int i = 0; i < 8; i++)
    CHECK(n[i] == (u8)i);

  CHECK(arena_realloc(a, p, 16) == NULL); // freed block
  CHECK(arena_realloc(a, n, UINT64_MAX) == NULL);
  CHECK(arena_realloc(a, n, KiB(8)) == NULL); // head, exceeds capacity

  void *m = arena_realloc(NULL, NULL, 16); // malloc fallback
  CHECK(m != NULL);
  arena_dealloc(NULL, m);

  arena_destroy(a);
}

static void test_clear_and_macros(void) {
  puts("arena_clear / macros");
  mem_arena *a = arena_create(KiB(4));
  typedef struct {
    int x;
    double y;
  } pair;

  pair *s = ALLOC_STRUCT(a, pair);
  CHECK(s != NULL);
  s->x = 3;
  s->y = 1.5;
  CHECK(s->x == 3 && s->y == 1.5);

  i32 *arr = ALLOC_ARRAY(a, i32, 10);
  CHECK(arr != NULL);
  CHECK(ARRAY_SIZE(arr, i32) >= 10);

  arena_clear(a);
  CHECK(a->head == NULL);
  CHECK(a->pos == ALIGN_UP_POW2(sizeof(mem_arena), ARENA_ALIGN));

  void *p = arena_alloc(a, 8);
  CHECK(p != NULL);
  arena_destroy(a);
}

int main(void) {
  mem_arena *gpa = arena_create(KiB(50));
  vector *vec = VEC_ARENA_CREATE(gpa, u32);
  for (u32 i = 0; i < 100; ++i) {
    vector_push(vec, &i);
  }

  u32 *values = VEC_CAST(vec, u32);
  for (u32 i = 0; i < 100; ++i) {
    printf("%u\n", values[i]);
  }

  arena_destroy(gpa);

  test_get_file_size();
  test_reserve_release();
  test_create_destroy();
  test_alloc();
  test_dealloc();
  test_realloc();
  test_clear_and_macros();

  printf("\n%d checks, %d failed\n", tests_run, tests_failed);
  return tests_failed ? 1 : 0;
}

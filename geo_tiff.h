#ifndef _GEO_TIFF_H_
#define _GEO_TIFF_H_

#include <assert.h>
#include <fcntl.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef ARENA_IMPLEMENTATION
#define ARENA_IMPLEMENTATION
#endif
#include "arena.h"

#ifndef STRING_IMPLEMENTATION
#define STRING_IMPLEMENTATION
#endif
#include "string8.h"

typedef uint8_t u8;
typedef u8 b8;
typedef int16_t i16;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef float f32;
typedef double f64;

#define _GT_READ_BE16(p) (((u16)((p)[0]) << 8) | ((u16)((p)[1])))

#define _GT_READ_BE32(p)                                                       \
  (((u32)((p)[0]) << 24) | ((u32)((p)[1]) << 16) | ((u32)((p)[2]) << 8) |      \
   ((u32)((p)[3])))

#define _GT_READ_BE64(p)                                                       \
  (((u64)((p)[0]) << 56) | ((u64)((p)[1]) << 48) | ((u64)((p)[2]) << 40) |     \
   ((u64)((p)[3]) << 32) | ((u32)((p)[4]) << 24) | ((u32)((p)[5]) << 16) |     \
   ((u64)((p)[6]) << 8) | ((u64)((p)[7])))

#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#define MAX(a, b) (((a) > (b)) ? (a) : (b))
#define ABS(a) (((a) < 0) ? -(a) : (a))

typedef enum {
  TIFF_TYPE_BYTE = 1,
  TIFF_TYPE_ASCII = 2,
  TIFF_TYPE_SHORT = 3,
  TIFF_TYPE_LONG = 4,
  TIFF_TYPE_RATIONAL = 5,
  TIFF_TYPE_SBYTE = 6,
  TIFF_TYPE_UNDEFINED = 7,
  TIFF_TYPE_SSHORT = 8,
  TIFF_TYPE_SLONG = 9,
  TIFF_TYPE_SRATIONAL = 10,
  TIFF_TYPE_FLOAT = 11,
  TIFF_TYPE_DOUBLE = 12,
} GT_FieldType;

typedef enum {
  GT_TAG_IMAGE_WIDTH = 256,
  GT_TAG_IMAGE_LENGTH = 257,
  GT_TAG_BITS_PER_SAMPLE = 258,
  GT_TAG_COMPRESSION = 259,
  GT_TAG_PHOTOMETRIC_INTERPRETATION = 262,
  GT_TAG_STRIP_OFFSETS = 273,
  GT_TAG_SAMPLES_PER_PIXEL = 277,
  GT_TAG_ROWS_PER_STRIP = 278,
  GT_TAG_STRIP_BYTE_COUNTS = 279,
  GT_TAG_PLANAR_CONFIGURATION = 284,
  GT_TAG_SAMPLE_FORMAT = 339,
  GT_TAG_MODEL_PIXEL_SCALE = 33550,
  GT_TAG_MODEL_TIE_POINT = 33922,
  GT_TAG_MODEL_TRANSFORMATION = 34264,
  GT_TAG_GEOKEY_DIRECTORY = 34735,
  GT_TAG_GEO_DOUBLE_PARAMS = 34736,
  GT_TAG_GEO_ASCII_PARAMS = 34737,
} GT_FieldTag;

i16 gt_field_type_size(GT_FieldType ftype);

typedef enum {
  GT_SAMPLE_UNSIGNED_INT = 1,
  GT_SAMPLE_SIGNED_INT = 2,
  GT_SAMPLE_FLOAT = 3,
  GT_SAMPLE_UNDEFINED = 4,
} GT_SampleFormat;

typedef struct {
  u16 tag;
  u16 type;
  u32 count, value_offset;
} IFD_entry;

typedef struct {
  u32 image_width;
  u32 image_length;
  u16 bits_per_sample;
  u16 compression;
  u16 photometric_interpretation;
  u16 samples_per_pixel;
  IFD_entry strip_offsets;
  u32 rows_per_strip;
  u16 planar_configuration;
  u16 sample_format;
  IFD_entry strip_byte_counts;
  string8 geo_ascii_params;
  IFD_entry model_tie_points;
  f64 model_pixel_scale[3];
  f64 model_transformation[16];
  IFD_entry geo_double_params;
} GT_ImageDescription;

typedef struct {
  u8 *file;
  u64 fsize;
  b8 big_endian;
  GT_ImageDescription meta;
} TifReader;

TifReader *tif_open(const char *fname);
void tif_close(TifReader *ds);
void ifd_entry_read(IFD_entry *entry, TifReader *tif, u32 ptr);
void *tif_data(const TifReader *tif, mem_arena *gpa);

u32 tif_x_size(const TifReader *tif);
u32 tif_y_size(const TifReader *tif);
string8 tif_projection(const TifReader *tif);
b8 tif_get_geotransform(const TifReader *tif, f64 geo_trans[6]);
b8 ifd_entry_process(TifReader *tif, const IFD_entry *entry);

static u16 read_u16(const TifReader *tif, u32 offset) {
  if (offset + 2 > tif->fsize) {
    fprintf(stderr, "Offset exceeds file size\n");
    return 0xffff;
  }
  u8 *ptr = tif->file + offset;
  return tif->big_endian ? _GT_READ_BE16(ptr) : *(u16 *)ptr;
}

static u32 read_u32(const TifReader *tif, u32 offset) {
  if (offset + 4 > tif->fsize) {
    fprintf(stderr, "Offset exceeds file size\n");
    return 0xffffffff;
  }
  u8 *ptr = tif->file + offset;
  return tif->big_endian ? _GT_READ_BE32(ptr) : *(u32 *)ptr;
}

static u64 read_u64(const TifReader *tif, u32 offset) {
  if (offset + 8 > tif->fsize) {
    fprintf(stderr, "Offset exceeds file size\n");
    return 0xffffffffffffffff;
  }
  u8 *ptr = tif->file + offset;
  return tif->big_endian ? _GT_READ_BE64(ptr) : *(u64 *)ptr;
}

static f64 read_f64(const TifReader *tif, u32 offset) {
  f64 out;
  u64 src = read_u64(tif, offset);
  memcpy(&out, &src, 8);
  return out;
}

#ifdef GEOTIFF_IMPLEMENTATION

string8 tif_projection(const TifReader *tif) {
  return tif->meta.geo_ascii_params;
}

u32 tif_x_size(const TifReader *tif) { return tif->meta.image_width; }
u32 tif_y_size(const TifReader *tif) { return tif->meta.image_length; }

TifReader *tif_open(const char *fname) {
  int fd = open(fname, O_RDONLY);
  if (fd == -1) {
    fprintf(stderr, "Could not read file\n");
    return NULL;
  }
  struct stat stat_buf;
  if (fstat(fd, &stat_buf) == -1) {
    fprintf(stderr, "Could not get file stats\n");
    return NULL;
  }

  TifReader *tif = (TifReader *)malloc(sizeof(TifReader));
  tif->meta.model_transformation[0] = NAN;
  tif->meta.model_pixel_scale[0] = NAN;
  tif->fsize = stat_buf.st_size;
  tif->file = (u8 *)mmap(NULL, tif->fsize, PROT_READ, MAP_PRIVATE, fd, 0);
  if (tif->file[0] == 'I' && tif->file[1] == 'I') {
    tif->big_endian = false;
  } else if (tif->file[0] == 'M' && tif->file[0] == 'M') {
    tif->big_endian = true;
  } else {
    fprintf(stderr, "Could not determine endianness\n");
    goto error_open;
  }

  u16 magic = read_u16(tif, 2);
  if (magic == 43) {
    fprintf(stderr, "Not dealing with bigtif yet\n");
    goto error_open;
  } else if (magic != 42) {
    fprintf(stderr, "Bad magic numbe\n");
    goto error_open;
  }

  u32 ifd_offset = read_u32(tif, 4);
  u16 n_ifd_entry = read_u16(tif, ifd_offset);
  u32 ptr = ifd_offset + 2;
  if (ptr + (u32)n_ifd_entry * 12 > tif->fsize) {
    fprintf(stderr, "Number of IFD entries exceeds file size\n");
    goto error_open;
  }
  IFD_entry entry = {0};
  for (u16 entry_idx; entry_idx < n_ifd_entry; entry_idx++) {
    ifd_entry_read(&entry, tif, ptr);
    ptr += 12;
    if (!ifd_entry_process(tif, &entry)) {
      fprintf(stderr, "Could not process IFD Entry with tag %d\n", entry.tag);
      goto error_open;
    }
  }

  return tif;

error_open:
  tif_close(tif);
  return NULL;
}

void tif_close(TifReader *tif) {
  munmap(tif->file, tif->fsize);
  free(tif);
}

i16 gt_field_type_size(GT_FieldType ftype) {
  switch (ftype) {
  case TIFF_TYPE_BYTE:
  case TIFF_TYPE_SBYTE:
  case TIFF_TYPE_ASCII:
  case TIFF_TYPE_UNDEFINED:
    return 1;
  case TIFF_TYPE_SHORT:
  case TIFF_TYPE_SSHORT:
    return 2;
  case TIFF_TYPE_LONG:
  case TIFF_TYPE_SLONG:
  case TIFF_TYPE_FLOAT:
    return 4;
  case TIFF_TYPE_RATIONAL:
  case TIFF_TYPE_SRATIONAL:
  case TIFF_TYPE_DOUBLE:
    return 8;
  }
  fprintf(stderr, "Unknown field type\n");
  return -1;
}

void ifd_entry_read(IFD_entry *entry, TifReader *tif, u32 ptr) {
  entry->tag = read_u16(tif, ptr);
  entry->type = read_u16(tif, ptr + 2);
  entry->count = read_u32(tif, ptr + 4),
  entry->value_offset = read_u32(tif, ptr + 8);
}

b8 ifd_entry_process(TifReader *tif, const IFD_entry *entry) {
  switch (entry->tag) {
  case GT_TAG_IMAGE_WIDTH: {
    tif->meta.image_width = entry->value_offset;
  } break;
  case GT_TAG_IMAGE_LENGTH: {
    tif->meta.image_length = entry->value_offset;
  } break;
  case GT_TAG_BITS_PER_SAMPLE: {
    tif->meta.bits_per_sample = (u16)entry->value_offset;
  } break;
  case GT_TAG_COMPRESSION: {
    tif->meta.compression = (u16)entry->value_offset;
  } break;
  case GT_TAG_PHOTOMETRIC_INTERPRETATION: {
    tif->meta.photometric_interpretation = (u16)entry->value_offset;
  } break;
  case GT_TAG_STRIP_OFFSETS: {
    if (entry->type != TIFF_TYPE_SHORT && entry->type != TIFF_TYPE_LONG) {
      fprintf(stderr, "Unexpected field type for strip offsets\n");
      return false;
    }
    tif->meta.strip_offsets = *entry;
  } break;
  case GT_TAG_SAMPLES_PER_PIXEL: {
    tif->meta.samples_per_pixel = (u16)entry->value_offset;
  } break;
  case GT_TAG_ROWS_PER_STRIP: {
    tif->meta.rows_per_strip = entry->value_offset;
  } break;
  case GT_TAG_STRIP_BYTE_COUNTS: {
    if (entry->type != TIFF_TYPE_SHORT && entry->type != TIFF_TYPE_LONG) {
      fprintf(stderr, "Unexpected field type for strip byte counts\n");
      return false;
    }
    tif->meta.strip_byte_counts = *entry;
  } break;
  case GT_TAG_PLANAR_CONFIGURATION: {
    tif->meta.planar_configuration = (u16)entry->value_offset;
  } break;
  case GT_TAG_SAMPLE_FORMAT: {
    tif->meta.sample_format = (u16)entry->value_offset;
  } break;
  case GT_TAG_MODEL_TIE_POINT: {
    if (entry->type != TIFF_TYPE_DOUBLE) {
      fprintf(stderr, "Unexpected file type for model tiepoints\n");
      return false;
    }
    tif->meta.model_tie_points = *entry;
  } break;
  case GT_TAG_MODEL_PIXEL_SCALE: {
    if (entry->count != 3) {
      fprintf(stderr, "Unexpected size for pixel scale\n");
      return false;
    }
    if (entry->type != TIFF_TYPE_DOUBLE) {
      fprintf(stderr, "Unexpected field type for pixel scale\n");
      return false;
    }
    u32 ptr = entry->value_offset;
    for (u64 i = 0; i < 3; ++i) {
      tif->meta.model_pixel_scale[i] = read_f64(tif, ptr);
      ptr += 8;
    }
  } break;
  case GT_TAG_MODEL_TRANSFORMATION: {
    if (entry->count != 16) {
      fprintf(stderr, "Unexpected size for model transformation\n");
      return false;
    }
    if (entry->type != TIFF_TYPE_DOUBLE) {
      fprintf(stderr, "Unexpected field type for model transformation\n");
      return false;
    }
    u32 ptr = entry->value_offset;
    for (u64 i = 0; i < 16; ++i) {
      tif->meta.model_transformation[i] = read_f64(tif, ptr);
      ptr += 8;
    }
  }
  case GT_TAG_GEOKEY_DIRECTORY: {
  } break;
  case GT_TAG_GEO_DOUBLE_PARAMS: {
    if (entry->type != TIFF_TYPE_DOUBLE) {
      fprintf(stderr, "Unexpected file type for geo_double_params\n");
      return false;
    }
    tif->meta.geo_double_params = *entry;
  } break;
  case GT_TAG_GEO_ASCII_PARAMS: {
    if (entry->type != TIFF_TYPE_ASCII) {
      fprintf(stderr, "Unexpected field type for Geo ASCII\n");
      return false;
    }
    if (entry->value_offset + entry->count > tif->fsize) {
      fprintf(stderr, "Geo ASCII parameters exceeds GeoTIFF file size\n");
      return false;
    }
    tif->meta.geo_ascii_params =
        (string8){.str = tif->file + entry->value_offset, .size = entry->count};
  } break;
  default:
    fprintf(stderr, "Uknown tag: %d\n", entry->tag);
    return false;
  }

  return true;
}

b8 tif_get_geotransform(const TifReader *tif, f64 geo_trans[6]) {
  const f64 *gtrans = tif->meta.model_transformation;
  if (!isnan(gtrans[0])) {
    geo_trans[0] = gtrans[3];
    geo_trans[1] = gtrans[0];
    geo_trans[2] = gtrans[1];
    geo_trans[3] = gtrans[7];
    geo_trans[4] = gtrans[4];
    geo_trans[5] = gtrans[5];
    return true;
  }
  return false;
}

void *tif_data(const TifReader *tif, mem_arena *gpa) {
  if (tif->meta.samples_per_pixel != 1) {
    fprintf(stderr, "Only working with 1 sample per pixel\n");
    return NULL;
  }
  u64 nx = tif_x_size(tif);
  u64 ny = tif_y_size(tif);
  u64 size = nx * ny;
  size *= tif->meta.bits_per_sample / 8;
  u8 *data = arena_alloc(gpa, size);
  IFD_entry strip_byte_counts = tif->meta.strip_byte_counts;
  IFD_entry strip_offsets = tif->meta.strip_offsets;
  if (strip_offsets.count != strip_byte_counts.count) {
    fprintf(stderr, "Strip offsets and byte counts have different size\n");
    return NULL;
  }

  if (strip_offsets.count == 1) {
    memcpy(data, tif->file + strip_offsets.value_offset,
           strip_byte_counts.value_offset);
    return data;
  }
  u32 offset;
  u32 offset_ptr = strip_offsets.value_offset;
  u32 byte_count;
  u32 count_ptr = strip_byte_counts.value_offset;
  u64 idx = 0;
  for (u32 i = 0; i < strip_offsets.count; ++i) {
    // Read strip offset
    if (strip_offsets.type == TIFF_TYPE_SHORT) {
      offset = (u32)read_u16(tif, offset_ptr);
      offset_ptr += 2;
    } else {
      offset = read_u32(tif, offset_ptr);
      offset_ptr += 4;
    }
    if (strip_byte_counts.type == TIFF_TYPE_SHORT) {
      byte_count = (u32)read_u16(tif, count_ptr);
      count_ptr += 2;
    } else {
      byte_count = read_u32(tif, count_ptr);
      count_ptr += 4;
    }
    // Read strip byte count
    if (offset + byte_count > tif->fsize) {
      fprintf(stderr, "Strip exceeds GeoTIFF file size\n");
      return NULL;
    }
    memcpy(data + idx, tif->file + offset, byte_count);
    idx += byte_count;
  }
  assert(idx == size);
  return data;
}

#endif
#endif

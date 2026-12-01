#ifndef TFP_PRESENTATION_REGISTRY_H
#define TFP_PRESENTATION_REGISTRY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct TfpPresentationTables {
  uint64_t units, padding;
  uint32_t capacity, padding2;
  uint64_t generations;
} TfpPresentationTables;
_Static_assert(sizeof(TfpPresentationTables) == 32, "registry read span");

typedef bool (*TfpPresentationRead)(uint64_t address, void *out, size_t length);

static inline bool tfp_presentation_tables_match(TfpPresentationRead read, uint64_t registry,
                                                  const TfpPresentationTables *expected) {
  TfpPresentationTables current;
  return read(registry + 0x88, &current, sizeof current) && current.units == expected->units &&
         current.capacity == expected->capacity && current.generations == expected->generations;
}

#endif

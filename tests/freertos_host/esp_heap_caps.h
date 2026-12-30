#pragma once
#include <cstddef>
#include <cstdint>
#define MALLOC_CAP_INTERNAL 1u
#define MALLOC_CAP_8BIT 2u
inline std::size_t heap_caps_get_free_size(uint32_t) { return 0; }
inline std::size_t heap_caps_get_largest_free_block(uint32_t) { return 0; }

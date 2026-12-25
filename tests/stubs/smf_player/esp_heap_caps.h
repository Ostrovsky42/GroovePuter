#pragma once
#include <cstddef>
#define MALLOC_CAP_INTERNAL 0
inline std::size_t heap_caps_get_free_size(int) { return 65536; }
inline std::size_t heap_caps_get_largest_free_block(int) { return 32768; }

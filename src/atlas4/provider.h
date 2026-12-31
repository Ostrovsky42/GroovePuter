#pragma once

namespace Atlas4 {

// No verified provider is linked. A saved preference, a 2.6 catalog or a
// successful host experiment must never change the product capability.
constexpr bool available() noexcept { return false; }

}  // namespace Atlas4

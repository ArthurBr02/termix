#include "support/Result.hpp"

#include <cstdio>
#include <cstdlib>

namespace termix {

void abortOnMisuse(std::string_view reason) {
    std::fprintf(stderr, "termix : %.*s\n", static_cast<int>(reason.size()), reason.data());
    std::abort();
}

}  // namespace termix

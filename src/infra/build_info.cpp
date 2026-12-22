#include "p2p/infra/build_info.hpp"

#ifndef P2P_BUILD_COMMIT
#define P2P_BUILD_COMMIT "unknown"
#endif

#ifndef P2P_VERSION
#define P2P_VERSION "0.0.0"
#endif

namespace p2p::infra {

BuildInfo build_info() noexcept { return {P2P_BUILD_COMMIT, P2P_VERSION}; }

}  // namespace p2p::infra

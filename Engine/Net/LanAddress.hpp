#pragma once
#include <string>

namespace BGE::Net {
// This machine's address on the local network, or 127.0.0.1 when it is not on one.
std::string DetectLanAddress();
} // namespace BGE::Net

#include "platform/Desktop.h"

namespace ge::platform {
bool PickFolder(std::string&, const std::string&) { return false; }
bool RevealInFileManager(const std::string&) { return false; }
bool OpenExternalUrl(const std::string&) { return false; }
} // namespace ge::platform

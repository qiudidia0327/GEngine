#pragma once

#include <string>

namespace ge::platform {

// Native folder picker (Windows: IFileOpenDialog). Returns false when cancelled or unsupported.
// Must be called from the main/UI thread; never called by automated tests.
bool PickFolder(std::string& outPath, const std::string& title = "");

// Reveals a file or directory in the OS file manager (Windows: explorer /select). Non-blocking.
bool RevealInFileManager(const std::string& path);

// Opens a URL in the default browser. Only call in response to an explicit user click.
bool OpenExternalUrl(const std::string& url);

} // namespace ge::platform

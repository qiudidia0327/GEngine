// Windows desktop integration helpers (folder picker, reveal in Explorer, open URL).
// Windows-only APIs are confined to the platform layer (isolation rule).
#if defined(_WIN32)

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <shobjidl.h>
#include <shellapi.h>

#include <filesystem>
#include <string>

#include "platform/Desktop.h"

namespace ge::platform {

namespace {
std::wstring Widen(const std::string& utf8) {
    if (utf8.empty()) return std::wstring();
    const int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (len <= 0) return std::wstring();
    std::wstring out(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, &out[0], len);
    if (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

std::string Narrow(const wchar_t* wide) {
    if (wide == nullptr || *wide == L'\0') return std::string();
    const int len = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return std::string();
    std::string out(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, &out[0], len, nullptr, nullptr);
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::wstring ForwardSlashes(std::wstring path) {
    for (wchar_t& ch : path) {
        if (ch == L'/') ch = L'\\';
    }
    return path;
}
} // namespace

bool PickFolder(std::string& outPath, const std::string& title) {
    const HRESULT initHr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    const bool shouldUninit = SUCCEEDED(initHr);
    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IFileOpenDialog, reinterpret_cast<void**>(&dialog));
    if (FAILED(hr) || dialog == nullptr) {
        if (shouldUninit) CoUninitialize();
        return false;
    }
    DWORD options = 0;
    bool ok = false;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        const DWORD pickFolders =
            FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_FILEMUSTEXIST;
        if (SUCCEEDED(dialog->SetOptions(options | pickFolders))) {
            const std::wstring wideTitle = Widen(title);
            if (!wideTitle.empty()) dialog->SetTitle(wideTitle.c_str());
            if (SUCCEEDED(dialog->Show(GetActiveWindow()))) {
                IShellItem* item = nullptr;
                if (SUCCEEDED(dialog->GetResult(&item)) && item != nullptr) {
                    PWSTR display = nullptr;
                    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &display)) &&
                        display != nullptr) {
                        outPath = Narrow(display);
                        CoTaskMemFree(display);
                        ok = !outPath.empty();
                    }
                    item->Release();
                }
            }
        }
    }
    dialog->Release();
    if (shouldUninit) CoUninitialize();
    return ok;
}

bool RevealInFileManager(const std::string& path) {
    if (path.empty()) return false;
    std::wstring widePath = ForwardSlashes(Widen(path));
    const DWORD attrs = GetFileAttributesW(widePath.c_str());
    std::wstring args;
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        args = L"/select,\"" + widePath + L"\"";
    } else {
        std::wstring dir = widePath;
        const size_t slash = dir.find_last_of(L'\\');
        if (attrs == INVALID_FILE_ATTRIBUTES && slash != std::wstring::npos) {
            dir = dir.substr(0, slash);
        }
        args = L"\"" + dir + L"\"";
    }
    const HINSTANCE result =
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

bool OpenExternalUrl(const std::string& url) {
    if (url.empty()) return false;
    const std::wstring wideUrl = Widen(url);
    const HINSTANCE result =
        ShellExecuteW(nullptr, L"open", wideUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

} // namespace ge::platform

#else

#include "platform/Desktop.h"

namespace ge::platform {
bool PickFolder(std::string&, const std::string&) { return false; }
bool RevealInFileManager(const std::string&) { return false; }
bool OpenExternalUrl(const std::string&) { return false; }
} // namespace ge::platform

#endif

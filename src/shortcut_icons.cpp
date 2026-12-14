#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <filesystem>
#include <memory>
#include <string>
#include <fstream>
#include <cstring>
#include "resource.h"

namespace quickdns {
namespace {
namespace fs = std::filesystem;

struct ComRelease {
    void operator()(IUnknown* object) const { object->Release(); }
};

fs::path known_folder(REFKNOWNFOLDERID id) {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, 0, nullptr, &raw))) return {};
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> guard(raw, CoTaskMemFree);
    return fs::path(raw);
}

// Explorer can keep decoded pixels for a path even after SHUpdateImage.
// Give each variant a stable, distinct file name.
bool publish_icon(const fs::path& path, bool dark, bool& changed) {
    auto resource = FindResourceW(nullptr, MAKEINTRESOURCEW(
        dark ? IDR_SHORTCUT_DARK : IDR_SHORTCUT_LIGHT), RT_RCDATA);
    if (!resource) return false;
    const DWORD length = SizeofResource(nullptr, resource);
    const auto* data = static_cast<const char*>(LockResource(LoadResource(nullptr, resource)));
    if (!data || !length) return false;

    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec) return false;
    if (fs::file_size(path, ec) == length && !ec) {
        std::ifstream input(path, std::ios::binary);
        std::string bytes(length, '\0');
        if (input.read(bytes.data(), length) && std::memcmp(data, bytes.data(), length) == 0)
            return true;
    }

    SHFILEINFOW old{};
    const auto cached = SHGetFileInfoW(path.c_str(), 0, &old, sizeof(old), SHGFI_SYSICONINDEX);
    auto temp = path;
    temp += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool saved = WriteFile(handle, data, length, &written, nullptr) && written == length;
    CloseHandle(handle);
    if (!saved || !MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    changed = true;
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, path.c_str(), nullptr);
    if (cached) SHUpdateImageW(path.c_str(), 0, 0, old.iIcon);
    return true;
}

// Only update the icon of an existing local link to this exact executable.
bool update_link(const fs::path& path, const fs::path& exe, const fs::path& previous,
                 const fs::path& desired, int index, bool changed) {
    const auto flags = GetFileAttributesW(path.c_str());
    if (flags == INVALID_FILE_ATTRIBUTES ||
        (flags & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_READONLY)))
        return false;

    IShellLinkW* shell = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&shell)))) return false;
    std::unique_ptr<IShellLinkW, ComRelease> link(shell);
    IPersistFile* raw = nullptr;
    if (FAILED(link->QueryInterface(IID_PPV_ARGS(&raw)))) return false;
    std::unique_ptr<IPersistFile, ComRelease> file(raw);
    if (FAILED(file->Load(path.c_str(), STGM_READ))) return false;

    wchar_t target[MAX_PATH]{}, icon[MAX_PATH]{};
    int old_index = 0;
    if (link->GetPath(target, MAX_PATH, nullptr, SLGP_RAWPATH) != S_OK ||
        _wcsicmp(target, exe.c_str()) != 0 ||
        FAILED(link->GetIconLocation(icon, MAX_PATH, &old_index))) return false;
    const bool already_set = _wcsicmp(icon, desired.c_str()) == 0 && old_index == index;
    if (already_set && !changed) return false;
    if (!already_set) {
        const bool bundled = _wcsicmp(icon, exe.c_str()) == 0 && (old_index == 0 || old_index == 1);
        const bool managed = _wcsicmp(icon, previous.c_str()) == 0 ||
            _wcsicmp(icon, (previous.parent_path() / L"QuickDNS.ico").c_str()) == 0 ||
            _wcsicmp(icon, (previous.parent_path() / L"QuickDNS-Lightning-Dark.ico").c_str()) == 0 ||
            _wcsicmp(icon, (previous.parent_path() / L"QuickDNS-Lightning-Light.ico").c_str()) == 0;
        if (*icon && !bundled && !managed)
            return false; // Preserve a manually chosen third-party icon.
        if (FAILED(link->SetIconLocation(desired.c_str(), index)) ||
            FAILED(file->Save(path.c_str(), TRUE))) return false;
    }
    file.reset();
    link.reset();
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, path.c_str(), nullptr);
    return true;
}
} // namespace

void sync_shortcut_icons(bool dark) {
    wchar_t path[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length >= MAX_PATH) return;
    const fs::path exe(path);
    auto desktop = known_folder(FOLDERID_Desktop);
    auto pinned = known_folder(FOLDERID_RoamingAppData);
    if (!pinned.empty())
        pinned /= LR"(Microsoft\Internet Explorer\Quick Launch\User Pinned\TaskBar)";
    const auto local = known_folder(FOLDERID_LocalAppData);
    if (local.empty()) return;
    const auto folder = local / LR"(QuickDNS\Icons)";
    const auto legacy = folder / L"QuickDNS-Lightning-Glass.ico";
    const auto icon = folder / (dark ? L"QuickDNS-Lightning-Dark.ico" : L"QuickDNS-Lightning-Light.ico");
    bool changed = false;
    const bool external = publish_icon(icon, dark, changed);
    for (const auto& dir : {desktop, pinned}) {
        if (dir.empty()) continue;
        bool updated = false;
        for (auto name : {L"QuickDNS.lnk", L"QuickDNS.exe.lnk"})
            updated |= update_link(dir / name, exe, legacy, external ? icon : exe,
                                   external || dark ? 0 : 1, changed);
        if (!updated) continue;
        SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW | SHCNF_FLUSHNOWAIT, dir.c_str(), nullptr);
        // The Windows 11 taskbar retains its own image after a .lnk update.
        // Only request the broader shell refresh when a pinned icon changed.
        if (dir == pinned)
            SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST | SHCNF_FLUSHNOWAIT, nullptr, nullptr);
    }
}
} // namespace quickdns

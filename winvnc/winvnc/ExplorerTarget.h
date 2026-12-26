// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <exdisp.h>
#include <shlwapi.h>
#include <string>
#include <userenv.h>
#include <cstring>
#include <cwchar>
#include <cwctype>
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "userenv.lib")

namespace FilePaste {
template<class T> struct Interface {
    T* ptr = nullptr;
    ~Interface() { if (ptr) ptr->Release(); }
};

// Only use a single unambiguous Explorer window. Shell namespaces, multiple
// matching tabs, UNC paths and inaccessible desktops require manual selection.
inline HWND ForegroundExplorer()
{
    HWND active = GetForegroundWindow();
    wchar_t cls[64] = {};
    return active && GetClassNameW(active, cls, 64) &&
        (!wcscmp(cls, L"CabinetWClass") || !wcscmp(cls, L"ExploreWClass")) ? active : nullptr;
}
inline bool ForegroundDirectory(char* output, int capacity)
{
    HWND active = ForegroundExplorer();
    if (!active) return false;
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) return false;
    struct Apartment { bool release; ~Apartment() { if (release) CoUninitialize(); } } apt{SUCCEEDED(init)};
    Interface<IShellWindows> windows;
    if (FAILED(CoCreateInstance(__uuidof(ShellWindows), nullptr, CLSCTX_LOCAL_SERVER,
                                IID_PPV_ARGS(&windows.ptr)))) return false;
    long count = 0;
    if (FAILED(windows.ptr->get_Count(&count)) || count > 128) return false;
    std::wstring found;
    for (long i = 0; i < count; ++i) {
        VARIANT index = {};
        index.vt = VT_I4;
        index.lVal = i;
        Interface<IDispatch> dispatch;
        Interface<IWebBrowser2> browser;
        SHANDLE_PTR handle = 0;
        if (windows.ptr->Item(index, &dispatch.ptr) != S_OK || !dispatch.ptr ||
            FAILED(dispatch.ptr->QueryInterface(IID_PPV_ARGS(&browser.ptr))) ||
            FAILED(browser.ptr->get_HWND(&handle)) || reinterpret_cast<HWND>(handle) != active)
            continue;
        if (!found.empty()) return false;
        BSTR url = nullptr;
        HRESULT hr = browser.ptr->get_LocationURL(&url);
        wchar_t path[MAX_PATH] = {};
        DWORD len = MAX_PATH;
        bool ok = SUCCEEDED(hr) && url && !_wcsnicmp(url, L"file:///", 8) &&
            SUCCEEDED(PathCreateFromUrlW(url, path, &len, 0));
        SysFreeString(url);
        if (!ok || !iswalpha(path[0]) || path[1] != L':' || path[2] != L'\\' ||
            wcslen(path) >= MAX_PATH - 3) return false;
        wchar_t root[] = {path[0], L':', L'\\', 0};
        if (GetDriveTypeW(root) != DRIVE_FIXED) return false;
        found = path;
        if (found.back() != L'\\') found += L'\\';
    }
    return !found.empty() && GetForegroundWindow() == active &&
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, found.c_str(), -1, output, capacity, nullptr, nullptr) > 0;
}

// The child runs before server initialization, communicates only over a pipe,
// and can be terminated if an out-of-process Explorer COM call hangs.
inline int WriteForegroundDirectory()
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!out || out == INVALID_HANDLE_VALUE || GetFileType(out) != FILE_TYPE_PIPE) return 1;
    char path[MAX_PATH * 3 + 2] = {};
    if (!ForegroundDirectory(path, sizeof(path))) return 1;
    DWORD size = static_cast<DWORD>(strlen(path) + 1), written = 0;
    return WriteFile(out, path, size, &written, nullptr) && written == size ? 0 : 1;
}

struct Handle {
    HANDLE value = nullptr;
    ~Handle() { close(); }
    void close() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); value = nullptr; }
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

#if _WIN32_WINNT >= 0x0600
constexpr bool ExplorerTargetSupported = true;
struct AttributeList {
    LPPROC_THREAD_ATTRIBUTE_LIST list = nullptr;
    bool initialized = false;
    ~AttributeList() {
        if (initialized) DeleteProcThreadAttributeList(list);
        if (list) LocalFree(list);
    }
    bool Init(HANDLE* handles, SIZE_T size) {
        SIZE_T bytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
        if (!bytes) return false;
        list = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(LocalAlloc(LMEM_FIXED, bytes));
        initialized = list && InitializeProcThreadAttributeList(list, 1, 0, &bytes);
        return initialized && UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
            handles, size, nullptr, nullptr);
    }
};

// userToken is the already validated logged-in user's primary token in
// service mode; null launches under the application process's own token.
// A failed restoration must cause the calling connection to close.
inline bool ResolveDirectory(HANDLE userToken, char* output, int capacity, bool& restored)
{
    restored = true;
    HWND active = ForegroundExplorer();
    if (!active || !output || capacity < 2 || capacity > MAX_PATH * 3 + 2) return false;
    output[0] = 0;
    wchar_t executable[MAX_PATH] = {};
    DWORD length = GetModuleFileNameW(nullptr, executable, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    std::wstring command = L"\"" + std::wstring(executable) + L"\" -explorer-target";
    std::wstring directory(executable);
    auto slash = directory.rfind(L'\\');
    if (slash == std::wstring::npos) return false;
    directory.resize(slash + 1);

    SECURITY_ATTRIBUTES attrs = {sizeof(attrs), nullptr, TRUE};
    Handle read, write, null;
    if (!CreatePipe(&read.value, &write.value, nullptr, 4096) ||
        !SetHandleInformation(write.value, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)) return false;
    null.value = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, &attrs, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (null.value == INVALID_HANDLE_VALUE) return false;
    // Inherit only the two explicit handles, not other connection/service handles.
    HANDLE inherited[] = {write.value, null.value};
    AttributeList attributes;
    if (!attributes.Init(inherited, sizeof(inherited))) return false;
    STARTUPINFOEXW start = {};
    start.StartupInfo.cb = sizeof(start);
    start.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    start.StartupInfo.hStdInput = null.value;
    start.StartupInfo.hStdError = null.value;
    start.StartupInfo.hStdOutput = write.value;
    wchar_t desktop[] = L"Winsta0\\Default";
    start.StartupInfo.lpDesktop = desktop;
    start.lpAttributeList = attributes.list;
    PROCESS_INFORMATION child = {};
    const DWORD flags = CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_UNICODE_ENVIRONMENT;
    BOOL created = FALSE;
    if (userToken) {
        // Do not leak the service's environment into the user process.
        LPVOID environment = nullptr;
        if (!CreateEnvironmentBlock(&environment, userToken, FALSE)) return false;
        if (RevertToSelf()) {
            created = CreateProcessAsUserW(userToken, executable, &command[0], nullptr, nullptr,
                TRUE, flags, environment, directory.c_str(), &start.StartupInfo, &child);
            restored = ImpersonateLoggedOnUser(userToken) != FALSE;
        } else {
            restored = false;
        }
        DestroyEnvironmentBlock(environment);
    } else {
        created = CreateProcessW(executable, &command[0], nullptr, nullptr, TRUE, flags,
            nullptr, directory.c_str(), &start.StartupInfo, &child);
    }
    Handle process, thread;
    process.value = child.hProcess;
    thread.value = child.hThread;
    write.close();
    null.close();
    if (!created) return false;
    if (!restored || WaitForSingleObject(process.value, 1000) != WAIT_OBJECT_0) {
        TerminateProcess(process.value, 1);
        return false;
    }

    // Never wait for EOF: a broken or unexpected child might retain a pipe handle.
    DWORD exitCode = 1, available = 0, got = 0;
    if (!GetExitCodeProcess(process.value, &exitCode) || exitCode ||
        !PeekNamedPipe(read.value, nullptr, 0, nullptr, &available, nullptr) ||
        !available || available > static_cast<DWORD>(capacity) ||
        !ReadFile(read.value, output, available, &got, nullptr) || got != available ||
        output[got - 1] != 0 || memchr(output, 0, got - 1) ||
        GetForegroundWindow() != active) return false;
    return true;
}
#else
constexpr bool ExplorerTargetSupported = false;
inline bool ResolveDirectory(HANDLE, char*, int, bool& restored)
{
    restored = true;
    return false;
}
#endif
}

import argparse
import pathlib
import subprocess
import tempfile

from native_regression import MSBUILD, ROOT, function


HARNESS = r'''
#include <windows.h>
#include <shlobj.h>
#include <gdiplus.h>
#include <tchar.h>
#include <string>
#include <ctime>
#include <cstdio>
#include <cstdlib>
#pragma comment(lib, "gdiplus")
#pragma comment(lib, "shell32")
#pragma comment(lib, "gdi32")
#pragma comment(lib, "user32")
class Snapshot {
    TCHAR m_folder[MAX_PATH] = {}, m_prefix[56] = {};
    std::wstring m_error, m_savedPath;
    int GetEncoderClsid(const WCHAR*, CLSID*);
public:
    static bool cancel;
    int DoDialogSnapshot(TCHAR*, TCHAR*) { return cancel ? FALSE : TRUE; }
    bool SaveJpeg(HBITMAP, TCHAR*, TCHAR*, TCHAR*, const TCHAR* = nullptr);
    const TCHAR* getError() const { return m_error.c_str(); }
    const TCHAR* getSavedPath() const { return m_savedPath.c_str(); }
};
bool Snapshot::cancel = false;
void TestLocalTime(SYSTEMTIME* now) { *now = {}; now->wYear = 2026; now->wMonth = 12; now->wDay = 2; }
#define GetLocalTime TestLocalTime
FUNCTIONS
int checks = 0;
void require(bool ok, const char* label) {
    ++checks;
    if (!ok) { std::printf("FAIL: %s (error %lu)\n", label, GetLastError()); std::exit(1); }
}
int wmain() {
    wchar_t temp[MAX_PATH], root[MAX_PATH];
    require(GetTempPathW(MAX_PATH, temp) != 0, "temp path");
    require(GetTempFileNameW(temp, L"uvs", 0, root) != 0, "unique path");
    DeleteFileW(root);
    require(CreateDirectoryW(root, nullptr) != 0, "temporary test folder");
    require(SetEnvironmentVariableW(L"UVNC_SNAPSHOT_TEST", root) != 0, "test environment");
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 2; info.bmiHeader.biHeight = 2;
    info.bmiHeader.biPlanes = 1; info.bmiHeader.biBitCount = 32;
    void* pixels = nullptr;
    HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    require(bitmap != nullptr, "synthetic bitmap");
    wchar_t folder[MAX_PATH] = L"%UVNC_SNAPSHOT_TEST%\\nested\\\u4e2d";
    wchar_t prefix[56] = L"%hostname%";
    wchar_t format[56] = L".jpeg";
    Snapshot first, second;
    require(first.SaveJpeg(bitmap, folder, prefix, format, L"pc:one"), "expanded nested Unicode path saves");
    std::wstring path = first.getSavedPath();
    require(path.find(L"%") == std::wstring::npos && path.find(L"pc_one") != std::wstring::npos, "tokens resolved and hostname sanitized");
    require(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES, "saved file exists");
    require(second.SaveJpeg(bitmap, folder, prefix, format, L"pc:one"), "second capture saves");
    require(path != second.getSavedPath(), "captures never overwrite");
    Gdiplus::GdiplusStartupInput input; ULONG_PTR token;
    require(Gdiplus::GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok, "decoder startup");
    {
        Gdiplus::Bitmap saved(path.c_str());
        require(saved.GetLastStatus() == Gdiplus::Ok && saved.GetWidth() == 2, "saved image decodes");
    }
    Gdiplus::GdiplusShutdown(token);
    DeleteFileW(path.c_str()); DeleteFileW(second.getSavedPath());
    for (const wchar_t* extension : { L".png", L".gif", L".bmp" }) {
        wcscpy_s(format, extension);
        require(first.SaveJpeg(bitmap, folder, prefix, format, L"pc"), "supported encoder saves");
        DeleteFileW(first.getSavedPath());
    }
    wcscpy_s(format, L".invalid");
    require(!first.SaveJpeg(bitmap, folder, prefix, format, L"pc") && *first.getError(), "invalid encoder reports failure");
    wcscpy_s(format, L".png");
    wcscpy_s(folder, root);
    wcscat_s(folder, L"\\missing:invalid");
    require(!first.SaveJpeg(bitmap, folder, prefix, format, L"pc") && *first.getError(), "invalid folder reports failure");
    folder[0] = 0; Snapshot::cancel = true;
    require(!first.SaveJpeg(bitmap, folder, prefix, format, L"pc") && !*first.getError(), "cancel is not a save error");
    Snapshot::cancel = false; wcscpy_s(folder, root);
    wmemset(prefix, L'x', 55); prefix[55] = 0;
    require(first.SaveJpeg(bitmap, folder, prefix, format, L"pc"), "maximum prefix fits");
    DeleteFileW(first.getSavedPath());
    require(!first.SaveJpeg(nullptr, folder, prefix, format, L"pc") && *first.getError(), "invalid bitmap rejected");
    require(SetEnvironmentVariableW(L"UVNC_SNAPSHOT_LONG", std::wstring(MAX_PATH, L'x').c_str()) != 0, "long test environment");
    wcscpy_s(folder, L"%UVNC_SNAPSHOT_LONG%");
    require(!first.SaveJpeg(bitmap, folder, prefix, format, L"pc") && *first.getError(), "oversized expanded folder rejected");
    std::wstring longFolder = std::wstring(root) + L"\\" + std::wstring(MAX_PATH - wcslen(root) - 31, L'x');
    wcscpy_s(folder, longFolder.c_str());
    require(!first.SaveJpeg(bitmap, folder, prefix, format, L"pc") && *first.getError(), "oversized output path rejected");
    RemoveDirectoryW(longFolder.c_str());
    wcscpy_s(folder, root); wcscat_s(folder, L"\\%hostname%"); wcscpy_s(prefix, L"capture");
    require(first.SaveJpeg(bitmap, folder, prefix, format, L"remote"), "hostname token in folder resolves");
    DeleteFileW(first.getSavedPath());
    std::wstring hostFolder = std::wstring(root) + L"\\remote";
    RemoveDirectoryW(hostFolder.c_str());
    DeleteObject(bitmap);
    std::wstring nested = std::wstring(root) + L"\\nested\\\u4e2d";
    RemoveDirectoryW(nested.c_str());
    nested = std::wstring(root) + L"\\nested";
    RemoveDirectoryW(nested.c_str()); RemoveDirectoryW(root);
    std::printf("%d snapshot checks passed\n", checks);
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--msbuild", type=pathlib.Path, default=MSBUILD)
    args = parser.parse_args()
    cpp = (ROOT / "vncviewer/Snapshot.cpp").read_text(encoding="utf-8-sig")
    dialog = function(cpp, "BOOL CALLBACK Snapshot::DlgProc(")
    assert "_countof(_this->m_prefix)" in dialog, "snapshot prefix read exceeds buffer capacity"
    functions = [function(cpp, signature) for signature in (
        "static std::basic_string<TCHAR> ReplaceToken(",
        "static std::basic_string<TCHAR> SanitizeFileName(",
        "bool Snapshot::SaveJpeg(",
        "int Snapshot::GetEncoderClsid(",
    )]
    project = '''<Project DefaultTargets="Build" xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
<ItemGroup Label="ProjectConfigurations"><ProjectConfiguration Include="Debug|x64"><Configuration>Debug</Configuration><Platform>x64</Platform></ProjectConfiguration></ItemGroup>
<PropertyGroup Label="Globals"><WindowsTargetPlatformVersion>10.0</WindowsTargetPlatformVersion></PropertyGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.Default.props" />
<PropertyGroup Label="Configuration"><ConfigurationType>Application</ConfigurationType><PlatformToolset>v143</PlatformToolset><CharacterSet>Unicode</CharacterSet><UseDebugLibraries>true</UseDebugLibraries></PropertyGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.props" />
<PropertyGroup><VcpkgEnabled>false</VcpkgEnabled><OutDir>$(ProjectDir)out\\</OutDir><IntDir>$(ProjectDir)obj\\</IntDir></PropertyGroup>
<ItemDefinitionGroup><ClCompile><LanguageStandard>stdcpp17</LanguageStandard><ExceptionHandling>Sync</ExceptionHandling><PreprocessorDefinitions>UNICODE;_UNICODE;_CRT_SECURE_NO_WARNINGS</PreprocessorDefinitions><Optimization>Disabled</Optimization><DebugInformationFormat>ProgramDatabase</DebugInformationFormat></ClCompile><Link><GenerateDebugInformation>true</GenerateDebugInformation></Link></ItemDefinitionGroup>
<ItemGroup><ClCompile Include="snapshot.cpp" /></ItemGroup>
<Import Project="$(VCTargetsPath)\\Microsoft.Cpp.targets" /></Project>'''
    with tempfile.TemporaryDirectory(prefix="uvnc-snapshot-") as directory:
        folder = pathlib.Path(directory)
        (folder / "snapshot.cpp").write_text(HARNESS.replace("FUNCTIONS", "\n\n".join(functions)), encoding="utf-8")
        (folder / "snapshot.vcxproj").write_text(project, encoding="utf-8")
        subprocess.run([str(args.msbuild), str(folder / "snapshot.vcxproj"), "-p:Configuration=Debug", "-p:Platform=x64", "-verbosity:minimal", "-nologo"], check=True)
        subprocess.run([str(folder / "out/snapshot.exe")], check=True)


if __name__ == "__main__":
    main()

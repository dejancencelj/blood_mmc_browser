// Blood emits SemVer only. Copy the build helper's VERSIONINFO into the staged
// executable, leaving Blood's application manifest and icons intact.
#define UNICODE
#include <windows.h>

int wmain(int argc, wchar_t **argv) {
    if (argc != 2) return 1;
    HRSRC resource = FindResourceW(NULL, MAKEINTRESOURCEW(1), RT_VERSION);
    if (!resource) return 1;
    DWORD size = SizeofResource(NULL, resource);
    void *data = LockResource(LoadResource(NULL, resource));
    if (!data || !size) return 1;
    HANDLE update = BeginUpdateResourceW(argv[1], FALSE);
    if (!update) return 1;
    BOOL ok = UpdateResourceW(update, RT_VERSION, MAKEINTRESOURCEW(1),
                              MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), data, size);
    return EndUpdateResourceW(update, !ok) && ok ? 0 : 1;
}

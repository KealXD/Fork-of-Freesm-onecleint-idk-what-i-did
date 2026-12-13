// SPDX-License-Identifier: GPL-3.0-only
/*
 *  BRTHRHD Client - Minecraft Launcher
 *  freesmlauncher.exe for the portable build: the client used to be called that, and old shortcuts and the update
 *  script of older portable versions still start it. Instead of a second full copy of the program (which would push the
 *  portable zip past GitHub's 100 MB file limit), it starts brthrhd.exe from the same folder with the same arguments.
 *
 *  Build: clang --target=x86_64-w64-windows-gnu --sysroot=<clang64 sysroot> -municode -mwindows -Os -fuse-ld=lld
 *         -rtlib=compiler-rt -o freesmlauncher.exe freesmlauncher-shim.c
 */

#include <windows.h>

static const wchar_t* skipProgramName(const wchar_t* cmd)
{
    if (*cmd == L'"') {
        cmd++;
        while (*cmd && *cmd != L'"')
            cmd++;
        if (*cmd == L'"')
            cmd++;
    } else {
        while (*cmd && *cmd != L' ' && *cmd != L'\t')
            cmd++;
    }
    while (*cmd == L' ' || *cmd == L'\t')
        cmd++;
    return cmd;
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE previous, PWSTR args, int show)
{
    (void)instance;
    (void)previous;
    (void)args;
    (void)show;
    wchar_t dir[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH)
        return 1;
    while (n > 0 && dir[n - 1] != L'\\' && dir[n - 1] != L'/')
        n--;
    dir[n] = 0;

    const wchar_t* rest = skipProgramName(GetCommandLineW());
    static wchar_t cmd[32768];
    wsprintfW(cmd, L"\"%sbrthrhd.exe\"%s%s", dir, *rest ? L" " : L"", rest);

    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si);
    si.cb = sizeof si;
    ZeroMemory(&pi, sizeof pi);
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, 0, NULL, dir, &si, &pi)) {
        MessageBoxW(NULL, L"Couldn't start brthrhd.exe from this folder.", L"BRTHRHD Client", MB_ICONERROR);
        return 1;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 0;
}

/* GUI-only convenience entry point. Resolve paths beside this executable so
 * moving the project folder never leaves an absolute shortcut pointing behind. */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <wchar.h>

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE previous,PWSTR arguments,int show) {
    (void)instance;(void)previous;(void)show;
    wchar_t folder[32768],game[32768];
    DWORD n=GetModuleFileNameW(NULL,folder,32768);
    if(!n||n>=32768) return 1;
    wchar_t *slash=wcsrchr(folder,L'\\');
    if(!slash)return 1;
    *slash=0;
    if(wcslen(folder)+32>=32768)return 1;
    wcscat(folder,L"\\deliverables");
    wcscpy(game,folder);wcscat(game,L"\\TreeOfLife.exe");
    if(GetFileAttributesW(game)==INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(NULL,L"找不到 deliverables\\TreeOfLife.exe。请将启动器放在项目根目录，或直接运行交付目录中的游戏。",L"生命之树",MB_OK|MB_ICONERROR);
        return 1;
    }
    HINSTANCE result=ShellExecuteW(NULL,L"open",game,arguments,folder,SW_SHOWNORMAL);
    if((INT_PTR)result<=32) {
        MessageBoxW(NULL,L"游戏启动失败。请直接运行 deliverables\\TreeOfLife.exe 查看系统提示。",L"生命之树",MB_OK|MB_ICONERROR);
        return 1;
    }
    return 0;
}

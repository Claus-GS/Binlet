/* Test tool: stands in for Explorer's desktop and drives Bins from outside. */
#define UNICODE
#include <windows.h>
#include <shlobj.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <stdio.h>
/* Wine does not raise the capture events itself, so this raises them.
 * Explorer's icon list: a drag from empty space holds the capture until the button is
 * up; a drag that starts on an icon (here x<60) lets go of it as soon as it moves. */
static LRESULT CALLBACK lv(HWND h,UINT m,WPARAM w,LPARAM l){ static int cap,sx; int x=(short)LOWORD(l);
 if(m==WM_LBUTTONDOWN){SetCapture(h);NotifyWinEvent(EVENT_SYSTEM_CAPTURESTART,h,0,0);cap=1;sx=x;} if(cap&&(m==WM_LBUTTONUP||(m==WM_MOUSEMOVE&&sx<60&&x>sx+4))){cap=0;ReleaseCapture();NotifyWinEvent(EVENT_SYSTEM_CAPTUREEND,h,0,0);}
 if(m==WM_ERASEBKGND){RECT r;GetClientRect(h,&r);HBRUSH b=CreateSolidBrush(RGB(60,120,110));FillRect((HDC)w,&r,b);DeleteObject(b);return 1;} return DefWindowProcW(h,m,w,l);}
static LRESULT CALLBACK dp(HWND h,UINT m,WPARAM w,LPARAM l){ if(m==WM_COPYDATA){COPYDATASTRUCT*c=(void*)l;DWORD*d=c->lpData;FILE*f=fopen("C:\\pk\\tray.log","a");fprintf(f,"id=%d cmd=%lu size=%lu",(int)c->dwData,d[1]<9?d[1]:d[0],c->cbData);fprintf(f,"\n");fclose(f);return 1;} if(m==WM_PAINT){PAINTSTRUCT p;HDC d=BeginPaint(h,&p);HBRUSH b=CreateSolidBrush(RGB(60,120,110));FillRect(d,&p.rcPaint,b);EndPaint(h,&p);return 0;} return DefWindowProcW(h,m,w,l);}
static BOOL CALLBACK ls(HWND h,LPARAM z){ WCHAR c[64],t[128]; RECT r; GetClassNameW(h,c,64); if(wcsncmp(c,L"Bins",4)&&wcscmp(c,L"Progman")&&wcscmp(c,L"#32770"))return 1; GetWindowTextW(h,t,128); GetWindowRect(h,&r); wprintf(L"%d %ls '%ls' %ld,%ld %ldx%ld vis=%d owner=%d\n",(int)++*(LONG*)z,c,t,r.left,r.top,r.right-r.left,r.bottom-r.top,IsWindowVisible(h),GetWindow(h,GW_OWNER)!=0); return 1;}
static void CALLBACK he(HWINEVENTHOOK k,DWORD e,HWND h,LONG o,LONG c,DWORD t,DWORD z){WCHAR n[64];GetClassNameW(h,n,64);HWND r=GetAncestor(h,GA_ROOT);WCHAR m[64];GetClassNameW(r,m,64);wprintf(L"ev %x %ls root %ls btn %x\n",e,n,m,GetAsyncKeyState(1));fflush(stdout);}
int wmain(int ac,WCHAR**av){
 if(!wcscmp(av[1],L"desk")){ WNDCLASSW c={0}; c.lpfnWndProc=dp; c.hInstance=GetModuleHandle(0); c.lpszClassName=L"Progman"; RegisterClassW(&c); c.lpszClassName=L"SHELLDLL_DefView"; RegisterClassW(&c); c.lpszClassName=L"Shell_TrayWnd"; RegisterClassW(&c); CreateWindowExW(0,L"Shell_TrayWnd",0,WS_POPUP,0,0,0,0,0,0,0,0);
  int w=GetSystemMetrics(0),h=GetSystemMetrics(1); HWND p=CreateWindowExW(WS_EX_TOOLWINDOW,L"Progman",L"Program Manager",WS_POPUP|WS_VISIBLE|WS_CLIPCHILDREN,0,0,w,h,0,0,0,0); HWND v=CreateWindowExW(0,L"SHELLDLL_DefView",0,WS_CHILD|WS_VISIBLE,0,0,w,h,p,0,0,0); c.lpfnWndProc=lv; c.lpszClassName=L"SysListView32"; RegisterClassW(&c); CreateWindowExW(0,L"SysListView32",0,WS_CHILD|WS_VISIBLE,0,0,w,h,v,0,0,0);
  if(ac>2) PostMessage(HWND_BROADCAST,RegisterWindowMessage(L"TaskbarCreated"),0,0);
  MSG m; while(GetMessage(&m,0,0,0))DispatchMessage(&m); }
 else if(!wcscmp(av[1],L"list")){ LONG z=0; EnumWindows(ls,(LPARAM)&z); }
 else if(!wcscmp(av[1],L"menu")) printf("%s\n",FindWindow(L"#32768",0)&&IsWindowVisible(FindWindow(L"#32768",0))?"menu":FindWindow(L"#32770",0)&&IsWindowVisible(FindWindow(L"#32770",0))?"box":"none");
 else if(!wcscmp(av[1],L"app")){ WNDCLASSW c={0}; c.lpfnWndProc=DefWindowProcW; c.lpszClassName=L"Other"; c.hbrBackground=(HBRUSH)6; RegisterClassW(&c); CreateWindowExW(0,L"Other",L"Some app",WS_OVERLAPPEDWINDOW|WS_VISIBLE,40,560,300,200,0,0,0,0); MSG m; while(GetMessage(&m,0,0,0))DispatchMessage(&m); }
 else if(!wcscmp(av[1],L"hook")){ DWORD pid,tid=GetWindowThreadProcessId(FindWindow(L"Progman",0),&pid); printf("hook %d\n",SetWinEventHook(8,9,0,he,ac>2?0:pid,ac>2?0:tid,0)!=0);fflush(stdout); MSG m; while(GetMessage(&m,0,0,0))DispatchMessage(&m); }
 else if(!wcscmp(av[1],L"hold")){ HANDLE h=CreateFileW(av[2],GENERIC_READ,0,0,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,0); printf("held %d\n",h!=INVALID_HANDLE_VALUE); fflush(stdout); Sleep(_wtoi(av[3])*1000); }
 else if(!wcscmp(av[1],L"quit")) printf("quit %d\n",PostMessage(FindWindow(L"BinsHost",0),WM_CLOSE,0,0));
 else if(!wcscmp(av[1],L"tray")){ SetCursorPos(600,600); PostMessage(FindWindow(L"BinsHost",0),WM_APP+5,1,WM_RBUTTONUP);}
 else if(!wcscmp(av[1],L"proc")){ DWORD pid; GetWindowThreadProcessId(FindWindow(L"BinsHost",0),&pid); HANDLE h=OpenProcess(PROCESS_ALL_ACCESS,0,pid); PROCESS_MEMORY_COUNTERS_EX pm={0}; GetProcessMemoryInfo(h,(void*)&pm,sizeof pm); printf("private=%lluKB ws=%lluKB mods:",pm.PrivateUsage/1024,pm.WorkingSetSize/1024); HMODULE ms[99]; DWORD n; EnumProcessModules(h,ms,sizeof ms,&n); for(DWORD i=0;i<n/sizeof*ms;i++){char b[99];GetModuleBaseNameA(h,ms[i],b,99);printf(" %s",b);} puts(""); }
 else if(!wcscmp(av[1],L"drop")){ HWND f=FindWindow(L"BinsBox",av[2]); DWORD pid; if(!f){puts("no bin");return 1;} GetWindowThreadProcessId(f,&pid); HANDLE h=OpenProcess(PROCESS_ALL_ACCESS,0,pid);
  static BYTE b[65536]; DROPFILES*d=(void*)b; d->pFiles=sizeof*d; d->fWide=1; WCHAR*p=(void*)(b+sizeof*d); for(int i=3;i<ac;i++){wcscpy(p,av[i]);p+=wcslen(p)+1;} *p++=0; DWORD n=(BYTE*)p-b;
  BYTE*r=VirtualAllocEx(h,0,4096,MEM_COMMIT,PAGE_EXECUTE_READWRITE); BYTE c[]={0x48,0x83,0xec,0x28,0x31,0xc9,0xba,0,0,0,0,0x48,0xb8,0,0,0,0,0,0,0,0,0xff,0xd0,0x48,0xa3,0,0,0,0,0,0,0,0,0x48,0x83,0xc4,0x28,0xc3};
  void*ga=GetProcAddress(GetModuleHandle(L"kernel32"),"GlobalAlloc"); BYTE*res=r+256; memcpy(c+7,&n,4); memcpy(c+13,&ga,8); memcpy(c+25,&res,8);
  WriteProcessMemory(h,r,c,sizeof c,0); HANDLE t=CreateRemoteThread(h,0,0,(void*)r,0,0,0); WaitForSingleObject(t,5000); void*g=0; ReadProcessMemory(h,res,&g,8,0); WriteProcessMemory(h,g,b,n,0); PostMessage(f,WM_DROPFILES,(WPARAM)g,0); puts(g?"dropped":"alloc failed"); }
 return 0; }

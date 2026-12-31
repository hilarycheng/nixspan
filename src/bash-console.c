/* Console entry for the adjacent Native interpreter. The shell owns
   parsing, editing, fork and exec. This process only brokers the terminal. */
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include "win32-launch.h"
#ifdef NX_NATIVE_FISH
#define SHELL_NAME "fish"
#define SHELL_PATH L"SHELL=/bin/fish"
#else
#define SHELL_NAME "bash"
#define SHELL_PATH L"SHELL=/bin/bash"
#endif

static int shell_pid;
static WCHAR line[32767];
static WCHAR environment[32767];
static size_t length,used;
static SRWLOCK controller_lock=SRWLOCK_INIT;
static Launch *controller;

/* The console callback can run concurrently with teardown. Only post the
   notification here. Native owns process handles and decides what to stop. */
static BOOL WINAPI control(DWORD event)
{
    if(event!=CTRL_C_EVENT && event!=CTRL_BREAK_EVENT) return FALSE;
    AcquireSRWLockShared(&controller_lock);
    if(controller) ns_console_interrupt(controller);
    ReleaseSRWLockShared(&controller_lock);
    return TRUE;
}

/* Native enforces foreground membership under its session lock. This
   launcher has a single foreground owner and no external job registry. */
int ns_foreground(int pid){return pid>0 && pid==shell_pid;}

static int emit(WCHAR c)
{
    if(length>=ARRAYSIZE(line)-1) return 0;
    line[length++]=c;
    return 1;
}

/* Inverse of rt_arguments. Quote all arguments, doubling trailing slashes. */
static int argument(const WCHAR *s)
{
    if((length && !emit(' ')) || !emit('"')) return 0;
    for(;;){
        size_t n=0;
        while(*s=='\\'){n++;s++;}
        if(!*s || *s=='"') n=n*2+(*s=='"');
        for(size_t i=0;i<n;i++) if(!emit('\\')) return 0;
        if(!*s) break;
        if(!emit(*s++)) return 0;
    }
    return emit('"');
}

static int variable(const WCHAR *s)
{
    size_t n=wcslen(s)+1;
    if(n>=ARRAYSIZE(environment)-used) return 0;
    wmemcpy(environment+used,s,n);
    used+=n;
    return 1;
}

/* Preserve the pane identity used to select a tmux session. Never
   forward the entire Windows environment into the Native shell. */
static int pane_settings(void)
{
    WCHAR server[272]=L"TMUX=",pane[45]=L"TMUX_PANE=";
    DWORD n=GetEnvironmentVariableW(L"TMUX",server+5,ARRAYSIZE(server)-5);
    if(!n || n>=ARRAYSIZE(server)-5 || server[5]!='/' || wcspbrk(server+5,L"\r\n")) return 1;
    n=GetEnvironmentVariableW(L"TMUX_PANE",pane+10,ARRAYSIZE(pane)-10);
    if(n<2 || n>=ARRAYSIZE(pane)-10 || pane[10]!='%') return 1;
    for(DWORD i=1;i<n;i++) if(pane[10+i]<'0' || pane[10+i]>'9') return 1;
    return variable(server) && variable(pane);
}

#ifdef NX_NATIVE_FISH
/* Keep the OS search path, loader settings and process credentials out of
   the shell. Forward explicit development settings as individual strings. */
static int fish_settings(void)
{
    static const WCHAR *const keys[]={
        L"GIT_",L"NX_",L"NIXSPAN_",L"OMF_",L"JAVA_HOME=",L"MAVEN_HOME=",L"NO_COLOR=",
        L"EDITOR=",L"VISUAL=",L"PAGER=",L"COLORTERM=",L"USER=",L"USERNAME="
    };
    LPWCH env=GetEnvironmentStringsW();
    if(!env) return 0;
    int ok=1;
    for(const WCHAR *s=env;ok && *s;s+=wcslen(s)+1){
        for(unsigned i=0;i<ARRAYSIZE(keys);i++){
            if(!wcsncmp(s,keys[i],wcslen(keys[i]))){
                ok=variable(s);
                break;
            }
        }
    }
    FreeEnvironmentStringsW(env);
    return ok;
}
#endif

static int settings(int interactive)
{
    WCHAR value[4096]=L"HOME=";
    DWORD n=GetCurrentDirectoryW(ARRAYSIZE(value)-5,value+5);
    if(n<3 || n>=ARRAYSIZE(value)-5 || value[6]!=':' || value[7]!='\\') return 0;
    WCHAR drive=value[5]|32;
    if(drive<'a' || drive>'z') return 0;
    value[5]='/';
    value[6]=drive;
    for(size_t i=7;i<5+(size_t)n;i++) if(value[i]=='\\') value[i]='/';
    if(*ns_home() && wcscpy_s(value+5,ARRAYSIZE(value)-5,ns_home())) return 0;
    if(!variable(value) || !variable(L"PATH=/bin") || !variable(L"LANG=C.UTF-8") ||
       !variable(SHELL_PATH) || !pane_settings()) return 0;
    WCHAR term[32];
    DWORD size=GetEnvironmentVariableW(L"TERM",term,ARRAYSIZE(term));
    int dumb=size==4 && !wcscmp(term,L"dumb");
    if(!variable(dumb?L"TERM=dumb":L"TERM=xterm-256color")) return 0;
#ifdef NX_NATIVE_FISH
    (void)interactive;
    return variable(L"TMPDIR=/tmp") && fish_settings();
#else
    if(!variable(L"HISTFILE=") || !variable(L"INPUTRC=/dev/null")) return 0;
    if(!interactive) return 1;
    if(!dumb && !variable(L"TERMCAP=xterm-256color|xterm:am:xn:co#80:li#24:it#8:"
                           L"cr=^M:le=^H:nd=\\E[C:up=\\E[A:do=^J:ce=\\E[K:cd=\\E[J:"
                           L"cl=\\E[H\\E[2J:dc=\\E[P:ku=\\E[A:kd=\\E[B:kr=\\E[C:kl=\\E[D:"
                           L"kh=\\E[H:@7=\\E[F:kD=\\E[3~:so=\\E[7m:se=\\E[27m:")) return 0;
    if(dumb || GetEnvironmentVariableW(L"NO_COLOR",NULL,0))
        return variable(L"NO_COLOR=1") && variable(L"PS1=bash-\\v \\w $ ");
    return variable(L"CLICOLOR=1") &&
           variable(L"PS1=\\[\\e[1;32m\\]bash-\\v\\[\\e[0m\\] \\[\\e[36m\\]\\w\\[\\e[0m\\] $ ");
#endif
}

static ULONG endpoint(HANDLE h,int index,DWORD *mode)
{
    if(GetConsoleMode(h,mode)) return NS_INPUT+(ULONG)index;
    DWORD kind=GetFileType(h);
    if(kind==FILE_TYPE_PIPE) return NS_STREAM_IN+(ULONG)index;
    if(kind==FILE_TYPE_CHAR || kind==FILE_TYPE_DISK) return index?NS_WRITE_FILE:NS_READ_FILE;
    return NS_CLOSED;
}

int wmain(int argc,WCHAR **argv)
{
    if(!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)) return 125;
    if(ns_session()<0) return 125;
#ifdef NX_NATIVE_FISH
    int interactive=1;
#else
    int interactive=argc==1 || (argc==2 && !wcscmp(argv[1],L"-i"));
    if(!interactive && !((argc==3 && !wcscmp(argv[1],L"-c")) ||
       (argc==2 && (argv[1][0]!='-' || !wcscmp(argv[1],L"--version"))))){
        fputs("Usage: bash [-i | --version | -c command | script]\n",stderr);
        return 2;
    }
#endif
    HANDLE h[]={GetStdHandle(STD_INPUT_HANDLE),GetStdHandle(STD_OUTPUT_HANDLE),GetStdHandle(STD_ERROR_HANDLE)};
    ULONG kind[3];
    DWORD mode[3]={0};
    for(int i=0;i<3;i++){
        kind[i]=endpoint(h[i],i,&mode[i]);
        /* Win32 redirection supplies inheritable disk handles. The launcher
           passes them explicitly and must not leak them to later children. */
        if((kind[i]==NS_READ_FILE || kind[i]==NS_WRITE_FILE) &&
           GetFileType(h[i])==FILE_TYPE_DISK &&
           !SetHandleInformation(h[i],HANDLE_FLAG_INHERIT,0)) return 125;
#ifdef NX_NATIVE_FISH
        if(!kind[i]) return 2;
        if(kind[i]>NS_ERROR) interactive=0;
#else
        if(!kind[i] || (interactive && kind[i]>NS_ERROR)){
            fputs("bash: interactive use needs a console on all three streams\n",stderr);
            return 2;
        }
#endif
    }
#ifdef NX_NATIVE_FISH
    if(!argument(L"fish") || !settings(interactive)) return 125;
    for(int i=1;i<argc;i++) if(!argument(argv[i])) return 2;
    Launch *child=ns_prepare_fish(line,environment,kind,h,&shell_pid);
#else
    if(!argument(L"bash") || !argument(L"--noprofile") || (!*ns_home() && !argument(L"--norc")) ||
       !settings(interactive)) return 125;
    if(interactive){
        if(!argument(L"-i")) return 125;
    }else for(int i=1;i<argc;i++) if(!argument(argv[i])) return 2;
    Launch *child=ns_prepare_shell(line,environment,kind,h,&shell_pid);
#endif
    if(!child){fputs(SHELL_NAME ": Native launch refused\n",stderr);return 125;}
    DWORD code=125;
    if(interactive){
        if(!ns_arm_interrupt(child)) goto done;
        controller=child;
        if(!SetConsoleCtrlHandler(control,TRUE)) goto done;
        /* An SSH or process-group launcher can leave Ctrl+C ignored even
           after registration. Re-enable it only for the interactive owner. */
        if(!SetConsoleCtrlHandler(NULL,FALSE)) goto done;
        DWORD vt=ENABLE_PROCESSED_OUTPUT|ENABLE_VIRTUAL_TERMINAL_PROCESSING;
        if(!SetConsoleMode(h[1],mode[1]|vt) || !SetConsoleMode(h[2],mode[2]|vt)) goto done;
    }
    if(ns_resume(child,shell_pid)) code=ns_wait(child);
done:
    if(controller){
        SetConsoleCtrlHandler(control,FALSE);
        AcquireSRWLockExclusive(&controller_lock);
        controller=NULL;
        ReleaseSRWLockExclusive(&controller_lock);
    }
    ns_release(child);
    if(interactive){
        for(int i=2;i>=1;i--) if(!SetConsoleMode(h[i],mode[i])) code=125;
    }
    if(code>255){
        fprintf(stderr,SHELL_NAME ": Native process exited with status 0x%08lx\n",code);
        return 125;
    }
    return (int)code;
}

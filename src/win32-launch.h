#pragma once
#include "launch.h"
typedef struct Launch Launch;
int ns_session(void);
const WCHAR *ns_home(void);
Launch *ns_prepare_windows(const WCHAR *,int,WCHAR *,WCHAR *,const ULONG [3],const HANDLE [3],int *);
Launch *ns_prepare_shell(const WCHAR *,WCHAR *,const ULONG [3],const HANDLE [3],int *);
BOOL ns_arm_interrupt(Launch *);
void ns_console_interrupt(Launch *);
void ns_release(Launch *);
int ns_resume(Launch *,int);
DWORD ns_wait(Launch *);
int ns_foreground(int);

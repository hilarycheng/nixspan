#pragma once
#include "core/warm.h"
typedef struct Launch Launch;
int ns_session(void);
typedef struct WarmSlot WarmSlot;
Launch *ns_prewarm(const WCHAR *);
WarmSlot *ns_queue_warm(const WCHAR *);
Launch *ns_take_warm(WarmSlot *);
int ns_bind_warm(Launch *,const WCHAR *const [],const WCHAR *const [],const WCHAR *,const NsFd *,size_t);
const WCHAR *ns_home(void);
Launch *ns_prepare_windows(const WCHAR *,int,WCHAR *,WCHAR *,const ULONG [3],const HANDLE [3],int *);
Launch *ns_prepare_fish(const WCHAR *,WCHAR *,const ULONG [3],const HANDLE [3],int *);
Launch *ns_prepare_shell(const WCHAR *,WCHAR *,const ULONG [3],const HANDLE [3],int *);
BOOL ns_arm_interrupt(Launch *);
void ns_console_interrupt(Launch *);
void ns_release(Launch *);
int ns_resume(Launch *,int);
DWORD ns_wait(Launch *);
int ns_foreground(int);

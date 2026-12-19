#pragma once
#include "../win32-launch.h"

/* The console monitor owns every slot. No new thread runs inside Native. */
typedef struct ClientHost ClientHost;
enum { CLIENT_SLOTS=8, CLIENT_WAITS=2*CLIENT_SLOTS };
BOOL client_host_key(ClientKey *);
ClientHost *client_host_open(HANDLE,ULONG,HANDLE [3],const ClientKey *);
void client_host_close(ClientHost *);
DWORD client_host_collect(ClientHost *,HANDLE *);
BOOL client_host_step(ClientHost *,HANDLE);
BOOL client_host_request(const ClientHost *,unsigned,const ClientRequest *,DWORD);
BOOL ns_native_adapter(const WCHAR *);
Launch *ns_start_client(const WCHAR *,ClientRequest *,WCHAR *,const HANDLE [3]);
HANDLE ns_process(const Launch *);

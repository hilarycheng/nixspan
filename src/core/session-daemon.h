#pragma once
#include <stdint.h>

typedef struct NxDaemon NxDaemon;
enum { NX_WORKER_KIB=8192, NX_PARENT_HANDLES=32 };
typedef enum { NX_TRUE=1, NX_DATE, NX_LS, NX_UTILITY } NxCommand;
typedef enum { NX_CLOSED, NX_GRANTED, NX_MISS, NX_BUSY, NX_DENIED } NxDecision;
typedef struct {
    uint32_t session[4];
    uint32_t command,id;
} NxTicket;

NxDaemon *nx_daemon_open(void);
void nx_daemon_close(NxDaemon *);
int nx_daemon_share(NxDaemon *);
void nx_daemon_retain(NxDaemon *);
void nx_daemon_release(NxDaemon *);
NxDecision nx_reserve(NxDaemon *,NxCommand,uint32_t,uint32_t,NxTicket *);
NxDecision nx_ready(NxDaemon *,const NxTicket *);
NxDecision nx_claim(NxDaemon *,NxCommand,NxTicket *);
NxDecision nx_consume(NxDaemon *,const NxTicket *);
NxDecision nx_retire(NxDaemon *,const NxTicket *);

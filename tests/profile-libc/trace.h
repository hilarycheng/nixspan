#pragma once
typedef unsigned long long NxTick;
typedef struct NxSpan {
    struct NxSpan *parent;
    NxTick start, nested, calls;
    unsigned id;
} NxSpan;
void nx_enter(NxSpan *, unsigned);
void nx_leave(NxSpan *);
void nx_start(void);
void nx_command(int, char **);
void nx_dump(void);
#define NX_SPAN(n) NxSpan nx_span __attribute__((cleanup(nx_leave))); nx_enter(&nx_span,n)
#define NX_NT(n,fn,...) __extension__ ({ NX_SPAN(n); fn(__VA_ARGS__); })

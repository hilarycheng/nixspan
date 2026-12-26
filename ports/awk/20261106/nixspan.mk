include makefile

CC = clang.exe --driver-mode=cl --target=x86_64-pc-windows-msvc
CFLAGS = /nologo /TC /std:c17 /O2 /W3 /utf-8 /GS /guard:cf /sdl /MT /Gy \
         /D_CRT_SECURE_NO_WARNINGS /D_CRT_NONSTDC_NO_WARNINGS /DHAS_ISBLANK \
         /D_WIN32_WINNT=0x0A00 /I"$(NX_PORT)" /I"$(NX_SDK)" /FI"$(NX_SRC)/hosted.h"

nixspan-objs: awkgram.tab.o $(OFILES)

%.o: %.c
	$(CC) $(CFLAGS) /c /Fo"$@" "$<"

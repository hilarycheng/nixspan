# Only these helpers are dependencies of the selected commands.
override LIBUTILOBJ = $(addprefix libutil/,$(addsuffix .o, \
    eprintf fshut putword concat writeall mkdirp strlcpy ealloc recurse \
    strtonum strlcat strsep memmem linecmp getlines parseoffset eregcomp strcasestr \
    rm cp enmasse unescape fnck md5 sha256 crypt))

include Makefile

CC = clang.exe --driver-mode=cl --target=x86_64-pc-windows-msvc
AR = llvm-ar.exe
ARFLAGS = rcs
RANLIB = llvm-ranlib.exe
CFLAGS = /nologo /TC /std:c17 /O2 /W4 /WX /utf-8 /GS /guard:cf /sdl /MT \
         /clang:-fno-builtin /clang:-Wno-unused-but-set-parameter /clang:-Wno-deprecated \
         /DNATIVE /D_WIN32_WINNT=0x0A00 /DWIN32_LEAN_AND_MEAN /DUNICODE /D_UNICODE \
         /I"$(NX_PORT)" /I"$(NX_SDK)" /I. /Ilibutil /FI"$(NX_FATAL)" \
         /DPATH_MAX=12288 /DNAME_MAX=255 /DSSIZE_MAX=LLONG_MAX /D_POSIX_NAME_MAX=14 /D_POSIX_PATH_MAX=256
rm.o: CFLAGS += /Dmain=upstream_rm
ls.o: CFLAGS += /clang:-Wno-sign-compare /clang:-Wno-unused-but-set-global \
               /Dreaddir=ls_readdir /Dgetcwd=ls_getcwd /Dchdir=ls_chdir
find.o: CFLAGS += /clang:-Wno-unused-parameter /Dopendir=find_opendir /Dclosedir=find_closedir /Dweprintf=eprintf
sed.o: CFLAGS += /clang:-Wno-unused-parameter /clang:-Wno-sign-compare
tail.o paste.o sort.o libutil/enmasse.o: CFLAGS += /clang:-Wno-sign-compare
libutil/crypt.o: CFLAGS += /clang:-Wno-sign-compare
libutil/rm.o: CFLAGS += /clang:-Wno-unused-parameter
libutil/unescape.o: CFLAGS += /J
libutil/fnck.o: CFLAGS += /Dfnck=upstream_fnck

# CPython's generated object lists and built-in module table come from
# Makefile.pre.in, Modules/Setup*.in and the upstream makesetup script.
include nx.mk
FLAGS = -U_MSC_VER -fgnuc-version=4.2.1 -O2 -std=gnu17 -DNDEBUG -DPy_BUILD_CORE \
        -Dthread_local= -fno-strict-aliasing -fwrapv -I$(port) -IModules/expat \
        -IModules/_hacl/include -IModules/_hacl -IInclude -IInclude/internal \
        -IInclude/internal/mimalloc -I. -I$(root)/build/libm/include \
        -I$(root)/build/libarchive/include -I$(root)/build/bzip2
LIBS = -L$(root)/build/libm -lm $(root)/build/libarchive/zlib.lib \
       $(root)/build/bzip2/bz2.lib $(root)/build/openssl-socket/libssl.a \
       $(root)/build/openssl-socket/libcrypto.a $(root)/build/sqlite/libsqlite3.a \
       $(root)/build/newt/newt.lib $(root)/build/slang/slang.lib $(root)/build/ncurses/ncursesw.lib

snack.o: $(root)/build/newt/snack.c
	@$(CC) $(FLAGS) -I$(root)/ports/newt/0.52.25 -I$(root)/build/slang -D__unix__ -c $< -o $@

Python/getplatform.o: FLAGS += -DPLATFORM='"nixspan"'
Python/sysmodule.o: FLAGS += -DABIFLAGS='""' -DMULTIARCH='"x86_64-nixspan"'
Modules/getpath.o: FLAGS += -DPYTHONPATH='""' -DPREFIX='"/usr"' -DEXEC_PREFIX='"/usr"' \
    -DVERSION='"3.14"' -DVPATH='""' -DPLATLIBDIR='"lib"' -DPYTHONFRAMEWORK='""'
Modules/selectmodule.o: FLAGS += -include sys/select.h
Modules/expat/%.o: FLAGS += -DXML_STATIC -DHAVE_EXPAT_CONFIG_H
Modules/pyexpat.o Modules/_elementtree.o: FLAGS += -DXML_STATIC
Modules/_decimal/%.o: FLAGS += -IModules/_decimal/libmpdec -DCONFIG_64=1 -DANSI=1
Modules/_decimal/libmpdec/mpdecimal.o: FLAGS += -Dinline=
Modules/_ssl.o Modules/_hashopenssl.o: FLAGS += -I$(root)/include/sync -I$(root)/build/openssl-socket/include
Modules/mmapmodule.o: FLAGS += -DHAVE_SYSCONF=1
Modules/_cursesmodule.o: FLAGS += -I$(root)/build/ncurses/include -DNCURSES_WIDECHAR=1
Modules/_sqlite/%.o: FLAGS += -I$(root)/build/sqlite -DSQLITE_OMIT_LOAD_EXTENSION

%.o: %.c
	@$(CC) $(FLAGS) -c $< -o $@
python.exe: $(OBJECTS)
	NIXSPAN_TOOL_MODULES=1 $(CC) $(FLAGS) $(OBJECTS) $(LIBS) -o $@

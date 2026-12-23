"""Generate target headers from the pinned gnulib templates."""
import re
import sys
from pathlib import Path

g, gen = map(Path, sys.argv[1:])
gen.mkdir(exist_ok=False)


def header(n,data):
    file = gen/n
    file.write_text(data, encoding='utf-8', newline='\n')


conf = (g/'lib/config.hin').read_text(encoding='utf-8')
header('config.h','#pragma once\n'+re.sub(r'^#undef \w+.*','',conf,flags=re.M)+'\n#include <nx-config.h>\n')
(gen/'malloc').mkdir(exist_ok=True)
header('malloc/scratch_buffer.gl.h',re.sub(r'^.*libc_hidden_proto.*$', '',(g/'lib/malloc/scratch_buffer.h').read_text(encoding='utf-8').replace('__always_inline','inline _GL_ATTRIBUTE_ALWAYS_INLINE').replace('__glibc_likely','_GL_LIKELY').replace('__glibc_unlikely','_GL_UNLIKELY'),flags=re.M))
header('obstack.h',(g/'lib/obstack.in.h').read_text(encoding='utf-8').replace('@SMALL_PTRDIFF_T@','0').replace('@REPLACE_OBSTACK@','0'))
header('fts.h',(g/'lib/fts_.h').read_text(encoding='utf-8'))
header('version.h','#define Version "9.7"\n')
header('configmake.h','#define LOCALEDIR "/usr/share/locale"\n#define BINDIR "/bin"\n')
header('getopt.h',(g/'lib/getopt.in.h').read_text(encoding='utf-8').replace('@GUARD_PREFIX@','NX').replace('@PRAGMA_SYSTEM_HEADER@','').replace('@PRAGMA_COLUMNS@','').replace('@HAVE_GETOPT_H@','0').replace('/* The definition of _GL_ARG_NONNULL is copied here.  */', (g/'lib/arg-nonnull.h').read_text(encoding='utf-8')))
header('getopt-cdefs.h',(g/'lib/getopt-cdefs.in.h').read_text(encoding='utf-8').replace('@HAVE_SYS_CDEFS_H@','0'))
header('alloca.h','#define alloca __builtin_alloca\n')
header('error.h',re.sub(r'@[A-Z_0-9]+@','0',(g/'lib/error.in.h').read_text(encoding='utf-8').replace('@GUARD_PREFIX@','NX')))

(gen/'selinux').mkdir()
for name in ('selinux', 'label', 'context'):
    template = (g/'lib'/f'se-{name}.in.h').read_text(encoding='utf-8')
    header(f'selinux/{name}.h',
           template.replace('@PRAGMA_SYSTEM_HEADER@', '').replace('@PRAGMA_COLUMNS@', '')
           .replace('@USE_SELINUX_SELINUX_H@', '0').replace('@GUARD_PREFIX@', 'NX'))

ptext=(g/'lib/pthread.in.h').read_text(encoding='utf-8').replace('@GUARD_PREFIX@','NX').replace('@PRAGMA_SYSTEM_HEADER@','').replace('@PRAGMA_COLUMNS@','')
for name in ('THREAD','COND','MUTEX'):
    ptext=ptext.replace('@GNULIB_PTHREAD_'+name+'@','1')
header('pthread.h',re.sub(r'@[A-Z_0-9]+@','0',ptext))
for name in ('unitypes','unistr'):
    header(name+'.h', (g/'lib'/(name+'.in.h')).read_text(encoding='utf-8'))

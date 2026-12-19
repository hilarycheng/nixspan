# netopen.c uses these declarations even on targets without socket redirection.
# Give the fallback the same Bash headers without enabling network support.
netopen.o: private ADDON_CFLAGS += -include config.h -include bashintl.h -include error.h

# shell.c expects a third argument. crt0 supplies the ISO C argument pair.
shell.o: private ADDON_CFLAGS += -Dmain=nx_main_envp

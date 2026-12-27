# The generated headers must precede direct program targets in a partial build.
.PHONY: nx-headers nx-data
nx-headers: $(BUILT_SOURCES)
nx-data: $(devutf8font_DATA) $(devasciifont_DATA) $(nodist_tmac_DATA)
	mkdir -p "$(NX_DATA)/font/devutf8" "$(NX_DATA)/font/devascii" "$(NX_DATA)/tmac/mdoc"
	cp $(devutf8font_DATA) "$(NX_DATA)/font/devutf8/"
	cp $(devasciifont_DATA) "$(NX_DATA)/font/devascii/"
	cp tmac/*.tmac tmac/hyphen.* tmac/hyphenex.* tmac/troffrc tmac/troffrc-end tmac/eqnrc $(dist_localtmac_DATA) "$(NX_DATA)/tmac/"
	cp $(dist_mdoc_DATA) "$(NX_DATA)/tmac/mdoc/"

.PHONY: nx-man
nx-man: src/roff/groff/groff.1 src/roff/troff/troff.1 src/devices/grotty/grotty.1 \
        src/preproc/tbl/tbl.1 src/preproc/preconv/preconv.1 src/preproc/eqn/eqn.1 src/preproc/pic/pic.1 src/preproc/soelim/soelim.1

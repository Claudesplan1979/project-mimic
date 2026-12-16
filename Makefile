# PROJECT MIMIC build
#   make          C core library, C console, Pascal hub (if fpc is present), tests
#   make test     run the experimental test battery
CC      ?= cc
CFLAGS  ?= -O2 -std=gnu99 -Wall -Wextra -Wno-unused-parameter
FPC     ?= fpc
CORE     = core/mm_util.o core/mm_brain.o core/mm_memory.o core/mm_mind.o core/mm_store.o

all: bin/libmimic.a bin/mimic bin/test_mimic hub

bin:
	mkdir -p bin

core/%.o: core/%.c core/mm_internal.h core/mimic.h
	$(CC) $(CFLAGS) -fPIC -c $< -o $@

bin/libmimic.a: $(CORE) | bin
	ar rcs $@ $(CORE)

bin/mimic: core/mm_cli.c bin/libmimic.a
	$(CC) $(CFLAGS) $< -Lbin -lmimic -lm -o $@

bin/test_mimic: tests/test_mimic.c bin/libmimic.a
	$(CC) $(CFLAGS) -Icore $< -Lbin -lmimic -lm -o $@

hub: bin/libmimic.a
	@if command -v $(FPC) >/dev/null 2>&1; then \
	  mkdir -p bin/pas && $(FPC) -O2 -Mobjfpc -Fubin -FUbin/pas -Fl$(CURDIR)/bin -obin/mimichub hub/mimichub.pas >bin/pas/build.log 2>&1 \
	  && echo "built bin/mimichub (Pascal control hub)" \
	  || { cat bin/pas/build.log; exit 1; }; \
	else echo "fpc not found: Pascal hub skipped (bin/mimic console still available)"; fi

test: bin/test_mimic
	./bin/test_mimic

clean:
	rm -rf bin core/*.o

.PHONY: all hub test clean

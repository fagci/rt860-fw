LEGACY_MAKEFILES := $(wildcard info/legacy/*/Makefile)
LEGACY_DIRS := $(dir $(LEGACY_MAKEFILES))

all:
	$(MAKE) -C src

legacy:
	@set -e; for d in $(LEGACY_DIRS); do echo "== $$d"; $(MAKE) -C $$d; done

clean:
	$(MAKE) -C src clean
	@set -e; for d in $(LEGACY_DIRS); do $(MAKE) -C $$d clean; done

.PHONY: all legacy clean

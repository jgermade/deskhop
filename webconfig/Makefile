# Config page: make (render + disk image), make test (browser test against simulated boards)
all: render disk

render:
	python3 -B render.py

disk: render
	../disk/create.sh

test: render
	$(MAKE) -C ../test tool
	node test/e2e.mjs config.htm
	node test/e2e.mjs config-unpacked.htm

.PHONY: all render disk test

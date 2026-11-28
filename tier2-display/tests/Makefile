# Tier 2 host tests: both panel init sequences turn into blobs the kernel
# driver can consume (mkpanelbin.py re-parses its own output).
.PHONY: check clean
check:
	mkdir -p build
	python3 ../blackhand-panel/mkpanelbin.py ../blackhand-panel/panel.txt build/panel.bin
	python3 ../blackhand-panel/mkpanelbin.py ../blackhand-panel/panel-nv3030b.txt build/nv3030b.bin

clean:
	rm -rf build

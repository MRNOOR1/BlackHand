# Tier 2 host tests:
# - both panel init sequences turn into blobs the kernel driver can consume
#   (mkpanelbin.py re-parses its own output)
# - fbfill fills a fake 240x280 XRGB8888 framebuffer (stride 960) completely,
#   in the right byte order, and rejects an unknown colour
FILL = FB=build/fb SYS=build/sys sh ../overlay/usr/bin/fbfill

.PHONY: check clean
check:
	mkdir -p build/sys
	python3 ../blackhand-panel/mkpanelbin.py ../blackhand-panel/panel.txt build/panel.bin
	python3 ../blackhand-panel/mkpanelbin.py ../blackhand-panel/panel-nv3030b.txt build/nv3030b.bin
	echo 960 > build/sys/stride; echo 240,280 > build/sys/virtual_size; echo 32 > build/sys/bits_per_pixel
	: > build/fb; $(FILL) 0B0C0D
	test "$$(wc -c < build/fb)" -eq 268800
	test "$$(od -An -tx1 -N4 build/fb | tr -d ' ')" = 0d0c0b00
	test "$$(od -An -tx1 -j268796 build/fb | tr -d ' ')" = 0d0c0b00
	! $(FILL) purple 2> /dev/null
	@echo "PASS: panel blobs, fbfill"

clean:
	rm -rf build

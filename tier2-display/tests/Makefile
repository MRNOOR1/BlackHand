# Tier 2 host tests:
# - both panel init sequences turn into blobs the kernel driver can consume
#   (mkpanelbin.py re-parses its own output)
# - fbfill fills 32-bpp and 16-bpp framebuffers completely in the right byte
#   order, handles named colours, rejects unknown colour/bpp, leaves no tmp files
# - tmux.conf disables Ctrl-b bindings; bh-session supervises crashing commands
#   with bounded backoff + log capture and falls back on unknown TERM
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
	sh fbfill.sh
	sh session.sh
	@echo "PASS: panel blobs, fbfill, tmux.conf, bh-session"

clean:
	rm -rf build

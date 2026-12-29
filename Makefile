# Black Hand OS. Tiers stack: building TIER=N includes tiers 0..N.
#
#   make image TIER=N              image with tiers 0..N -> output/tierN-sdcard.img
#   make test TIER=N               host tests for tiers 0..N, in the build container (Linux, like the device)
#   make update TIER=N HOST=ip     the last image over Wi-Fi; a version that fails goes back to the old one
#   make device-test TIER=N HOST=ip  on-device checks for tiers 1..N over SSH
#   make shell                     shell in the build container
#
# Wi-Fi credentials: tier1-boot/wifi.env (see tier1-boot/README.md).

TIER ?= 1
IMAGE = blackhand-buildroot
DOCKER_RUN = docker run --rm \
	-v blackhand-cache:/work/cache \
	-v "$(CURDIR)":/work/blackhand \
	-e BLACKHAND_WIFI_SSID -e BLACKHAND_WIFI_PSK \
	$(IMAGE)
TIER_DIRS = $(foreach t,$(shell seq 0 $(TIER)),$(wildcard tier$(t)-*))

.PHONY: image update test device-test shell docker
image: docker
	$(DOCKER_RUN) tier0-build/build.sh $(TIER)

# Two streams into the slot that isn't running, a restart, then `keep` once the
# new version answers over SSH (tier1-boot/overlay/usr/bin/bh-update).
BOOT_ID = ssh -o ConnectTimeout=5 root@$(HOST) cat /proc/sys/kernel/random/boot_id
IMAGES = /work/cache/output-tier$(TIER)/images
update: docker
	@test -n "$(HOST)" || { echo "usage: make update TIER=N HOST=<device ip>"; exit 2; }
	@set -e; old=$$($(BOOT_ID)); \
	echo ">>> sending the kernel"; \
	$(DOCKER_RUN) sh -ec 'mkdir /tmp/new; cd $(IMAGES); \
		cp -r Image bcm2711-rpi-cm4.dtb overlays cmdline.txt /tmp/new; cp config.txt /tmp/new/config.new; \
		cd /tmp/new; find * -type f -exec md5sum {} + > /tmp/SUMS; tar -cf - * -C /tmp SUMS' | \
		ssh root@$(HOST) bh-update boot; \
	echo ">>> sending the root filesystem"; \
	sum=$$($(DOCKER_RUN) sh -c 'md5sum < $(IMAGES)/rootfs.ext2'); \
	$(DOCKER_RUN) gzip -1c $(IMAGES)/rootfs.ext2 | ssh root@$(HOST) bh-update root $${sum%% *}; \
	echo ">>> waiting for the phone (up to 5 minutes)"; \
	for i in $$(seq 60); do \
		sleep 5; new=$$($(BOOT_ID) 2>/dev/null) || continue; \
		[ "$$new" = "$$old" ] || exec ssh root@$(HOST) bh-update keep; \
	done; echo "no answer: a restart goes back to the old version"; exit 1

test: docker
	@$(DOCKER_RUN) sh -ec 'for d in $(TIER_DIRS); do \
		[ -f $$d/tests/Makefile ] || continue; \
		echo "== $$d"; make -s -C $$d/tests clean check; \
	done'

device-test:
	@test -n "$(HOST)" || { echo "usage: make device-test TIER=N HOST=<device ip>"; exit 2; }
	@fail=0; for d in $(TIER_DIRS); do \
		[ -f $$d/tests/device.sh ] || continue; \
		ssh root@$(HOST) sh -s < $$d/tests/device.sh || fail=1; \
	done; exit $$fail

shell: docker
	docker run --rm -it -v blackhand-cache:/work/cache -v "$(CURDIR)":/work/blackhand $(IMAGE) bash

docker:
	@docker build -q -t $(IMAGE) tier0-build > /dev/null

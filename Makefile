# Builds chlorine-creport and the Chlorine app, and lays out what goes on the SD card in build/sd.
# Both parts carry this version; built on their own, they are "dev".
export CHLORINE_VERSION := 1.3.1

all:
	$(MAKE) -C chlorine-creport
	$(MAKE) -C chlorine-nro
	mkdir -p build/sd/switch
	cp -R chlorine-creport/build/sd/kaihen build/sd/
	cp chlorine-nro/chlorine.nro build/sd/switch/

# build/release has the files for a GitHub release: the app, and hpak's package.json with this version. The changelog in
# hpak.json starts with the version, so an old one stops the release.
release: all
	@grep -qF '"changelog": "$(CHLORINE_VERSION): ' hpak.json || \
	    { echo "Update the changelog in hpak.json for $(CHLORINE_VERSION)"; exit 1; }
	rm -rf build/release
	mkdir -p build/release
	cp build/sd/switch/chlorine.nro build/release/
	sed 's/@VERSION@/$(CHLORINE_VERSION)/' hpak.json > build/release/package.json

clean:
	$(MAKE) -C chlorine-creport clean
	$(MAKE) -C chlorine-nro clean
	rm -rf build

.PHONY: all release clean

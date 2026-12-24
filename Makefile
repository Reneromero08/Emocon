.PHONY: build test run build-data install-bridge clean build-blood test-blood

build build-blood:
	PATH="$(HOME)/.blood/bin:$(PATH)" blood build -o emocon-blood

test test-blood:
	PATH="$(HOME)/.blood/bin:$(PATH)" blood check && PATH="$(HOME)/.blood/bin:$(PATH)" blood test && python3 tools/verify_fonts.py

run: build
	./emocon-blood

build-data:
	python3 tools/build_emoji.py && python3 tools/enrich_panels.py

install-bridge:
	mkdir -p "$(HOME)/.local/share/gnome-shell/extensions/emocon-bridge@emocon"
	cp -r gnome-extension/emocon-bridge@emocon/* "$(HOME)/.local/share/gnome-shell/extensions/emocon-bridge@emocon/"
	gnome-extensions enable emocon-bridge@emocon || true

clean:
	rm -rf .blood emocon-blood

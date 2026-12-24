.PHONY: build test test-ui run build-data install-bridge clean build-blood test-blood

build build-blood:
	PATH="$(HOME)/.blood/bin:$(PATH)" blood build -o emocon-blood

test test-blood:
	PATH="$(HOME)/.blood/bin:$(PATH)" blood check && PATH="$(HOME)/.blood/bin:$(PATH)" blood test

test-ui: build
	xvfb-run -a -s "-screen 0 1920x2160x24" ./emocon-blood --verify-ui

run: build
	./emocon-blood

build-data: build
	./emocon-blood --build-data

install-bridge:
	mkdir -p "$(HOME)/.local/share/gnome-shell/extensions/emocon-bridge@emocon"
	cp -r gnome-extension/emocon-bridge@emocon/* "$(HOME)/.local/share/gnome-shell/extensions/emocon-bridge@emocon/"
	gnome-extensions enable emocon-bridge@emocon || true

clean:
	rm -rf .blood emocon-blood

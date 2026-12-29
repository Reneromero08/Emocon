.PHONY: build test test-ui check-repo run build-data install-bridge clean build-blood test-blood

build build-blood:
	PATH="$(HOME)/.blood/bin:$(PATH)" blood build -o emocon-blood

test test-blood: build
	@[ -f data/emoji.json ] || ./emocon-blood --build-data
	PATH="$(HOME)/.blood/bin:$(PATH)" blood check && PATH="$(HOME)/.blood/bin:$(PATH)" blood test

check-repo: build
	./emocon-blood --check-repo

test-ui: build
	@[ -f data/emoji.json ] || ./emocon-blood --build-data
	@bash -c 'set -euo pipefail; F=$$(mktemp); Xvfb -displayfd 3 -screen 0 1920x2160x24 -nolisten tcp 3>"$$F" >/dev/null 2>&1 & XPID=$$!; trap "kill $$XPID 2>/dev/null || true; rm -f \"$$F\"" EXIT; for _ in $$(seq 1 60); do [ -s "$$F" ] && break; sleep 0.05; done; DISPLAY=":$$(cat "$$F")" ./emocon-blood --verify-ui'

run: build
	@[ -f data/emoji.json ] || ./emocon-blood --build-data
	./emocon-blood

build-data: build
	./emocon-blood --build-data

install-bridge:
	mkdir -p "$(HOME)/.local/share/gnome-shell/extensions/emocon-bridge@emocon"
	cp -r gnome-extension/emocon-bridge@emocon/* "$(HOME)/.local/share/gnome-shell/extensions/emocon-bridge@emocon/"
	gnome-extensions enable emocon-bridge@emocon || true

clean:
	rm -rf .blood emocon-blood

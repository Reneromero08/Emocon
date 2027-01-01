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
	@bash -c 'set -euo pipefail; \
		runtime=$$(mktemp -d); F="$$runtime/display"; \
		Xvfb -displayfd 3 -screen 0 1920x2160x24 -nolisten tcp 3>"$$F" >/dev/null 2>&1 & XPID=$$!; \
		cleanup() { kill "$$XPID" 2>/dev/null || true; wait "$$XPID" 2>/dev/null || true; rm -rf -- "$$runtime"; }; \
		trap cleanup EXIT; \
		for _ in $$(seq 1 60); do [ -s "$$F" ] && break; sleep 0.05; done; \
		[[ $$(cat "$$F") =~ ^[0-9]+$$ ]] && kill -0 "$$XPID" || exit 1; \
		export XDG_RUNTIME_DIR="$$runtime" TMPDIR="$$runtime" GTK_A11Y=none GDK_BACKEND=x11; \
		env -u WAYLAND_DISPLAY -u DBUS_SESSION_BUS_ADDRESS -u IBUS_ADDRESS -u XMODIFIERS -u GTK_IM_MODULE -u QT_IM_MODULE EMOCON_NO_DELIVER=1 DISPLAY=":$$(cat "$$F")" ./emocon-blood --verify-ui "$${EMOCON_UI_SNAP_DIR:-}"'

run: build
	@[ -f data/emoji.json ] || ./emocon-blood --build-data
	./emocon-blood

build-data: build
	./emocon-blood --build-data

install-bridge: build
	./emocon-blood --install-bridge

clean:
	rm -rf .blood emocon-blood

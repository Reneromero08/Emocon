.PHONY: check build-data build-blood test-blood

check:
	bash tools/check.sh

build-data:
	python3 tools/build_emoji.py && python3 tools/enrich_panels.py

build-blood:
	PATH="$(HOME)/.blood/bin:$(PATH)" blood build -o emocon-blood

test-blood:
	PATH="$(HOME)/.blood/bin:$(PATH)" blood check && PATH="$(HOME)/.blood/bin:$(PATH)" blood test

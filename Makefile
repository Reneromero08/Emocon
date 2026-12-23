.PHONY: check build-data

check:
	bash tools/check.sh

build-data:
	python3 tools/build_emoji.py

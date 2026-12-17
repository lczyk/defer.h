.SUFFIXES:

CC ?= cc
CFLAGS = -pedantic -Wall -Wextra -Werror
BUILD ?= build
DOCKER_IMAGE ?= ubuntu:26.04
PLATFORMS ?= linux/arm64 linux/amd64

help:  ## Show this help
	@awk 'BEGIN {FS = ":.*?## "} /^##@/ {printf "\n\033[1m%s\033[0m\n", substr($$0, 5)} /^[a-zA-Z0-9_.\/-]+:.*?## / {printf "  \033[36m%-14s\033[0m %s\n", $$1, $$2}' $(MAKEFILE_LIST)

.PHONY: test
test:  ## Run the tests under c99 / c11 at -O0 / -O2 (pick the compiler via CC=..)
	@mkdir -p $(BUILD)
	@set -e; for std in c99 c11; do for opt in -O0 -O2; do \
		printf '== %s -std=%s %s\n' "$(CC)" $$std $$opt; \
		$(CC) -std=$$std $$opt $(CFLAGS) test.c -o $(BUILD)/test; \
		$(BUILD)/test; \
	done; done

.PHONY: example
example:  ## Build and run example.c
	@mkdir -p $(BUILD)
	$(CC) -std=c99 $(CFLAGS) example.c -o $(BUILD)/example
	$(BUILD)/example

# the docker host's own platform has to pass. the others need emulation, so they're skipped where docker can't run them
.PHONY: test-docker
test-docker:  ## Run the tests with gcc and clang on linux in docker (narrow via PLATFORMS=..)
	@if ! native=$$(docker version --format '{{.Server.Os}}/{{.Server.Arch}}' 2>/dev/null); then \
		echo "docker not available, skipping"; exit 0; \
	fi; \
	set -e; for plat in $(PLATFORMS); do \
		if [ "$$plat" != "$$native" ] && ! docker run --rm --platform $$plat $(DOCKER_IMAGE) true >/dev/null 2>&1; then \
			printf '#### %s -- docker cannot run it on this host, skipping\n' $$plat; continue; \
		fi; \
		printf '#### %s\n' $$plat; \
		docker run --rm --platform $$plat -v "$(CURDIR):/src:ro" -w /src $(DOCKER_IMAGE) sh -c '\
			apt-get -qq update >/dev/null && apt-get -qq install -y --no-install-recommends gcc clang libc6-dev make >/dev/null 2>&1 && \
			make test CC=gcc BUILD=/tmp/build && make test CC=clang BUILD=/tmp/build'; \
	done

.PHONY: test-rosetta
test-rosetta:  ## Run the tests as x86-64 under rosetta (macos only, skipped elsewhere)
	@if [ "$$(uname -s)" = Darwin ] && arch -x86_64 /usr/bin/true 2>/dev/null; then \
		$(MAKE) test CC="cc -arch x86_64" BUILD=$(BUILD)/x86; \
	else \
		echo "no rosetta on this host, skipping"; \
	fi

.PHONY: test-all
test-all: test test-rosetta test-docker  ## Run everything above

.PHONY: clean
clean:  ## Remove build output
	rm -rf $(BUILD)

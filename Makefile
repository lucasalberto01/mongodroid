.PHONY: build setup test clean clean-setup

export ROM_DIR

build:
ifneq ($(strip $(ROM_DIR)),)
	bash build/setup.sh --build "$$ROM_DIR"
else
	bash build/build_all.sh
	@case "$${HELLO_DEVICE:-samsung/sm-a015m}" in samsung/*) bash build/prepare_artifacts.sh ;; esac
endif

setup:
	bash build/setup.sh $${ROM_DIR:+"$$ROM_DIR"}

test:
	bash build/verify_boot.sh

clean:
	bash build/clean.sh

clean-setup: clean
	rm -rf -- local
	@echo 'Setup local removido. A próxima preparação começará do zero.'

.PHONY: build setup test clean clean-setup

export ROM_DIR

build:
ifneq ($(strip $(ROM_DIR)),)
	bash build/setup.sh "$$ROM_DIR"
endif
	bash build/build_all.sh
ifneq ($(strip $(ROM_DIR)),)
	bash build/prepare_artifacts.sh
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

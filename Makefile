.DEFAULT_GOAL := help
PYTHON ?= python3
APP ?= hello
PORT ?=
GCC ?= riscv32-esp-elf-gcc
PACKAGE ?=
SDK = $(PYTHON) tools/sdk.py
.PHONY: help app-build app-install app-start app-stop app-status monitor device-info iap-enter runtime-install runtime-verify runtime-start boot-info verify
help:
	@echo 'make app-build [APP=hello|minimal] [GCC=/path/to/riscv32-esp-elf-gcc]'
	@echo 'make app-install [APP=hello] [PACKAGE=/path/to/app.xapp] PORT=...'
	@echo 'make app-start | app-stop | app-status | monitor | device-info PORT=...'
	@echo 'make runtime-install PORT=...   # released Runtime through IAP; preserves App slot'
	@echo 'make verify                    # verify original release files'
	@echo 'Device control: python3 tools/control.py --help (or pip install -e ".[ble]")'
app-build:
	@$(SDK) build --app '$(APP)' --gcc '$(GCC)'
app-install:
	@$(SDK) app-install --app '$(APP)' --port '$(PORT)' $(if $(PACKAGE),--package='$(PACKAGE)')
app-start app-stop app-status monitor device-info iap-enter runtime-install runtime-verify runtime-start boot-info:
	@$(SDK) $@ --port '$(PORT)'
verify:
	@$(SDK) verify

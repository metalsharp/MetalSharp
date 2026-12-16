CC ?= clang
MACOSX_DEPLOYMENT_TARGET ?= 14.0
PROJECT_ROOT := $(abspath ../..)
BUILD_DIR ?= $(CURDIR)/build
TARGET ?= $(BUILD_DIR)/metalsharp-backend
INSTALL_TARGET ?= $(TARGET)
VERSION ?= 1.14.0
# regular: the x86_64 Wine runtime through Rosetta; fex: MetalSharp Wine (arm64, FEX)
VARIANT ?= regular
JSON_TEST ?= $(BUILD_DIR)/json-test
MIGRATION_TEST ?= $(BUILD_DIR)/migration-test
SETUP_GRAPHICS_TEST ?= $(BUILD_DIR)/setup-graphics-test
HTTP_SERVER_TEST ?= $(BUILD_DIR)/http-server-test
GAME_EXE_TEST ?= $(BUILD_DIR)/game-executable-test
MONO_LEFTOVERS_TEST ?= $(BUILD_DIR)/mono-leftovers-test
GAME_TUNING_TEST ?= $(BUILD_DIR)/game-tuning-test
WINE_RUNTIME_TEST ?= $(BUILD_DIR)/wine-runtime-test
MTSP_RULES_TEST ?= $(BUILD_DIR)/mtsp-rules-test
SETUP_VARIANT_TEST ?= $(BUILD_DIR)/setup-variant-test
STORE_LAUNCHERS_TEST ?= $(BUILD_DIR)/store-launchers-test
LIBRARY_LOCATIONS_TEST ?= $(BUILD_DIR)/library-locations-test
LAUNCHER_UNINSTALL_TEST ?= $(BUILD_DIR)/launcher-uninstall-test
NGX_CORE_TEST ?= $(BUILD_DIR)/ngx-core-test
CURL_CONFIG_TEST ?= $(BUILD_DIR)/curl-config-test
GAME_REGISTRY_TEST ?= $(BUILD_DIR)/game-registry-test
PACKED_APP_TEST ?= $(BUILD_DIR)/packed-app-test
SUBPROCESS_TEST ?= $(BUILD_DIR)/subprocess-test
# A MetalSharp-Wine.app for the fex facade test; without one it checks only the mapping.
METALSHARP_WINE_APP ?=

CFLAGS ?= -std=c11 -O2 -g -D_POSIX_C_SOURCE=200809L
CFLAGS += -Wall -Wextra -Wpedantic -Werror -fstack-protector-strong
ifeq ($(shell uname -s),Darwin)
CFLAGS += -mmacosx-version-min=$(MACOSX_DEPLOYMENT_TARGET)
LDFLAGS += -mmacosx-version-min=$(MACOSX_DEPLOYMENT_TARGET)
endif
CPPFLAGS += -I$(CURDIR)/include -DMS_BACKEND_VERSION=\"$(VERSION)\" -DMS_BACKEND_VARIANT=\"$(VARIANT)\"
LDFLAGS ?=

SOURCES := \
	runtime/backend.c \
	runtime/config.c \
	runtime/curl_config.c \
	runtime/cache.c \
	runtime/logs.c \
	runtime/launch_log.c \
	runtime/metalfx.c \
	runtime/frame_rate.c \
	runtime/mtsp.c \
	runtime/mtsp_catalog.c \
	runtime/setup.c \
	runtime/scan.c \
	runtime/steam.c \
	runtime/game_executable.c \
	runtime/game_tuning.c \
	runtime/mono_leftovers.c \
	runtime/updater.c \
	runtime/wine_runtime.c \
	runtime/rosetta.c \
	runtime/process.c \
	runtime/subprocess.c \
	runtime/steam_actions.c \
	runtime/ngx_core.c \
	runtime/game_registry.c \
	runtime/wine_reg.c \
	runtime/bottles.c \
	runtime/sharp.c \
	runtime/gamejolt.c \
	runtime/gog.c \
	runtime/steamcmd.c \
	runtime/ubisoft.c \
	runtime/ubisoft_settings.c \
	runtime/store_launcher.c \
	runtime/library_locations.c \
	runtime/launcher_uninstall.c \
	runtime/packed_app.c \
	runtime/rockstar.c \
	runtime/battlenet.c \
	runtime/epic_launcher.c \
	runtime/game.c \
	runtime/bottle_actions.c \
	runtime/d3dmetal.c \
	runtime/migration.c \
	runtime/streaming.c \
	runtime/metalvr.c \
	runtime/http_server.c \
	runtime/local_socket.c \
	runtime/json.c \
	runtime/json_writer.c \
	runtime/main.c
OBJECTS := $(SOURCES:%.c=$(BUILD_DIR)/c-backend/%.o)

.PHONY: all clean install test test-regular test-fex

all: $(TARGET)

install: $(TARGET)
	@if [ "$(TARGET)" != "$(INSTALL_TARGET)" ]; then \
		mkdir -p "$(dir $(INSTALL_TARGET))"; \
		cp "$(TARGET)" "$(INSTALL_TARGET)"; \
	fi
	chmod 755 "$(INSTALL_TARGET)"

$(TARGET): $(OBJECTS)
	@mkdir -p "$(@D)"
	$(CC) $(CFLAGS) $(LDFLAGS) -o "$@" $(OBJECTS)
	@chmod 755 "$@"

# The version and variant are compiled in (-D above): the stamp changes with them, so every object is rebuilt
# rather than an old one keeping a previous release's version (#862: a backend reporting 1.1.0).
BUILD_FLAGS_STAMP := $(BUILD_DIR)/c-backend/build-flags
BUILD_FLAGS := $(VERSION) $(VARIANT)
$(shell mkdir -p "$(BUILD_DIR)/c-backend" && { [ "$$(cat "$(BUILD_FLAGS_STAMP)" 2>/dev/null)" = "$(BUILD_FLAGS)" ] || printf '%s' "$(BUILD_FLAGS)" > "$(BUILD_FLAGS_STAMP)"; })

$(BUILD_DIR)/c-backend/%.o: %.c $(BUILD_FLAGS_STAMP)
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c "$<" -o "$@"

-include $(OBJECTS:.o=.d)

$(BUILD_DIR)/runtime-routes-test: tests/runtime_routes_test.c runtime/steam_actions.c $(OBJECTS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o "$@" tests/runtime_routes_test.c $(filter-out $(BUILD_DIR)/c-backend/runtime/main.o $(BUILD_DIR)/c-backend/runtime/steam_actions.o $(BUILD_DIR)/c-backend/runtime/ubisoft.o,$(OBJECTS))

# rockstar.c, battlenet.c and epic_launcher.c are #included for their static helpers, so their objects are left out.
$(STORE_LAUNCHERS_TEST): tests/store_launchers_test.c runtime/rockstar.c runtime/battlenet.c runtime/epic_launcher.c $(OBJECTS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o "$@" tests/store_launchers_test.c $(filter-out $(BUILD_DIR)/c-backend/runtime/main.o $(BUILD_DIR)/c-backend/runtime/rockstar.o $(BUILD_DIR)/c-backend/runtime/battlenet.o $(BUILD_DIR)/c-backend/runtime/epic_launcher.o,$(OBJECTS))

# The backend whole (without main), on fake homes, prefixes and volumes: no Wine is started.
$(NGX_CORE_TEST): runtime/ngx_core.c runtime/wine_reg.c tests/ngx_core_test.c include/metalsharp_backend/ngx_core.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/ngx_core.c runtime/wine_reg.c tests/ngx_core_test.c

$(CURL_CONFIG_TEST): runtime/curl_config.c tests/curl_config_test.c include/metalsharp_backend/curl_config.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/curl_config.c tests/curl_config_test.c

$(GAME_REGISTRY_TEST): runtime/game_registry.c runtime/wine_reg.c tests/game_registry_test.c include/metalsharp_backend/game_registry.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/game_registry.c runtime/wine_reg.c tests/game_registry_test.c

$(LAUNCHER_UNINSTALL_TEST): tests/launcher_uninstall_test.c $(OBJECTS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o "$@" tests/launcher_uninstall_test.c $(filter-out $(BUILD_DIR)/c-backend/runtime/main.o,$(OBJECTS))

# Packed game apps, made in a folder standing in for /Applications with a stand-in launcher.
$(PACKED_APP_TEST): tests/packed_app_test.c $(OBJECTS)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o "$@" tests/packed_app_test.c $(filter-out $(BUILD_DIR)/c-backend/runtime/main.o,$(OBJECTS))

test: test-$(VARIANT)

# The FEX build's suite (make VARIANT=fex BUILD_DIR=... test): its backend and the tests that hold for
# MetalSharp Wine. The route, smoke, graphics staging and update-download tests describe
# the regular build's x86_64 runtime and run in test-regular.
test-fex: $(TARGET) $(JSON_TEST) $(MIGRATION_TEST) $(HTTP_SERVER_TEST) $(GAME_EXE_TEST) $(MONO_LEFTOVERS_TEST) $(GAME_TUNING_TEST) $(WINE_RUNTIME_TEST) $(MTSP_RULES_TEST) $(SETUP_VARIANT_TEST) $(STORE_LAUNCHERS_TEST) $(LIBRARY_LOCATIONS_TEST) $(LAUNCHER_UNINSTALL_TEST) $(NGX_CORE_TEST) $(CURL_CONFIG_TEST) $(GAME_REGISTRY_TEST) $(PACKED_APP_TEST) $(SUBPROCESS_TEST)
	@"$(SUBPROCESS_TEST)"
	@"$(SETUP_VARIANT_TEST)"
	@home="$$(mktemp -d)"; "$(STORE_LAUNCHERS_TEST)" "$$home"; rc=$$?; rm -rf "$$home"; exit $$rc
	@dir="$$(mktemp -d)"; "$(LIBRARY_LOCATIONS_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(LAUNCHER_UNINSTALL_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(NGX_CORE_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(CURL_CONFIG_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(GAME_REGISTRY_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(PACKED_APP_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@"$(JSON_TEST)"
	@cd "$(PROJECT_ROOT)" && METALSHARP_HOME= "$(abspath $(MTSP_RULES_TEST))"
	@"$(MIGRATION_TEST)"
	@"$(HTTP_SERVER_TEST)"
	@"$(GAME_EXE_TEST)"
	@"$(MONO_LEFTOVERS_TEST)"
	@"$(GAME_TUNING_TEST)"
	@ms_home="$$(mktemp -d)"; "$(WINE_RUNTIME_TEST)" "$$ms_home" $(METALSHARP_WINE_APP); rc=$$?; rm -rf "$$ms_home"; exit $$rc
	@bash "$(PROJECT_ROOT)/app/updater/tests/legacy_shutdown_timeout_test.sh" "$(PROJECT_ROOT)/app/updater/update.sh"
	@bash "$(PROJECT_ROOT)/app/updater/tests/install_progress_test.sh" "$(PROJECT_ROOT)/app/updater/update.sh"
	@bash "$(PROJECT_ROOT)/app/updater/tests/build_switch_test.sh" "$(PROJECT_ROOT)/app/updater/update.sh"
	@bash "$(PROJECT_ROOT)/app/updater/tests/stopped_status_test.sh" "$(PROJECT_ROOT)/app/updater/update.sh"
	@python3 "$(CURDIR)/tests/steam_process_test.py" "$(TARGET)"

test-regular: $(TARGET) $(JSON_TEST) $(MIGRATION_TEST) $(HTTP_SERVER_TEST) $(SETUP_GRAPHICS_TEST) $(GAME_EXE_TEST) $(MONO_LEFTOVERS_TEST) $(GAME_TUNING_TEST) $(WINE_RUNTIME_TEST) $(MTSP_RULES_TEST) $(SETUP_VARIANT_TEST) $(BUILD_DIR)/runtime-routes-test $(STORE_LAUNCHERS_TEST) $(LIBRARY_LOCATIONS_TEST) $(LAUNCHER_UNINSTALL_TEST) $(NGX_CORE_TEST) $(CURL_CONFIG_TEST) $(GAME_REGISTRY_TEST) $(PACKED_APP_TEST) $(SUBPROCESS_TEST)
	@"$(SUBPROCESS_TEST)"
	@"$(SETUP_VARIANT_TEST)"
	@home="$$(mktemp -d)"; "$(STORE_LAUNCHERS_TEST)" "$$home"; rc=$$?; rm -rf "$$home"; exit $$rc
	@dir="$$(mktemp -d)"; "$(LIBRARY_LOCATIONS_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(LAUNCHER_UNINSTALL_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(NGX_CORE_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(CURL_CONFIG_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(GAME_REGISTRY_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@dir="$$(mktemp -d)"; "$(PACKED_APP_TEST)" "$$dir"; rc=$$?; rm -rf "$$dir"; exit $$rc
	@cd "$(PROJECT_ROOT)" && METALSHARP_HOME= "$(abspath $(MTSP_RULES_TEST))"
	@home="$$(mktemp -d)"; "$(BUILD_DIR)/runtime-routes-test" "$$home"; rc=$$?; rm -rf "$$home"; exit $$rc
	@ms_home="$$(mktemp -d)"; test_home="$$(mktemp -d)"; HOME="$$test_home" METALSHARP_HOME="$$ms_home" "$(CURDIR)/tests/smoke.sh" "$(TARGET)"; rc=$$?; rm -rf "$$test_home" "$$ms_home"; exit $$rc
	@"$(JSON_TEST)"
	@"$(MIGRATION_TEST)"
	@ms_home="$$(mktemp -d)"; "$(SETUP_GRAPHICS_TEST)" $$ms_home; rc=$$?; rm -rf "$$ms_home"; exit $$rc
	@"$(HTTP_SERVER_TEST)"
	@"$(GAME_EXE_TEST)"
	@"$(MONO_LEFTOVERS_TEST)"
	@"$(GAME_TUNING_TEST)"
	@ms_home="$$(mktemp -d)"; "$(WINE_RUNTIME_TEST)" "$$ms_home" $(METALSHARP_WINE_APP); rc=$$?; rm -rf "$$ms_home"; exit $$rc
	@python3 "$(CURDIR)/tests/updater_test.py" "$(TARGET)"
	@bash "$(PROJECT_ROOT)/app/updater/tests/legacy_shutdown_timeout_test.sh" "$(PROJECT_ROOT)/app/updater/update.sh"
	@bash "$(PROJECT_ROOT)/app/updater/tests/install_progress_test.sh" "$(PROJECT_ROOT)/app/updater/update.sh"
	@bash "$(PROJECT_ROOT)/app/updater/tests/build_switch_test.sh" "$(PROJECT_ROOT)/app/updater/update.sh"
	@bash "$(PROJECT_ROOT)/app/updater/tests/stopped_status_test.sh" "$(PROJECT_ROOT)/app/updater/update.sh"
	@python3 "$(CURDIR)/tests/steam_process_test.py" "$(TARGET)"

# Volumes come from a folder standing in for /Volumes, and HOME from the test's own folder.
$(LIBRARY_LOCATIONS_TEST): runtime/library_locations.c runtime/ubisoft_settings.c runtime/json.c runtime/json_writer.c tests/library_locations_test.c include/metalsharp_backend/library_locations.h include/metalsharp_backend/ubisoft.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/library_locations.c runtime/ubisoft_settings.c runtime/json.c runtime/json_writer.c tests/library_locations_test.c

$(SUBPROCESS_TEST): runtime/subprocess.c tests/subprocess_test.c include/metalsharp_backend/subprocess.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/subprocess.c tests/subprocess_test.c -lpthread

$(JSON_TEST): runtime/json.c runtime/json_writer.c tests/json_test.c include/metalsharp_backend/json.h include/metalsharp_backend/json_writer.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/json.c runtime/json_writer.c tests/json_test.c

$(MIGRATION_TEST): runtime/json.c runtime/json_writer.c runtime/migration.c tests/migration_test.c include/metalsharp_backend/migration.h include/metalsharp_backend/steam_actions.h include/metalsharp_backend/json.h include/metalsharp_backend/json_writer.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/json.c runtime/json_writer.c runtime/logs.c runtime/wine_runtime.c runtime/subprocess.c runtime/cache.c runtime/library_locations.c tests/migration_test.c -lpthread

$(HTTP_SERVER_TEST): runtime/http_server.c runtime/local_socket.c tests/http_server_test.c include/metalsharp_backend/http_server.h include/metalsharp_backend/local_socket.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/http_server.c runtime/local_socket.c tests/http_server_test.c

$(MONO_LEFTOVERS_TEST): runtime/mono_leftovers.c tests/mono_leftovers_test.c include/metalsharp_backend/mono_leftovers.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/mono_leftovers.c tests/mono_leftovers_test.c -lpthread

$(GAME_EXE_TEST): runtime/game_executable.c tests/game_executable_test.c include/metalsharp_backend/game_executable.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/game_executable.c tests/game_executable_test.c

# game_tuning.c alone: the test stands in for the Wine, shim and process helpers it calls.
$(GAME_TUNING_TEST): runtime/game_tuning.c runtime/config.c runtime/json.c runtime/json_writer.c tests/game_tuning_test.c include/metalsharp_backend/game_tuning.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/game_tuning.c runtime/config.c runtime/json.c runtime/json_writer.c tests/game_tuning_test.c

# setup.c and migration.c together, as this VARIANT builds them (both #included, like the graphics staging test).
$(SETUP_VARIANT_TEST): runtime/setup.c runtime/migration.c runtime/json.c runtime/json_writer.c runtime/logs.c runtime/rosetta.c runtime/wine_runtime.c runtime/subprocess.c runtime/cache.c runtime/library_locations.c tests/setup_variant_test.c include/metalsharp_backend/setup.h include/metalsharp_backend/migration.h include/metalsharp_backend/wine_runtime.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/json.c runtime/json_writer.c runtime/logs.c runtime/rosetta.c runtime/wine_runtime.c runtime/subprocess.c runtime/cache.c runtime/library_locations.c tests/setup_variant_test.c -lpthread

# This build's game rule set (configs/mtsp-rules.toml, or mtsp-rules-fex.toml with VARIANT=fex).
$(MTSP_RULES_TEST): runtime/mtsp.c runtime/mtsp_catalog.c runtime/json.c runtime/json_writer.c runtime/wine_runtime.c runtime/subprocess.c runtime/cache.c runtime/library_locations.c runtime/logs.c tests/mtsp_rules_test.c include/metalsharp_backend/mtsp.h $(PROJECT_ROOT)/configs/mtsp-rules.toml $(PROJECT_ROOT)/configs/mtsp-rules-fex.toml
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/mtsp.c runtime/mtsp_catalog.c runtime/json.c runtime/json_writer.c runtime/wine_runtime.c runtime/subprocess.c runtime/cache.c runtime/library_locations.c runtime/logs.c tests/mtsp_rules_test.c -lpthread

# The fex build's code, whatever VARIANT this build is.
$(WINE_RUNTIME_TEST): runtime/wine_runtime.c runtime/subprocess.c runtime/logs.c runtime/cache.c runtime/library_locations.c runtime/metalfx.c tests/wine_runtime_test.c include/metalsharp_backend/wine_runtime.h include/metalsharp_backend/cache.h include/metalsharp_backend/metalfx.h
	@mkdir -p "$(@D)"
	$(CC) $(filter-out -DMS_BACKEND_VARIANT=%,$(CPPFLAGS)) -DMS_BACKEND_VARIANT=\"fex\" $(CFLAGS) -o "$@" runtime/wine_runtime.c runtime/subprocess.c runtime/logs.c runtime/cache.c runtime/library_locations.c runtime/metalfx.c runtime/json.c runtime/json_writer.c tests/wine_runtime_test.c

# The graphics staging test #includes runtime/setup.c for its static helpers, so
# setup.c itself must not be linked into this binary.
$(SETUP_GRAPHICS_TEST): runtime/json.c runtime/json_writer.c runtime/logs.c runtime/rosetta.c runtime/wine_runtime.c runtime/subprocess.c runtime/cache.c runtime/library_locations.c tests/setup_graphics_test.c runtime/setup.c include/metalsharp_backend/setup.h include/metalsharp_backend/rosetta.h include/metalsharp_backend/json.h include/metalsharp_backend/json_writer.h
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) -o "$@" runtime/json.c runtime/json_writer.c runtime/logs.c runtime/rosetta.c runtime/wine_runtime.c runtime/subprocess.c runtime/cache.c runtime/library_locations.c tests/setup_graphics_test.c -lpthread

# The runtime-ready sim #includes runtime/migration.c for runtime_ready();
# migration.c must not be linked into this binary (same pattern as the graphics
# staging test with setup.c).
clean:
	rm -rf "$(BUILD_DIR)"

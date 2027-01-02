CXX      ?= g++
PKG_CFG  ?= pkg-config

SHELL_TARGET := build/coustom-shell
APPS         := build/coustom-files build/coustom-settings build/coustom-monitor \
                build/coustom-notes build/coustom-music build/coustom-viewer \
                build/coustom-installer build/coustom-calc build/coustom-about \
                build/coustom-lock
ALL_TARGETS  := $(SHELL_TARGET) $(APPS)

OPTFLAGS ?= -Os -flto=auto -ffunction-sections -fdata-sections
LDOPT    ?= -Os -flto=auto -Wl,--gc-sections -Wl,--as-needed

PKGS     := Qt6Widgets Qt6Gui Qt6Core Qt6DBus x11
CXXFLAGS := -std=c++20 $(OPTFLAGS) -Wall -Wextra -Wpedantic -fPIC \
            $(shell $(PKG_CFG) --cflags $(PKGS)) -Isrc
LDFLAGS  := $(LDOPT) $(shell $(PKG_CFG) --libs $(PKGS))

QT_PKGS    := Qt6Widgets Qt6Gui Qt6Core
APP_CFLAGS := -std=c++20 $(OPTFLAGS) -Wall -Wextra -Wpedantic -fPIC \
              $(shell $(PKG_CFG) --cflags $(QT_PKGS)) -Isrc
APP_LIBS   := $(LDOPT) $(shell $(PKG_CFG) --libs $(QT_PKGS))

MOC := $(shell $(PKG_CFG) --variable=libexecdir Qt6Core 2>/dev/null)/moc
ifeq ($(wildcard $(MOC)),)
  MOC := $(firstword $(wildcard /usr/lib/qt6/moc /usr/lib/x86_64-linux-gnu/qt6/libexec/moc moc-qt6 moc))
endif

HEADERS  := src/blood.hpp src/ewmh.hpp src/desktop.hpp src/topbar.hpp \
            src/dock.hpp src/launcher.hpp src/switcher.hpp src/popups.hpp \
            src/notifications.hpp src/session.hpp
SOURCES  := src/main.cpp src/icons.cpp src/blood.cpp src/ewmh.cpp \
            src/desktop.cpp src/topbar.cpp src/dock.cpp src/launcher.cpp \
            src/switcher.cpp src/popups.cpp src/notifications.cpp src/session.cpp

MOC_SRCS := $(patsubst src/%.hpp,build/moc_%.cpp,$(HEADERS))
OBJECTS  := $(patsubst src/%.cpp,build/%.o,$(SOURCES)) \
            $(patsubst build/%.cpp,build/%.o,$(MOC_SRCS))

SHARED_APP_OBJS := build/icons.o build/blood.o build/moc_blood.o

.PHONY: all clean

all: $(ALL_TARGETS)

build:
	mkdir -p build

build/moc_%.cpp: src/%.hpp | build
	$(MOC) $< -o $@

build/%.o: src/%.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/moc_%.o: build/moc_%.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(SHELL_TARGET): $(OBJECTS)
	$(CXX) $(OBJECTS) $(LDFLAGS) -o $@

build/coustom-files: src/apps/files_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-settings: src/apps/settings_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-monitor: src/apps/monitor_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-notes: src/apps/notes_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-music: src/apps/music_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-viewer: src/apps/viewer_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-installer: src/apps/installer_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-calc: src/apps/calc_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-about: src/apps/about_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

build/coustom-lock: src/apps/lock_main.cpp src/design.hpp $(SHARED_APP_OBJS) | build
	$(CXX) $(APP_CFLAGS) $< $(SHARED_APP_OBJS) $(APP_LIBS) -o $@

clean:
	rm -rf build

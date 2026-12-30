CXX      ?= g++
PKG_CFG  ?= pkg-config
TARGET   := build/coustom-shell

PKGS     := Qt6Widgets Qt6Gui Qt6Core x11
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -Wpedantic -fPIC \
            $(shell $(PKG_CFG) --cflags $(PKGS)) -Isrc
LDFLAGS  := $(shell $(PKG_CFG) --libs $(PKGS))

MOC      := $(shell $(PKG_CFG) --variable=libexecdir Qt6Core 2>/dev/null)/moc
ifeq ($(wildcard $(MOC)),)
  MOC := $(firstword $(wildcard /usr/lib/qt6/moc /usr/lib/x86_64-linux-gnu/qt6/libexec/moc moc-qt6 moc))
endif

HEADERS  := src/blood.hpp src/ewmh.hpp src/desktop.hpp src/topbar.hpp \
            src/dock.hpp src/launcher.hpp src/popups.hpp src/session.hpp
SOURCES  := src/main.cpp src/icons.cpp src/blood.cpp src/ewmh.cpp \
            src/desktop.cpp src/topbar.cpp src/dock.cpp src/launcher.cpp \
            src/popups.cpp src/session.cpp

MOC_SRCS := $(patsubst src/%.hpp,build/moc_%.cpp,$(HEADERS))
OBJECTS  := $(patsubst src/%.cpp,build/%.o,$(SOURCES)) \
            $(patsubst build/%.cpp,build/%.o,$(MOC_SRCS))

.PHONY: all clean

all: $(TARGET)

build:
	mkdir -p build

build/moc_%.cpp: src/%.hpp | build
	$(MOC) $< -o $@

build/%.o: src/%.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

build/moc_%.o: build/moc_%.cpp | build
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET): $(OBJECTS)
	$(CXX) $(OBJECTS) $(LDFLAGS) -o $@

clean:
	rm -rf build

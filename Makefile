-include Config

# Accept both BUILD="RELEASE" (as written in Config) and BUILD=RELEASE (command line).
BUILD_TYPE := $(subst ",,$(BUILD))

#### Compilation flags ####
FLAGS_RELEASE = -O1
FLAGS_DEBUG = -Og -ggdb -DDEBUG

ifeq ($(BUILD_TYPE),RELEASE)
    C_FLAGS = $(FLAGS_RELEASE)
else ifeq ($(BUILD_TYPE),DEBUG)
    C_FLAGS = $(FLAGS_DEBUG)
else
    $(error "BUILD should be either RELEASE or DEBUG")
endif

SHARED_LIBS = -lzmq -lpthread -lpaho-mqtt3as
C_FLAGS += -std=c11 -Wall -c -fmessage-length=0

# Tool used to strip the release binary. Packaging sets STRIP=true and lets
# dh_strip do it (it knows the cross toolchain and creates the -dbgsym package).
STRIP ?= strip

# Install locations (used by "make install" and the Debian packaging).
PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin
LIBEXECDIR ?= $(PREFIX)/lib/paraevo
SYSCONFDIR ?= /etc
UNITDIR ?= /usr/lib/systemd/system
SYSUSERSDIR ?= /usr/lib/sysusers.d

SRC_DIR = src
BUILD_DIR = build
BINARY_NAME = paraevo

INCLUDES = \
    -I"$(SRC_DIR)/include"


OBJS = \
	$(BUILD_DIR)/$(SRC_DIR)/main.o \
	$(BUILD_DIR)/$(SRC_DIR)/mqtt_mgr.o \
	$(BUILD_DIR)/$(SRC_DIR)/para_mgr.o \
	$(BUILD_DIR)/$(SRC_DIR)/para_serial.o \
	$(BUILD_DIR)/$(SRC_DIR)/zmq_helpers.o

#### Targets ####
.PHONY: all clean install

all: $(BINARY_NAME)

$(OBJS): $(BUILD_DIR)/%.o: %.c
	mkdir -p $(@D)
	$(CC) $(INCLUDES) $(CPPFLAGS) $(C_FLAGS) $(CFLAGS) $(T_DEFINES) -MMD -MP -MF"$(@:%.o=%.d)" -MT"$(@)" -o "$@" "$<"

$(BINARY_NAME): $(OBJS)
	@echo "Linking final binary $(BINARY_NAME)"
	$(CC) $(LDFLAGS) -o $(BINARY_NAME) $(OBJS) $(SHARED_LIBS)
ifeq ($(BUILD_TYPE),RELEASE)
	$(STRIP) $(BINARY_NAME)
endif

install: $(BINARY_NAME)
	install -D -m 0755 $(BINARY_NAME) $(DESTDIR)$(BINDIR)/$(BINARY_NAME)
	install -D -m 0755 start_daemon.py $(DESTDIR)$(LIBEXECDIR)/start_daemon.py
	install -D -m 0640 systemd/paraevo.yaml $(DESTDIR)$(SYSCONFDIR)/paraevo/paraevo.yaml
	install -D -m 0644 systemd/paraevo.service $(DESTDIR)$(UNITDIR)/paraevo.service
	install -D -m 0644 systemd/paraevo.sysusers $(DESTDIR)$(SYSUSERSDIR)/paraevo.conf

clean:
	rm -rf $(BUILD_DIR) $(BINARY_NAME)

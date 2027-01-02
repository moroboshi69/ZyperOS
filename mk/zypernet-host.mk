# SPDX-License-Identifier: GPL-3.0-only
# ZyperNet's program and its checks as this computer builds them
# (mk/checks/check-zypernet*.mk), before those read it. Without OpenSSL and
# liblzma there is no program, and its checks say that they are skipped.
include mk/zypernet.mk
ZN_FLAGS = -std=gnu11 -Wall -Wextra -Werror -O2 -Isrc -Isrc/zypernet
ZN_LAB = tools/zypernet
ZN_OUT ?= build-native
ZN_TLS := $(shell pkg-config --exists openssl liblzma 2>/dev/null && echo yes)
ZN_SCTP := $(shell pkg-config --exists openssl usrsctp 2>/dev/null && echo yes)

$(ZN_OUT)/zypernet: $(ZN_BROKER) $(ZN_BROKER_HEADERS)
	@mkdir -p $(ZN_OUT)
	$(CC) $(ZN_FLAGS) -D_GNU_SOURCE $(ZN_INCLUDES) -o $@ $(ZN_BROKER) \
	      $$(pkg-config --cflags --libs openssl liblzma) $(ZS_DATA) $(filter-out -lssl -lcrypto -llzma,$(ZN_LIBS))

################################################################################
#
# usrsctp: the WebRTC data channel in Share Screen (src/zystream/channel.c)
#
################################################################################

USRSCTP_VERSION = c8aebc95f877c7d506942d84b40e3ae6e5cfc9c7
USRSCTP_SITE = $(call github,sctplab,usrsctp,$(USRSCTP_VERSION))
USRSCTP_LICENSE = BSD-3-Clause
USRSCTP_LICENSE_FILES = LICENSE.md
USRSCTP_INSTALL_STAGING = YES
USRSCTP_INSTALL_TARGET = NO

# No SCTP sockets on the network. AF_CONN sends each packet through the
# viewer's authenticated DTLS connection. Link the library into zystream.
USRSCTP_CONF_OPTS = \
	-DCMAKE_INSTALL_LIBDIR=lib \
	-DBUILD_SHARED_LIBS=OFF \
	-Dsctp_build_shared_lib=OFF \
	-Dsctp_build_programs=OFF \
	-Dsctp_debug=OFF \
	-Dsctp_inet=OFF \
	-Dsctp_inet6=OFF

$(eval $(cmake-package))

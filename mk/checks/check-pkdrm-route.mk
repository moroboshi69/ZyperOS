CHECKS += check-pkdrm-route
#| Portkeys on a split DRM device: either order of the display/GPU nodes, the live
#| LCD or TV, and no guess for absent, blank, oversized or ambiguous routes.

check-pkdrm-route:
	@if [ "$$(uname -s)" = Linux ]; then \
		mkdir -p build-native && \
		$(CC) -std=gnu11 -Wall -Wextra -Werror $$(pkg-config --cflags libdrm 2>/dev/null) \
			-o build-native/pkdrm-check tools/pkdrm-check.c && build-native/pkdrm-check; \
	else echo "check-pkdrm-route: skipped (Linux DRM UAPI headers required)"; fi

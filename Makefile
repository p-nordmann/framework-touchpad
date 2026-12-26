CFLAGS ?= -O2 -Wall -Wextra -Wno-unused-parameter
HARDEN = -Wl,-z,now,-z,relro
all: framework-touchpad bridge.so
framework-touchpad: app.c
	$(CC) $(CFLAGS) $< -o $@ $(HARDEN) $$(pkg-config --cflags --libs gtk+-3.0) -lm
bridge.so: bridge.c
	$(CC) $(CFLAGS) -fPIC -shared $< -o $@ $(HARDEN) -Wl,-z,defs $$(pkg-config --cflags --libs libinput) -ldl
check: all
	desktop-file-validate framework-touchpad.desktop
	/usr/bin/python3 tests.py
package: check
	bash pack.sh dist
clean:
	rm -f framework-touchpad bridge.so graph.png
.PHONY: all check package clean

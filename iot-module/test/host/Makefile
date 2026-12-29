# make: builds and runs the protocol library test on this computer
test:
	@mkdir -p build
	cc -std=c11 -Wall -Wextra -I../../lib/gs3link/src test_gs3link.c ../../lib/gs3link/src/gs3link.c -o build/test_gs3link
	build/test_gs3link
.PHONY: test

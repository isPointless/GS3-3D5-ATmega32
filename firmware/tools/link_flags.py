# The same size options as the Makefile, also when linking (see Makefile CFLAGS).
Import("env")
env.Append(LINKFLAGS=["-mcall-prologues", "-mrelax"])

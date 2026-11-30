#
# Makefile for libssd1322.a
#
# Build Circle first (configure + makeall), then:
#   make CIRCLEHOME=/path/to/circle
#

CIRCLEHOME ?= ../circle

OBJS	= src/ssd1322display.o

INCLUDE	+= -I include

EXTRACLEAN = src/*.o src/*.d

libssd1322.a: $(OBJS)
	@echo "  AR    $@"
	@rm -f $@
	@$(AR) cr $@ $(OBJS)

include $(CIRCLEHOME)/Rules.mk

-include $(DEPS)

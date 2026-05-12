# Makefile for OV5640 V4L2 capture application
# i.MX6ULL cross-compile

CROSS_COMPILE = /opt/toolchains/arm-linux-gnueabihf-gcc-4.9.4/bin/arm-linux-gnueabihf-
CC            = $(CROSS_COMPILE)gcc

CFLAGS  = -Wall -O2 -std=gnu99
LDFLAGS = -static

TARGET  = ov5640_capture
SRCS    = ov5640_capture.c

all: $(TARGET)

$(TARGET): $(SRCS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "[OK] 编译完成: $(TARGET)"
	@file $(TARGET)

clean:
	rm -f $(TARGET)
	rm -f *.o

.PHONY: all clean

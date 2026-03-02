CC=gcc
CFLAGS=-O2 -g -Wall -Wextra -pthread \
  -I. -Ilvgl \
  -DLV_CONF_INCLUDE_SIMPLE

# LVGL sources (compile everything in lvgl/src)
LVGL_SRC := $(shell find lvgl/src -type f -name '*.c')
APP_SRC := main.c
OBJ := $(LVGL_SRC:.c=.o) $(APP_SRC:.c=.o)

all: demo

demo: $(OBJ)
	$(CC) $(CFLAGS) -o $@ $(OBJ)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f demo $(OBJ)

CC       := gcc
CFLAGS   := -g -Wall -Werror -pedantic-errors
LDFLAGS  := 
LDLIBS   := 

SRC      := minishell.c
OBJS     := $(SRC:.c=.o)
TARGET   := minishell

.PHONY: all clean

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) $^ -o $@ $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f $(OBJS) $(TARGET)


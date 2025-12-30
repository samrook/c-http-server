# The compiler to use
CC = clang

# Compiler flags:
# -Wall -Wextra: Show all warnings (highly recommended for learners)
# -g: Include debugging symbols for GDB/CLion
# -march=native: Performance optimization for your CachyOS CPU
CFLAGS = -Wall -Wextra -g -march=native

# The name of your final program
TARGET = server

# Default rule to build the program
all: $(TARGET)

$(TARGET): main.c
	$(CC) $(CFLAGS) main.c -o $(TARGET)

# Rule to delete the binary and start fresh
clean:
	rm -f $(TARGET)

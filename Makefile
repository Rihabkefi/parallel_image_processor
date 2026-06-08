CC      = gcc
CFLAGS  = -Wall -Wextra -O2 -Iinclude
LDFLAGS = -lpthread

SRC     = src/main.c src/ipc.c src/worker.c
TARGET  = imgprocessor

all: $(TARGET)

$(TARGET): $(SRC)
	$(CC) $(CFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

clean:
	rm -f $(TARGET)
	rm -rf output_images/

run:
	./imgprocessor --processes 2 --threads 2 --filter grayscale

blur:
	./imgprocessor --processes 2 --threads 2 --filter blur

resize:
	./imgprocessor --processes 2 --threads 2 --filter resize

sepia:
	./imgprocessor --processes 2 --threads 2 --filter sepia

benchmark:
	./imgprocessor --benchmark --filter grayscale

.PHONY: all clean run blur resize sepia benchmark

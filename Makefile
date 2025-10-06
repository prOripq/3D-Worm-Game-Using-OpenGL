# =========================================
# Worm Game — Normal Map Implementation for 3D Objects
# =========================================

# Compiler and settings
CXX = g++
CXXFLAGS = -std=c++17 -Wall -O2

# Include directories
INCLUDES = -Iinclude -I/usr/include -I/usr/local/include

# Libraries (for Linux/macOS)
LIBS = -lglfw -lGL -lGLEW -lm

# Files
SRC = main.cpp
OUT = worm_game

# Default target
all: $(OUT)

$(OUT): $(SRC)
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(SRC) -o $(OUT) $(LIBS)

run: $(OUT)
	./$(OUT)

clean:
	rm -f $(OUT)

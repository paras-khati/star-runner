CXX = g++
CXXFLAGS = -std=c++17 -O2 -Wall
LDFLAGS = -lncurses
TARGET = starrunner
SRC = main.cpp

.PHONY: all clean run

all: $(TARGET)

$(TARGET): $(SRC)
	$(CXX) $(CXXFLAGS) $(SRC) -o $(TARGET) $(LDFLAGS)

run: $(TARGET)
	./$(TARGET)

clean:
	rm -f $(TARGET) highscore.txt

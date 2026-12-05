CXX := g++
CXXFLAGS := -std=c++20 -Wall -Wextra -Wpedantic

TARGET := myshell

SOURCES := $(wildcard src/*.cpp)
HEADERS := $(wildcard src/*.h)

.PHONY: all run test clean

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	$(CXX) $(CXXFLAGS) $(SOURCES) -o $(TARGET)

run: $(TARGET)
	./$(TARGET)

test: $(TARGET)
	python3 -m unittest discover -s tests -p "test_*.py" -v

clean:
	rm -f $(TARGET)

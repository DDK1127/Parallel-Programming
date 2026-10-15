CXX := g++
CXXFLAGS := -std=c++17 -O2 -Wall -Wextra -Wpedantic
TARGET := pi.out
SOURCE := pi.cpp

$(TARGET): $(SOURCE)
	$(CXX) $(CXXFLAGS) $(SOURCE) -o $(TARGET)

.PHONY: clean
clean:
	rm -f $(TARGET) gmon.out profiling_result

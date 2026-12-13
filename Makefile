CXX = clang++
CXXFLAGS = -std=c++17 -Wall -Wextra -g

minishell: main.cpp
	$(CXX) $(CXXFLAGS) main.cpp -o minishell

clean:
	rm -f minishell 

.PHONY: clean
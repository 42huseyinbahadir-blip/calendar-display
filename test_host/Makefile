test: test_parser
	./test_parser

test_parser: test_parser.cpp ../src/ics_parser.h
	g++ -std=c++17 -Wall -Wextra -O1 -o test_parser test_parser.cpp

clean:
	rm -f test_parser

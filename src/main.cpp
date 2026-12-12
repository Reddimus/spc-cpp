#include "cli.hpp"

#include <iostream>

int main(int argc, char** argv) {
	return OutlookCommand{std::cin, std::cout, std::cerr}.run(argc, argv);
}

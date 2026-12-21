#include <iostream>
#include <string_view>

#include "libuasset/version.hpp"

namespace {

void print_usage(std::ostream& out) {
    out << "Usage: libuasset-cli [options]\n"
        << "\n"
        << "Options:\n"
        << "  -h, --help     Show this help message\n"
        << "  -V, --version  Show the libuasset version\n";
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 1) {
        print_usage(std::cout);
        return 0;
    }

    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "-h" || argument == "--help") {
            print_usage(std::cout);
            return 0;
        }
        if (argument == "-V" || argument == "--version") {
            std::cout << libuasset::project_name << ' ' << libuasset::version << '\n';
            return 0;
        }
        std::cerr << "Unknown option: " << argument << "\n\n";
        print_usage(std::cerr);
        return 2;
    }

    print_usage(std::cout);
    return 0;
}

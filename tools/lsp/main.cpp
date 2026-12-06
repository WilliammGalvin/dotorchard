#include "server.hpp"

#include <iostream>
#include <orchard/dot/version.hpp>
#include <string>

namespace {

void usage() {
  std::cout << "usage: orchard-dot-lsp [options]\n"
            << "\n"
            << "options:\n"
            << "  --stdio       use stdio transport (default; accepted for\n"
            << "                compatibility with LSP clients)\n"
            << "  --version     print the server version\n"
            << "  -h, --help    show this help\n";
}

} // namespace

int main(int argc, char **argv) {
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];

    if (arg == "-h" || arg == "--help") {
      usage();
      return 0;
    }

    if (arg == "--version") {
      std::cout << orchard::dot::version_string << '\n';
      return 0;
    }

    if (arg == "--stdio")
      continue;

    std::cerr << "unknown argument: " << arg << '\n';
    usage();
    return 2;
  }

  orchard_lsp::Server server;
  return server.run();
}

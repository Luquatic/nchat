// test010.cpp - Literal desktop notification arguments
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include <cstdlib>
#include <iostream>
#include <string>
#include <unistd.h>

#include "desktopnotify.h"
#include "unittest.h"

static const std::string title = "-e 'Ada' 👋 %2";
static const std::string body =
    "\"hello\" %1\n$HOME $(printf expanded) `printf changed` \\";

int main(int argc, char **argv) {
  try {
    // The notification executable is a symlink to this test. Inspect the
    // actual argv received after exec, including the option terminator.
#if defined(__APPLE__)
    const std::string command = "osascript";
#else
    const std::string command = "notify-send";
#endif
    if (argv[0] == command) {
#if defined(__APPLE__)
      unittest::ExpectEqual(int, argc, 6);
      unittest::ExpectEqual(std::string, argv[1], "-e");
      unittest::ExpectEqual(std::string, argv[2],
                            "on run argv\ndisplay notification (item 2 of "
                            "argv) with title (item 1 of argv)\nend run");
#else
      unittest::ExpectEqual(int, argc, 4);
#endif
      unittest::ExpectEqual(std::string, argv[argc - 3], "--");
      unittest::ExpectEqual(std::string, argv[argc - 2], title);
      unittest::ExpectEqual(std::string, argv[argc - 1], body);
      return EXIT_SUCCESS;
    }

    char directory[] = "/tmp/nchat-notify-XXXXXX";
    unittest::ExpectTrue(mkdtemp(directory) != nullptr);
    const std::string executable = std::string(directory) + "/" + command;
    char *self = realpath(argv[0], nullptr);
    unittest::ExpectTrue(self != nullptr);
    const int linked = symlink(self, executable.c_str());
    free(self);
    unittest::ExpectEqual(int, linked, 0);
    unittest::ExpectEqual(int, setenv("PATH", directory, 1), 0);
    const bool sent = DesktopNotify::Send(title, body);
    unlink(executable.c_str());
    rmdir(directory);
    unittest::ExpectTrue(sent);
    unittest::ExpectFalse(DesktopNotify::Send(title, body));
  } catch (const std::exception &error) {
    std::cerr << error.what() << std::endl;
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}

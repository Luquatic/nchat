// desktopnotify.h
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <cerrno>
#include <fcntl.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

extern char **environ;

namespace DesktopNotify {
inline bool Send(const std::string &p_Title, const std::string &p_Body) {
  if ((p_Title.find('\0') != std::string::npos) ||
      (p_Body.find('\0') != std::string::npos))
    return false;

#if defined(__APPLE__)
  std::vector<std::string> args = {
      "osascript",
      "-e",
      "on run argv\ndisplay notification (item 2 of argv) with title (item 1 "
      "of argv)\nend run",
      "--",
      p_Title,
      p_Body};
#else
  std::vector<std::string> args = {"notify-send", "--", p_Title, p_Body};
#endif
  std::vector<char *> argv;
  for (auto &arg : args)
    argv.push_back(&arg[0]);
  argv.push_back(nullptr);

  // Backend output must not overwrite the ncurses screen.
  posix_spawn_file_actions_t actions;
  if (posix_spawn_file_actions_init(&actions) != 0)
    return false;
  int error = posix_spawn_file_actions_addopen(&actions, STDOUT_FILENO,
                                               "/dev/null", O_WRONLY, 0);
  if (!error)
    error = posix_spawn_file_actions_adddup2(&actions, STDOUT_FILENO,
                                             STDERR_FILENO);
  pid_t pid;
  if (!error)
    error = posix_spawnp(&pid, argv.front(), &actions, nullptr, argv.data(),
                         environ);
  posix_spawn_file_actions_destroy(&actions);
  if (error)
    return false;

  int status;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR)
      return false;
  }
  return WIFEXITED(status) && (WEXITSTATUS(status) == 0);
}
} // namespace DesktopNotify

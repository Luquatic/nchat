// uicontroller.cpp
//
// Copyright (c) 2019-2023 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uicontroller.h"

#include <cwchar>

#include <sys/select.h>
#include <unistd.h>

#include "uikeyinput.h"

UiController::UiController() {}

UiController::~UiController() {}

void UiController::Init() {}

void UiController::Cleanup() {}

wint_t UiController::GetKey(int p_TimeOutMs) {
  // ncurses can buffer the tail of an OSC packet (or a following key) even
  // after the terminal fd has been drained. Check it before waiting on select.
  wint_t key = 0;
  if (UiKeyInput::GetWch(&key) != ERR)
    return key;

  fd_set fds;
  FD_ZERO(&fds);
  FD_SET(STDIN_FILENO, &fds);
  int maxfd = STDIN_FILENO;
  struct timeval tv = {(p_TimeOutMs / 1000), (p_TimeOutMs % 1000) * 1000};
  key = 0;
  select(maxfd + 1, &fds, NULL, NULL,
         &tv); // ignore select() rv to get resize events
  if (FD_ISSET(STDIN_FILENO, &fds)) {
    if (UiKeyInput::GetWch(&key) == ERR)
      key = 0;
  }

  return key;
}

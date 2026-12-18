// uikeyinput.h
//
// Copyright (c) 2023 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#pragma once

#include <atomic>
#include <ncurses.h>

#include "uiterminalpaste.h"

class UiKeyInput {
public:
  static void Init();
  static void SetPasteEvents(bool p_Enabled);
  static bool IsPasteKey(wint_t p_Key);
  static UiTerminalPaste::Paste TakePaste();
  static void CancelPastes();
  static uint64_t GetPasteContext();
  static int GetWch(wint_t *p_Wch);
  static void EnableMetaSendsEsc();
  static void RestoreMetaSendsEsc();

private:
  static wint_t m_PasteKey;
  static UiTerminalPaste m_Paste;
  static std::atomic<uint64_t> m_PasteContext;
};

// uikeyinput.cpp
//
// Copyright (c) 2023 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uikeyinput.h"

#include <cstdio>

#include <ncurses.h>

#include "uikeyconfig.h"

wint_t UiKeyInput::m_PasteKey = 0;
UiTerminalPaste UiKeyInput::m_Paste;
std::atomic<uint64_t> UiKeyInput::m_PasteContext{ 1 };

void UiKeyInput::Init()
{
  m_PasteKey = UiKeyConfig::GetKeyCode("\\33\\135\\65\\65\\62\\62\\73"); // ESC ] 5522 ;
  SetPasteEvents(true);
}

void UiKeyInput::SetPasteEvents(bool p_Enabled)
{
  // Unsupported terminals ignore this private mode and retain their usual paste.
  printf(p_Enabled ? "\033[?5522h" : "\033[?5522l");
  fflush(stdout);
  m_Paste.CancelPacket();
  keypad(stdscr, TRUE);
}

bool UiKeyInput::IsPasteKey(wint_t p_Key)
{
  return m_PasteKey && (p_Key == m_PasteKey);
}

UiTerminalPaste::Paste UiKeyInput::TakePaste()
{
  m_Paste.SetContext(GetPasteContext());
  return m_Paste.TakePaste();
}

void UiKeyInput::CancelPastes()
{
  // Chat changes can originate in a protocol callback on another thread.
  ++m_PasteContext;
}

uint64_t UiKeyInput::GetPasteContext()
{
  return m_PasteContext.load();
}

int UiKeyInput::GetWch(wint_t* p_Wch)
{
  m_Paste.SetContext(GetPasteContext());
  m_Paste.Expire(std::chrono::steady_clock::now());
  while (true)
  {
    if (m_Paste.HasPaste())
    {
      *p_Wch = m_PasteKey;
      return KEY_CODE_YES;
    }

    const int rv = get_wch(p_Wch);
    if (rv == ERR) return rv;
    if (rv == KEY_CODE_YES)
    {
      *p_Wch = UiKeyConfig::GetOffsettedKeyCode(*p_Wch, true);
    }

    if (m_Paste.InPacket() && (rv == OK))
    {
      // Ctrl+Q must remain usable even if a terminal packet lost its terminator.
      if (*p_Wch == 17)
      {
        m_Paste.CancelPacket();
        flushinp();
        keypad(stdscr, TRUE);
        return rv;
      }
      m_Paste.Feed(static_cast<char>(*p_Wch));
      if (!m_Paste.InPacket())
      {
        keypad(stdscr, TRUE);
        std::string request;
        while (!(request = m_Paste.TakeRequest()).empty())
        {
          fwrite(request.data(), 1, request.size(), stdout);
        }
        fflush(stdout);
      }
    }
    else if (IsPasteKey(*p_Wch))
    {
      m_Paste.BeginPacket();
      // Packet bodies are ASCII, not key sequences. In particular, do not wait
      // ESCDELAY for the ST terminator at the end of every image chunk.
      keypad(stdscr, FALSE);
    }
    else
    {
      return rv;
    }
  }
}

void UiKeyInput::EnableMetaSendsEsc()
{
  // save xterm meta/alt sends escape modes, then enable them, so that alt-key
  // combinations are sent esc-prefixed (ignored by terminals not supporting it)
  printf("\033[?1036;1039s\033[?1036;1039h");
}

void UiKeyInput::RestoreMetaSendsEsc()
{
  // restore xterm meta/alt sends escape modes
  printf("\033[?1036;1039r");
}

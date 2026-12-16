// uimodel.cpp
//
// Copyright (c) 2019-2026 Kristofer Berggren
// All rights reserved.
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uimodel.h"

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <fstream>

#include <ncurses.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "appconfig.h"
#include "messagecache.h"
#include "apputil.h"
#include "clipboard.h"
#include "composescript.h"
#include "describescript.h"
#include "desktopnotify.h"
#include "fileutil.h"
#include "log.h"
#include "numutil.h"
#include "protocolutil.h"
#include "sethelp.h"
#include "status.h"
#include "strutil.h"
#include "sysutil.h"
#include "timeutil.h"
#include "uidialog.h"
#include "uichatlistdialog.h"
#include "uiconfig.h"
#include "uicontactlistdialog.h"
#include "uigroupmemberlistdialog.h"
#include "uicontroller.h"
#include "uiemojilistdialog.h"
#include "uifilelistdialog.h"
#include "uikeyconfig.h"
#include "uikeyinput.h"
#include "uimessagedialog.h"
#include "uireactionpreview.h"
#include "uiskintonelistdialog.h"
#include "uitextinputdialog.h"
#include "uivimmotion.h"
#include "uiview.h"

// ---------------------------------------------------------------------
// Vim motion helpers (pure, operate on raw wstring indices)
// ---------------------------------------------------------------------
namespace
{
  int VimAdvance(const std::wstring& s, int pos, int count)
  {
    while ((count-- > 0) && (pos < (int)s.size())) pos = StrUtil::NextCursorPos(s, pos);
    return pos;
  }

  void VimReplace(std::wstring& s, int& pos, int count, wchar_t ch)
  {
    int end = pos;
    int replaced = 0;
    while ((replaced < count) && (end < (int)s.size()))
    {
      end = StrUtil::NextCursorPos(s, end);
      ++replaced;
    }
    s.replace(pos, end - pos, replaced, ch);
    pos += replaced - 1;
  }

  // 0 = whitespace, 1 = word char (alnum/_), 2 = punctuation
  int VimCharClass(wchar_t c)
  {
    if ((c == L' ') || (c == L'\t') || (c == L'\n')) return 0;
    if (iswalnum((wint_t)c) || (c == L'_')) return 1;
    return 2;
  }

  int VimLineStart(const std::wstring& s, int p)
  {
    while ((p > 0) && (s[p - 1] != L'\n'))
    {
      --p;
    }
    return p;
  }

  int VimLineEnd(const std::wstring& s, int p)
  {
    int n = (int)s.size();
    while ((p < n) && (s[p] != L'\n'))
    {
      ++p;
    }
    return p;
  }

  int VimFirstNonBlank(const std::wstring& s, int p)
  {
    int b = VimLineStart(s, p);
    int e = VimLineEnd(s, p);
    while ((b < e) && ((s[b] == L' ') || (s[b] == L'\t')))
    {
      ++b;
    }
    return b;
  }

  // w: start of next word
  int VimWordFwd(const std::wstring& s, int p)
  {
    int n = (int)s.size();
    if (p >= n) return n;
    int cls = VimCharClass(s[p]);
    if (cls != 0)
    {
      while ((p < n) && (VimCharClass(s[p]) == cls))
      {
        ++p;
      }
    }
    while ((p < n) && (VimCharClass(s[p]) == 0))
    {
      ++p;
    }
    return p;
  }

  // e: end of next word (target char inclusive)
  int VimWordEnd(const std::wstring& s, int p)
  {
    int n = (int)s.size();
    if (p >= n - 1) return n > 0 ? n - 1 : 0;
    ++p;
    while ((p < n) && (VimCharClass(s[p]) == 0))
    {
      ++p;
    }
    if (p >= n) return n - 1;
    int cls = VimCharClass(s[p]);
    while ((p + 1 < n) && (VimCharClass(s[p + 1]) == cls))
    {
      ++p;
    }
    return p;
  }

  // b: start of previous word
  int VimWordBack(const std::wstring& s, int p)
  {
    if (p <= 0) return 0;
    --p;
    while ((p > 0) && (VimCharClass(s[p]) == 0))
    {
      --p;
    }
    if (p <= 0) return 0;
    int cls = VimCharClass(s[p]);
    while ((p > 0) && (VimCharClass(s[p - 1]) == cls))
    {
      --p;
    }
    return p;
  }

  // f/t forward: find char c after p. till=true -> stop one before.
  // returns -1 if not found.
  int VimFindFwd(const std::wstring& s, int p, wchar_t c, bool till)
  {
    int n = (int)s.size();
    for (int i = p + 1; i < n; ++i)
    {
      if (s[i] == L'\n') break; // motions stay on current line
      if (s[i] == c) return till ? i - 1 : i;
    }
    return -1;
  }

  int VimFindBack(const std::wstring& s, int p, wchar_t c, bool till)
  {
    for (int i = p - 1; i >= 0; --i)
    {
      if (s[i] == L'\n') break;
      if (s[i] == c)
      {
        if (till) return StrUtil::NextCursorPos(s, i);
        return i;
      }
    }
    return -1;
  }

  // ): start of next sentence (after . ! ? followed by space/newline)
  int VimSentenceFwd(const std::wstring& s, int p)
  {
    int n = (int)s.size();
    int i = p;
    while (i < n)
    {
      wchar_t c = s[i];
      if ((c == L'.') || (c == L'!') || (c == L'?'))
      {
        ++i;
        while ((i < n) && ((s[i] == L' ') || (s[i] == L'\t') || (s[i] == L'\n')))
        {
          ++i;
        }
        if (i > p) return i;
      }
      else
      {
        ++i;
      }
    }
    return n;
  }

  // (: start of current/previous sentence
  int VimSentenceBack(const std::wstring& s, int p)
  {
    int i = p - 1;
    while ((i > 0) && ((s[i] == L' ') || (s[i] == L'\t') || (s[i] == L'\n')))
    {
      --i;
    }
    while (i > 0)
    {
      wchar_t c = s[i - 1];
      if ((c == L'.') || (c == L'!') || (c == L'?'))
      {
        int j = i;
        while ((j < (int)s.size()) && ((s[j] == L' ') || (s[j] == L'\t') || (s[j] == L'\n')))
        {
          ++j;
        }
        if (j < p) return j;
      }
      --i;
    }
    return 0;
  }

  // }: next blank line (paragraph boundary)
  int VimParaFwd(const std::wstring& s, int p)
  {
    int n = (int)s.size();
    int i = VimLineEnd(s, p);
    while (i < n)
    {
      if ((s[i] == L'\n') && (i + 1 < n) && (s[i + 1] == L'\n')) return i + 1;
      ++i;
    }
    return n;
  }

  // {: previous blank line
  int VimParaBack(const std::wstring& s, int p)
  {
    int i = VimLineStart(s, p);
    if (i > 0) i -= 1; // step onto preceding newline
    while (i > 0)
    {
      if ((s[i] == L'\n') && (s[i - 1] == L'\n')) return i;
      --i;
    }
    return 0;
  }

  // iw / aw: returns [lo, hi) covering the word (or whitespace run) at p.
  // around=true → also consume trailing whitespace; if none, consume leading.
  void VimWordObjectRange(const std::wstring& s, int p, bool around, int& lo, int& hi)
  {
    int n = (int)s.size();
    if (n == 0) { lo = hi = 0; return; }
    if (p >= n) p = n - 1;
    if (p < 0) p = 0;
    int cls = VimCharClass(s[p]);
    lo = p;
    while ((lo > 0) && (VimCharClass(s[lo - 1]) == cls)) --lo;
    hi = p;
    while ((hi < n) && (VimCharClass(s[hi]) == cls)) ++hi;
    if (around)
    {
      if (cls == 0)
      {
        // aw on whitespace: extend over adjacent non-whitespace word
        while ((hi < n) && (VimCharClass(s[hi]) != 0)) ++hi;
      }
      else
      {
        int th = hi;
        while ((th < n) && (VimCharClass(s[th]) == 0) && (s[th] != L'\n')) ++th;
        if (th > hi) { hi = th; }
        else
        {
          while ((lo > 0) && (VimCharClass(s[lo - 1]) == 0) && (s[lo - 1] != L'\n')) --lo;
        }
      }
    }
  }

  // i"/a" i'/a' i`/a`  — quote text-objects on current line.
  // around=true includes the quote chars (and one trailing or leading space).
  bool VimQuoteObjectRange(const std::wstring& s, int p, wchar_t q, bool around, int& lo, int& hi)
  {
    int ls = VimLineStart(s, p);
    int le = VimLineEnd(s, p);
    // Find first quote at-or-after line start, count to determine pairing.
    int first = -1;
    for (int i = ls; i <= std::min(p, le - 1); ++i)
    {
      if (s[i] == q) { if (first < 0) first = i; }
    }
    int open = -1, close = -1;
    if ((first >= 0) && (first < p) && (s[first] == q))
    {
      // p is inside or after a quote opened at `first`; find its mate after p
      open = first;
      for (int i = p; i < le; ++i) { if (s[i] == q) { close = i; break; } }
      if (close < 0) { open = -1; }
    }
    if (open < 0)
    {
      // p is on or before opening quote — find next quote ≥ p, then mate
      int a = -1, b = -1;
      for (int i = std::max(ls, p); i < le; ++i) { if (s[i] == q) { a = i; break; } }
      if (a >= 0) for (int i = a + 1; i < le; ++i) { if (s[i] == q) { b = i; break; } }
      if ((a < 0) || (b < 0)) return false;
      open = a; close = b;
    }
    if (around)
    {
      lo = open;
      hi = close + 1;
      // trailing space, else leading
      if ((hi < le) && (s[hi] == L' ')) { while ((hi < le) && (s[hi] == L' ')) ++hi; }
      else if ((lo > ls) && (s[lo - 1] == L' ')) { while ((lo > ls) && (s[lo - 1] == L' ')) --lo; }
    }
    else
    {
      lo = open + 1;
      hi = close;
    }
    return hi > lo;
  }

  // i(/a( i[/a[ i{/a{ i</a<  — balanced bracket text-objects.
  bool VimBracketObjectRange(const std::wstring& s, int p, wchar_t openc, wchar_t closec, bool around, int& lo, int& hi)
  {
    int n = (int)s.size();
    if (n == 0) return false;
    // walk left counting balance; start at p (or p-1 if on close)
    int depth = 1;
    p = std::min(p, n - 1);
    int start = (s[p] == closec) ? p - 1 : p;
    int open = -1;
    for (int i = start; i >= 0; --i)
    {
      if (s[i] == closec) ++depth;
      else if (s[i] == openc) { --depth; if (depth == 0) { open = i; break; } }
    }
    if (open < 0) return false;
    depth = 1;
    int close = -1;
    for (int i = open + 1; i < n; ++i)
    {
      if (s[i] == openc) ++depth;
      else if (s[i] == closec) { --depth; if (depth == 0) { close = i; break; } }
    }
    if (close < 0) return false;
    if (around) { lo = open; hi = close + 1; }
    else { lo = open + 1; hi = close; }
    return hi > lo;
  }

  // is/as — sentence text-object built on VimSentenceFwd/Back semantics.
  bool VimSentenceObjectRange(const std::wstring& s, int p, bool around, int& lo, int& hi)
  {
    int n = (int)s.size();
    if (n == 0) return false;
    // start: previous sentence boundary at-or-before p
    int sb = VimSentenceBack(s, std::min(p + 1, n));
    lo = sb;
    // end: next sentence boundary after p
    int ne = VimSentenceFwd(s, p);
    hi = ne;
    if (around)
    {
      // include trailing whitespace already consumed by SentenceFwd; if at EOF, eat leading
      if ((hi >= n) && (lo > 0))
      {
        while ((lo > 0) && ((s[lo - 1] == L' ') || (s[lo - 1] == L'\t'))) --lo;
      }
    }
    else
    {
      // strip trailing whitespace from hi
      while ((hi > lo) && ((s[hi - 1] == L' ') || (s[hi - 1] == L'\t') || (s[hi - 1] == L'\n'))) --hi;
    }
    return hi > lo;
  }

  // ip/ap — paragraph text-object using blank-line boundaries.
  bool VimParaObjectRange(const std::wstring& s, int p, bool around, int& lo, int& hi)
  {
    int n = (int)s.size();
    if (n == 0) return false;
    int i = std::min(p, n - 1);
    // back to start of paragraph
    while ((i > 0) && !((s[i] == L'\n') && (i > 0) && (s[i - 1] == L'\n'))) --i;
    if ((i > 0) && (s[i] == L'\n')) ++i;
    lo = i;
    int j = std::min(p, n - 1);
    while ((j < n) && !((j + 1 < n) && (s[j] == L'\n') && (s[j + 1] == L'\n'))) ++j;
    hi = std::min(n, j + 1);
    if (around)
    {
      // include one trailing blank line if available
      if ((hi < n) && (s[hi] == L'\n')) ++hi;
    }
    return hi > lo;
  }
}

// ---------------------------------------------------------------------
// UiModel::Impl
// ---------------------------------------------------------------------

const std::pair<std::string, std::string> UiModel::Impl::s_ChatNone;

UiModel::Impl::Impl(UiModel* p_UiModel)
{
  m_View = std::make_shared<UiView>(p_UiModel);
}

UiModel::Impl::~Impl()
{
}

void UiModel::Impl::Init()
{
  m_View->Init();
  m_VimMode = (UiConfig::GetNum("vim_mode") == 1);
  m_VimInsertEscape = StrUtil::ToWString(UiConfig::GetStr("vim_insert_escape"));
  m_VimInsertEscapeTimeoutMs = UiConfig::GetNum("vim_insert_escape_timeout_ms");
  m_VimInsertMode = false; // start in normal mode, matching Vim
  if (m_VimMode)
  {
    fputs("\033[2 q", stdout); // steady block cursor: start in normal mode
    fflush(stdout);
  }
}

void UiModel::Impl::Cleanup()
{
  if (m_VimMode)
  {
    fputs("\033[0 q", stdout); // restore terminal default cursor
    fflush(stdout);
  }
}

void UiModel::Impl::AnyUserKeyInput()
{
  // set current chat upon any user interaction
  if (SetCurrentChatIndexIfNotSet())
  {
    LOG_TRACE("set current chat on key input");
  }

  if (m_HomeFetchAll)
  {
    LOG_TRACE("home fetch stopped");
    m_HomeFetchAll = false;
  }
}

void UiModel::Impl::TerminalResize()
{
  SetHelpOffset(0);
  ReinitView();
  if (m_ChatNavigation.IsFocused() && !m_View->IsListVisible())
  {
    CancelChatNavigation();
  }
}

void UiModel::Impl::TerminalControlPause()
{
  m_TermLines = LINES;
  m_TermCols = COLS;
  UiKeyInput::SetPasteEvents(false);
  printf("\033[?1004l"); // disable terminal focus in/out event
  UiKeyInput::RestoreMetaSendsEsc();
  fflush(stdout);
  endwin();
}

void UiModel::Impl::TerminalControlResume()
{
  refresh();
  printf("\033[?1004h"); // enable terminal focus in/out event
  UiKeyInput::EnableMetaSendsEsc();
  fflush(stdout);
  wint_t key = 0;
  while (UiKeyInput::GetWch(&key) != ERR)
  {
    // Discard any remaining input
    if (UiKeyInput::IsPasteKey(key)) UiKeyInput::TakePaste();
  }
  UiKeyInput::SetPasteEvents(true);

  // check if terminal was resized while controlled by external program
  struct winsize ws;
  if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0)
  {
    if (ws.ws_row != m_TermLines || ws.ws_col != m_TermCols)
    {
      resizeterm(ws.ws_row, ws.ws_col);
      TerminalResize();
    }
  }
}

void UiModel::Impl::OnKeyDecreaseListWidth()
{
  AnyUserKeyInput();
  m_View->DecreaseListWidth();
  ReinitView();
  if (m_ChatNavigation.IsFocused() && !m_View->IsListVisible())
  {
    CancelChatNavigation();
  }
}

void UiModel::Impl::OnKeyIncreaseListWidth()
{
  AnyUserKeyInput();
  m_View->IncreaseListWidth();
  ReinitView();
}

void UiModel::Impl::OnKeyToggleHelp()
{
  AnyUserKeyInput();
  m_View->SetHelpEnabled(!m_View->GetHelpEnabled());
  ReinitView();
}

void UiModel::Impl::OnKeyToggleList()
{
  AnyUserKeyInput();
  if (m_ChatNavigation.IsFocused())
  {
    UiKeyInput::CancelPastes();
    m_ChatNavigation.Cancel();
    m_ChatNavigationPendingG = false;
  }
  m_View->SetListEnabled(!m_View->GetListEnabled());
  ReinitView();
}

void UiModel::Impl::OnKeyToggleTop()
{
  AnyUserKeyInput();
  m_View->SetTopEnabled(!m_View->GetTopEnabled());
  ReinitView();
}

void UiModel::Impl::OnKeyToggleEmoji()
{
  AnyUserKeyInput();
  m_View->SetEmojiEnabled(!m_View->GetEmojiEnabled());
  EntryConvertEmojiEnabled();
  UpdateList();
  UpdateStatus();
  UpdateHistory();
  UpdateEntry();
}

void UiModel::Impl::OnKeySendMsg()
{
  AnyUserKeyInput();
  bool editMessageActive = GetEditMessageActive();
  if (editMessageActive)
  {
    SaveEditMessage();
  }
  else
  {
    SendMessage();
  }
}

void UiModel::Impl::SendMessage()
{
  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  std::wstring& entryStr = m_EntryStr[profileId][chatId];
  int& entryPos = m_EntryPos[profileId][chatId];

  if (entryStr.empty()) return;

  std::shared_ptr<SendMessageRequest> sendMessageRequest = std::make_shared<SendMessageRequest>();
  sendMessageRequest->chatId = chatId;
  sendMessageRequest->chatMessage.text = EntryStrToSendStr(entryStr);
  sendMessageRequest->chatMessage.mentions = ParseMentions(profileId, chatId,
                                                           sendMessageRequest->chatMessage.text);

  if (GetSelectMessageActive())
  {
    AddQuoteFromSelectedMessage(sendMessageRequest->chatMessage);
    SetSelectMessageActive(false);
  }

  AddPendingSend(profileId, chatId, sendMessageRequest->chatMessage.text, entryStr, false /*p_IsCaption*/);
  SendProtocolRequest(profileId, sendMessageRequest);

  ResetVimEdit();
  entryStr.clear();
  entryPos = 0;

  UpdateEntry();
  ResetMessageOffset();
  SetHistoryInteraction(true);
}

void UiModel::Impl::OnKeyOtherCommandsHelp()
{
  AnyUserKeyInput();
  SetHelpOffset(GetHelpOffset() + 1);
  m_View->Draw();
}

void UiModel::Impl::EntryKeyHandler(wint_t p_Key)
{
  AnyUserKeyInput();

  if (m_VimMode && m_VimInsertMode)
  {
    BeginVimEdit();
  }

  static wint_t keyDown = UiKeyConfig::GetKey("down");
  static wint_t keyUp = UiKeyConfig::GetKey("up");
  static wint_t keyLeft = UiKeyConfig::GetKey("left");
  static wint_t keyRight = UiKeyConfig::GetKey("right");
  static wint_t keyBackspace = UiKeyConfig::GetKey("backspace");
  static wint_t keyBackspaceAlt = UiKeyConfig::GetKey("backspace_alt");
  static wint_t keyDelete = UiKeyConfig::GetKey("delete");
  static wint_t keyDeleteLineAfterCursor = UiKeyConfig::GetKey("delete_line_after_cursor");
  static wint_t keyDeleteLineBeforeCursor = UiKeyConfig::GetKey("delete_line_before_cursor");
  static wint_t keyBeginLine = UiKeyConfig::GetKey("begin_line");
  static wint_t keyEndLine = UiKeyConfig::GetKey("end_line");
  static wint_t keyBackwardWord = UiKeyConfig::GetKey("backward_word");
  static wint_t keyForwardWord = UiKeyConfig::GetKey("forward_word");
  static wint_t keyBackwardKillWord = UiKeyConfig::GetKey("backward_kill_word");
  static wint_t keyKillWord = UiKeyConfig::GetKey("kill_word");
  static wint_t keyLinebreak = UiKeyConfig::GetKey("linebreak");
  static wint_t keyTab = UiKeyConfig::GetKey("tab");

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  int& entryPos = m_EntryPos[profileId][chatId];
  std::wstring& entryStr = m_EntryStr[profileId][chatId];

  const int messageCount = m_MessageVec[profileId][chatId].size();
  int& messageOffset = m_MessageOffset[profileId][chatId];
  int& messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];

  if (p_Key == keyUp)
  {
    if (GetSelectMessageActive() && !GetEditMessageActive())
    {
      messageSelectionOffset = std::min(messageSelectionOffset + 1, messageCount - 1);
      const int visibleMessageCount = std::max(m_View->GetHistoryShowCount(), 1);
      if (messageSelectionOffset >= (messageOffset + visibleMessageCount))
      {
        ++messageOffset;
        while (!m_MessageOffsetStack[profileId][chatId].empty())
        {
          m_MessageOffsetStack[profileId][chatId].pop();
        }
      }
      RequestMessagesCurrentChat();
    }
    else
    {
      if ((entryPos == 0) && (messageCount > 0) && !GetEditMessageActive())
      {
        SetSelectMessageActive(true);
      }
      else
      {
        int cx = 0;
        int cy = 0;
        int width = m_View->GetEntryWidth();
        std::vector<std::wstring> lines =
          StrUtil::WordWrap(entryStr, width, false, false, false, 2, entryPos, cy, cx);
        if (cy > 0)
        {
          int stepsBack = 0;
          int prevLineLen = lines.at(cy - 1).size();
          if (prevLineLen > cx)
          {
            stepsBack = prevLineLen + 1;
          }
          else
          {
            stepsBack = cx + 1;
          }

          stepsBack = std::min(stepsBack, width);
          entryPos = NumUtil::Bound(0, entryPos - stepsBack, (int)entryStr.size());
          entryPos = StrUtil::SnapCursorPos(entryStr, entryPos);
        }
        else
        {
          entryPos = 0;
        }
      }
    }

    UpdateHistory();
  }
  else if (p_Key == keyDown)
  {
    if (GetSelectMessageActive() && !GetEditMessageActive())
    {
      if (messageSelectionOffset > messageOffset)
      {
        --messageSelectionOffset;
      }
      else if (messageOffset > 0)
      {
        --messageSelectionOffset;
        --messageOffset;
        while (!m_MessageOffsetStack[profileId][chatId].empty())
        {
          m_MessageOffsetStack[profileId][chatId].pop();
        }
      }
      else
      {
        SetSelectMessageActive(false);
      }
    }
    else
    {
      if (entryPos < (int)entryStr.size())
      {
        int cx = 0;
        int cy = 0;
        int width = m_View->GetEntryWidth();
        std::vector<std::wstring> lines =
          StrUtil::WordWrap(entryStr, width, false, false, false, 2, entryPos, cy, cx);

        int stepsForward = (int)lines.at(cy).size() - cx + 1;
        if ((cy + 1) < (int)lines.size())
        {
          if ((int)lines.at(cy + 1).size() > cx)
          {
            stepsForward += cx;
          }
          else
          {
            stepsForward += lines.at(cy + 1).size();
          }
        }

        stepsForward = std::min(stepsForward, width);
        entryPos = NumUtil::Bound(0, entryPos + stepsForward, (int)entryStr.size());
        entryPos = StrUtil::SnapCursorPos(entryStr, entryPos);
      }
    }

    UpdateHistory();
  }
  else if (p_Key == keyLeft)
  {
    entryPos = StrUtil::PrevCursorPos(entryStr, entryPos);
  }
  else if (p_Key == keyRight)
  {
    entryPos = StrUtil::NextCursorPos(entryStr, entryPos);
  }
  else if ((p_Key == keyBackspace) || (p_Key == keyBackspaceAlt))
  {
    if (entryPos > 0)
    {
      const int prevPos = StrUtil::PrevCursorPos(entryStr, entryPos);
      entryStr.erase(prevPos, entryPos - prevPos);
      entryPos = prevPos;
      SetTyping(profileId, chatId, true);
    }
  }
  else if (p_Key == keyDelete)
  {
    if (entryPos < (int)entryStr.size())
    {
      const int nextPos = StrUtil::NextCursorPos(entryStr, entryPos);
      entryStr.erase(entryPos, nextPos - entryPos);
      SetTyping(profileId, chatId, true);
    }
  }
  else if (p_Key == keyDeleteLineAfterCursor)
  {
    StrUtil::DeleteToNextMatch(entryStr, entryPos, 0, L"\n");
    SetTyping(profileId, chatId, true);
  }
  else if (p_Key == keyDeleteLineBeforeCursor)
  {
    StrUtil::DeleteToPrevMatch(entryStr, entryPos, -1, L"\n");
    SetTyping(profileId, chatId, true);
  }
  else if (p_Key == keyBeginLine)
  {
    StrUtil::JumpToPrevMatch(entryStr, entryPos, -1, L"\n");
  }
  else if (p_Key == keyEndLine)
  {
    StrUtil::JumpToNextMatch(entryStr, entryPos, 0, L"\n");
  }
  else if (p_Key == keyBackwardWord)
  {
    StrUtil::JumpToPrevMatch(entryStr, entryPos, -2, L" \n");
  }
  else if (p_Key == keyForwardWord)
  {
    StrUtil::JumpToNextMatch(entryStr, entryPos, 1, L" \n");
  }
  else if (p_Key == keyBackwardKillWord)
  {
    StrUtil::DeleteToPrevMatch(entryStr, entryPos, -1, L" \n");
    SetTyping(profileId, chatId, true);
  }
  else if (p_Key == keyKillWord)
  {
    StrUtil::DeleteToNextMatch(entryStr, entryPos, 0, L" \n");
    SetTyping(profileId, chatId, true);
  }
  else if (p_Key == keyLinebreak)
  {
    wint_t keyLF = 0xA;
    entryStr.insert(entryPos++, 1, keyLF);
    SetTyping(profileId, chatId, true);
  }
  else if (p_Key == keyTab)
  {
    static const int tabSize = UiConfig::GetNum("tab_size");
    wint_t keySpace = 0x20;
    for (int i = 0; i < tabSize; ++i)
    {
      entryStr.insert(entryPos++, 1, keySpace);
    }

    SetTyping(profileId, chatId, true);
  }
  else if (StrUtil::IsValidTextKey(p_Key))
  {
    entryStr.insert(entryPos++, 1, p_Key);
    if (p_Key > 0xff)
    {
      if (StrUtil::WStringWidth(std::wstring(1, p_Key)) > 1)
      {
        entryStr.insert(entryPos++, std::wstring(1, (wchar_t)EMOJI_PAD));
      }
    }

    SetTyping(profileId, chatId, true);
  }
  else
  {
    return;
  }

  UpdateEntry();
}

void UiModel::Impl::SetVimInsertMode(bool p_Insert)
{
  if (p_Insert && !m_VimInsertMode)
  {
    BeginVimEdit();
  }
  else if (!p_Insert && m_VimInsertMode)
  {
    CommitAllVimEdits();
  }
  m_VimInsertMode = p_Insert;
  m_VimInsertEscapeTimeMs = 0;
  ResetVimPendingCommand();
  // DECSCUSR: steady bar in insert, steady block in normal
  fputs(p_Insert ? "\033[6 q" : "\033[2 q", stdout);
  fflush(stdout);
  m_View->SetStatusDirty(true);
  UpdateHelp();
}

void UiModel::Impl::ResetVimPendingCommand()
{
  m_VimCount = 0;
  m_VimOperatorCount = 1;
  m_VimPendingKey = 0;
  m_VimPendingG = false;
  m_VimPendingFind = 0;
  m_VimPendingTextObj = 0;
  m_VimPendingReplace = false;
}

void UiModel::Impl::BeginVimEdit()
{
  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  m_VimEditHistory.Begin(profileId, chatId, m_EntryStr[profileId][chatId], m_EntryPos[profileId][chatId]);
}

void UiModel::Impl::CommitVimEdit()
{
  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  m_VimEditHistory.Commit(profileId, chatId, m_EntryStr[profileId][chatId]);
}

void UiModel::Impl::CommitAllVimEdits()
{
  for (const auto& profile : m_EntryStr)
  {
    for (const auto& chat : profile.second)
    {
      m_VimEditHistory.Commit(profile.first, chat.first, chat.second);
    }
  }
}

void UiModel::Impl::ResetVimEdit()
{
  m_VimEditHistory.Reset(m_CurrentChat.first, m_CurrentChat.second);
}

void UiModel::Impl::UndoVimEdit()
{
  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  std::wstring& entryStr = m_EntryStr[profileId][chatId];
  int& entryPos = m_EntryPos[profileId][chatId];

  m_VimEditHistory.Commit(profileId, chatId, entryStr);
  if (m_VimEditHistory.Undo(profileId, chatId, entryStr, entryPos))
  {
    entryPos = NumUtil::Bound(0, entryPos, (int)entryStr.size());
    SetTyping(profileId, chatId, true);
    UpdateEntry();
  }
}

std::wstring UiModel::Impl::GetVimClipboardText()
{
  std::string text = StrUtil::Textize(Clipboard::GetText());
  if (m_View->GetEmojiEnabled())
  {
    text = StrUtil::Emojize(text, true /*p_Pad*/);
  }
  SanitizeEntryStr(text);
  return StrUtil::ToWString(text);
}

std::vector<UiChatListItem> UiModel::Impl::GetChatListItems()
{
  std::vector<UiChatListItem> items;
  items.reserve(m_ChatVec.size());
  for (const auto& profileChat : m_ChatVec)
  {
    const std::string name = GetContactListName(profileChat.first, profileChat.second,
                                                true /*p_AllowId*/, true /*p_AllowAlias*/);
    if (name.empty()) continue;
    items.push_back(UiChatListItem{ profileChat.first, profileChat.second, name, name });
  }
  return items;
}

void UiModel::Impl::FocusChatNavigation()
{
  if (m_EditMessageActive) return;

  if (!m_View->EnsureListVisible()) return;
  ReinitView();
  if (!m_View->IsListVisible()) return;

  UiKeyInput::CancelPastes();
  ResetVimPendingCommand();
  const std::vector<UiChatListItem> items = GetChatListItems();
  m_ChatNavigation.Focus(items, m_CurrentChat.first, m_CurrentChat.second);
  m_ChatNavigationPendingG = false;
  UpdateList(false);
  UpdateHelp();
  UpdateEntry();
}

bool UiModel::Impl::CanFocusChatNavigation() const
{
  return m_VimMode && !m_VimInsertMode && !m_VimVisual &&
    (m_VimPendingKey == 0) && !m_VimPendingG && (m_VimPendingFind == 0) &&
    (m_VimPendingTextObj == 0) && !m_VimPendingReplace;
}

void UiModel::Impl::CancelChatNavigation()
{
  if (m_ChatNavigation.IsFocused()) UiKeyInput::CancelPastes();
  m_ChatNavigation.Cancel();
  m_ChatNavigationPendingG = false;
  UpdateList(false);
  UpdateHelp();
  UpdateEntry();
}

std::vector<UiChatListItem> UiModel::Impl::GetChatNavigationVisibleItems()
{
  return m_ChatNavigation.GetVisibleItems();
}

void UiModel::Impl::ChatNavigationKeyHandler(wint_t p_Key)
{
  static const wint_t keyEscape = 27;
  static const wint_t keyOk = UiKeyConfig::GetKey("ok");
  static const wint_t keyUp = UiKeyConfig::GetKey("up");
  static const wint_t keyDown = UiKeyConfig::GetKey("down");
  static const wint_t keyBackspace = UiKeyConfig::GetKey("backspace");
  static const wint_t keyBackspaceAlt = UiKeyConfig::GetKey("backspace_alt");
  static const wint_t keyCtrlN = UiKeyConfig::GetKeyCode("KEY_CTRLN");
  static const wint_t keyCtrlP = UiKeyConfig::GetKeyCode("KEY_CTRLP");
  static const wint_t keyCtrlX = UiKeyConfig::GetKeyCode("KEY_CTRLX");

  AnyUserKeyInput();
  const std::vector<UiChatListItem> items = GetChatListItems();
  const bool filtering = m_ChatNavigation.IsFiltering();

  if (p_Key == keyEscape)
  {
    m_ChatNavigation.Escape(items, m_CurrentChat.first, m_CurrentChat.second);
  }
  else if (!filtering && (p_Key == L'q'))
  {
    m_ChatNavigation.Cancel();
  }
  else if ((p_Key == keyOk) || (!filtering && (p_Key == L'l')))
  {
    if (m_ChatNavigation.HasCandidate())
    {
      const UiChatListItem candidate = m_ChatNavigation.GetCandidate();
      UiKeyInput::CancelPastes();
      m_ChatNavigation.Cancel();
      m_ChatNavigationPendingG = false;
      GotoChat(std::make_pair(candidate.profileId, candidate.chatId));
      return;
    }
  }
  else if (!filtering && m_ChatNavigationPendingG)
  {
    m_ChatNavigationPendingG = false;
    if (p_Key == L'g')
    {
      m_ChatNavigation.First(items, m_CurrentChat.first, m_CurrentChat.second);
    }
  }
  else if (!filtering && (p_Key == L'g'))
  {
    m_ChatNavigationPendingG = true;
    return;
  }
  else if (!filtering && (p_Key == L'G'))
  {
    m_ChatNavigation.Last(items, m_CurrentChat.first, m_CurrentChat.second);
  }
  else if (!filtering && (p_Key == L'/'))
  {
    m_ChatNavigation.BeginFilter();
  }
  else if (p_Key == keyCtrlX)
  {
    m_ChatNavigation.ClearFilter(items, m_CurrentChat.first, m_CurrentChat.second);
  }
  else if ((p_Key == keyUp) || (filtering && (p_Key == keyCtrlP)) ||
           (!filtering && (p_Key == L'k')))
  {
    m_ChatNavigation.Move(items, m_CurrentChat.first, m_CurrentChat.second, -1);
  }
  else if ((p_Key == keyDown) || (filtering && (p_Key == keyCtrlN)) ||
           (!filtering && (p_Key == L'j')))
  {
    m_ChatNavigation.Move(items, m_CurrentChat.first, m_CurrentChat.second, 1);
  }
  else if (filtering && ((p_Key == keyBackspace) || (p_Key == keyBackspaceAlt)))
  {
    m_ChatNavigation.BackspaceFilter(items, m_CurrentChat.first, m_CurrentChat.second);
  }
  else if (filtering && StrUtil::IsValidTextKey(p_Key))
  {
    m_ChatNavigation.AppendFilter(items, m_CurrentChat.first, m_CurrentChat.second, p_Key);
  }
  else
  {
    m_ChatNavigationPendingG = false;
    return;
  }

  m_ChatNavigationPendingG = false;
  if (!m_ChatNavigation.IsFocused()) UiKeyInput::CancelPastes();
  UpdateList(false);
  UpdateHelp();
  UpdateEntry();
}

bool UiModel::Impl::VimIsMotionKey(wint_t p_Key)
{
  return UiVimMotion::IsMotionKey(p_Key);
}

int UiModel::Impl::VimComputeMotion(wint_t p_Motion, wint_t p_FindChar, int p_Count,
                                    bool& p_Inclusive, bool& p_Linewise, bool& p_Valid)
{
  std::wstring& s = m_EntryStr[m_CurrentChat.first][m_CurrentChat.second];
  int pos = m_EntryPos[m_CurrentChat.first][m_CurrentChat.second];
  int n = (int)s.size();
  p_Inclusive = false;
  p_Linewise = false;
  p_Valid = true;
  int t = pos;
  int reps = (p_Count > 0) ? p_Count : 1;

  switch (p_Motion)
  {
    case L'h':
      for (int i = 0; (i < reps) && (t > 0); ++i) t = StrUtil::PrevCursorPos(s, t);
      break;
    case L'l': t = VimAdvance(s, pos, reps); break;
    case L'0': t = VimLineStart(s, pos); break;
    case L'^': t = VimFirstNonBlank(s, pos); break;
    case L'$':
      t = pos;
      for (int i = 1; i < reps; ++i)
      {
        int le = VimLineEnd(s, t); if (le >= n)
          break;
        t = le + 1;
      }
      t = VimLineEnd(s, t);
      p_Inclusive = true;
      break;
    case L'w': case L'W': t = pos; for (int i = 0; i < reps; ++i)
      {
        t = VimWordFwd(s, t);
      }
      break;
    case L'e': case L'E': t = pos; for (int i = 0; i < reps; ++i)
      {
        t = VimWordEnd(s, t);
      }
      p_Inclusive = true; break;
    case L'b': case L'B': t = pos; for (int i = 0; i < reps; ++i)
      {
        t = VimWordBack(s, t);
      }
      break;
    case L'f': t = VimFindFwd(s, pos, (wchar_t)p_FindChar, false); p_Inclusive = true; break;
    case L'F': t = VimFindBack(s, pos, (wchar_t)p_FindChar, false); break;
    case L't': t = VimFindFwd(s, pos, (wchar_t)p_FindChar, true); p_Inclusive = true; break;
    case L'T': t = VimFindBack(s, pos, (wchar_t)p_FindChar, true); break;
    case L')': t = pos; for (int i = 0; i < reps; ++i)
      {
        t = VimSentenceFwd(s, t);
      }
      break;
    case L'(': t = pos; for (int i = 0; i < reps; ++i)
      {
        t = VimSentenceBack(s, t);
      }
      break;
    case L'}': t = pos; for (int i = 0; i < reps; ++i)
      {
        t = VimParaFwd(s, t);
      }
      break;
    case L'{': t = pos; for (int i = 0; i < reps; ++i)
      {
        t = VimParaBack(s, t);
      }
      break;
    case L'j': t = UiVimMotion::LineDown(s, pos, reps, EMOJI_PAD); p_Linewise = true; break;
    case L'k': t = UiVimMotion::LineUp(s, pos, reps, EMOJI_PAD); p_Linewise = true; break;
    case L'g': t = UiVimMotion::FirstLine(s, std::max(p_Count, 1)); p_Linewise = true; break;
    case L'G': t = UiVimMotion::LastLine(s, p_Count); p_Linewise = true; break;
    default: p_Valid = false; break;
  }

  if (t < 0) { p_Valid = false; t = pos; }
  return StrUtil::SnapCursorPos(s, t);
}

void UiModel::Impl::VimExpandLinewise(int& p_From, int& p_To)
{
  std::wstring& s = m_EntryStr[m_CurrentChat.first][m_CurrentChat.second];
  int n = (int)s.size();
  p_From = VimLineStart(s, p_From);
  p_To = VimLineEnd(s, p_To);
  if (p_To < n) ++p_To;             // include trailing newline
  else if (p_From > 0) --p_From;    // last line: consume preceding newline
}

void UiModel::Impl::VimApplyOperator(wint_t p_Op, int p_From, int p_To, bool p_Inclusive, bool p_Linewise)
{
  std::wstring& s = m_EntryStr[m_CurrentChat.first][m_CurrentChat.second];
  int& pos = m_EntryPos[m_CurrentChat.first][m_CurrentChat.second];
  int n = (int)s.size();

  int lo = StrUtil::SnapCursorPos(s, std::min(p_From, p_To));
  int hi = StrUtil::SnapCursorPos(s, std::max(p_From, p_To));
  if (p_Linewise)
  {
    VimExpandLinewise(lo, hi);
  }
  else if (p_Inclusive)
  {
    hi = StrUtil::NextCursorPos(s, hi);
  }
  lo = std::max(0, lo);
  hi = std::min(n, hi);
  if (hi <= lo) return;

  m_VimRegister = s.substr(lo, hi - lo);
  Clipboard::SetText(StrUtil::ToString(UiVimClipboardText(m_VimRegister, EMOJI_PAD)));

  if ((p_Op == L'd') || (p_Op == L'c'))
  {
    BeginVimEdit();
    s.erase(lo, hi - lo);
    pos = lo;
    SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
    if (p_Op == L'c')
    {
      SetVimInsertMode(true);
    }
    else
    {
      CommitVimEdit();
    }
  }
  else if (p_Op == L'y')
  {
    pos = lo;
  }
  UpdateEntry();
}

void UiModel::Impl::VimHistoryUp()
{
  AnyUserKeyInput();
  if (GetEditMessageActive()) return;

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  const int messageCount = m_MessageVec[profileId][chatId].size();
  int& messageOffset = m_MessageOffset[profileId][chatId];
  int& messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];

  if (GetSelectMessageActive())
  {
    messageSelectionOffset = std::min(messageSelectionOffset + 1, messageCount - 1);
    const int visibleMessageCount = std::max(m_View->GetHistoryShowCount(), 1);
    if (messageSelectionOffset >= (messageOffset + visibleMessageCount))
    {
      ++messageOffset;
      while (!m_MessageOffsetStack[profileId][chatId].empty())
      {
        m_MessageOffsetStack[profileId][chatId].pop();
      }
    }
    RequestMessagesCurrentChat();
  }
  else if (messageCount > 0)
  {
    SetSelectMessageActive(true);
  }

  UpdateHistory();
}

void UiModel::Impl::VimHistoryDown()
{
  AnyUserKeyInput();
  if (GetEditMessageActive()) return;

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  int& messageOffset = m_MessageOffset[profileId][chatId];
  int& messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];

  if (GetSelectMessageActive())
  {
    if (messageSelectionOffset > messageOffset)
    {
      --messageSelectionOffset;
    }
    else if (messageOffset > 0)
    {
      --messageSelectionOffset;
      --messageOffset;
      while (!m_MessageOffsetStack[profileId][chatId].empty())
      {
        m_MessageOffsetStack[profileId][chatId].pop();
      }
    }
    else
    {
      SetSelectMessageActive(false);
    }
  }

  UpdateHistory();
}

void UiModel::Impl::VimRepeatLast(int p_Count)
{
  const VimLastChange& lc = m_VimLast;
  if (lc.kind == 0) return;
  int count = (p_Count > 0) ? p_Count : lc.count;
  std::wstring& s = m_EntryStr[m_CurrentChat.first][m_CurrentChat.second];
  int& pos = m_EntryPos[m_CurrentChat.first][m_CurrentChat.second];
  int n = (int)s.size();
  switch (lc.kind)
  {
    case L'x':
      BeginVimEdit();
      for (int i = 0; i < count; ++i) EntryKeyHandler(UiKeyConfig::GetKey("delete"));
      CommitVimEdit();
      break;
    case L'X':
      BeginVimEdit();
      for (int i = 0; i < count; ++i) EntryKeyHandler(UiKeyConfig::GetKey("backspace"));
      CommitVimEdit();
      break;
    case L'C':
    {
      bool incl, lw, valid;
      int t = VimComputeMotion(L'$', 0, 1, incl, lw, valid);
      if (valid) VimApplyOperator(L'c', pos, t, incl, lw);
      break;
    }
    case L'D':
    {
      bool incl, lw, valid;
      int t = VimComputeMotion(L'$', 0, 1, incl, lw, valid);
      if (valid) VimApplyOperator(L'd', pos, t, incl, lw);
      break;
    }
    case L'Y':
    {
      bool incl, lw, valid;
      int t = VimComputeMotion(L'$', 0, 1, incl, lw, valid);
      if (valid) VimApplyOperator(L'y', pos, t, incl, lw);
      break;
    }
    case L'~':
      BeginVimEdit();
      for (int i = 0; i < count; ++i)
      {
        if (pos >= (int)s.size()) break;
        wchar_t c = s[pos];
        if ((c >= L'a') && (c <= L'z')) s[pos] = (wchar_t)(c - L'a' + L'A');
        else if ((c >= L'A') && (c <= L'Z')) s[pos] = (wchar_t)(c - L'A' + L'a');
        pos = StrUtil::NextCursorPos(s, pos);
        SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
      }
      UpdateEntry();
      CommitVimEdit();
      break;
    case L'r':
      if ((pos < n) && (lc.replaceChar != 0))
      {
        BeginVimEdit();
        VimReplace(s, pos, count, (wchar_t)lc.replaceChar);
        SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
        UpdateEntry();
        CommitVimEdit();
      }
      break;
    case L'p':
      {
        std::wstring clip = GetVimClipboardText();
        if (!clip.empty()) m_VimRegister = clip;
        if (!m_VimRegister.empty())
        {
          BeginVimEdit();
          for (int i = 0; i < count; ++i)
          {
            int ins = StrUtil::NextCursorPos(s, pos);
            s.insert(ins, m_VimRegister);
            pos = StrUtil::PrevCursorPos(s, ins + (int)m_VimRegister.size());
          }
          CommitVimEdit();
        }
        SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
        UpdateEntry();
        break;
      }
    case L'P':
      {
        std::wstring clip = GetVimClipboardText();
        if (!clip.empty()) m_VimRegister = clip;
        if (!m_VimRegister.empty())
        {
          BeginVimEdit();
          for (int i = 0; i < count; ++i)
          {
            s.insert(pos, m_VimRegister);
            pos = StrUtil::PrevCursorPos(s, pos + (int)m_VimRegister.size());
          }
          CommitVimEdit();
        }
        SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
        UpdateEntry();
        break;
      }
    case L'c':
    case L'd':
    case L'y':
      if (lc.textObjPrefix != 0)
      {
        bool around = (lc.textObjPrefix == L'a');
        int lo = -1, hi = -1; bool ok = false;
        switch (lc.textObjKind)
        {
          case L'w': case L'W': VimWordObjectRange(s, pos, around, lo, hi); ok = hi > lo; break;
          case L's': ok = VimSentenceObjectRange(s, pos, around, lo, hi); break;
          case L'p': ok = VimParaObjectRange(s, pos, around, lo, hi); break;
          case L'"': case L'\'': case L'`':
            ok = VimQuoteObjectRange(s, pos, (wchar_t)lc.textObjKind, around, lo, hi); break;
          case L'(': case L')': case L'b':
            ok = VimBracketObjectRange(s, pos, L'(', L')', around, lo, hi); break;
          case L'[': case L']':
            ok = VimBracketObjectRange(s, pos, L'[', L']', around, lo, hi); break;
          case L'{': case L'}': case L'B':
            ok = VimBracketObjectRange(s, pos, L'{', L'}', around, lo, hi); break;
          case L'<': case L'>':
            ok = VimBracketObjectRange(s, pos, L'<', L'>', around, lo, hi); break;
          default:
            break;
        }
        if (ok) VimApplyOperator(lc.kind, lo, hi - 1, true, false);
      }
      else if (lc.linewise)
      {
        int from = pos, to = pos;
        for (int i = 1; i < count; ++i)
        {
          int le = VimLineEnd(s, to); if (le >= (int)s.size()) break;
          to = le + 1;
        }
        VimApplyOperator(lc.kind, from, to, false, true);
      }
      else if (lc.motion != 0)
      {
        bool incl, lw, valid;
        int t = VimComputeMotion(lc.motion, lc.findChar, count, incl, lw, valid);
        if (valid) VimApplyOperator(lc.kind, pos, t, incl, lw);
      }
      break;
    default:
      break;
  }
}

void UiModel::Impl::VimKeyHandler(wint_t p_Key)
{
  if (!m_VimMode)
  {
    EntryKeyHandler(p_Key);
    return;
  }

  if (m_VimInsertMode && (m_VimInsertEscapeTimeMs != 0))
  {
    const int64_t elapsedMs = TimeUtil::GetCurrentTimeMSec() - m_VimInsertEscapeTimeMs;
    std::wstring& entryStr = m_EntryStr[m_CurrentChat.first][m_CurrentChat.second];
    int& entryPos = m_EntryPos[m_CurrentChat.first][m_CurrentChat.second];
    const bool validEscape = (m_VimInsertEscape.size() == 2) && (m_VimInsertEscapeTimeoutMs > 0);
    const bool sameEntry = validEscape && (m_CurrentChat.first == m_VimInsertEscapeProfileId) &&
      (m_CurrentChat.second == m_VimInsertEscapeChatId) && (entryPos == m_VimInsertEscapePos) &&
      (entryPos > 0) && (entryStr.at(entryPos - 1) == m_VimInsertEscape.at(0));
    const bool matches = validEscape && (p_Key == static_cast<wint_t>(m_VimInsertEscape.at(1))) &&
      (elapsedMs <= m_VimInsertEscapeTimeoutMs) && sameEntry;
    m_VimInsertEscapeTimeMs = 0;
    if (matches)
    {
      entryStr.erase(--entryPos, 1);
      SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
      SetVimInsertMode(false);
      UpdateEntry();
      return;
    }
  }

  static const wint_t keyDown = UiKeyConfig::GetKey("down");
  static const wint_t keyUp = UiKeyConfig::GetKey("up");
  if ((p_Key == keyDown) || (p_Key == keyUp))
  {
    (p_Key == keyDown) ? VimHistoryDown() : VimHistoryUp();
    return;
  }

  const wint_t ESC = 27;

  if (m_VimInsertMode)
  {
    if (p_Key == ESC)
    {
      SetVimInsertMode(false);
    }
    else
    {
      EntryKeyHandler(p_Key);
      if ((m_VimInsertEscape.size() == 2) &&
          (p_Key == static_cast<wint_t>(m_VimInsertEscape.at(0))) &&
          (m_VimInsertEscapeTimeoutMs > 0))
      {
        m_VimInsertEscapeTimeMs = TimeUtil::GetCurrentTimeMSec();
        m_VimInsertEscapeProfileId = m_CurrentChat.first;
        m_VimInsertEscapeChatId = m_CurrentChat.second;
        m_VimInsertEscapePos = m_EntryPos[m_CurrentChat.first][m_CurrentChat.second];
      }
    }
    return;
  }

  VimNormalKey(p_Key);
}

void UiModel::Impl::VimNormalKey(wint_t p_Key)
{
  static wint_t keyLeft = UiKeyConfig::GetKey("left");
  static wint_t keyRight = UiKeyConfig::GetKey("right");
  static wint_t keyDown = UiKeyConfig::GetKey("down");

  const wint_t ESC = 27;
  std::wstring& entryStr = m_EntryStr[m_CurrentChat.first][m_CurrentChat.second];
  int& entryPos = m_EntryPos[m_CurrentChat.first][m_CurrentChat.second];
  int n = (int)entryStr.size();

  // ESC: clear pending state / exit visual
  if (p_Key == ESC)
  {
    ResetVimPendingCommand();
    if (m_VimVisual)
    {
      m_VimVisual = false;
      m_VimVisualLinewise = false;
      m_View->SetStatusDirty(true);
      UpdateHelp();
      UpdateEntry();
    }
    return;
  }

  // Resolve pending replace ('r<char>'): overwrite count chars under cursor, stay normal
  if (m_VimPendingReplace)
  {
    m_VimPendingReplace = false;
    int count = (m_VimCount > 0) ? m_VimCount : 1;
    m_VimCount = 0;
    if ((p_Key == L'\r') || (p_Key == L'\n')) p_Key = L'\n';
    if ((entryPos < n) && (p_Key >= 32 || p_Key == L'\n' || p_Key == L'\t'))
    {
      BeginVimEdit();
      VimReplace(entryStr, entryPos, count, (wchar_t)p_Key);
      SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
      UpdateEntry();
      m_VimLast = VimLastChange{L'r', count, p_Key, 0, 0, false, 0, 0};
      CommitVimEdit();
    }
    return;
  }

  // Resolve pending text-object ('iX'/'aX' after d/c/y operator, or in visual mode)
  if (m_VimPendingTextObj != 0)
  {
    bool around = (m_VimPendingTextObj == L'a');
    wint_t op = m_VimPendingKey;
    bool wasVisual = m_VimVisual;
    m_VimPendingTextObj = 0;
    m_VimPendingKey = 0;
    m_VimCount = 0;
    m_VimOperatorCount = 1;
    if (op == 0 && !wasVisual) return;
    if (wasVisual && (op == 0) && !around && (p_Key == L'g'))
    {
      const UiVimSelectionRange range = UiVimWholeBufferRange(entryStr);
      m_VimVisualAnchor = range.first;
      entryPos = StrUtil::SnapCursorPos(entryStr, range.last);
      m_View->SetStatusDirty(true);
      UpdateEntry();
      return;
    }
    int lo = -1, hi = -1; bool ok = false;
    switch (p_Key)
    {
      case L'w': case L'W':
        VimWordObjectRange(entryStr, entryPos, around, lo, hi);
        ok = hi > lo;
        break;
      case L's':
        ok = VimSentenceObjectRange(entryStr, entryPos, around, lo, hi);
        break;
      case L'p':
        ok = VimParaObjectRange(entryStr, entryPos, around, lo, hi);
        break;
      case L'"': case L'\'': case L'`':
        ok = VimQuoteObjectRange(entryStr, entryPos, (wchar_t)p_Key, around, lo, hi);
        break;
      case L'(': case L')': case L'b':
        ok = VimBracketObjectRange(entryStr, entryPos, L'(', L')', around, lo, hi);
        break;
      case L'[': case L']':
        ok = VimBracketObjectRange(entryStr, entryPos, L'[', L']', around, lo, hi);
        break;
      case L'{': case L'}': case L'B':
        ok = VimBracketObjectRange(entryStr, entryPos, L'{', L'}', around, lo, hi);
        break;
      case L'<': case L'>':
        ok = VimBracketObjectRange(entryStr, entryPos, L'<', L'>', around, lo, hi);
        break;
      default: break;
    }
    if (ok)
    {
      if (wasVisual)
      {
        m_VimVisualAnchor = lo;
        entryPos = StrUtil::PrevCursorPos(entryStr, hi);
        m_View->SetStatusDirty(true);
        UpdateEntry();
      }
      else
      {
        VimApplyOperator(op, lo, hi - 1, true /*inclusive*/, false);
        if ((op == L'd') || (op == L'c') || (op == L'y'))
        {
          m_VimLast = VimLastChange{op, 1, 0, 0, 0, false, static_cast<wint_t>(around ? L'a' : L'i'), p_Key};
        }
      }
    }
    return;
  }

  // Resolve a pending find (f/F/t/T) — this key is the target char
  if (m_VimPendingFind != 0)
  {
    wint_t findKey = m_VimPendingFind;
    m_VimPendingFind = 0;
    m_VimLastFindKey = findKey;
    m_VimLastFindChar = p_Key;
    const int motionCount = (m_VimCount > 0) ? m_VimCount : 1;
    const int count = (m_VimPendingKey != 0) ?
      UiVimMotion::CombineCounts(m_VimOperatorCount, motionCount) : motionCount;
    m_VimCount = 0;
    m_VimOperatorCount = 1;
    bool incl, lw, valid;
    int target = VimComputeMotion(findKey, p_Key, count, incl, lw, valid);
    if (!valid) { m_VimPendingKey = 0; return; }
    if (m_VimPendingKey != 0)
    {
      wint_t op = m_VimPendingKey;
      VimApplyOperator(op, entryPos, target, incl, lw);
      m_VimPendingKey = 0;
      if ((op == L'd') || (op == L'y'))
      {
        m_VimLast = VimLastChange{op, count, 0, findKey, p_Key, false, 0, 0};
      }
    }
    else
    {
      entryPos = NumUtil::Bound(0, target, n);
      UpdateEntry();
    }
    return;
  }

  // Resolve the second key in a pending 'g' motion without losing an operator.
  if (m_VimPendingG)
  {
    m_VimPendingG = false;
    if (p_Key == L'g')
    {
      const int motionCount = (m_VimCount > 0) ? m_VimCount : 1;
      const int count = (m_VimPendingKey != 0) ?
        UiVimMotion::CombineCounts(m_VimOperatorCount, motionCount) : motionCount;
      bool incl, linewise, valid;
      const int target = VimComputeMotion(L'g', 0, count, incl, linewise, valid);
      if (valid && ((m_VimPendingKey == L'd') || (m_VimPendingKey == L'c') ||
                    (m_VimPendingKey == L'y')))
      {
        const wint_t op = m_VimPendingKey;
        VimApplyOperator(op, entryPos, target, incl, linewise);
        if ((op == L'd') || (op == L'y'))
        {
          m_VimLast = VimLastChange{op, count, 0, L'g', 0, false, 0, 0};
        }
      }
      else if (valid)
      {
        entryPos = NumUtil::Bound(0, target, n);
        UpdateEntry();
      }
    }
    m_VimPendingKey = 0;
    m_VimCount = 0;
    m_VimOperatorCount = 1;
    return;
  }

  // Count prefix (leading 0 stays a motion)
  if ((p_Key >= L'1' && p_Key <= L'9') || (p_Key == L'0' && m_VimCount > 0))
  {
    m_VimCount = (m_VimCount * 10) + (int)(p_Key - L'0');
    if (m_VimCount > 100000) m_VimCount = 100000;
    return;
  }

  const bool hadCount = (m_VimCount > 0);
  int count = hadCount ? m_VimCount : 1;
  bool haveOp = (m_VimPendingKey == L'd') || (m_VimPendingKey == L'c') || (m_VimPendingKey == L'y');

  // Horizontal arrow keys retain compose cursor movement.
  if ((p_Key == keyLeft) || (p_Key == keyRight))
  {
    m_VimPendingKey = 0;
    m_VimCount = 0;
    m_VimOperatorCount = 1;
    for (int i = 0; i < count; ++i)
    {
      EntryKeyHandler(p_Key);
    }
    return;
  }

  if (!m_VimVisual && ((p_Key == L'J') || (p_Key == L'K')))
  {
    m_VimPendingKey = 0;
    m_VimCount = 0;
    m_VimOperatorCount = 1;
    for (int i = 0; i < count; ++i)
    {
      (p_Key == L'J') ? VimHistoryDown() : VimHistoryUp();
    }
    return;
  }

  // Find prefix
  if ((p_Key == L'f') || (p_Key == L'F') || (p_Key == L't') || (p_Key == L'T'))
  {
    m_VimPendingFind = p_Key; // op (if any) stays pending; count stays
    return;
  }

  // ; / , — repeat last f/F/t/T
  if (((p_Key == L';') || (p_Key == L',')) && (m_VimLastFindKey != 0))
  {
    wint_t findKey = m_VimLastFindKey;
    if (p_Key == L',')
    {
      switch (findKey) {
        case L'f': findKey = L'F'; break;
        case L'F': findKey = L'f'; break;
        case L't': findKey = L'T'; break;
        case L'T': findKey = L't'; break;
        default:
          break;
      }
    }
    bool incl, lw, valid;
    const int effectiveCount = haveOp ?
      UiVimMotion::CombineCounts(m_VimOperatorCount, count) : count;
    int target = VimComputeMotion(findKey, m_VimLastFindChar, effectiveCount, incl, lw, valid);
    m_VimCount = 0;
    m_VimOperatorCount = 1;
    if (!valid) { m_VimPendingKey = 0; return; }
    if (haveOp)
    {
      VimApplyOperator(m_VimPendingKey, entryPos, target, incl, lw);
      m_VimPendingKey = 0;
    }
    else
    {
      entryPos = NumUtil::Bound(0, target, n);
      UpdateEntry();
    }
    return;
  }

  // Visual mode: operator acts on [anchor, cursor] immediately
  if (m_VimVisual && ((p_Key == L'd') || (p_Key == L'x') || (p_Key == L'y') || (p_Key == L'c')))
  {
    wint_t op = (p_Key == L'x') ? L'd' : p_Key;
    m_VimCount = 0;
    bool linewise = m_VimVisualLinewise;
    m_VimVisual = false;
    m_VimVisualLinewise = false;
    VimApplyOperator(op, m_VimVisualAnchor, entryPos, !linewise /*inclusive*/, linewise);
    m_View->SetStatusDirty(true);
    UpdateHelp();
    return;
  }

  // Operators
  if ((p_Key == L'd') || (p_Key == L'c') || (p_Key == L'y'))
  {
    if (haveOp && (p_Key == m_VimPendingKey))
    {
      // doubled operator → linewise on current line(s): dd/cc/yy
      m_VimCount = 0;
      count = UiVimMotion::CombineCounts(m_VimOperatorCount, count);
      m_VimOperatorCount = 1;
      int from = entryPos, to = entryPos;
      for (int i = 1; i < count; ++i)
      {
        int le = VimLineEnd(entryStr, to); if (le >= (int)entryStr.size())
          break;
        to = le + 1;
      }
      VimApplyOperator(p_Key, from, to, false, true);
      m_VimPendingKey = 0;
      if ((p_Key == L'd') || (p_Key == L'y'))
      {
        m_VimLast = VimLastChange{p_Key, count, 0, 0, 0, true, 0, 0};
      }
      return;
    }
    m_VimPendingKey = p_Key; // await motion
    m_VimOperatorCount = count;
    m_VimCount = 0;
    return;
  }

  // Text-object prefix 'i'/'a' after an operator or in visual mode
  if ((haveOp || m_VimVisual) && ((p_Key == L'i') || (p_Key == L'a')))
  {
    m_VimPendingTextObj = p_Key;
    return;
  }

  // 'r' replace: next key overwrites char at cursor (stays normal)
  if (p_Key == L'r')
  {
    m_VimPendingReplace = true;
    return;
  }

  // 'g' prefix start
  if (p_Key == L'g')
  {
    m_VimPendingG = true;
    return;
  }

  // Motions (operator target or cursor move)
  if (VimIsMotionKey(p_Key))
  {
    bool incl, lw, valid;
    int motionCount = ((p_Key == L'G') && !hadCount) ? 0 : count;
    if (haveOp && ((motionCount > 0) || (m_VimOperatorCount > 1)))
    {
      motionCount = UiVimMotion::CombineCounts(m_VimOperatorCount, count);
    }
    int target = VimComputeMotion(p_Key, 0, motionCount, incl, lw, valid);
    m_VimCount = 0;
    m_VimOperatorCount = 1;
    if (!valid) { m_VimPendingKey = 0; return; }
    if (haveOp)
    {
      wint_t op = m_VimPendingKey;
      VimApplyOperator(op, entryPos, target, incl, lw);
      m_VimPendingKey = 0;
      if ((op == L'd') || (op == L'y'))
      {
        m_VimLast = VimLastChange{op, motionCount, 0, p_Key, 0, false, 0, 0};
      }
    }
    else
    {
      entryPos = NumUtil::Bound(0, target, n);
      UpdateEntry();
    }
    return;
  }

  // Past here: non-motion commands. A dangling operator is cancelled.
  m_VimPendingKey = 0;
  m_VimPendingG = false;
  m_VimCount = 0;
  m_VimOperatorCount = 1;

  switch (p_Key)
  {
    case L'\r': case L'\n':
      for (int i = 0; i < count; ++i)
      {
        EntryKeyHandler(keyDown);
      }
      break;
    case L'x':
      BeginVimEdit();
      for (int i = 0; i < count; ++i)
      {
        EntryKeyHandler(UiKeyConfig::GetKey("delete"));
      }
      m_VimLast = VimLastChange{L'x', count, 0, 0, 0, false, 0, 0};
      CommitVimEdit();
      break;
    case L'X':
      BeginVimEdit();
      for (int i = 0; i < count; ++i)
      {
        EntryKeyHandler(UiKeyConfig::GetKey("backspace"));
      }
      m_VimLast = VimLastChange{L'X', count, 0, 0, 0, false, 0, 0};
      CommitVimEdit();
      break;
    case L'.': // repeat last change
      VimRepeatLast(count > 1 ? count : 0);
      break;
    case L'D': // delete to end of line
      {
        bool incl, lw, valid;
        int target = VimComputeMotion(L'$', 0, 1, incl, lw, valid);
        if (valid) VimApplyOperator(L'd', entryPos, target, incl, lw);
        m_VimLast = VimLastChange{L'D', 1, 0, 0, 0, false, 0, 0};
        break;
      }
    case L'C': // change to end of line
      {
        bool incl, lw, valid;
        int target = VimComputeMotion(L'$', 0, 1, incl, lw, valid);
        if (valid) VimApplyOperator(L'c', entryPos, target, incl, lw);
        m_VimLast = VimLastChange{L'C', 1, 0, 0, 0, false, 0, 0};
        break;
      }
    case L'Y': // yank to end of line (matches D/C symmetry)
      {
        bool incl, lw, valid;
        int target = VimComputeMotion(L'$', 0, 1, incl, lw, valid);
        if (valid) VimApplyOperator(L'y', entryPos, target, incl, lw);
        m_VimLast = VimLastChange{L'Y', 1, 0, 0, 0, false, 0, 0};
        break;
      }
    case L'~': // toggle case under cursor, advance count chars
      BeginVimEdit();
      for (int i = 0; i < count; ++i)
      {
        if (entryPos >= (int)entryStr.size()) break;
        wchar_t c = entryStr[entryPos];
        if ((c >= L'a') && (c <= L'z')) entryStr[entryPos] = (wchar_t)(c - L'a' + L'A');
        else if ((c >= L'A') && (c <= L'Z')) entryStr[entryPos] = (wchar_t)(c - L'A' + L'a');
        entryPos = StrUtil::NextCursorPos(entryStr, entryPos);
        SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
      }
      UpdateEntry();
      m_VimLast = VimLastChange{L'~', count, 0, 0, 0, false, 0, 0};
      CommitVimEdit();
      break;
    case L'p': // paste register after cursor
      {
        std::wstring clip = GetVimClipboardText();
        if (!clip.empty()) m_VimRegister = clip;
        if (!m_VimRegister.empty())
        {
          BeginVimEdit();
          int ins = StrUtil::NextCursorPos(entryStr, entryPos);
          entryStr.insert(ins, m_VimRegister);
          entryPos = StrUtil::PrevCursorPos(entryStr, ins + (int)m_VimRegister.size());
          SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
          UpdateEntry();
          CommitVimEdit();
        }
        m_VimLast = VimLastChange{L'p', count, 0, 0, 0, false, 0, 0};
        break;
      }
    case L'P': // paste register before cursor
      {
        std::wstring clip = GetVimClipboardText();
        if (!clip.empty()) m_VimRegister = clip;
        if (!m_VimRegister.empty())
        {
          BeginVimEdit();
          entryStr.insert(entryPos, m_VimRegister);
          entryPos = StrUtil::PrevCursorPos(entryStr, entryPos + (int)m_VimRegister.size());
          SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
          UpdateEntry();
          CommitVimEdit();
        }
        m_VimLast = VimLastChange{L'P', count, 0, 0, 0, false, 0, 0};
        break;
      }
    case L'v':
      m_VimVisual = !m_VimVisual;
      m_VimVisualLinewise = false;
      m_VimVisualAnchor = entryPos;
      m_View->SetStatusDirty(true);
      UpdateHelp();
      UpdateEntry();
      break;
    case L'V':
      m_VimVisual = !m_VimVisual;
      m_VimVisualLinewise = m_VimVisual;
      m_VimVisualAnchor = entryPos;
      m_View->SetStatusDirty(true);
      UpdateHelp();
      UpdateEntry();
      break;
    case L'i':
      SetVimInsertMode(true);
      UpdateEntry();
      break;
    case L'a':
      BeginVimEdit();
      entryPos = StrUtil::NextCursorPos(entryStr, entryPos);
      SetVimInsertMode(true);
      UpdateEntry();
      break;
    case L'A':
      BeginVimEdit();
      entryPos = VimLineEnd(entryStr, entryPos);
      SetVimInsertMode(true);
      UpdateEntry();
      break;
    case L'I':
      BeginVimEdit();
      entryPos = VimFirstNonBlank(entryStr, entryPos);
      SetVimInsertMode(true);
      UpdateEntry();
      break;
    case L'o': // open line below + insert
      BeginVimEdit();
      entryPos = VimLineEnd(entryStr, entryPos);
      entryStr.insert(entryPos, 1, L'\n');
      entryPos += 1;
      SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
      SetVimInsertMode(true);
      UpdateEntry();
      break;
    case L'O': // open line above + insert
      BeginVimEdit();
      entryPos = VimLineStart(entryStr, entryPos);
      entryStr.insert(entryPos, 1, L'\n');
      SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
      SetVimInsertMode(true);
      UpdateEntry();
      break;
    case L's': // substitute char(s): delete count chars under cursor + insert
      {
        BeginVimEdit();
        int del = VimAdvance(entryStr, entryPos, count) - entryPos;
        if (del > 0)
        {
          m_VimRegister = entryStr.substr(entryPos, del);
          entryStr.erase(entryPos, del);
          SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
        }
        SetVimInsertMode(true);
        UpdateEntry();
        break;
      }
    case L'S': // substitute line: clear current line content + insert (like cc)
      {
        BeginVimEdit();
        int ls = VimLineStart(entryStr, entryPos);
        int le = VimLineEnd(entryStr, entryPos);
        if (le > ls)
        {
          m_VimRegister = entryStr.substr(ls, le - ls);
          entryStr.erase(ls, le - ls);
        }
        entryPos = ls;
        SetTyping(m_CurrentChat.first, m_CurrentChat.second, true);
        SetVimInsertMode(true);
        UpdateEntry();
        break;
      }
    case L'u':
      if (!m_VimVisual) UndoVimEdit();
      break;
    default:
      break;
  }
}

void UiModel::Impl::SetTyping(const std::string& p_ProfileId, const std::string& p_ChatId, bool p_IsTyping)
{
  static const bool typingStatusShare = UiConfig::GetBool("typing_status_share");
  if (!typingStatusShare) return;

  static std::string lastProfileId;
  static std::string lastChatId;
  static bool lastIsTyping = false;
  static int64_t lastTypeTime = 0;
  static int64_t lastSendTime = 0;

  if (!p_IsTyping && !lastIsTyping)
  {
    return;
  }

  const int64_t nowTime = TimeUtil::GetCurrentTimeMSec();
  if (((nowTime - lastTypeTime) > 3000) && !p_IsTyping && lastIsTyping)
  {
    LOG_TRACE("send stop typing %s", lastChatId.c_str());

    std::shared_ptr<SendTypingRequest> sendTypingRequest = std::make_shared<SendTypingRequest>();
    sendTypingRequest->chatId = lastChatId;
    sendTypingRequest->isTyping = false;
    SendProtocolRequest(lastProfileId, sendTypingRequest);

    lastProfileId = "";
    lastChatId = "";
    lastIsTyping = false;
    return;
  }

  if (p_IsTyping)
  {
    if ((p_ProfileId == lastProfileId) && (p_ChatId == lastChatId) && (p_IsTyping == lastIsTyping))
    {
      if (HasProtocolFeature(p_ProfileId, FeatureTypingTimeout) && ((nowTime - lastSendTime) > 2500))
      {
        LOG_TRACE("send typing %s refresh", p_ChatId.c_str());

        std::shared_ptr<SendTypingRequest> sendTypingRequest = std::make_shared<SendTypingRequest>();
        sendTypingRequest->chatId = p_ChatId;
        sendTypingRequest->isTyping = true;
        SendProtocolRequest(p_ProfileId, sendTypingRequest);
        lastSendTime = nowTime;
      }
      else
      {
        LOG_TRACE("no typing update");
      }
    }
    else
    {
      if (!lastProfileId.empty() && !lastChatId.empty() && lastIsTyping)
      {
        LOG_TRACE("send stop typing %s", lastChatId.c_str());

        std::shared_ptr<SendTypingRequest> sendTypingRequest = std::make_shared<SendTypingRequest>();
        sendTypingRequest->chatId = lastChatId;
        sendTypingRequest->isTyping = false;
        SendProtocolRequest(lastProfileId, sendTypingRequest);
      }

      LOG_TRACE("send typing %s", p_ChatId.c_str());

      std::shared_ptr<SendTypingRequest> sendTypingRequest = std::make_shared<SendTypingRequest>();
      sendTypingRequest->chatId = p_ChatId;
      sendTypingRequest->isTyping = true;
      SendProtocolRequest(p_ProfileId, sendTypingRequest);
      lastSendTime = nowTime;

      lastProfileId = p_ProfileId;
      lastChatId = p_ChatId;
      lastIsTyping = p_IsTyping;
    }

    lastTypeTime = nowTime;
  }
}

void UiModel::Impl::OnKeyNextChat()
{
  AnyUserKeyInput();

  if (GetEditMessageActive()) return;

  if (m_ChatVec.empty()) return;

  ++m_CurrentChatIndex;
  if (m_CurrentChatIndex >= (int)m_ChatVec.size())
  {
    m_CurrentChatIndex = 0;
  }

  m_CurrentChat = m_ChatVec.at(m_CurrentChatIndex);
  OnCurrentChatChanged();
  SetSelectMessageActive(false);
}

void UiModel::Impl::OnKeyPrevChat()
{
  AnyUserKeyInput();

  if (GetEditMessageActive()) return;

  if (m_ChatVec.empty()) return;

  --m_CurrentChatIndex;
  if (m_CurrentChatIndex < 0)
  {
    m_CurrentChatIndex = m_ChatVec.size() - 1;
  }

  m_CurrentChat = m_ChatVec.at(m_CurrentChatIndex);
  OnCurrentChatChanged();
  SetSelectMessageActive(false);
}

void UiModel::Impl::OnKeyUnreadChat()
{
  AnyUserKeyInput();

  if (GetEditMessageActive()) return;

  if (m_ChatVec.empty()) return;

  std::vector<int> unreadVec;
  bool unreadIsSelected = false;

  for (size_t i = 0; i < m_ChatVec.size(); ++i)
  {
    const std::pair<std::string, std::string>& chat = m_ChatVec.at(i);
    const bool isUnread = GetChatIsUnread(chat.first, chat.second);
    if (isUnread)
    {
      unreadVec.push_back(i);
      if (m_CurrentChatIndex == (int)i)
      {
        unreadIsSelected = true;
      }
    }
  }

  if (!unreadVec.empty())
  {
    if (!unreadIsSelected)
    {
      m_CurrentChatIndex = unreadVec.at(0);
    }
    else if (unreadVec.size() > 1)
    {
      auto it = std::find(unreadVec.begin(), unreadVec.end(), m_CurrentChatIndex);
      if (it != unreadVec.end())
      {
        size_t idx = std::distance(unreadVec.begin(), it);
        ++idx;
        if (idx >= unreadVec.size())
        {
          idx = 0;
        }

        m_CurrentChatIndex = unreadVec.at(idx);
      }
    }

    m_CurrentChat = m_ChatVec.at(m_CurrentChatIndex);
    OnCurrentChatChanged();
    SetSelectMessageActive(false);
  }
}

void UiModel::Impl::OnKeyPrevPage()
{
  AnyUserKeyInput();

  if (GetEditMessageActive()) return;

  int historyShowCount = m_View->GetHistoryShowCount();
  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;

  const int messageCount = m_Messages[profileId][chatId].size();
  int& messageOffset = m_MessageOffset[profileId][chatId];
  std::stack<int>& messageOffsetStack = m_MessageOffsetStack[profileId][chatId];

  int addOffset = std::min(historyShowCount, std::max(messageCount - messageOffset - 1, 0));
  LOG_TRACE("count %d offset %d addoffset %d", messageCount, messageOffset, addOffset);
  if (addOffset > 0)
  {
    messageOffsetStack.push(addOffset);
    messageOffset += addOffset;
    RequestMessagesCurrentChat();
    UpdateHistory();
  }

  SetSelectMessageActive(false);
}

void UiModel::Impl::OnKeyNextPage()
{
  AnyUserKeyInput();

  if (GetEditMessageActive()) return;

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;

  int& messageOffset = m_MessageOffset[profileId][chatId];
  std::stack<int>& messageOffsetStack = m_MessageOffsetStack[profileId][chatId];

  int decOffset = 0;
  if (!messageOffsetStack.empty())
  {
    decOffset = messageOffsetStack.top();
    messageOffsetStack.pop();
  }
  else if (messageOffset > 0)
  {
    decOffset = messageOffset;
  }

  if (decOffset > 0)
  {
    messageOffset = std::max((messageOffset - decOffset), 0);
    UpdateHistory();
  }
  else
  {
    SetHistoryInteraction(true);
  }

  SetSelectMessageActive(false);
}

bool UiModel::Impl::OnKeyHomeFetchCache()
{
  AnyUserKeyInput();

  if (GetEditMessageActive()) return false;

  static const bool homeFetchAll = UiConfig::GetBool("home_fetch_all");
  if (homeFetchAll)
  {
    m_HomeFetchAll = true;
    LOG_TRACE("home fetch start");
  }

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;

  bool& fetchedAllCache = m_FetchedAllCache[profileId][chatId];
  if (!fetchedAllCache)
  {
    fetchedAllCache = true;
    std::string fromId = GetLastMessageId(profileId, chatId);
    int limit = std::numeric_limits<int>::max();
    LOG_DEBUG("fetch all");
    std::shared_ptr<GetMessagesRequest> getMessagesRequest = std::make_shared<GetMessagesRequest>();
    getMessagesRequest->chatId = chatId;
    getMessagesRequest->fromMsgId = fromId;
    getMessagesRequest->limit = limit;
    LOG_TRACE("request messages from %s limit %d", fromId.c_str(), limit);
    SendProtocolRequest(m_CurrentChat.first, getMessagesRequest);
    return true;
  }

  return false;
}

void UiModel::Impl::OnKeyHomeFetchNext()
{
  if (GetEditMessageActive()) return;

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;

  const int messageCount = m_Messages[profileId][chatId].size();
  int& messageOffset = m_MessageOffset[profileId][chatId];
  std::stack<int>& messageOffsetStack = m_MessageOffsetStack[profileId][chatId];

  int addOffset = std::max(messageCount - messageOffset - 1, 0);
  LOG_TRACE("count %d offset %d addoffset %d", messageCount, messageOffset, addOffset);
  if (addOffset > 0)
  {
    for (int i = 0; i < addOffset; ++i)
    {
      messageOffsetStack.push(1); // @todo: consider building a nicer stack for page down from home
    }

    messageOffset += addOffset;
    RequestMessagesCurrentChat();
    UpdateHistory();
  }

  SetSelectMessageActive(false);
}

void UiModel::Impl::HomeFetchNext(const std::string& p_ProfileId, const std::string& p_ChatId, int p_MsgCount)
{
  if (m_HomeFetchAll)
  {
    if ((p_ProfileId == m_CurrentChat.first) && (p_ChatId == m_CurrentChat.second))
    {
      if (p_MsgCount > 0)
      {
        const int messageCount = m_Messages[p_ProfileId][p_ChatId].size();
        int& messageOffset = m_MessageOffset[p_ProfileId][p_ChatId];
        std::stack<int>& messageOffsetStack = m_MessageOffsetStack[p_ProfileId][p_ChatId];

        if ((p_MsgCount == 1) && ((messageCount % 8) != 0))
        {
          LOG_TRACE("home fetch skip");
          return;
        }

        int addOffset = std::max(messageCount - messageOffset - 1, 0);
        if (addOffset > 0)
        {
          for (int i = 0; i < addOffset; ++i)
          {
            messageOffsetStack.push(1);
          }

          messageOffset += addOffset;
        }

        LOG_TRACE("home fetch offset + %d = %d", addOffset, messageOffset);
        RequestMessagesCurrentChat();
        UpdateHistory();
      }
      else
      {
        LOG_TRACE("home fetch complete");
        m_HomeFetchAll = false;
      }
    }
  }
}

void UiModel::Impl::OnKeyEnd()
{
  AnyUserKeyInput();

  if (GetEditMessageActive()) return;

  ResetMessageOffset();

  SetHistoryInteraction(true);
  SetSelectMessageActive(false);
}

void UiModel::Impl::ResetMessageOffset()
{
  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;

  int& messageOffset = m_MessageOffset[profileId][chatId];
  std::stack<int>& messageOffsetStack = m_MessageOffsetStack[profileId][chatId];

  messageOffset = 0;
  while (!messageOffsetStack.empty())
  {
    messageOffsetStack.pop();
  }

  UpdateHistory();
}

void UiModel::Impl::MarkRead(const std::string& p_ProfileId, const std::string& p_ChatId, const std::string& p_MsgId,
                             bool p_WasUnread)
{
  // Generally only mark read if message was unread, except if protocol needs to know every view
  const bool markReadEveryView = HasProtocolFeature(p_ProfileId, FeatureMarkReadEveryView);
  if (!markReadEveryView && !p_WasUnread) return;

  // mark_read_on_view must be enabled (default), or user has performed view end of history action; page down, end, etc
  static const bool markReadOnView = UiConfig::GetBool("mark_read_on_view");
  if (!markReadOnView && !m_HistoryInteraction) return;

  // Terminal must be active (default), unless mark_read_when_inactive is enabled
  static const bool markReadWhenInactive = UiConfig::GetBool("mark_read_when_inactive");
  if (!(m_TerminalActive || markReadWhenInactive)) return;

  // Current chat must be set (default), unless mark_read_any_chat is enabled
  static const bool markReadAnyChat = UiConfig::GetBool("mark_read_any_chat");
  if ((m_CurrentChatIndex < 0) || markReadAnyChat) return;

  std::string senderId;
  std::unordered_map<std::string, ChatMessage>& messages = m_Messages[p_ProfileId][p_ChatId];
  auto mit = messages.find(p_MsgId);
  if (mit != messages.end())
  {
    if (p_WasUnread)
    {
      mit->second.isRead = true;
    }
    senderId = mit->second.senderId;
  }

  std::shared_ptr<MarkMessageReadRequest> markMessageReadRequest = std::make_shared<MarkMessageReadRequest>();
  markMessageReadRequest->chatId = p_ChatId;
  markMessageReadRequest->msgId = p_MsgId;
  markMessageReadRequest->senderId = senderId;
  SendProtocolRequest(p_ProfileId, markMessageReadRequest);

  UpdateChatInfoIsUnread(p_ProfileId, p_ChatId, nullptr);

  UpdateList();
}

void UiModel::Impl::OnStatusUpdate(uint32_t p_Status)
{
  if (!m_Running) return;

  const bool isOnline = (p_Status & Status::FlagOnline);

  // Ignore first transition to online status
  static bool wasEverOnline = false;
  if (!wasEverOnline)
  {
    if (isOnline)
    {
      LOG_TRACE("status online");
      wasEverOnline = true;
      m_LastSyncMessageTime = TimeUtil::GetCurrentTimeMSec();
    }

    return;
  }

  // Notify on online status change
  static bool lastOnline = true;
  if (isOnline != lastOnline)
  {
    static const bool desktopNotifyConnectivity = UiConfig::GetBool("desktop_notify_connectivity");
    if (desktopNotifyConnectivity)
    {
      DesktopNotify("Connection", isOnline ? "Online" : "Offline");
    }

    LOG_TRACE("status %s", isOnline ? "online" : "offline");

    lastOnline = isOnline;
  }
}

void UiModel::Impl::DownloadAttachment(const std::string& p_ProfileId, const std::string& p_ChatId,
                                       const std::string& p_MsgId, const std::string& p_FileId,
                                       DownloadFileAction p_DownloadFileAction)
{
  std::shared_ptr<DownloadFileRequest> downloadFileRequest = std::make_shared<DownloadFileRequest>();
  downloadFileRequest->chatId = p_ChatId;
  downloadFileRequest->msgId = p_MsgId;
  downloadFileRequest->fileId = p_FileId;
  downloadFileRequest->downloadFileAction = p_DownloadFileAction;

  SendProtocolRequest(p_ProfileId, downloadFileRequest);

  std::unordered_map<std::string, ChatMessage>& messages = m_Messages[p_ProfileId][p_ChatId];
  auto mit = messages.find(p_MsgId);
  if (mit == messages.end()) return;

  if (mit->second.fileInfo.empty())
  {
    LOG_WARNING("message has no attachment");
    return;
  }

  FileInfo fileInfo = ProtocolUtil::FileInfoFromHex(mit->second.fileInfo);
  fileInfo.fileStatus = FileStatusDownloading;
  mit->second.fileInfo = ProtocolUtil::FileInfoToHex(fileInfo);
}

void UiModel::Impl::OnKeyDeleteMsg()
{
  AnyUserKeyInput();

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];

  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return;
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end())
  {
    LOG_WARNING("error finding message id to delete");
    return;
  }

  std::string senderId;
  bool alreadyDeleted = false;
  const std::string msgId = *it;
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
  auto mit = messages.find(msgId);
  if (mit != messages.end())
  {
    senderId = mit->second.senderId;
    alreadyDeleted = mit->second.isDeleted;
  }
  else
  {
    LOG_WARNING("error finding message");
  }

  if (alreadyDeleted)
  {
    // Message already marked deleted (by other user). Skip protocol-level delete and remove locally only.
    MessageCache::DeleteOneMessage(profileId, chatId, msgId);

    std::shared_ptr<DeleteMessageNotify> deleteMessageNotify = std::make_shared<DeleteMessageNotify>(profileId);
    deleteMessageNotify->success = true;
    deleteMessageNotify->chatId = chatId;
    deleteMessageNotify->msgId = msgId;
    deleteMessageNotify->isOutgoing = true;
    MessageHandler(deleteMessageNotify);
    return;
  }

  std::shared_ptr<DeleteMessageRequest> deleteMessageRequest = std::make_shared<DeleteMessageRequest>();
  deleteMessageRequest->chatId = chatId;
  deleteMessageRequest->senderId = senderId;
  deleteMessageRequest->msgId = msgId;
  SendProtocolRequest(profileId, deleteMessageRequest);
}

void UiModel::Impl::OnKeyDeleteChat()
{
  AnyUserKeyInput();

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;

  std::shared_ptr<DeleteChatRequest> deleteChatRequest = std::make_shared<DeleteChatRequest>();
  deleteChatRequest->chatId = chatId;
  SendProtocolRequest(profileId, deleteChatRequest);
}

void UiModel::Impl::OnKeyArchiveChat()
{
  AnyUserKeyInput();

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;

  bool isArchived = m_ChatInfos[profileId][chatId].isArchived;
  std::shared_ptr<ArchiveChatRequest> archiveChatRequest = std::make_shared<ArchiveChatRequest>();
  archiveChatRequest->chatId = chatId;
  archiveChatRequest->isArchived = !isArchived;
  SendProtocolRequest(profileId, archiveChatRequest);
}

void UiModel::Impl::OnKeyPinChat()
{
  AnyUserKeyInput();

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;

  bool isPinned = m_ChatInfos[profileId][chatId].isPinned;
  std::shared_ptr<PinChatRequest> pinChatRequest = std::make_shared<PinChatRequest>();
  pinChatRequest->chatId = chatId;
  pinChatRequest->isPinned = !isPinned;
  SendProtocolRequest(profileId, pinChatRequest);
}

void UiModel::Impl::OnKeyPinMsg()
{
  AnyUserKeyInput();

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];

  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return;
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end())
  {
    LOG_WARNING("error finding message id to pin");
    return;
  }

  const std::string msgId = *it;
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
  auto mit = messages.find(msgId);
  if (mit == messages.end())
  {
    LOG_WARNING("error finding message");
    return;
  }

  std::shared_ptr<PinMessageRequest> pinMessageRequest = std::make_shared<PinMessageRequest>();
  pinMessageRequest->chatId = chatId;
  pinMessageRequest->senderId = mit->second.senderId;
  pinMessageRequest->msgId = msgId;
  pinMessageRequest->isPinned = !mit->second.isPinned;
  SendProtocolRequest(profileId, pinMessageRequest);
}

void UiModel::Impl::OnKeyOpenMsg()
{
  AnyUserKeyInput();

  if (!GetSelectMessageActive() || GetEditMessageActive()) return;

  static const std::string openCmd = []()
  {
    std::string messageOpenCommand = UiConfig::GetStr("message_open_command");
    if (messageOpenCommand.empty())
    {
      messageOpenCommand = std::string(getenv("PAGER") ? getenv("PAGER") : "less");
    }

    return messageOpenCommand;
  }();

  const std::string profileId = m_CurrentChat.first;
  const std::string chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return;
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end()) return;

  const std::string messageId = *it;
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
  const ChatMessage& chatMessage = messages.at(messageId);

  TerminalControlPause();
  std::string tempPath = FileUtil::GetTempDir() + "/view.txt";
  FileUtil::WriteFile(tempPath, chatMessage.text);

  const std::string cmd = openCmd + " " + tempPath;
  LOG_DEBUG("launching external pager: %s", cmd.c_str());
  int rv = SysUtil::System(cmd);
  if (rv == 0)
  {
    LOG_DEBUG("external pager exited successfully");
  }
  else
  {
    LOG_WARNING("external pager exited with %d", rv);
  }

  FileUtil::RmFile(tempPath);
  TerminalControlResume();
}

bool UiModel::Impl::GetMessageAttachmentPath(std::string& p_FilePath, DownloadFileAction p_DownloadFileAction)
{

  if (!GetSelectMessageActive()) return false;

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];

  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return false;
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end())
  {
    LOG_WARNING("error finding message id");
    return false;
  }

  std::string msgId = *it;
  auto mit = messages.find(msgId);
  if (mit == messages.end())
  {
    LOG_WARNING("error finding message");
    return false;
  }

  if (mit->second.fileInfo.empty())
  {
    LOG_WARNING("message has no attachment");
    return false;
  }

  FileInfo fileInfo = ProtocolUtil::FileInfoFromHex(mit->second.fileInfo);
  if (UiModel::Impl::IsAttachmentDownloaded(fileInfo))
  {
    p_FilePath = fileInfo.filePath;
    return true;
  }
  else if (UiModel::Impl::IsAttachmentDownloadable(fileInfo, true /*p_AllowRetryFailed*/))
  {
    DownloadAttachment(profileId, chatId, msgId, fileInfo.fileId, p_DownloadFileAction);
    UpdateHistory();
    LOG_DEBUG("message attachment %s download started", fileInfo.fileId.c_str());
  }

  return false;
}

void UiModel::Impl::OnKeyOpenAttachment(std::string p_FilePath /*= std::string()*/)
{
  AnyUserKeyInput();
  if (p_FilePath.empty())
  {
    // user-triggered call
    if (!GetMessageAttachmentPath(p_FilePath, DownloadFileActionOpen)) return;
  }
  else
  {
    // protocol-triggered call
    LOG_TRACE("download file action open %s", p_FilePath.c_str());
  }

  OpenAttachment(p_FilePath);
}

void UiModel::Impl::OpenLink(const std::string& p_Url)
{
  static const std::string cmdTemplate = []()
  {
    std::string linkOpenCommand = UiConfig::GetStr("link_open_command");
    if (linkOpenCommand.empty())
    {
#if defined(__APPLE__)
      linkOpenCommand = "open '%1' &";
#else
      linkOpenCommand = "xdg-open >/dev/null 2>&1 '%1' &";
#endif
    }

    return linkOpenCommand;
  }();

  std::string cmd = cmdTemplate;
  StrUtil::ReplaceString(cmd, "%1", StrUtil::EscapeSingleQuote(p_Url));

  RunProgram(cmd);
}

void UiModel::Impl::OpenAttachment(const std::string& p_Path)
{
  static const std::string cmdTemplate = []()
  {
    std::string attachmentOpenCommand = UiConfig::GetStr("attachment_open_command");
    if (attachmentOpenCommand.empty())
    {
#if defined(__APPLE__)
      attachmentOpenCommand = "open '%1' &";
#else
      attachmentOpenCommand = "xdg-open >/dev/null 2>&1 '%1' &";
#endif
    }

    return attachmentOpenCommand;
  }();

  std::string cmd = cmdTemplate;
  StrUtil::ReplaceString(cmd, "%1", StrUtil::EscapeSingleQuote(p_Path));

  RunProgram(cmd);
}

// Used when taking over terminal is disallowed or when output needs to be captured
bool UiModel::Impl::RunCommand(const std::string& p_Cmd, std::string* p_StdOut /*= nullptr*/)
{
  return SysUtil::RunCommand(p_Cmd, p_StdOut);
}

// Used when taking over terminal is allowed
void UiModel::Impl::RunProgram(const std::string& p_Cmd)
{
  bool isBackground = (p_Cmd.back() == '&');

  if (!isBackground)
  {
    TerminalControlPause();
  }

  // run command
  LOG_TRACE("cmd \"%s\" start", p_Cmd.c_str());
  int rv = SysUtil::System(p_Cmd);
  if (rv != 0)
  {
    LOG_WARNING("cmd \"%s\" failed (%d)", p_Cmd.c_str(), rv);
  }

  if (!isBackground)
  {
    TerminalControlResume();
  }
}

void UiModel::Impl::OnKeyOpenLink()
{
  AnyUserKeyInput();

  if (!GetSelectMessageActive()) return;

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];

  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return;
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end())
  {
    LOG_WARNING("error finding message id");
    return;
  }

  std::string msgId = *it;
  auto mit = messages.find(msgId);
  if (mit == messages.end())
  {
    LOG_WARNING("error finding message");
    return;
  }

  std::vector<std::string> msgUrls = StrUtil::ExtractUrlsFromStr(mit->second.text);
  if (!msgUrls.empty())
  {
    for (const auto& msgUrl : msgUrls)
    {
      LOG_DEBUG("open url %s", msgUrl.c_str());
      OpenLink(msgUrl);
    }
  }
  else
  {
    LOG_WARNING("message does not contain a link");
  }
}

std::string UiModel::Impl::OnKeySaveAttachment(std::string p_FilePath /*= std::string()*/)
{
  AnyUserKeyInput();
  if (p_FilePath.empty())
  {
    // user-triggered call
    if (!GetMessageAttachmentPath(p_FilePath, DownloadFileActionSave)) return "";
  }
  else
  {
    // protocol-triggered call
    LOG_TRACE("download file action save %s", p_FilePath.c_str());
  }

  std::string srcFileName = FileUtil::BaseName(p_FilePath);
  std::string downloadsDir = FileUtil::GetDownloadsDir();
  std::string dstFileName = srcFileName;
  int i = 1;
  while (FileUtil::Exists(downloadsDir + "/" + dstFileName))
  {
    dstFileName = FileUtil::RemoveFileExt(srcFileName) + "_" + std::to_string(i++) +
      FileUtil::GetFileExt(srcFileName);
  }

  std::string dstFilePath = downloadsDir + "/" + dstFileName;
  FileUtil::CopyFile(p_FilePath, dstFilePath);
  return dstFilePath;
}

void UiModel::Impl::TransferFile(const std::vector<std::string>& p_FilePaths)
{
  AnyUserKeyInput();

  if (!p_FilePaths.empty())
  {
    std::string profileId = m_CurrentChat.first;
    std::string chatId = m_CurrentChat.second;

    for (auto it = p_FilePaths.begin(); it != p_FilePaths.end(); ++it)
    {
      const std::string& filePath = *it;

      FileInfo fileInfo;
      fileInfo.filePath = filePath;

      std::shared_ptr<SendMessageRequest> sendMessageRequest =
        std::make_shared<SendMessageRequest>();
      sendMessageRequest->chatId = chatId;
      sendMessageRequest->chatMessage.fileInfo = ProtocolUtil::FileInfoToHex(fileInfo);

      static const bool transferSendCaption = UiConfig::GetBool("transfer_send_caption");
      if (transferSendCaption)
      {
        // add caption to first file
        if (it == p_FilePaths.begin())
        {
          std::wstring& entryStr = m_EntryStr[profileId][chatId];
          int& entryPos = m_EntryPos[profileId][chatId];

          sendMessageRequest->chatMessage.text = EntryStrToSendStr(entryStr);
          AddPendingSend(profileId, chatId, sendMessageRequest->chatMessage.text, entryStr, true /*p_IsCaption*/);

          ResetVimEdit();
          entryStr.clear();
          entryPos = 0;

          UpdateEntry();
        }
      }

      if (GetSelectMessageActive())
      {
        // add quote for first file
        if (it == p_FilePaths.begin())
        {
          AddQuoteFromSelectedMessage(sendMessageRequest->chatMessage);
          SetSelectMessageActive(false);
        }
      }

      SendProtocolRequest(profileId, sendMessageRequest);
    }
  }

  ReinitView();
  ResetMessageOffset();
  SetHistoryInteraction(true);
}

void UiModel::Impl::InsertEmoji(const std::wstring& p_Emoji)
{
  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  int& entryPos = m_EntryPos[profileId][chatId];
  std::wstring& entryStr = m_EntryStr[profileId][chatId];

  if (m_VimMode) BeginVimEdit();
  entryStr.insert(entryPos, p_Emoji);
  entryPos += p_Emoji.size();

  if (m_View->GetEmojiEnabled() && (StrUtil::WStringWidth(p_Emoji) > 1))
  {
    entryStr.insert(entryPos, std::wstring(1, (wchar_t)EMOJI_PAD));
    entryPos += 1;
  }

  if (m_VimMode && !m_VimInsertMode) CommitVimEdit();
  SetTyping(profileId, chatId, true);
  UpdateEntry();

  ReinitView();
}

void UiModel::Impl::InsertText(const std::wstring& p_Text)
{
  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  int& entryPos = m_EntryPos[profileId][chatId];
  std::wstring& entryStr = m_EntryStr[profileId][chatId];

  if (m_VimMode) BeginVimEdit();
  entryStr.insert(entryPos, p_Text);
  entryPos += p_Text.size();

  if (m_VimMode && !m_VimInsertMode) CommitVimEdit();
  SetTyping(profileId, chatId, true);
  UpdateEntry();

  ReinitView();
}

void UiModel::Impl::RequestGroupMembers(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  auto it = m_GroupMembers.find(p_ProfileId);
  if (it != m_GroupMembers.end() && it->second.count(p_ChatId))
  {
    return;
  }

  auto pit = m_Protocols.find(p_ProfileId);
  if (pit != m_Protocols.end())
  {
    auto request = std::make_shared<GetGroupMembersRequest>();
    request->chatId = p_ChatId;
    pit->second->SendRequest(request);
  }
}

std::vector<std::string> UiModel::Impl::GetGroupMembers(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  auto it = m_GroupMembers.find(p_ProfileId);
  if (it != m_GroupMembers.end())
  {
    auto it2 = it->second.find(p_ChatId);
    if (it2 != it->second.end())
    {
      return it2->second;
    }
  }
  // Fallback: synchronous fetch from MessageCache (member IDs + contact names)
  std::vector<ContactInfo> contactInfos = MessageCache::FetchGroupMembersSync(p_ProfileId, p_ChatId);
  if (!contactInfos.empty())
  {
    std::vector<std::string> memberIds;
    for (const auto& ci : contactInfos)
    {
      memberIds.push_back(ci.id);
      if (!ci.name.empty() && m_ContactInfos[p_ProfileId].find(ci.id) == m_ContactInfos[p_ProfileId].end())
      {
        m_ContactInfos[p_ProfileId][ci.id] = ci;
      }
    }
    m_GroupMembers[p_ProfileId][p_ChatId] = memberIds;
    m_GroupMembersUpdateTime = TimeUtil::GetCurrentTimeMSec();
    return memberIds;
  }
  return std::vector<std::string>();
}

bool UiModel::Impl::GetChatInfoIsGroup(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  auto it = m_Protocols.find(p_ProfileId);
  if (it != m_Protocols.end())
  {
    return it->second->IsGroupChat(p_ChatId);
  }
  return false;
}

std::map<std::string, std::string> UiModel::Impl::ParseMentions(const std::string& p_ProfileId,
                                                                const std::string& p_ChatId,
                                                                const std::string& p_Text)
{
  std::map<std::string, std::string> mentions;

  std::vector<std::string> memberIds = GetGroupMembers(p_ProfileId, p_ChatId);
  if (memberIds.empty()) return mentions;

  // Build name -> memberId map
  std::map<std::string, std::string> nameMemberMap;
  for (const auto& memberId : memberIds)
  {
    auto cit = m_ContactInfos.find(p_ProfileId);
    if (cit != m_ContactInfos.end())
    {
      auto cit2 = cit->second.find(memberId);
      if (cit2 != cit->second.end() && !cit2->second.name.empty())
      {
        nameMemberMap[cit2->second.name] = memberId;
      }
    }
  }

  if (nameMemberMap.empty()) return mentions;

  // Scan text for @[Name With Spaces] and @Name patterns
  size_t pos = 0;
  while (pos < p_Text.size())
  {
    if (p_Text[pos] == '@')
    {
      if ((pos + 1 < p_Text.size()) && p_Text[pos + 1] == '[')
      {
        // Bracket-quoted mention: @[Name With Spaces]
        size_t closePos = p_Text.find(']', pos + 2);
        if (closePos != std::string::npos)
        {
          std::string name = p_Text.substr(pos + 2, closePos - pos - 2);
          auto it = nameMemberMap.find(name);
          if (it != nameMemberMap.end())
          {
            mentions[name] = it->second;
          }
          pos = closePos + 1;
          continue;
        }
      }

      // Simple mention: @Word
      size_t end = pos + 1;
      while (end < p_Text.size() && p_Text[end] != ' ' && p_Text[end] != '\n' && p_Text[end] != '\t')
      {
        ++end;
      }

      if (end > pos + 1)
      {
        std::string name = p_Text.substr(pos + 1, end - pos - 1);
        auto it = nameMemberMap.find(name);
        if (it == nameMemberMap.end())
        {
          // Trim trailing punctuation (e.g. @Name, or @Name.) and retry
          while (!name.empty() && (name.back() == '.' || name.back() == ',' ||
                                   name.back() == '!' || name.back() == '?' ||
                                   name.back() == ':' || name.back() == ';'))
          {
            name.pop_back();
          }
          it = nameMemberMap.find(name);
        }
        if (it != nameMemberMap.end())
        {
          mentions[name] = it->second;
        }
      }

      pos = end;
    }
    else
    {
      ++pos;
    }
  }

  return mentions;
}

void UiModel::Impl::OpenCreateChat(const std::pair<std::string, std::string>& p_Chat)
{
  std::string profileId = p_Chat.first;
  std::string userId = p_Chat.second;

  LOG_TRACE("selected %s contact %s", profileId.c_str(), userId.c_str());

  std::unordered_map<std::string, ChatInfo>& profileChatInfos = m_ChatInfos[profileId];
  if (profileChatInfos.count(userId))
  {
    if (profileChatInfos[userId].isArchived)
    {
      std::shared_ptr<ArchiveChatRequest> archiveChatRequest = std::make_shared<ArchiveChatRequest>();
      archiveChatRequest->chatId = userId;
      archiveChatRequest->isArchived = false;
      SendProtocolRequest(profileId, archiveChatRequest);

      // unarchive locally right away, as the protocol notify may arrive after requested messages
      profileChatInfos[userId].isArchived = false;
      if (m_ChatSet[profileId].insert(userId).second)
      {
        m_ChatVec.push_back(std::make_pair(profileId, userId));
      }
    }

    m_CurrentChatIndex = 0;
    m_CurrentChat.first = profileId;
    m_CurrentChat.second = userId;
    SortChats();
    OnCurrentChatChanged();
    SetSelectMessageActive(false);
  }
  else
  {
    LOG_TRACE("create chat %s", userId.c_str());
    std::shared_ptr<CreateChatRequest> createChatRequest = std::make_shared<CreateChatRequest>();
    createChatRequest->userId = userId;
    SendProtocolRequest(profileId, createChatRequest);
  }

  ReinitView();
}

void UiModel::Impl::FetchCachedMessage(const std::string& p_ProfileId, const std::string& p_ChatId,
                                       const std::string& p_MsgId)
{
  static std::map<std::string, std::map<std::string, std::set<std::string>>> fetchedCache;
  std::set<std::string>& msgIdFetchedCache = fetchedCache[p_ProfileId][p_ChatId];
  if (msgIdFetchedCache.find(p_MsgId) != msgIdFetchedCache.end())
  {
    return;
  }
  else
  {
    std::shared_ptr<GetMessageRequest> getMessageRequest = std::make_shared<GetMessageRequest>();
    getMessageRequest->chatId = p_ChatId;
    getMessageRequest->msgId = p_MsgId;
    getMessageRequest->cached = true;
    LOG_TRACE("request message %s in %s", p_MsgId.c_str(), p_ChatId.c_str());
    SendProtocolRequest(p_ProfileId, getMessageRequest);

    msgIdFetchedCache.insert(p_MsgId);
  }
}

void UiModel::Impl::MessageHandler(std::shared_ptr<ServiceMessage> p_ServiceMessage)
{
  const std::string profileId = p_ServiceMessage->profileId;
  switch (p_ServiceMessage->GetMessageType())
  {
    case ConnectNotifyType:
      {
        std::shared_ptr<ConnectNotify> connectNotify = std::static_pointer_cast<ConnectNotify>(p_ServiceMessage);
        LOG_TRACE("connect notify %d", connectNotify->success);
        if (!HasProtocolFeature(profileId, FeatureAutoGetChatsOnLogin))
        {
          std::shared_ptr<GetChatsRequest> getChatsRequest = std::make_shared<GetChatsRequest>();
          LOG_TRACE("get chats");
          SendProtocolRequest(profileId, getChatsRequest);
        }

        if (!HasProtocolFeature(profileId, FeatureAutoGetContactsOnLogin))
        {
          std::shared_ptr<GetContactsRequest> getContactsRequest = std::make_shared<GetContactsRequest>();
          LOG_TRACE("get contacts");
          SendProtocolRequest(profileId, getContactsRequest);
        }

        if (connectNotify->success)
        {
          SetStatusOnline(profileId, true);
        }

        m_ConnectTime[profileId] = TimeUtil::GetCurrentTimeMSec();
        LOG_TRACE("connect time %lld", m_ConnectTime[profileId]);
      }
      break;

    case NewContactsNotifyType:
      {
        std::shared_ptr<NewContactsNotify> newContactsNotify = std::static_pointer_cast<NewContactsNotify>(
          p_ServiceMessage);
        const bool fullSync = newContactsNotify->fullSync;
        if (fullSync)
        {
          m_ContactInfos[profileId].clear();
        }

        const std::vector<ContactInfo>& contactInfos = newContactsNotify->contactInfos;
        for (auto& contactInfo : contactInfos)
        {
          LOG_TRACE("NewContacts %s", contactInfo.id.c_str());
          m_ContactInfos[profileId][contactInfo.id] = contactInfo;
        }

        m_ContactInfosUpdateTime = TimeUtil::GetCurrentTimeMSec();

        UpdateList();
        UpdateStatus();
        UpdateHistory();
      }
      break;

    case NewChatsNotifyType:
      {
        std::shared_ptr<NewChatsNotify> newChatsNotify = std::static_pointer_cast<NewChatsNotify>(p_ServiceMessage);
        if (newChatsNotify->success)
        {
          LOG_TRACE("new chats %d", newChatsNotify->chatInfos.size());
          for (auto& chatInfo : newChatsNotify->chatInfos)
          {
            LOG_TRACE("new chats %s", chatInfo.id.c_str());
            if (IsChatForceHidden(chatInfo.id)) continue;

            if (IsChatForceMuted(chatInfo.id))
            {
              chatInfo.isMuted = true;
            }

            m_ChatInfos[profileId][chatInfo.id] = chatInfo;

            if (chatInfo.isArchived) continue;

            if (m_ChatSet[profileId].insert(chatInfo.id).second)
            {
              m_ChatVec.push_back(std::make_pair(profileId, chatInfo.id));
            }

            UpdateChatInfoLastMessageTime(profileId, chatInfo.id);
            UpdateChatInfoIsUnread(profileId, chatInfo.id, nullptr);
          }

          SortChats();
          UpdateList();
          UpdateStatus();
        }
      }
      break;

    case NewMessagesNotifyType:
      {
        std::shared_ptr<NewMessagesNotify> newMessagesNotify = std::static_pointer_cast<NewMessagesNotify>(
          p_ServiceMessage);
        if (newMessagesNotify->success)
        {
          bool hasMessage = false;
          const ChatMessage* notifyMessage = nullptr;
          const std::string& chatId = newMessagesNotify->chatId;
          if (IsChatForceHidden(chatId)) return;
          if (m_ChatInfos[profileId].count(chatId) && m_ChatInfos[profileId][chatId].isArchived) return;

          std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
          std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
          const std::vector<ChatMessage>& chatMessages = newMessagesNotify->chatMessages;
          const std::string& fromMsgId = newMessagesNotify->fromMsgId;

          if (!newMessagesNotify->cached)
          {
            LOG_TRACE("new messages %s count %d from %s", chatId.c_str(), chatMessages.size(), fromMsgId.c_str());
          }
          else
          {
            LOG_TRACE("new cached messages %s count %d from %s", chatId.c_str(), chatMessages.size(),
                      fromMsgId.c_str());
          }

          std::string& oldestMessageId = m_OldestMessageId[profileId][chatId];
          int64_t& oldestMessageTime = m_OldestMessageTime[profileId][chatId];

          for (auto& chatMessage : chatMessages)
          {
            hasMessage = true;
            if (messages.insert({ chatMessage.id, chatMessage }).second)
            {
              if (!newMessagesNotify->cached && !chatMessage.isOutgoing && !chatMessage.isRead &&
                  (!notifyMessage || (chatMessage.timeSent > notifyMessage->timeSent)))
              {
                notifyMessage = &chatMessage;
              }
              messageVec.push_back(chatMessage.id);
            }
            else
            {
              messages[chatMessage.id] = chatMessage;
            }

            if (newMessagesNotify->sequence)
            {
              int64_t messageTime = chatMessage.timeSent;
              if ((messageTime < oldestMessageTime) || (oldestMessageTime == 0))
              {
                oldestMessageTime = messageTime;
                oldestMessageId = chatMessage.id;
                LOG_TRACE("oldest %s at %lld", oldestMessageId.c_str(), oldestMessageTime);
              }
            }
          }

          if (hasMessage)
          {
            std::string viewportMessageId;
            std::string selectedMessageId;
            int& messageOffset = m_MessageOffset[profileId][chatId];
            if ((profileId == m_CurrentChat.first) && (chatId == m_CurrentChat.second))
            {
              if ((messageOffset > 0) && (messageOffset < (int)messageVec.size()))
              {
                viewportMessageId = messageVec[messageOffset];
              }
              const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
              if (GetSelectMessageActive() && (messageSelectionOffset >= 0) &&
                  (messageSelectionOffset < (int)messageVec.size()))
              {
                selectedMessageId = messageVec[messageSelectionOffset];
              }
            }

            // *INDENT-OFF*
            std::sort(messageVec.begin(), messageVec.end(),
                      [&](const std::string& lhs, const std::string& rhs) -> bool
            {
              return messages.at(lhs).timeSent > messages.at(rhs).timeSent;
            });
            // *INDENT-ON*

            if ((profileId == m_CurrentChat.first) && (chatId == m_CurrentChat.second))
            {
              if (!viewportMessageId.empty())
              {
                auto it = std::find(messageVec.begin(), messageVec.end(), viewportMessageId);
                if (it != messageVec.end())
                {
                  messageOffset = it - messageVec.begin();
                }
              }
              if (!selectedMessageId.empty())
              {
                auto it = std::find(messageVec.begin(), messageVec.end(), selectedMessageId);
                if (it != messageVec.end())
                {
                  m_MessageSelectionOffset[profileId][chatId] = it - messageVec.begin();
                }
              }

              if (!newMessagesNotify->cached)
              {
                RequestMessagesCurrentChat();
              }

              UpdateHistory();
            }

            SetHistoryInteraction(false);
          }

          const std::pair<std::string, std::string>& nextChat = GetNextChat();
          if ((profileId == nextChat.first) && (chatId == nextChat.second))
          {
            if (!newMessagesNotify->cached)
            {
              RequestMessagesNextChat();
            }
          }

          std::unordered_map<std::string, ChatInfo>& chatInfos = m_ChatInfos[profileId];
          if (!chatInfos.count(chatId))
          {
            LOG_TRACE("new message in unknown chat, get chat %s", chatId.c_str());
            std::shared_ptr<GetChatsRequest> getChatsRequest = std::make_shared<GetChatsRequest>();
            getChatsRequest->chatIds.insert(chatId);
            SendProtocolRequest(profileId, getChatsRequest);
          }

          UpdateChatInfoLastMessageTime(profileId, chatId);
          UpdateChatInfoIsUnread(profileId, chatId, notifyMessage);
          SortChats();
          UpdateList();
          HomeFetchNext(profileId, chatId, (int)chatMessages.size());
        }
      }
      break;

    case SendMessageNotifyType:
      {
        std::shared_ptr<SendMessageNotify> sendMessageNotify = std::static_pointer_cast<SendMessageNotify>(
          p_ServiceMessage);
        LOG_TRACE(sendMessageNotify->success ? "send ok" : "send failed");
        HandleSendResult(profileId, sendMessageNotify);
      }
      break;

    case MarkMessageReadNotifyType:
      {
        std::shared_ptr<MarkMessageReadNotify> markMessageReadNotify = std::static_pointer_cast<MarkMessageReadNotify>(
          p_ServiceMessage);
        LOG_TRACE(markMessageReadNotify->success ? "mark read ok" : "mark read failed");
      }
      break;

    case DeleteMessageNotifyType:
      {
        std::shared_ptr<DeleteMessageNotify> deleteMessageNotify = std::static_pointer_cast<DeleteMessageNotify>(
          p_ServiceMessage);
        LOG_TRACE(deleteMessageNotify->success ? "delete ok" : "delete failed");
        if (deleteMessageNotify->success)
        {
          std::string chatId = deleteMessageNotify->chatId;
          std::string msgId = deleteMessageNotify->msgId;

          std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
          auto deletedIt = std::find(messageVec.begin(), messageVec.end(), msgId);
          const int deletedOffset = (deletedIt == messageVec.end()) ? -1 :
            std::distance(messageVec.begin(), deletedIt);
          messageVec.erase(std::remove(messageVec.begin(), messageVec.end(), msgId), messageVec.end());

          std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
          messages.erase(msgId);

          int& messageOffset = m_MessageOffset[profileId][chatId];
          int& messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
          if ((deletedOffset >= 0) && (deletedOffset < messageOffset)) --messageOffset;
          if ((deletedOffset >= 0) && (deletedOffset < messageSelectionOffset)) --messageSelectionOffset;

          if (messageVec.empty())
          {
            messageOffset = 0;
            messageSelectionOffset = 0;
            if ((profileId == m_CurrentChat.first) && (chatId == m_CurrentChat.second))
            {
              SetSelectMessageActive(false);
            }
          }
          else
          {
            messageOffset = std::min(messageOffset, (int)messageVec.size() - 1);
            messageSelectionOffset = std::min(messageSelectionOffset, (int)messageVec.size() - 1);
          }
          while (!m_MessageOffsetStack[profileId][chatId].empty())
          {
            m_MessageOffsetStack[profileId][chatId].pop();
          }

          UpdateChatInfoLastMessageTime(profileId, chatId);
          UpdateChatInfoIsUnread(profileId, chatId, nullptr);
          SortChats();
          UpdateList();
          UpdateHistory();
        }
      }
      break;

    case SendTypingNotifyType:
      {
        std::shared_ptr<SendTypingNotify> sendTypingNotify =
          std::static_pointer_cast<SendTypingNotify>(p_ServiceMessage);
        LOG_TRACE(sendTypingNotify->success ? "send typing ok" : "send typing failed");
      }
      break;

    case SetStatusNotifyType:
      {
        std::shared_ptr<SetStatusNotify> setStatusNotify = std::static_pointer_cast<SetStatusNotify>(p_ServiceMessage);
        LOG_TRACE(setStatusNotify->success ? "set status ok" : "set status failed");
      }
      break;

    case NewMessageStatusNotifyType:
      {
        std::shared_ptr<NewMessageStatusNotify> newMessageStatusNotify =
          std::static_pointer_cast<NewMessageStatusNotify>(p_ServiceMessage);
        std::string chatId = newMessageStatusNotify->chatId;
        std::string msgId = newMessageStatusNotify->msgId;
        bool isRead = newMessageStatusNotify->isRead;
        LOG_TRACE("new read status %s is %s", msgId.c_str(), (isRead ? "read" : "unread"));
        std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
        auto mit = messages.find(msgId);
        if (mit != messages.end())
        {
          mit->second.isRead = isRead;
        }

        UpdateChatInfoIsUnread(profileId, chatId, nullptr);
        UpdateHistory();
        UpdateList();
      }
      break;

    case NewMessageIsPinnedNotifyType:
      {
        std::shared_ptr<NewMessageIsPinnedNotify> newMessageIsPinnedNotify =
          std::static_pointer_cast<NewMessageIsPinnedNotify>(p_ServiceMessage);
        std::string chatId = newMessageIsPinnedNotify->chatId;
        std::string msgId = newMessageIsPinnedNotify->msgId;
        bool isPinned = newMessageIsPinnedNotify->isPinned;
        LOG_TRACE("new pin status %s is %s", msgId.c_str(), (isPinned ? "pinned" : "unpinned"));
        std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
        auto mit = messages.find(msgId);
        if (mit != messages.end())
        {
          mit->second.isPinned = isPinned;
        }

        UpdateHistory();
      }
      break;

    case NewMessageFileNotifyType:
      {
        std::shared_ptr<NewMessageFileNotify> newMessageFileNotify = std::static_pointer_cast<NewMessageFileNotify>(
          p_ServiceMessage);
        std::string chatId = newMessageFileNotify->chatId;
        std::string msgId = newMessageFileNotify->msgId;
        std::string fileInfoStr = newMessageFileNotify->fileInfo;
        DownloadFileAction downloadFileAction = newMessageFileNotify->downloadFileAction;
        LOG_TRACE("new file info for %s is %s", msgId.c_str(), fileInfoStr.c_str());
        std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
        auto mit = messages.find(msgId);
        if (mit != messages.end())
        {
          mit->second.fileInfo = fileInfoStr;
        }

        if (downloadFileAction == DownloadFileActionOpen)
        {
          FileInfo fileInfo = ProtocolUtil::FileInfoFromHex(fileInfoStr);
          if (!fileInfo.filePath.empty())
          {
            OnKeyOpenAttachment(fileInfo.filePath);
          }
        }
        else if (downloadFileAction == DownloadFileActionSave)
        {
          FileInfo fileInfo = ProtocolUtil::FileInfoFromHex(fileInfoStr);
          if (!fileInfo.filePath.empty())
          {
            OnKeySaveAttachment(fileInfo.filePath);
          }
        }

        UpdateHistory();
      }
      break;

    case NewMessageReactionsNotifyType:
      {
        std::shared_ptr<NewMessageReactionsNotify> newMessageReactionsNotify =
          std::static_pointer_cast<NewMessageReactionsNotify>(p_ServiceMessage);
        if (newMessageReactionsNotify->liveReactionTime != 0)
        {
          NotifyReaction(*newMessageReactionsNotify);
        }
        if (!newMessageReactionsNotify->reactions.needConsolidationWithCache)
        {
          std::string chatId = newMessageReactionsNotify->chatId;
          std::string msgId = newMessageReactionsNotify->msgId;

          LOG_TRACE("new reactions for %s in %s count %d", msgId.c_str(), chatId.c_str(),
                    newMessageReactionsNotify->reactions.emojiCounts.size());
          std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
          auto mit = messages.find(msgId);
          if (mit != messages.end())
          {
            mit->second.reactions = newMessageReactionsNotify->reactions;
          }

          UpdateHistory();
        }
      }
      break;

    case ReceiveTypingNotifyType:
      {
        std::shared_ptr<ReceiveTypingNotify> receiveTypingNotify = std::static_pointer_cast<ReceiveTypingNotify>(
          p_ServiceMessage);
        bool isTyping = receiveTypingNotify->isTyping;
        std::string chatId = receiveTypingNotify->chatId;
        std::string userId = receiveTypingNotify->userId;
        LOG_TRACE("received user %s in chat %s is %s", userId.c_str(), chatId.c_str(), (isTyping ? "typing" : "idle"));
        if (isTyping)
        {
          m_UsersTyping[profileId][chatId].insert(userId);
        }
        else
        {
          m_UsersTyping[profileId][chatId].erase(userId);
        }
        UpdateStatus();
      }
      break;

    case ReceiveStatusNotifyType:
      {
        std::shared_ptr<ReceiveStatusNotify> receiveStatusNotify = std::static_pointer_cast<ReceiveStatusNotify>(
          p_ServiceMessage);
        std::string userId = receiveStatusNotify->userId;
        bool isOnline = receiveStatusNotify->isOnline;
        int64_t timeSeen = receiveStatusNotify->timeSeen;
        LOG_TRACE("received user %s is %s seen %lld", userId.c_str(),
                  (isOnline ? "online" : "away"), timeSeen);
        m_UserOnline[profileId][userId] = isOnline;
        if (timeSeen != -1)
        {
          m_UserTimeSeen[profileId][userId] = timeSeen;
        }
        UpdateStatus();
      }
      break;

    case CreateChatNotifyType:
      {
        std::shared_ptr<CreateChatNotify> createChatNotify =
          std::static_pointer_cast<CreateChatNotify>(p_ServiceMessage);
        if (createChatNotify->success)
        {
          const ChatInfo& chatInfo = createChatNotify->chatInfo;
          LOG_TRACE("chat created %s", chatInfo.id.c_str());

          m_ChatInfos[profileId][chatInfo.id] = chatInfo;
          if (m_ChatSet[profileId].insert(chatInfo.id).second)
          {
            m_ChatVec.push_back(std::make_pair(profileId, chatInfo.id));
          }

          m_CurrentChatIndex = 0;
          m_CurrentChat.first = profileId;
          m_CurrentChat.second = chatInfo.id;
          SortChats();
          OnCurrentChatChanged();
          SetSelectMessageActive(false);
        }
      }
      break;

    case DeleteChatNotifyType:
      {
        std::shared_ptr<DeleteChatNotify> deleteChatNotify = std::static_pointer_cast<DeleteChatNotify>(
          p_ServiceMessage);
        if (deleteChatNotify->success)
        {
          std::string chatId = deleteChatNotify->chatId;
          LOG_TRACE("chat deleted %s", chatId.c_str());

          for (auto it = m_ChatVec.begin(); it != m_ChatVec.end(); /* incremented in loop */)
          {
            if ((it->first == profileId) && (it->second == chatId))
            {
              m_ChatSet[profileId].erase(it->second);
              it = m_ChatVec.erase(it);
            }
            else
            {
              ++it;
            }
          }

          m_ChatInfos[profileId].erase(chatId);

          if ((m_CurrentChat.first == profileId) && (m_CurrentChat.second == chatId))
          {
            const int nextIndex = UiChatNavigation::ClampIndex(m_ChatVec.size(), m_CurrentChatIndex);
            m_CurrentChat = (nextIndex >= 0) ? m_ChatVec[nextIndex] : s_ChatNone;
            m_CurrentChatIndex = nextIndex;
            SortChats();
            OnCurrentChatChanged();
            SetSelectMessageActive(false);
          }
          else
          {
            SortChats();
            OnCurrentChatChanged();
          }
        }
      }
      break;

    case MoveChatNotifyType:
      {
        std::shared_ptr<MoveChatNotify> moveChatNotify = std::static_pointer_cast<MoveChatNotify>(p_ServiceMessage);
        const std::string& chatId = moveChatNotify->chatId;
        const std::string& newChatId = moveChatNotify->newChatId;
        std::unordered_map<std::string, ChatInfo>& chatInfos = m_ChatInfos[profileId];
        if (!chatInfos.count(chatId)) return;

        LOG_TRACE("chat moved %s to %s", chatId.c_str(), newChatId.c_str());

        // replace old chat with new chat, merging into new chat if already present
        const ChatInfo oldChatInfo = chatInfos[chatId];
        chatInfos.erase(chatId);
        if (chatInfos.count(newChatId))
        {
          ChatInfo& newChatInfo = chatInfos[newChatId];
          newChatInfo.lastMessageTime = std::max(newChatInfo.lastMessageTime, oldChatInfo.lastMessageTime);
          newChatInfo.isUnread = newChatInfo.isUnread || oldChatInfo.isUnread;
        }
        else
        {
          ChatInfo newChatInfo = oldChatInfo;
          newChatInfo.id = newChatId;
          chatInfos[newChatId] = newChatInfo;
        }

        for (auto it = m_ChatVec.begin(); it != m_ChatVec.end(); /* incremented in loop */)
        {
          if ((it->first == profileId) && (it->second == chatId))
          {
            it = m_ChatVec.erase(it);
          }
          else
          {
            ++it;
          }
        }

        m_ChatSet[profileId].erase(chatId);
        if (m_ChatSet[profileId].insert(newChatId).second)
        {
          m_ChatVec.push_back(std::make_pair(profileId, newChatId));
        }

        // keep any unsent draft
        if (m_EntryStr[profileId][newChatId].empty())
        {
          m_EntryStr[profileId][newChatId] = m_EntryStr[profileId][chatId];
          m_EntryPos[profileId][newChatId] = m_EntryPos[profileId][chatId];
          m_VimEditHistory.Move(profileId, chatId, newChatId);
        }
        else
        {
          m_VimEditHistory.Reset(profileId, chatId);
        }

        m_EntryStr[profileId].erase(chatId);
        m_EntryPos[profileId].erase(chatId);
        auto failedDraft = m_FailedDraftsDuringEdit.find({ profileId, chatId });
        if (failedDraft != m_FailedDraftsDuringEdit.end())
        {
          std::wstring& draft = m_FailedDraftsDuringEdit[{ profileId, newChatId }];
          if (!draft.empty()) draft += L"\n";
          draft += failedDraft->second;
          m_FailedDraftsDuringEdit.erase(failedDraft);
        }

        // reset message state, to fetch merged messages from cache
        for (const std::string& id : { chatId, newChatId })
        {
          m_MessageVec[profileId].erase(id);
          m_Messages[profileId].erase(id);
          m_MessageOffset[profileId].erase(id);
          m_MessageOffsetStack[profileId].erase(id);
          m_MessageSelectionOffset[profileId].erase(id);
          m_MsgFromIdsRequested[profileId].erase(id);
          m_FetchedAllCache[profileId].erase(id);
          m_OldestMessageId[profileId].erase(id);
          m_OldestMessageTime[profileId].erase(id);
        }

        if ((m_CurrentChat.first == profileId) &&
            ((m_CurrentChat.second == chatId) || (m_CurrentChat.second == newChatId)))
        {
          m_CurrentChat.second = newChatId;
          SetSelectMessageActive(false);
        }

        SortChats();
        OnCurrentChatChanged();
      }
      break;

    case ResetChatHistoryNotifyType:
      {
        std::shared_ptr<ResetChatHistoryNotify> resetChatHistoryNotify =
          std::static_pointer_cast<ResetChatHistoryNotify>(p_ServiceMessage);
        const std::string& chatId = resetChatHistoryNotify->chatId;
        if (!m_MessageVec[profileId].count(chatId) || m_MessageVec[profileId][chatId].empty()) break;

        LOG_TRACE("chat history reset %s", chatId.c_str());

        // reset message state, to fetch messages anew as held ones may not be contiguous with
        // following new messages
        m_MessageVec[profileId].erase(chatId);
        m_Messages[profileId].erase(chatId);
        m_MessageOffset[profileId].erase(chatId);
        m_MessageOffsetStack[profileId].erase(chatId);
        m_MessageSelectionOffset[profileId].erase(chatId);
        m_MsgFromIdsRequested[profileId].erase(chatId);
        m_FetchedAllCache[profileId].erase(chatId);
        m_OldestMessageId[profileId].erase(chatId);
        m_OldestMessageTime[profileId].erase(chatId);

        if ((m_CurrentChat.first == profileId) && (m_CurrentChat.second == chatId))
        {
          SetSelectMessageActive(false);
          UpdateHistory();
          RequestMessagesCurrentChat();
        }

        const std::pair<std::string, std::string>& nextChat = GetNextChat();
        if ((nextChat.first == profileId) && (nextChat.second == chatId))
        {
          RequestMessagesNextChat();
        }
      }
      break;

    case UpdateMuteNotifyType:
      {
        std::shared_ptr<UpdateMuteNotify> updateMuteNotify = std::static_pointer_cast<UpdateMuteNotify>(
          p_ServiceMessage);
        bool isMuted = updateMuteNotify->isMuted;
        std::string chatId = updateMuteNotify->chatId;
        LOG_TRACE("mute notify %s is %s", chatId.c_str(), (isMuted ? "muted" : "unmuted"));
        if (!m_ChatInfos[profileId].count(chatId)) break;

        m_ChatInfos[profileId][chatId].isMuted = isMuted;
        UpdateChatInfoLastMessageTime(profileId, chatId);
        SortChats();
        UpdateList();
        UpdateStatus();
      }
      break;

    case UpdatePinNotifyType:
      {
        std::shared_ptr<UpdatePinNotify> updatePinNotify = std::static_pointer_cast<UpdatePinNotify>(
          p_ServiceMessage);
        std::string chatId = updatePinNotify->chatId;
        bool isPinned = updatePinNotify->isPinned;
        int64_t lastMessageTime = updatePinNotify->timePinned;
        LOG_TRACE("pin notify %s is %s", chatId.c_str(), (isPinned ? "pinned" : "unpinned"));
        if (!m_ChatInfos[profileId].count(chatId)) break;

        m_ChatInfos[profileId][chatId].isPinned = isPinned;
        if (isPinned)
        {
          m_ChatInfos[profileId][chatId].lastMessageTime = lastMessageTime;
        }
        UpdateChatInfoLastMessageTime(profileId, chatId);
        SortChats();
        UpdateList();
        UpdateStatus();
      }
      break;

    case UpdateArchivedNotifyType:
      {
        std::shared_ptr<UpdateArchivedNotify> updateArchivedNotify = std::static_pointer_cast<UpdateArchivedNotify>(
          p_ServiceMessage);
        std::string chatId = updateArchivedNotify->chatId;
        bool isArchived = updateArchivedNotify->isArchived;
        LOG_TRACE("archived notify %s is %s", chatId.c_str(), (isArchived ? "archived" : "unarchived"));
        if (!m_ChatInfos[profileId].count(chatId)) break;

        m_ChatInfos[profileId][chatId].isArchived = isArchived;
        if (isArchived)
        {
          m_ChatSet[profileId].erase(chatId);
          m_ChatVec.erase(
            std::remove(m_ChatVec.begin(), m_ChatVec.end(), std::make_pair(profileId, chatId)),
            m_ChatVec.end());

          if ((m_CurrentChat.first == profileId) && (m_CurrentChat.second == chatId))
          {
            const int nextIndex = UiChatNavigation::ClampIndex(m_ChatVec.size(), m_CurrentChatIndex);
            m_CurrentChat = (nextIndex >= 0) ? m_ChatVec[nextIndex] : s_ChatNone;
            m_CurrentChatIndex = nextIndex;
            SortChats();
            OnCurrentChatChanged();
            SetSelectMessageActive(false);
          }
        }
        else
        {
          if (m_ChatSet[profileId].insert(chatId).second)
          {
            m_ChatVec.push_back(std::make_pair(profileId, chatId));
          }

          // request fresh chat details to get correct lastMessageTime
          std::shared_ptr<GetChatsRequest> getChatsRequest = std::make_shared<GetChatsRequest>();
          getChatsRequest->chatIds.insert(chatId);
          SendProtocolRequest(profileId, getChatsRequest);

          // fetch messages so they're available when user selects this chat
          RequestMessages(profileId, chatId);
        }
        SortChats();
        UpdateList();
        UpdateStatus();
      }
      break;

    case NewGroupMembersNotifyType:
      {
        LOG_INFO("NewGroupMembersNotifyType received");

        std::shared_ptr<NewGroupMembersNotify> notify =
          std::static_pointer_cast<NewGroupMembersNotify>(p_ServiceMessage);
        std::string chatId = notify->chatId;

        // Update contacts (names may be new), preserving isSelf flag
        for (auto& ci : notify->contactInfos)
        {
          if (!ci.name.empty())
          {
            auto existIt = m_ContactInfos[profileId].find(ci.id);
            if (existIt != m_ContactInfos[profileId].end())
            {
              ci.isSelf = existIt->second.isSelf;
            }
            m_ContactInfos[profileId][ci.id] = ci;
          }
        }
        m_ContactInfosUpdateTime = TimeUtil::GetCurrentTimeMSec();

        // Update runtime cache
        std::vector<std::string> memberIds;
        for (auto& ci : notify->contactInfos)
        {
          memberIds.push_back(ci.id);
        }
        m_GroupMembers[profileId][chatId] = memberIds;
        m_GroupMembersUpdateTime = TimeUtil::GetCurrentTimeMSec();
      }
      break;

    case ProtocolUiControlNotifyType:
      {
        std::shared_ptr<ProtocolUiControlNotify> protocolUiControlNotify =
          std::static_pointer_cast<ProtocolUiControlNotify>(p_ServiceMessage);
        SetProtocolUiControl(profileId, protocolUiControlNotify->isTakeControl);
      }
      break;

    case RequestAppExitNotifyType:
      {
        std::shared_ptr<RequestAppExitNotify> requestAppExitNotify =
          std::static_pointer_cast<RequestAppExitNotify>(p_ServiceMessage);
        Quit();
      }
      break;

    case AvailableReactionsNotifyType:
      {
        std::shared_ptr<AvailableReactionsNotify> availableReactionsNotify =
          std::static_pointer_cast<AvailableReactionsNotify>(p_ServiceMessage);
        std::string chatId = availableReactionsNotify->chatId;
        // ignore msgId for now
        m_AvailableReactions[profileId][chatId] = availableReactionsNotify->emojis;
        m_AvailableReactionsPending[profileId][chatId] = false;
        LOG_TRACE("available reactions notify %s count %d", chatId.c_str(), availableReactionsNotify->emojis.size());
      }
      break;

    case FindMessageNotifyType:
      {
        SetFindMessageActive(false);
        std::shared_ptr<FindMessageNotify> findMessageNotify =
          std::static_pointer_cast<FindMessageNotify>(p_ServiceMessage);
        bool success = findMessageNotify->success;
        std::string chatId = findMessageNotify->chatId;
        std::string msgId = findMessageNotify->msgId;
        LOG_TRACE("find message notify %s %s", (success ? "found" : "not found"), msgId.c_str());
        if (!msgId.empty())
        {
          const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
          int& messageOffset = m_MessageOffset[profileId][chatId];
          std::stack<int>& messageOffsetStack = m_MessageOffsetStack[profileId][chatId];

          auto it = std::find(messageVec.begin(), messageVec.end(), msgId);
          if (it != messageVec.end())
          {
            int newMessageOffset = std::distance(messageVec.begin(), it);
            int addOffset = newMessageOffset - messageOffset;
            if (addOffset > 0)
            {
              messageOffsetStack.push(addOffset);
            }

            SetSelectMessageActive(true);
            messageOffset = newMessageOffset;
            m_MessageSelectionOffset[profileId][chatId] = newMessageOffset;
            RequestMessagesCurrentChat();
            UpdateHistory();
          }
          else
          {
            LOG_WARNING("message %s not available in ui", msgId.c_str());
          }
        }
        else
        {
          m_TriggerTerminalBell = true;
        }
      }
      break;

    default:
      LOG_DEBUG("unknown service message %d", p_ServiceMessage->GetMessageType());
      break;
  }
}

void UiModel::Impl::AddProtocol(std::shared_ptr<Protocol> p_Protocol)
{
  const std::string profileId = p_Protocol->GetProfileId();
  m_Protocols[profileId] = p_Protocol;
}

std::unordered_map<std::string, std::shared_ptr<Protocol>> UiModel::Impl::GetProtocols()
{
  return m_Protocols;
}

bool UiModel::Impl::Process()
{
  if (m_TriggerTerminalBell)
  {
    m_TriggerTerminalBell = false;
    m_View->TerminalBell();
  }

  ProcessTimers();

  SetTyping("", "", false);
  m_View->Draw();
  return m_Running;
}

void UiModel::Impl::ProcessTimers()
{
  static int64_t lastTimeMs = TimeUtil::GetCurrentTimeMSec();
  int64_t nowTimeMs = TimeUtil::GetCurrentTimeMSec();
  int64_t elapsedMs = nowTimeMs - lastTimeMs;

  if (elapsedMs > 200)
  {
    lastTimeMs = nowTimeMs;

    static const int autoSelectChatTimeoutSec = UiConfig::GetNum("auto_select_chat_timeout_sec");
    if (!IsCurrentChatSet() && (autoSelectChatTimeoutSec != 0) && (m_LastSyncMessageTime != 0))
    {
      int64_t elapsedSinceLastSyncMessageSec = (nowTimeMs - m_LastSyncMessageTime) / 1000;
      if (elapsedSinceLastSyncMessageSec >= autoSelectChatTimeoutSec)
      {
        if (SetCurrentChatIndexIfNotSet())
        {
          LOG_TRACE("set current chat on old msg sync timeout");
        }
      }
    }
  }
}

void UiModel::Impl::SortChats()
{
  static const bool mutedPositionByTimestamp = UiConfig::GetBool("muted_position_by_timestamp");
  std::sort(m_ChatVec.begin(), m_ChatVec.end(),
            [&](const std::pair<std::string, std::string>& lhs, const std::pair<std::string, std::string>& rhs) -> bool
  {
    const ChatInfo& lhsChatInfo = m_ChatInfos[lhs.first][lhs.second];
    const ChatInfo& rhsChatInfo = m_ChatInfos[rhs.first][rhs.second];

    // pinned are listed first
    if (lhsChatInfo.isPinned > rhsChatInfo.isPinned) return true;
    if (lhsChatInfo.isPinned < rhsChatInfo.isPinned) return false;

    if (!mutedPositionByTimestamp)
    {
      // non-muted are listed first
      if (lhsChatInfo.isMuted < rhsChatInfo.isMuted) return true;
      if (lhsChatInfo.isMuted > rhsChatInfo.isMuted) return false;
    }

    // greater (=newer) message time are listed first
    if (lhsChatInfo.lastMessageTime > rhsChatInfo.lastMessageTime) return true;
    if (lhsChatInfo.lastMessageTime < rhsChatInfo.lastMessageTime) return false;

    // lower chat ids are listed first
    if (lhsChatInfo.id < rhsChatInfo.id) return true;
    if (lhsChatInfo.id > rhsChatInfo.id) return false;

    return false;
  });

  if (!m_ChatVec.empty())
  {
    if (m_CurrentChatIndex == -1)
    {
      m_CurrentChat = m_ChatVec.at(0);
      OnCurrentChatChanged();
    }
    else
    {
      for (size_t i = 0; i < m_ChatVec.size(); ++i)
      {
        if (m_ChatVec.at(i) == m_CurrentChat)
        {
          m_CurrentChatIndex = i;
        }
      }
    }
  }
}

std::string UiModel::Impl::GetLastMessageId(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[p_ProfileId][p_ChatId];
  const std::vector<std::string>& messageVec = m_MessageVec[p_ProfileId][p_ChatId];
  if (messageVec.empty()) return std::string();

  std::string lastMessageId;
  for (const auto& messageId : messageVec)
  {
    auto messageIt = messages.find(messageId);
    if (messageIt == messages.end()) continue;

    lastMessageId = messageId;
    break;
  }

  return lastMessageId;
}

void UiModel::Impl::UpdateChatInfoLastMessageTime(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[p_ProfileId][p_ChatId];
  const std::string lastMessageId = GetLastMessageId(p_ProfileId, p_ChatId);
  if (lastMessageId.empty()) return;

  const int64_t lastMessageTimeSent = messages.at(lastMessageId).timeSent;
  std::unordered_map<std::string, ChatInfo>& profileChatInfos = m_ChatInfos[p_ProfileId];
  if (profileChatInfos.count(p_ChatId))
  {
    if (!profileChatInfos[p_ChatId].isPinned)
    {
      profileChatInfos[p_ChatId].lastMessageTime = lastMessageTimeSent;
    }
  }

  // If message is received after connection time, ensure current chat is set
  if ((m_ConnectTime.count(p_ProfileId) > 0) && (lastMessageTimeSent > m_ConnectTime[p_ProfileId]))
  {
    if (SetCurrentChatIndexIfNotSet())
    {
      LOG_TRACE("set current chat on new msg %lld", lastMessageTimeSent);
    }
  }
  else
  {
    if (!IsCurrentChatSet() && (m_LastSyncMessageTime != 0))
    {
      m_LastSyncMessageTime = TimeUtil::GetCurrentTimeMSec();
    }

    if (m_CurrentChatIndex < 0)
    {
      LOG_TRACE("dont set current chat on old msg %lld", lastMessageTimeSent);
    }
  }
}

bool UiModel::Impl::ShouldDesktopNotify(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  if (!m_TerminalActive) return UiConfig::GetBool("desktop_notify_inactive");
  return UiConfig::GetBool(IsCurrentChat(p_ProfileId, p_ChatId) ?
                           "desktop_notify_active_current" : "desktop_notify_active_noncurrent");
}

void UiModel::Impl::NotifyFromSender(const std::string& p_ProfileId, const std::string& p_ChatId,
                                    const std::string& p_SenderId, const std::string& p_Body)
{
  std::string name = GetContactName(p_ProfileId, p_SenderId);
  if (p_SenderId != p_ChatId) name = GetContactName(p_ProfileId, p_ChatId) + " - " + name;
  DesktopNotify(name + GetProfileSuffix(p_ProfileId), p_Body);
}

void UiModel::Impl::NotifyReaction(const NewMessageReactionsNotify& p_Reaction)
{
  const auto& profileId = p_Reaction.profileId;
  const auto& chatId = p_Reaction.chatId;
  const auto connected = m_ConnectTime.find(profileId);
  if ((connected == m_ConnectTime.end()) || (p_Reaction.liveReactionTime <= connected->second)) return;
  if (!ShouldDesktopNotify(profileId, chatId)) return;
  const auto& chats = m_ChatInfos[profileId];
  const auto chat = chats.find(chatId);
  if ((chat == chats.end()) || chat->second.isArchived ||
      (chat->second.isMuted && !UiConfig::GetBool("muted_notify_unread"))) return;

  const auto& senders = p_Reaction.reactions.senderEmojis;
  if (senders.size() != 1) return;
  const auto& reaction = *senders.begin();
  if (reaction.first == s_ReactionsSelfId) return;

  const auto& messages = m_Messages[profileId][chatId];
  const auto it = messages.find(p_Reaction.msgId);
  if ((it == messages.end()) && p_Reaction.cachedTarget.empty()) return;
  const auto& target = (it != messages.end()) ? it->second : p_Reaction.cachedTarget.front();
  const auto body = UiReactionPreview(target, reaction.second);
  if (!body.empty()) NotifyFromSender(profileId, chatId, reaction.first, body);
}

void UiModel::Impl::UpdateChatInfoIsUnread(const std::string& p_ProfileId, const std::string& p_ChatId,
                                        const ChatMessage* p_NotifyMessage)
{
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[p_ProfileId][p_ChatId];
  const std::string lastMessageId = GetLastMessageId(p_ProfileId, p_ChatId);
  if (lastMessageId.empty()) return;

  const ChatMessage& lastMessage = messages.at(lastMessageId);
  const bool isUnread = !lastMessage.isOutgoing && !lastMessage.isRead;
  std::unordered_map<std::string, ChatInfo>& profileChatInfos = m_ChatInfos[p_ProfileId];
  if (profileChatInfos.count(p_ChatId))
  {
    if (profileChatInfos[p_ChatId].isArchived)
    {
      profileChatInfos[p_ChatId].isUnread = isUnread;
      return;
    }

    static const bool mutedNotifyUnread = UiConfig::GetBool("muted_notify_unread");
    if (mutedNotifyUnread || !profileChatInfos[p_ChatId].isMuted)
    {
      static const bool notifyEveryUnread = UiConfig::GetBool("notify_every_unread");
      if (p_NotifyMessage && (!profileChatInfos[p_ChatId].isUnread || notifyEveryUnread))
      {
        // Notify the fresh incoming message, not the timestamp-sorted latest message.
        const ChatMessage& chatMessage = *p_NotifyMessage;
        const bool receivedAfterConnect = (m_ConnectTime.count(p_ProfileId) > 0) &&
          (chatMessage.timeSent > m_ConnectTime[p_ProfileId]);
        if (receivedAfterConnect)
        {
          static const bool terminalBellActive = UiConfig::GetBool("terminal_bell_active");
          static const bool terminalBellInactive = UiConfig::GetBool("terminal_bell_inactive");
          bool terminalBell = m_TerminalActive ? terminalBellActive : terminalBellInactive;
          if (terminalBell)
          {
            m_TriggerTerminalBell = true;
          }

          if (ShouldDesktopNotify(p_ProfileId, p_ChatId))
          {
            const auto& body = chatMessage.notificationBody.empty() ? chatMessage.text : chatMessage.notificationBody;
            NotifyFromSender(p_ProfileId, p_ChatId, chatMessage.senderId, body);
          }
        }
      }
    }

    profileChatInfos[p_ChatId].isUnread = isUnread;
  }
}

std::string UiModel::Impl::GetContactName(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  const ContactInfo& contactInfo = m_ContactInfos[p_ProfileId][p_ChatId];
  const std::string& chatName = contactInfo.name;
  if (contactInfo.isSelf)
  {
    return "You";
  }
  else if (chatName.empty())
  {
    return p_ChatId;
  }

  return chatName;
}

std::string UiModel::Impl::GetContactNameIncludingSelf(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  const ContactInfo& contactInfo = m_ContactInfos[p_ProfileId][p_ChatId];
  const std::string& chatName = contactInfo.name;
  if (chatName.empty())
  {
    if (contactInfo.isSelf)
    {
      return "You";
    }
    else
    {
      return p_ChatId;
    }
  }

  return chatName;
}

std::string UiModel::Impl::GetContactListName(const std::string& p_ProfileId, const std::string& p_ChatId,
                                              bool p_AllowId, bool p_AllowAlias)
{
  const ContactInfo& contactInfo = m_ContactInfos[p_ProfileId][p_ChatId];
  const std::string& chatName = contactInfo.name;
  if (!p_AllowAlias && contactInfo.isAlias)
  {
    return "";
  }
  else if (contactInfo.isSelf)
  {
    return "You";
  }
  else if (p_AllowId && chatName.empty())
  {
    return p_ChatId;
  }

  return chatName;
}

std::string UiModel::Impl::GetContactPhone(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  const ContactInfo& contactInfo = m_ContactInfos[p_ProfileId][p_ChatId];
  return contactInfo.phone.empty() ? "" : "+" + contactInfo.phone;
}

bool UiModel::Impl::IsContactSelf(const std::string& p_ProfileId, const std::string& p_ContactId)
{
  return m_ContactInfos[p_ProfileId][p_ContactId].isSelf;
}

int64_t UiModel::Impl::GetLastMessageTime(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  const ChatInfo& chatInfo = m_ChatInfos[p_ProfileId][p_ChatId];
  return chatInfo.lastMessageTime;
}

bool UiModel::Impl::GetChatIsUnread(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  const ChatInfo& chatInfo = m_ChatInfos[p_ProfileId][p_ChatId];
  static const bool mutedIndicateUnread = UiConfig::GetBool("muted_indicate_unread");
  const bool indicateUnread = chatInfo.isUnread && (mutedIndicateUnread || !chatInfo.isMuted);
  return indicateUnread;
}

bool UiModel::Impl::GetChatIsPinned(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  const ChatInfo& chatInfo = m_ChatInfos[p_ProfileId][p_ChatId];
  return chatInfo.isPinned;
}

std::string UiModel::Impl::GetChatStatus(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  std::string chatStatus;
  const std::set<std::string>& usersTyping = m_UsersTyping[p_ProfileId][p_ChatId];
  const ContactInfo& contactInfo = m_ContactInfos[p_ProfileId][p_ChatId];
  const ChatInfo& chatInfo = m_ChatInfos[p_ProfileId][p_ChatId];

  if (!usersTyping.empty())
  {
    if (usersTyping.size() > 1)
    {
      std::vector<std::string> userIds = ToVector(usersTyping);
      std::vector<std::string> userNames;
      for (auto& userId : userIds)
      {
        userNames.push_back(GetContactName(p_ProfileId, userId));
      }

      std::string userNamesJoined = StrUtil::Join(userNames, ", ");
      chatStatus = userNamesJoined + " are typing";
    }
    else
    {
      std::string userId = *usersTyping.begin();
      if (userId == p_ChatId)
      {
        chatStatus = "typing";
      }
      else
      {
        std::string userName = GetContactName(p_ProfileId, userId);
        chatStatus = userName + " is typing";
      }
    }
  }
  else if (m_UserOnline[p_ProfileId].count(p_ChatId) && !contactInfo.isSelf)
  {
    if (m_UserOnline[p_ProfileId][p_ChatId])
    {
      chatStatus = "online";
    }
    else
    {
      int64_t timeSeen = m_UserTimeSeen[p_ProfileId].count(p_ChatId) ? m_UserTimeSeen[p_ProfileId][p_ChatId] : -1;
      switch (timeSeen)
      {
        case TimeSeenNone:
          chatStatus = "away";
          break;

        case TimeSeenLastMonth:
          chatStatus = "seen last month";
          break;

        case TimeSeenLastWeek:
          chatStatus = "seen last week";
          break;

        default:
          chatStatus = "seen " + TimeUtil::GetTimeString(timeSeen, false /* p_IsExport */);
          break;
      }
    }
  }
  else
  {
    chatStatus = "";
  }

  if (chatInfo.isMuted)
  {
    if (chatStatus.empty())
    {
      chatStatus = "muted";
    }
    else
    {
      chatStatus = chatStatus + ", muted";
    }
  }

  if (chatInfo.isPinned)
  {
    if (chatStatus.empty())
    {
      chatStatus = "pinned";
    }
    else
    {
      chatStatus = chatStatus + ", pinned";
    }
  }

  if (chatStatus.empty())
  {
    return "";
  }
  else
  {
    return " (" + chatStatus + ")";
  }
}

void UiModel::Impl::OnCurrentChatChanged()
{
  UiKeyInput::CancelPastes();
  LOG_TRACE("current chat %s %s", m_CurrentChat.first.c_str(), m_CurrentChat.second.c_str());
  SetHistoryInteraction(false);
  UpdateList();
  UpdateStatus();
  UpdateHistory();
  UpdateHelp();
  UpdateEntry();
  RequestMessagesCurrentChat();
  RequestMessagesNextChat();
  RequestUserStatusCurrentChat();
  RequestUserStatusNextChat();
  ProtocolSetCurrentChat();
}

void UiModel::Impl::RequestMessagesCurrentChat()
{
  if (m_CurrentChat == s_ChatNone) return;

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  RequestMessages(profileId, chatId);
}

void UiModel::Impl::RequestMessagesNextChat()
{
  const std::pair<std::string, std::string>& nextChat = GetNextChat();
  if (nextChat == s_ChatNone) return;

  const std::string& profileId = nextChat.first;
  const std::string& chatId = nextChat.second;
  RequestMessages(profileId, chatId);
}

void UiModel::Impl::RequestMessages(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  std::unordered_set<std::string>& msgFromIdsRequested = m_MsgFromIdsRequested[p_ProfileId][p_ChatId];
  const std::string& oldestMessageId = m_OldestMessageId[p_ProfileId][p_ChatId];
  std::string fromId = (msgFromIdsRequested.empty() || oldestMessageId.empty()) ? "" : oldestMessageId;

  int historySize = 0;
  if (!oldestMessageId.empty())
  {
    const std::vector<std::string>& messageVec = m_MessageVec[p_ProfileId][p_ChatId];
    historySize = messageVec.size();
    for (auto msgIt = messageVec.rbegin(); msgIt != messageVec.rend(); ++msgIt)
    {
      if (*msgIt == oldestMessageId)
      {
        break;
      }

      --historySize;
    }
  }

  int messageOffset = m_MessageOffset[p_ProfileId][p_ChatId];
  if (GetSelectMessageActive() && (p_ProfileId == m_CurrentChat.first) &&
      (p_ChatId == m_CurrentChat.second))
  {
    messageOffset = std::max(messageOffset, m_MessageSelectionOffset[p_ProfileId][p_ChatId]);
  }
  const int maxHistory = m_HomeFetchAll ? 8 : (((GetHistoryLines() * 2) / 3) + 1);
  const int limit = std::max(0, (messageOffset + 1 + maxHistory - historySize));
  if (limit == 0)
  {
    LOG_TRACE("no message to request %d + %d - %d >= %d",
              messageOffset, maxHistory, historySize, limit);
    return;
  }

  if (msgFromIdsRequested.find(fromId) != msgFromIdsRequested.end())
  {
    LOG_TRACE("get messages from %s already requested", fromId.c_str());
    return;
  }
  else
  {
    msgFromIdsRequested.insert(fromId);
  }

  std::shared_ptr<GetMessagesRequest> getMessagesRequest = std::make_shared<GetMessagesRequest>();
  getMessagesRequest->chatId = p_ChatId;
  getMessagesRequest->fromMsgId = fromId;
  getMessagesRequest->limit = limit;
  LOG_TRACE("request messages in %s from %s limit %d", p_ChatId.c_str(), fromId.c_str(), getMessagesRequest->limit);
  SendProtocolRequest(p_ProfileId, getMessagesRequest);
}

void UiModel::Impl::RequestUserStatusCurrentChat()
{
  if (m_CurrentChat == s_ChatNone) return;

  RequestUserStatus(m_CurrentChat);
}

void UiModel::Impl::RequestUserStatusNextChat()
{
  const std::pair<std::string, std::string>& nextChat = GetNextChat();
  if (nextChat == s_ChatNone) return;

  RequestUserStatus(nextChat);
}

void UiModel::Impl::RequestUserStatus(const std::pair<std::string, std::string>& p_Chat)
{
  static std::set<std::pair<std::string, std::string>> requestedStatuses;
  if (requestedStatuses.count(p_Chat)) return;

  requestedStatuses.insert(p_Chat);

  const std::string& profileId = p_Chat.first;
  const std::string& chatId = p_Chat.second;

  std::shared_ptr<GetStatusRequest> getStatusRequest = std::make_shared<GetStatusRequest>();
  getStatusRequest->userId = chatId;
  LOG_TRACE("get status %s", chatId.c_str());
  SendProtocolRequest(profileId, getStatusRequest);
}

void UiModel::Impl::ProtocolSetCurrentChat()
{
  static std::pair<std::string, std::string> lastCurrentChat;
  if (lastCurrentChat != m_CurrentChat)
  {
    lastCurrentChat = m_CurrentChat;

    const std::string& profileId = m_CurrentChat.first;
    const std::string& chatId = m_CurrentChat.second;
    std::shared_ptr<SetCurrentChatRequest> setCurrentChatRequest = std::make_shared<SetCurrentChatRequest>();
    setCurrentChatRequest->chatId = chatId;
    LOG_TRACE("notify current chat %s", chatId.c_str());
    SendProtocolRequest(profileId, setCurrentChatRequest);
  }
}

void UiModel::Impl::SetStatusOnline(const std::string& p_ProfileId, bool p_IsOnline)
{
  static const bool onlineStatusShare = UiConfig::GetBool("online_status_share");
  if (!onlineStatusShare) return;

  std::shared_ptr<SetStatusRequest> setStatusRequest = std::make_shared<SetStatusRequest>();
  setStatusRequest->isOnline = p_IsOnline;
  LOG_TRACE("set status %s online %d", p_ProfileId.c_str(), (int)p_IsOnline);
  SendProtocolRequest(p_ProfileId, setStatusRequest);

  if (!p_IsOnline && HasProtocolFeature(p_ProfileId, FeaturePresenceRequiresOnline))
  {
    // For protocols that only deliver contact presence while we are marked online,
    // announcing offline (going away) stops further presence updates, so any typing
    // or online indicator we last received would get stuck showing. Reset that stale
    // live activity for this profile. Protocols that keep streaming presence while
    // offline must not advertise this feature or they would show stale data.
    bool statusChanged = false;

    auto typingIt = m_UsersTyping.find(p_ProfileId);
    if ((typingIt != m_UsersTyping.end()) && !typingIt->second.empty())
    {
      typingIt->second.clear();
      statusChanged = true;
    }

    // Clear online flags so the chat status degrades from "online" to "away" / "seen
    // ..." rather than a stale "online" we can no longer confirm.
    auto onlineIt = m_UserOnline.find(p_ProfileId);
    if (onlineIt != m_UserOnline.end())
    {
      auto& profileTimeSeen = m_UserTimeSeen[p_ProfileId];
      for (auto& userOnline : onlineIt->second)
      {
        if (userOnline.second)
        {
          userOnline.second = false;
          statusChanged = true;

          // A peer flagged online was active right up to now, so refresh last-seen -
          // but only if we already hold a real timestamp for them (i.e. they share
          // last-seen). Fabricating one would disclose a last-seen they chose to hide.
          auto timeSeenIt = profileTimeSeen.find(userOnline.first);
          if (timeSeenIt != profileTimeSeen.end())
          {
            timeSeenIt->second = TimeUtil::GetCurrentTimeMSec();
          }
        }
      }
    }

    if (statusChanged)
    {
      UpdateStatus();
    }
  }
}

int UiModel::Impl::GetHistoryLines()
{
  return m_View->GetHistoryLines();
}

void UiModel::Impl::RequestContacts()
{
  for (auto& protocol : m_Protocols)
  {
    LOG_TRACE("get contacts %s", protocol.first.c_str());
    std::shared_ptr<GetContactsRequest> getContactsRequest = std::make_shared<GetContactsRequest>();
    protocol.second->SendRequest(getContactsRequest);
  }
}

int UiModel::Impl::GetScreenWidth()
{
  return m_View->GetScreenWidth();
}

int UiModel::Impl::GetScreenHeight()
{
  return m_View->GetScreenHeight();
}

void UiModel::Impl::SetRunning(bool p_Running)
{
  m_Running = p_Running;
}

void UiModel::Impl::ReinitView()
{
  m_View->Init();
}

void UiModel::Impl::UpdateList(bool p_ReconcileChatNavigation)
{
  if (p_ReconcileChatNavigation && m_ChatNavigation.IsFocused())
  {
    m_ChatNavigation.Reconcile(GetChatListItems(), m_CurrentChat.first, m_CurrentChat.second);
  }
  m_View->SetListDirty(true);
  m_View->SetEntryDirty(true);
}

void UiModel::Impl::UpdateStatus()
{
  m_View->SetStatusDirty(true);
  m_View->SetEntryDirty(true);
}

void UiModel::Impl::UpdateHistory()
{
  m_View->SetHistoryDirty(true);
  m_View->SetEntryDirty(true);
}

void UiModel::Impl::UpdateHelp()
{
  m_View->SetHelpDirty(true);
  m_View->SetEntryDirty(true);
}

void UiModel::Impl::UpdateEntry()
{
  m_View->SetEntryDirty(true);
}

std::wstring& UiModel::Impl::GetEntryStr()
{
  return m_EntryStr[m_CurrentChat.first][m_CurrentChat.second];
}

int& UiModel::Impl::GetEntryPos()
{
  return m_EntryPos[m_CurrentChat.first][m_CurrentChat.second];
}

std::vector<std::pair<std::string, std::string>>& UiModel::Impl::GetChatVec()
{
  return m_ChatVec;
}

std::vector<std::pair<std::string, std::string>>& UiModel::Impl::GetChatVecLock()
{
  return GetChatVec();
}

std::unordered_map<std::string, std::unordered_map<std::string, ContactInfo>> UiModel::Impl::GetContactInfos()
{
  return m_ContactInfos;
}

int64_t UiModel::Impl::GetContactInfosUpdateTime()
{
  return m_ContactInfosUpdateTime;
}

int64_t UiModel::Impl::GetGroupMembersUpdateTime()
{
  return m_GroupMembersUpdateTime;
}

std::pair<std::string, std::string>& UiModel::Impl::GetCurrentChat()
{
  return m_CurrentChat;
}

bool UiModel::Impl::IsCurrentChat(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  return ((p_ProfileId == m_CurrentChat.first) && (p_ChatId == m_CurrentChat.second));
}

int& UiModel::Impl::GetCurrentChatIndex()
{
  return m_CurrentChatIndex;
}

std::unordered_map<std::string, ChatMessage>& UiModel::Impl::GetMessages(const std::string& p_ProfileId,
                                                                         const std::string& p_ChatId)
{
  return m_Messages[p_ProfileId][p_ChatId];
}

std::vector<std::string>& UiModel::Impl::GetMessageVec(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  return m_MessageVec[p_ProfileId][p_ChatId];
}

int& UiModel::Impl::GetMessageOffset(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  return m_MessageOffset[p_ProfileId][p_ChatId];
}

int& UiModel::Impl::GetMessageSelectionOffset(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  return m_MessageSelectionOffset[p_ProfileId][p_ChatId];
}

bool UiModel::Impl::GetSelectMessageActive()
{
  return m_SelectMessageActive;
}

void UiModel::Impl::SetSelectMessageActive(bool p_SelectMessageActive)
{
  if (p_SelectMessageActive && !m_SelectMessageActive)
  {
    m_MessageSelectionOffset[m_CurrentChat.first][m_CurrentChat.second] =
      m_MessageOffset[m_CurrentChat.first][m_CurrentChat.second];
  }
  m_SelectMessageActive = p_SelectMessageActive;
  SetHelpOffset(0);
  UpdateHelp();
}

bool UiModel::Impl::GetListDialogActive()
{
  return m_ListDialogActive;
}

void UiModel::Impl::SetListDialogActive(bool p_ListDialogActive)
{
  m_ListDialogActive = p_ListDialogActive;
  SetHelpOffset(0);
  UpdateHelp();
  UpdateHistory();
}

bool UiModel::Impl::GetFileListDialogActive()
{
  return m_FileListDialogActive;
}

void UiModel::Impl::SetFileListDialogActive(bool p_FileListDialogActive)
{
  m_FileListDialogActive = p_FileListDialogActive;
  SetHelpOffset(0);
  UpdateHelp();
  UpdateHistory();
}

bool UiModel::Impl::GetMessageDialogActive()
{
  return m_MessageDialogActive;
}

void UiModel::Impl::SetMessageDialogActive(bool p_MessageDialogActive)
{
  m_MessageDialogActive = p_MessageDialogActive;
  SetHelpOffset(0);
  UpdateHelp();
  UpdateHistory();
}

bool UiModel::Impl::GetEditMessageActive()
{
  return m_EditMessageActive;
}

void UiModel::Impl::SetEditMessageActive(bool p_EditMessageActive)
{
  if (m_EditMessageActive != p_EditMessageActive) UiKeyInput::CancelPastes();
  m_EditMessageActive = p_EditMessageActive;
  if (!m_EditMessageActive)
  {
    m_EditMessageId.clear();
  }

  SetHelpOffset(0);
  UpdateHelp();
}

bool UiModel::Impl::GetFindMessageActive()
{
  return m_FindMessageActive;
}

void UiModel::Impl::SetFindMessageActive(bool p_FindMessageActive)
{
  m_FindMessageActive = p_FindMessageActive;
}

void UiModel::Impl::SetHelpOffset(int p_HelpOffset)
{
  m_HelpOffset = p_HelpOffset;
  UpdateHelp();
}

int UiModel::Impl::GetHelpOffset()
{
  return m_HelpOffset;
}

bool UiModel::Impl::GetEmojiEnabled()
{
  return m_View->GetEmojiEnabled();
}

bool UiModel::Impl::GetEmojiEnabledLock()
{
  return GetEmojiEnabled();
}

bool UiModel::Impl::IsCurrentChatSet()
{
  return (m_CurrentChatIndex >= 0);
}

bool UiModel::Impl::SetCurrentChatIndexIfNotSet()
{
  if ((m_CurrentChatIndex >= 0) || (m_ChatVec.empty())) return false;

  UiKeyInput::CancelPastes();
  m_CurrentChatIndex = 0;
  m_CurrentChat = m_ChatVec.at(m_CurrentChatIndex);

  UpdateHistory();
  return true;
}

void UiModel::Impl::SetTerminalActive(bool p_TerminalActive)
{
  if (p_TerminalActive != m_TerminalActive)
  {
    m_TerminalActive = p_TerminalActive;
    LOG_TRACE("set terminal active %d", m_TerminalActive);

    static const bool onlineStatusDynamic = UiConfig::GetBool("online_status_dynamic");
    if (onlineStatusDynamic)
    {
      for (auto& protocol : m_Protocols)
      {
        const std::string& profileId = protocol.first;
        SetStatusOnline(profileId, m_TerminalActive);
      }
    }

    if (m_TerminalActive)
    {
      UpdateHistory(); // refresh history as we may need to mark messages as read
    }
  }
}

void UiModel::Impl::DesktopNotify(const std::string& p_Name, const std::string& p_Text)
{
  static const bool desktopNotifyEnabled = UiConfig::GetBool("desktop_notify_enabled");
  if (!desktopNotifyEnabled) return;

  static const std::string cmdTemplate = UiConfig::GetStr("desktop_notify_command");
  if (cmdTemplate.empty())
  {
    if (!DesktopNotify::Send(p_Name, p_Text))
    {
      LOG_WARNING("desktop notification failed");
    }
    return;
  }

  // clean up sender name and text
  std::string name = p_Name;
  std::string text = p_Text;
  name.erase(remove_if(name.begin(), name.end(),
                       [](char c) { return ((c == '\'') || (c == '%') || (c == '"')); }),
             name.end());
  text.erase(remove_if(text.begin(), text.end(),
                       [](char c) { return ((c == '\'') || (c == '%') || (c == '"')); }),
             text.end());

  // insert sender name and text into command
  std::string cmd = cmdTemplate;
  StrUtil::ReplaceString(cmd, "%1", name);
  StrUtil::ReplaceString(cmd, "%2", text);

  // run command
  RunCommand(cmd);
}

void UiModel::Impl::SetHistoryInteraction(bool p_HistoryInteraction)
{
  static const bool markReadOnView = UiConfig::GetBool("mark_read_on_view");
  if (!markReadOnView && !m_HistoryInteraction && p_HistoryInteraction)
  {
    UpdateHistory();
  }

  m_HistoryInteraction = p_HistoryInteraction;
}

bool UiModel::Impl::IsAttachmentDownloaded(const FileInfo& p_FileInfo)
{
  if (p_FileInfo.fileStatus == FileStatusNone)
  {
    LOG_WARNING("message attachment has invalid status");
    return false;
  }
  else if (p_FileInfo.fileStatus == FileStatusDownloading)
  {
    LOG_DEBUG("message attachment is downloading");
    return false;
  }
  else if (p_FileInfo.fileStatus == FileStatusDownloadFailed)
  {
    LOG_WARNING("message attachment download failed");
    return false;
  }
  else if (p_FileInfo.fileStatus == FileStatusNotDownloaded)
  {
    LOG_DEBUG("message attachment is not downloaded");
    return false;
  }
  else if (p_FileInfo.fileStatus == FileStatusDownloaded)
  {
    std::string filePath = p_FileInfo.filePath;
    if (filePath.empty())
    {
      LOG_WARNING("message attachment %s empty path", filePath.c_str());
      return false;
    }
    else if (filePath.at(0) != '/')
    {
      LOG_WARNING("message attachment %s is not an absolute path", filePath.c_str());
      return false;
    }
    else if (!FileUtil::Exists(filePath))
    {
      LOG_WARNING("message attachment %s does not exist", filePath.c_str());
      return false;
    }
    else
    {
      LOG_DEBUG("message attachment %s exists", filePath.c_str());
      return true;
    }
  }

  LOG_WARNING("message attachment unexpected state");
  return false;
}

bool UiModel::Impl::IsAttachmentDownloadable(const FileInfo& p_FileInfo, bool p_AllowRetryFailed)
{
  const bool hasFileId = !p_FileInfo.fileId.empty();

  if (p_FileInfo.fileStatus == FileStatusNone)
  {
    LOG_WARNING("message attachment has invalid status");
    return false;
  }
  else if (p_FileInfo.fileStatus == FileStatusDownloading)
  {
    LOG_DEBUG("message attachment is already downloading");
    return false;
  }
  else if (p_FileInfo.fileStatus == FileStatusDownloadFailed)
  {
    // a failed download (ex: expired media url, transient network error) may be retried as long
    // as the download info is still available. only allow retry for user-initiated downloads, to
    // avoid a permanently-failing attachment being retried repeatedly by automatic prefetch.
    const bool canRetry = p_AllowRetryFailed && hasFileId;
    LOG_WARNING("message attachment download failed, retry %d", canRetry);
    return canRetry;
  }
  else if (p_FileInfo.fileStatus == FileStatusNotDownloaded)
  {
    LOG_DEBUG("message attachment is not downloaded %d", hasFileId);
    return hasFileId;
  }
  else if (p_FileInfo.fileStatus == FileStatusDownloaded)
  {
    std::string filePath = p_FileInfo.filePath;
    if (filePath.empty())
    {
      LOG_WARNING("message attachment %s empty path %d", filePath.c_str(), hasFileId);
      return hasFileId;
    }
    else if (filePath.at(0) != '/')
    {
      LOG_WARNING("message attachment %s is not an absolute path %d", filePath.c_str(), hasFileId);
      return hasFileId;
    }
    else if (!FileUtil::Exists(filePath))
    {
      LOG_WARNING("message attachment %s does not exist %d", filePath.c_str(), hasFileId);
      return hasFileId;
    }
    else
    {
      LOG_WARNING("message attachment %s exists", filePath.c_str());
      return false;
    }
  }

  LOG_WARNING("message attachment unexpected state");
  return false;
}

void UiModel::Impl::SanitizeEntryStr(std::string& p_Str)
{
  static const int tabSize = UiConfig::GetNum("tab_size");
  StrUtil::ReplaceString(p_Str, "\t", std::string(tabSize, ' '));
}

std::string UiModel::Impl::GetSelectedMessageText()
{
  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];

  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return "";
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end())
  {
    LOG_WARNING("error finding message id");
    return "";
  }

  std::string msgId = *it;
  auto mit = messages.find(msgId);
  if (mit == messages.end())
  {
    LOG_WARNING("error finding message");
    return "";
  }

  return mit->second.text;
}

void UiModel::Impl::Cut()
{
  AnyUserKeyInput();

  {
    std::string profileId = m_CurrentChat.first;
    std::string chatId = m_CurrentChat.second;
    int& entryPos = m_EntryPos[profileId][chatId];
    std::wstring& entryStr = m_EntryStr[profileId][chatId];

    std::string text = StrUtil::ToString(entryStr);
    Clipboard::SetText(text);

    if (m_VimMode) BeginVimEdit();
    entryStr.clear();
    entryPos = 0;

    if (m_VimMode && !m_VimInsertMode) CommitVimEdit();
    SetTyping(profileId, chatId, true);
    UpdateEntry();
  }
}

void UiModel::Impl::Copy()
{
  AnyUserKeyInput();

  if (GetSelectMessageActive())
  {
    std::string text = UiModel::Impl::GetSelectedMessageText();
    Clipboard::SetText(text);
  }
  else
  {
    std::string profileId = m_CurrentChat.first;
    std::string chatId = m_CurrentChat.second;
    std::wstring& entryStr = m_EntryStr[profileId][chatId];

    std::string text = StrUtil::ToString(entryStr);
    Clipboard::SetText(text);
  }
}

void UiModel::Impl::Paste()
{
  PasteText(Clipboard::GetText());
}

void UiModel::Impl::PasteText(const std::string& p_Text)
{
  AnyUserKeyInput();

  if (m_ChatNavigation.IsFocused())
  {
    if (m_ChatNavigation.IsFiltering())
    {
      const auto items = GetChatListItems();
      std::wstring text;
      for (wchar_t ch : StrUtil::ToWString(p_Text))
      {
        if (StrUtil::IsValidTextKey(ch)) text += ch;
      }
      m_ChatNavigation.AppendFilter(items, m_CurrentChat.first, m_CurrentChat.second, text);
      UpdateList(false);
      UpdateHelp();
      UpdateEntry();
    }
    return;
  }

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  int& entryPos = m_EntryPos[profileId][chatId];
  std::wstring& entryStr = m_EntryStr[profileId][chatId];

  std::string text = p_Text;
  text = StrUtil::Textize(text);
  if (m_View->GetEmojiEnabled())
  {
    text = StrUtil::Emojize(text, true /*p_Pad*/);
  }

  SanitizeEntryStr(text);
  std::wstring wtext = StrUtil::ToWString(text);
  if (m_VimMode) BeginVimEdit();
  entryStr.insert(entryPos, wtext);
  entryPos += wtext.size();

  if (m_VimMode && !m_VimInsertMode) CommitVimEdit();
  SetTyping(profileId, chatId, true);
  UpdateEntry();
}

void UiModel::Impl::Clear()
{
  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  int& entryPos = m_EntryPos[profileId][chatId];
  std::wstring& entryStr = m_EntryStr[profileId][chatId];

  ResetVimEdit();
  entryStr.clear();
  auto failedDraft = m_FailedDraftsDuringEdit.find(m_CurrentChat);
  if (failedDraft != m_FailedDraftsDuringEdit.end())
  {
    entryStr.swap(failedDraft->second);
    m_FailedDraftsDuringEdit.erase(failedDraft);
  }
  entryPos = (int)entryStr.size();

  UpdateEntry();
}

bool UiModel::Impl::PreEditMsg(std::string& p_ProfileId, std::string& p_ChatId, std::string& p_MsgId,
                               std::string& p_MsgDialogText)
{
  p_ProfileId = m_CurrentChat.first;
  if (!HasProtocolFeature(p_ProfileId, FeatureEditMessagesWithinTwoDays) &&
      !HasProtocolFeature(p_ProfileId, FeatureEditMessagesWithinFifteenMins))
  {
    p_MsgDialogText = "Protocol does not support editing.";
    return false;
  }

  p_ChatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[p_ProfileId][p_ChatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[p_ProfileId][p_ChatId];
  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return false;
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end())
  {
    LOG_WARNING("error finding message id");
    return false;
  }

  p_MsgId = *it;
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[p_ProfileId][p_ChatId];
  const ChatMessage& chatMessage = messages.at(p_MsgId);
  if (!chatMessage.isOutgoing)
  {
    p_MsgDialogText = "Received messages cannot be edited.";
    return false;
  }

  const time_t timeNow = time(NULL);
  const time_t timeSent = (time_t)(chatMessage.timeSent / 1000);
  const time_t messageAgeSec = timeNow - timeSent;
  static const time_t twoDaysSec = 48 * 3600;
  static const time_t fifteenMinsSec = 15 * 60;

  if (HasProtocolFeature(p_ProfileId, FeatureEditMessagesWithinTwoDays) &&
      (messageAgeSec >= twoDaysSec))
  {
    p_MsgDialogText = "Messages older than 48 hours cannot be edited.";
    return false;
  }
  else if (HasProtocolFeature(p_ProfileId, FeatureEditMessagesWithinFifteenMins) &&
           (messageAgeSec >= fifteenMinsSec))
  {
    p_MsgDialogText = "Messages older than 15 minutes cannot be edited.";
    return false;
  }

  return true;
}

void UiModel::Impl::StartEditMsg(const std::string& p_ProfileId, const std::string& p_ChatId,
                                  const std::string& p_MsgId)
{
  AnyUserKeyInput();

  m_EditMessageId = p_MsgId;
  SetEditMessageActive(true);

  std::string text = GetSelectedMessageText();
  text = StrUtil::Textize(text);
  if (m_View->GetEmojiEnabled())
  {
    text = StrUtil::Emojize(text, true /*p_Pad*/);
  }

  int& entryPos = m_EntryPos[p_ProfileId][p_ChatId];
  std::wstring& entryStr = m_EntryStr[p_ProfileId][p_ChatId];

  m_VimEditHistory.Reset(p_ProfileId, p_ChatId);
  std::wstring wtext = StrUtil::ToWString(text);
  entryStr = wtext;
  entryPos = wtext.size();

  UpdateEntry();
}

void UiModel::Impl::SaveEditMessage()
{
  if (!GetEditMessageActive()) return;

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  std::wstring& entryStr = m_EntryStr[profileId][chatId];
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
  const auto original = messages.find(m_EditMessageId);
  if (original == messages.end()) return; // history may be reloading
  const ChatMessage& chatMessage = original->second;

  if (entryStr.empty()) return;

  std::shared_ptr<EditMessageRequest> editMessageRequest =
    std::make_shared<EditMessageRequest>();
  editMessageRequest->chatId = chatId;
  editMessageRequest->msgId = m_EditMessageId;

  // copy original message (time sent, quote id, etc)
  editMessageRequest->chatMessage = chatMessage;

  // quote text and sender are not cached for all protocols, fill them from the quoted message if loaded
  if (!chatMessage.quotedId.empty() && chatMessage.quotedSender.empty())
  {
    auto quotedMessage = messages.find(chatMessage.quotedId);
    if (quotedMessage != messages.end())
    {
      editMessageRequest->chatMessage.quotedText = quotedMessage->second.text;
      editMessageRequest->chatMessage.quotedSender = quotedMessage->second.senderId;
    }
  }

  // update text content
  editMessageRequest->chatMessage.text = EntryStrToSendStr(entryStr);
  editMessageRequest->chatMessage.mentions = ParseMentions(profileId, chatId,
                                                           editMessageRequest->chatMessage.text);
  SendProtocolRequest(profileId, editMessageRequest);

  SetEditMessageActive(false);

  Clear();
}

void UiModel::Impl::OnKeyCancel()
{
  AnyUserKeyInput();
  if (GetEditMessageActive())
  {
    SetEditMessageActive(false);
  }

  Clear();
}

std::string UiModel::Impl::GetSendBlockedReason()
{
  if (!IsCurrentChatSet()) return "";

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  if (m_EntryStr[profileId][chatId].empty()) return "";

  if (GetEditMessageActive() && !m_Messages[profileId][chatId].count(m_EditMessageId))
  {
    return "Cannot save edit while the original message is unavailable.";
  }

  // protocols without offline send support fail when offline, block send instead
  if (!Status::IsOnline(profileId) && !HasProtocolFeature(profileId, FeatureOfflineSend))
  {
    return "Cannot send while offline.";
  }

  // one text message in flight per profile, as protocol requests are sequential and later ones fail too
  if (!GetEditMessageActive())
  {
    const std::vector<PendingSend>& pendingSends = m_PendingSends[profileId];
    const bool isSending = std::any_of(pendingSends.begin(), pendingSends.end(),
                                       [&](const PendingSend& p_PendingSend)
    {
      return !p_PendingSend.isCaption;
    });
    if (isSending)
    {
      return "Cannot send while previous message is sending.";
    }
  }

  return "";
}

void UiModel::Impl::AddPendingSend(const std::string& p_ProfileId, const std::string& p_ChatId,
                                   const std::string& p_SendStr, const std::wstring& p_EntryStr, bool p_IsCaption)
{
  if (p_SendStr.empty()) return;

  // keep entry text until send result is known, to restore it if send fails
  m_PendingSends[p_ProfileId].push_back(PendingSend{ p_ChatId, p_SendStr, p_EntryStr, p_IsCaption });
}

void UiModel::Impl::HandleSendResult(const std::string& p_ProfileId,
                                     std::shared_ptr<SendMessageNotify> p_SendMessageNotify)
{
  const std::string& chatId = p_SendMessageNotify->chatId;
  const std::string& sendStr = p_SendMessageNotify->chatMessage.text;
  if (sendStr.empty()) return;

  std::vector<PendingSend>& pendingSends = m_PendingSends[p_ProfileId];
  auto it = std::find_if(pendingSends.begin(), pendingSends.end(), [&](const PendingSend& p_PendingSend)
  {
    return (p_PendingSend.chatId == chatId) && (p_PendingSend.sendStr == sendStr);
  });
  if (it == pendingSends.end()) return; // not from entry, e.g. forwarded message

  const std::wstring failedStr = it->entryStr;
  pendingSends.erase(it);
  if (p_SendMessageNotify->success) return;

  std::wstring& entryStr = m_EntryStr[p_ProfileId][chatId];
  int& entryPos = m_EntryPos[p_ProfileId][chatId];
  const bool isEditing = GetEditMessageActive() && (m_CurrentChat == std::make_pair(p_ProfileId, chatId));
  if (isEditing)
  {
    // Preserve the active edit; Clear restores the failed draft on save or cancel.
    LOG_WARNING("send failed, keeping draft until edit ends");
    std::wstring& draft = m_FailedDraftsDuringEdit[m_CurrentChat];
    if (!draft.empty()) draft += L"\n";
    draft += failedStr;
  }
  else if (entryStr.empty())
  {
    LOG_WARNING("send failed, text restored to entry");
    m_VimEditHistory.Reset(p_ProfileId, chatId);
    entryStr = failedStr;
    entryPos = (int)entryStr.size();
  }
  else
  {
    LOG_WARNING("send failed, text restored to start of entry");
    m_VimEditHistory.Reset(p_ProfileId, chatId);
    entryStr = failedStr + L"\n" + entryStr;
    entryPos += (int)failedStr.size() + 1;
  }

  UpdateEntry();

  const std::string chatName = GetContactName(p_ProfileId, chatId) + GetProfileSuffix(p_ProfileId);
  if (std::find(m_SendFailedChatNames.begin(), m_SendFailedChatNames.end(), chatName) ==
      m_SendFailedChatNames.end())
  {
    m_SendFailedChatNames.push_back(chatName);
  }
}

std::string UiModel::Impl::TakeSendFailedText()
{
  if (m_SendFailedChatNames.empty()) return "";

  std::string chatNames;
  for (const auto& chatName : m_SendFailedChatNames)
  {
    chatNames += (chatNames.empty() ? "" : ", ") + chatName;
  }

  m_SendFailedChatNames.clear();
  return "Message to " + chatNames + " failed to send. Draft text has been kept.";
}

std::string UiModel::Impl::EntryStrToSendStr(const std::wstring& p_EntryStr)
{
  std::wstring wstr = p_EntryStr;
  wstr.erase(std::remove(wstr.begin(), wstr.end(), EMOJI_PAD), wstr.end());

  std::string str;
  if (m_View->GetEmojiEnabled())
  {
    str = StrUtil::ToString(wstr);
  }
  else
  {
    str = StrUtil::Emojize(StrUtil::ToString(wstr));
  }

  return str;
}

void UiModel::Impl::OnKeySpell()
{
  AnyUserKeyInput();

  static const std::string cmd = [this]()
  {
    std::string spellCheckCommand = UiConfig::GetStr("spell_check_command");
    if (spellCheckCommand.empty())
    {
      std::string output;
      if (RunCommand("which aspell ispell | head -1", &output))
      {
        if (!output.empty())
        {
          if (output.find("/aspell") != std::string::npos)
          {
            spellCheckCommand = "aspell -c";
          }
          else if (output.find("/ispell") != std::string::npos)
          {
            spellCheckCommand = "ispell -o -x";
          }
        }
      }

      if (spellCheckCommand.empty())
      {
        LOG_WARNING("command 'aspell' or 'ispell' not found");
      }
    }

    return spellCheckCommand;
  }();

  if (!cmd.empty())
  {
    CallExternalEdit(cmd);
  }
}

void UiModel::Impl::OnKeyExtEdit()
{
  AnyUserKeyInput();
  static const std::string editorCmd = []()
  {
    std::string messageEditCommand = UiConfig::GetStr("message_edit_command");
    if (messageEditCommand.empty())
    {
      messageEditCommand = std::string(getenv("EDITOR") ? getenv("EDITOR") : "nano");
    }

    return messageEditCommand;
  }();

  CallExternalEdit(editorCmd);
}

void UiModel::Impl::CallExternalEdit(const std::string& p_EditorCmd)
{

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  std::wstring& entryStr = m_EntryStr[profileId][chatId];
  int& entryPos = m_EntryPos[profileId][chatId];

  TerminalControlPause();
  std::string tempPath = FileUtil::GetTempDir() + "/compose.md";
  std::string composeStr = StrUtil::ToString(entryStr);
  FileUtil::WriteFile(tempPath, composeStr);
  const std::string cmd = p_EditorCmd + " " + tempPath;
  LOG_DEBUG("launching external editor: %s", cmd.c_str());
  int rv = SysUtil::System(cmd);
  if (rv == 0)
  {
    LOG_DEBUG("external editor exited successfully");
    std::string str = FileUtil::ReadFile(tempPath);

    // trim trailing linebreak
    if (!str.empty() && str.back() == '\n')
    {
      str = str.substr(0, str.length() - 1);
    }

    if (m_VimMode) BeginVimEdit();
    entryStr = StrUtil::ToWString(str);
    entryPos = (int)entryStr.size();
    if (m_VimMode && !m_VimInsertMode) CommitVimEdit();
  }
  else
  {
    LOG_WARNING("external editor exited with %d", rv);
  }

  FileUtil::RmFile(tempPath);
  TerminalControlResume();
  UpdateEntry();
}

const std::pair<std::string, std::string>& UiModel::Impl::GetNextChat()
{
  if (m_ChatVec.empty()) return s_ChatNone;

  const int chatIndex = std::max(m_CurrentChatIndex, 0);
  int nextChatIndex = chatIndex + 1;
  if (nextChatIndex >= (int)m_ChatVec.size())
  {
    nextChatIndex = 0;
  }

  const std::pair<std::string, std::string>& nextChat = m_ChatVec.at(nextChatIndex);
  return nextChat;
}

std::string UiModel::Impl::PreExtCall()
{
  AnyUserKeyInput();
  const std::string phone = GetContactPhone(m_CurrentChat.first, m_CurrentChat.second);
  return phone;
}

void UiModel::Impl::StartExtCall(const std::string& p_Phone)
{
  static const std::string cmdTemplate = []()
  {
    std::string callCommand = UiConfig::GetStr("call_command");
    if (callCommand.empty())
    {
#if defined(__APPLE__)
      callCommand = "open 'tel://%1' &";
#else
      callCommand = "xdg-open >/dev/null 2>&1 'tel://%1' &";
#endif
    }

    return callCommand;
  }();

  std::string cmd = cmdTemplate;
  StrUtil::ReplaceString(cmd, "%1", StrUtil::EscapeSingleQuote(p_Phone));

  RunProgram(cmd);
}

void UiModel::Impl::SendProtocolRequest(const std::string& p_ProfileId, std::shared_ptr<RequestMessage> p_Request)
{
  if (!m_Protocols.count(p_ProfileId))
  {
    LOG_WARNING("no profile \"%s\"", p_ProfileId.c_str());
    return;
  }

  m_Protocols[p_ProfileId]->SendRequest(p_Request);
}

bool UiModel::Impl::HasProtocolFeature(const std::string& p_ProfileId, ProtocolFeature p_ProtocolFeature)
{
  if (!m_Protocols.count(p_ProfileId))
  {
    LOG_WARNING("no profile \"%s\"", p_ProfileId.c_str());
    return false;
  }

  return m_Protocols[p_ProfileId]->HasFeature(p_ProtocolFeature);
}

std::string UiModel::Impl::GetSelfId(const std::string& p_ProfileId)
{
  if (!m_Protocols.count(p_ProfileId))
  {
    LOG_WARNING("no profile \"%s\"", p_ProfileId.c_str());
    return "";
  }

  return m_Protocols[p_ProfileId]->GetSelfId();
}

bool UiModel::Impl::IsMultipleProfiles()
{
  static bool isMultipleProfiles = (m_Protocols.size() > 1);
  return isMultipleProfiles;
}

std::string UiModel::Impl::GetProfileDisplayName(const std::string& p_ProfileId)
{
  static std::map<std::string, std::string> s_DisplayNames = [&]()
  {
    std::map<std::string, int> protocolCount;
    for (const auto& protocol : m_Protocols)
    {
      protocolCount[StrUtil::GetProtocolName(protocol.first)]++;
    }

    std::map<std::string, std::string> displayNames;
    for (const auto& protocol : m_Protocols)
    {
      std::string displayName = protocol.second->GetProfileDisplayName();
      if (displayName.empty())
      {
        std::string protocolName = StrUtil::GetProtocolName(protocol.first);
        if (protocolCount[protocolName] > 1)
        {
          // use full profile name
          displayName = protocol.first;
        }
        else
        {
          // use only protocol name
          displayName = protocolName;
        }
      }

      displayNames[protocol.first] = displayName;
    }

    return displayNames;
  }();

  return s_DisplayNames[p_ProfileId];
}

std::string UiModel::Impl::GetProfileSuffix(const std::string& p_ProfileId)
{
  return IsMultipleProfiles() ? " @ " + GetProfileDisplayName(p_ProfileId) : "";
}

void UiModel::Impl::OnKeyQuit()
{
  AnyUserKeyInput();
  Quit();
}

void UiModel::Impl::Quit()
{
  m_Running = false;
}

void UiModel::Impl::EntryConvertEmojiEnabled()
{
  const bool emojiEnabled = GetEmojiEnabled();
  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;
  int& entryPos = m_EntryPos[profileId][chatId];
  std::wstring& entryStr = m_EntryStr[profileId][chatId];

  if (!entryStr.empty())
  {
    ResetVimEdit();
    if (!emojiEnabled)
    {
      std::wstring wstr = entryStr;
      wstr.erase(std::remove(wstr.begin(), wstr.end(), EMOJI_PAD), wstr.end());
      entryStr = StrUtil::ToWString(StrUtil::Textize(StrUtil::ToString(wstr)));
    }
    else
    {
      entryStr = StrUtil::ToWString(StrUtil::Emojize(StrUtil::ToString(entryStr), true));
    }

    entryPos = entryStr.size();
  }
}

void UiModel::Impl::SetProtocolUiControl(const std::string& p_ProfileId, bool& p_IsTakeControl)
{
  if (p_IsTakeControl)
  {
    if (m_ProtocolUiControl.empty())
    {
      m_ProtocolUiControl = p_ProfileId;
      LOG_TRACE("set protocol ui control ok \"%s\"", m_ProtocolUiControl.c_str());
    }
    else if (m_ProtocolUiControl == p_ProfileId)
    {
      LOG_TRACE("set protocol ui control ok duplicate \"%s\"", m_ProtocolUiControl.c_str());
    }
    else
    {
      p_IsTakeControl = false; // indicate failure to caller, as no point waiting under lock
      LOG_TRACE("set protocol ui control failed, owned by \"%s\"", m_ProtocolUiControl.c_str());
    }
  }
  else
  {
    if (m_ProtocolUiControl == p_ProfileId)
    {
      m_ProtocolUiControl.clear();
      LOG_TRACE("set protocol ui control cleared ok");
    }
    else
    {
      LOG_WARNING("set protocol ui control invalid state \"%s\" != \"%s\"",
                  m_ProtocolUiControl.c_str(), p_ProfileId.c_str());
    }
  }
}

bool UiModel::Impl::IsProtocolUiControlActive()
{
  return !m_ProtocolUiControl.empty();
}

void UiModel::Impl::HandleProtocolUiControlStart()
{
  LOG_TRACE("handle protocol ui control start");
  UiKeyInput::SetPasteEvents(false);
  endwin();
}

void UiModel::Impl::HandleProtocolUiControlEnd()
{
  LOG_TRACE("handle protocol ui control end");
  refresh();

  wint_t key = 0;
  while (UiKeyInput::GetWch(&key) != ERR)
  {
    // Discard any remaining input
    if (UiKeyInput::IsPasteKey(key)) UiKeyInput::TakePaste();
  }
  UiKeyInput::SetPasteEvents(true);
}

bool UiModel::Impl::PreReact(std::string& p_ProfileId, std::string& p_ChatId, std::string& p_SenderId,
                             std::string& p_MsgId, std::string& p_SelfEmoji, bool& p_HasLimitedReactions)
{
  p_ProfileId = m_CurrentChat.first;
  p_ChatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[p_ProfileId][p_ChatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[p_ProfileId][p_ChatId];
  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return false;
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end()) return false;

  p_MsgId = *it;
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[p_ProfileId][p_ChatId];
  auto mit = messages.find(p_MsgId);
  if (mit == messages.end())
  {
    LOG_WARNING("message %s missing", p_MsgId.c_str());
    return false;
  }
  else
  {
    p_SenderId = mit->second.senderId;
    auto sit = mit->second.reactions.senderEmojis.find(s_ReactionsSelfId);
    if (sit != mit->second.reactions.senderEmojis.end())
    {
      p_SelfEmoji = sit->second;
    }
  }

  p_HasLimitedReactions = HasProtocolFeature(p_ProfileId, FeatureLimitedReactions);
  if (p_HasLimitedReactions)
  {
    LOG_TRACE("request available reactions");
    m_AvailableReactionsPending[p_ProfileId][p_ChatId] = true;
    std::shared_ptr<GetAvailableReactionsRequest> getAvailableReactionsRequest =
      std::make_shared<GetAvailableReactionsRequest>();
    getAvailableReactionsRequest->chatId = p_ChatId;
    getAvailableReactionsRequest->msgId = p_MsgId;
    SendProtocolRequest(p_ProfileId, getAvailableReactionsRequest);
  }

  return true;
}

void UiModel::Impl::SetReact(const std::string& p_ProfileId, const std::string& p_ChatId, const std::string& p_SenderId,
                             const std::string& p_MsgId, const std::string& p_SelfEmoji, const std::string& p_Emoji)
{
  if (p_Emoji != p_SelfEmoji)
  {
    std::shared_ptr<SendReactionRequest> sendReactionRequest = std::make_shared<SendReactionRequest>();
    sendReactionRequest->chatId = p_ChatId;
    sendReactionRequest->senderId = p_SenderId;
    sendReactionRequest->msgId = p_MsgId;
    sendReactionRequest->emoji = p_Emoji;
    sendReactionRequest->prevEmoji = p_SelfEmoji;
    SendProtocolRequest(p_ProfileId, sendReactionRequest);

    UpdateHistory();
  }

  ResetMessageOffset();
  SetHistoryInteraction(true);
  SetSelectMessageActive(false);
  ReinitView();
}

void UiModel::Impl::GetAvailableEmojis(std::set<std::string>& p_AvailableEmojis, bool& p_Pending)
{

  std::string profileId = m_CurrentChat.first;
  std::string chatId = m_CurrentChat.second;

  p_AvailableEmojis.clear();
  p_Pending = m_AvailableReactionsPending[profileId][chatId];
  auto it = m_AvailableReactions[profileId].find(chatId);
  if (it != m_AvailableReactions[profileId].end())
  {
    p_AvailableEmojis = it->second;
  }

  LOG_DEBUG("get available reactions %d pending %d", p_AvailableEmojis.size(), p_Pending);
}

void UiModel::Impl::OnKeyJumpQuoted()
{
  AnyUserKeyInput();

  if (!GetSelectMessageActive() || GetEditMessageActive()) return;

  std::string quotedId;
  const std::string profileId = m_CurrentChat.first;
  const std::string chatId = m_CurrentChat.second;
  std::string& oldestMessageId = m_OldestMessageId[profileId][chatId];

  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return;
  auto it = std::next(messageVec.begin(), messageSelectionOffset);
  if (it == messageVec.end()) return;

  std::string msgId = *it;
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];
  auto mit = messages.find(msgId);
  if (mit == messages.end())
  {
    LOG_WARNING("message %s not fetched by ui", msgId.c_str());
    return;
  }
  else
  {
    quotedId = mit->second.quotedId;
  }

  if (quotedId.empty())
  {
    LOG_WARNING("message %s has no quoted message", msgId.c_str());
    return;
  }

  std::shared_ptr<FindMessageRequest> findMessageRequest = std::make_shared<FindMessageRequest>();
  findMessageRequest->chatId = chatId;
  findMessageRequest->lastMsgId = oldestMessageId;
  findMessageRequest->findMsgId = quotedId;
  SendProtocolRequest(profileId, findMessageRequest);
}

void UiModel::Impl::OnKeyJumpPinned()
{
  AnyUserKeyInput();

  const std::string profileId = m_CurrentChat.first;
  const std::string chatId = m_CurrentChat.second;
  std::string& oldestMessageId = m_OldestMessageId[profileId][chatId];

  std::string fromMsgId;
  if (GetSelectMessageActive())
  {
    const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
    const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
    if ((messageSelectionOffset >= 0) && (messageSelectionOffset < (int)messageVec.size()))
    {
      auto it = std::next(messageVec.begin(), messageSelectionOffset);
      fromMsgId = *it;
    }
  }

  std::shared_ptr<FindMessageRequest> findMessageRequest = std::make_shared<FindMessageRequest>();
  findMessageRequest->chatId = chatId;
  findMessageRequest->fromMsgId = fromMsgId;
  findMessageRequest->lastMsgId = oldestMessageId;
  findMessageRequest->findPinned = true;
  SendProtocolRequest(profileId, findMessageRequest);
}

void UiModel::Impl::Find(const std::string& p_FindText)
{
  if (!p_FindText.empty())
  {
    PerformFindNext(p_FindText);
  }

  ReinitView();
}

void UiModel::Impl::PerformFindNext(const std::string& p_FindText)
{
  const std::string profileId = m_CurrentChat.first;
  const std::string chatId = m_CurrentChat.second;
  std::string& oldestMessageId = m_OldestMessageId[profileId][chatId];

  std::string fromMsgId;
  if (GetSelectMessageActive())
  {
    const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
    const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
    if ((messageSelectionOffset >= 0) && (messageSelectionOffset < (int)messageVec.size()))
    {
      auto it = std::next(messageVec.begin(), messageSelectionOffset);
      fromMsgId = *it;
    }
  }

  std::shared_ptr<FindMessageRequest> findMessageRequest = std::make_shared<FindMessageRequest>();
  findMessageRequest->chatId = chatId;
  findMessageRequest->fromMsgId = fromMsgId;
  findMessageRequest->lastMsgId = oldestMessageId;
  findMessageRequest->findText = p_FindText;
  SendProtocolRequest(profileId, findMessageRequest);
}

void UiModel::Impl::ForwardMessage(const std::pair<std::string, std::string>& p_Chat)
{
  PerformForwardMessage(p_Chat);
  ReinitView();
}

void UiModel::Impl::PerformForwardMessage(const std::pair<std::string, std::string>& p_Chat)
{
  ChatMessage message;
  std::string profileId;
  std::string chatId;

  {
    profileId = m_CurrentChat.first;
    chatId = m_CurrentChat.second;
    const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
    const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
    const std::unordered_map<std::string, ChatMessage>& messages =
      m_Messages[profileId][chatId];

    if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size()))
    {
      LOG_WARNING("error finding selected message id");
      return;
    }
    auto it = std::next(messageVec.begin(), messageSelectionOffset);

    auto msg = messages.find(*it);
    if (msg == messages.end())
    {
      LOG_WARNING("error finding selected message content");
      return;
    }

    message = msg->second;
  }

  // switch current chat to recipient
  bool found = false;
  for (size_t i = 0; i < m_ChatVec.size(); ++i)
  {
    if (m_ChatVec.at(i) == p_Chat)
    {
      m_CurrentChatIndex = i;
      m_CurrentChat = m_ChatVec.at(m_CurrentChatIndex);
      found = true;
      break;
    }
  }

  if (found)
  {
    // fetch recipient messages before send, to avoid fetching outgoing message with temporary id
    OnCurrentChatChanged();
  }
  else
  {
    LOG_WARNING("recipient %s %s not found", p_Chat.first.c_str(), p_Chat.second.c_str());
    return;
  }

  std::shared_ptr<SendMessageRequest> sendMessageRequest =
    std::make_shared<SendMessageRequest>();

  // copy file, text and use selected chat
  sendMessageRequest->chatMessage.fileInfo = message.fileInfo;
  sendMessageRequest->chatMessage.text = message.text;
  sendMessageRequest->chatId = p_Chat.second;

  SendProtocolRequest(p_Chat.first, sendMessageRequest);

  // reset message offset and selection mode
  m_MessageOffset[profileId][chatId] = 0;
  SetSelectMessageActive(false);
}

bool UiModel::Impl::IsChatForceHidden(const std::string& p_ChatId)
{
  static const bool statusBroadcastHidden = (UiConfig::GetNum("status_broadcast") == 0);
  static const bool newsletterHidden = (UiConfig::GetNum("newsletter") == 0);
  static const std::string newsletterSuffix = "@newsletter";
  if (statusBroadcastHidden && (p_ChatId == "status@broadcast")) return true;
  if (newsletterHidden && (p_ChatId.size() >= newsletterSuffix.size()) &&
      (p_ChatId.compare(p_ChatId.size() - newsletterSuffix.size(), newsletterSuffix.size(), newsletterSuffix) == 0))
  {
    return true;
  }
  return false;
}

bool UiModel::Impl::IsChatForceMuted(const std::string& p_ChatId)
{
  static const bool statusBroadcastMuted = (UiConfig::GetNum("status_broadcast") == 1);
  return statusBroadcastMuted && (p_ChatId == "status@broadcast");
}

void UiModel::Impl::GotoChat(const std::pair<std::string, std::string>& p_Chat)
{
  // switch current chat
  bool found = false;
  for (size_t i = 0; i < m_ChatVec.size(); ++i)
  {
    if (m_ChatVec.at(i) == p_Chat)
    {
      m_CurrentChatIndex = i;
      m_CurrentChat = m_ChatVec.at(m_CurrentChatIndex);
      found = true;
      break;
    }
  }

  if (found)
  {
    OnCurrentChatChanged();
  }
  else
  {
    LOG_WARNING("chat %s %s not found", p_Chat.first.c_str(), p_Chat.second.c_str());
  }

  ReinitView();
}

void UiModel::Impl::AddQuoteFromSelectedMessage(ChatMessage& p_ChatMessage)
{
  const std::string profileId = m_CurrentChat.first;
  const std::string chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];

  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size()))
  {
    LOG_WARNING("error finding selected message id");
    return;
  }
  auto it = std::next(messageVec.begin(), messageSelectionOffset);

  auto msg = messages.find(*it);
  if (msg == messages.end())
  {
    LOG_WARNING("error finding selected message content");
    return;
  }

  p_ChatMessage.quotedId = msg->second.id;
  p_ChatMessage.quotedText = msg->second.text;
  p_ChatMessage.quotedSender = msg->second.senderId;
}

void UiModel::Impl::Draw()
{
  m_View->Draw();
}

bool UiModel::Impl::AutoCompose()
{
  AnyUserKeyInput();

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const std::unordered_map<std::string, ChatMessage>& messages = m_Messages[profileId][chatId];

  const int messageOffset = GetSelectMessageActive() ? m_MessageSelectionOffset[profileId][chatId] : 0;
  const int editOffset = GetEditMessageActive() ? 1 : 0;
  const int offset = messageOffset + editOffset;

  if ((offset < 0) || (offset >= (int)messageVec.size()))
  {
    LOG_WARNING("end of message history");
    return false;
  }
  auto it = std::next(messageVec.begin(), offset);
  if (it == messageVec.end())
  {
    LOG_WARNING("end of message history");
    return false;
  }

  std::string historyStr;
  static const int autoComposeHistoryCount = UiConfig::GetNum("auto_compose_history_count");
  for (int i = 0; (i < autoComposeHistoryCount) && (it != messageVec.end()); ++i, ++it)
  {
    auto msgIt = messages.find(*it);
    if (msgIt == messages.end())
    {
      LOG_WARNING("error finding message");
      continue;
    }

    const ChatMessage& msg = msgIt->second;
    std::string text = msg.text;
    StrUtil::ReplaceString(text, "\n", " ");
    if (text.empty())
    {
      LOG_TRACE("skip empty msg text");
      continue;
    }

    std::string name = GetContactNameIncludingSelf(profileId, msg.senderId);
    StrUtil::ReplaceString(name, ":", "");
    StrUtil::ReplaceString(name, "\n", " ");
    if (name.empty())
    {
      LOG_TRACE("skip empty sender name");
      continue;
    }

    std::string line = name + ": " + text + "\n";
    historyStr = line + historyStr;
  }

  if (historyStr.empty())
  {
    LOG_WARNING("no message history extracted");
    return false;
  }

  std::string selfName = GetContactNameIncludingSelf(profileId, GetSelfId(profileId));
  StrUtil::ReplaceString(selfName, ":", "");
  StrUtil::ReplaceString(selfName, "\n", " ");
  historyStr += selfName + ":\n";

  std::string tempPath = FileUtil::GetTempDir() + "/history.txt";
  FileUtil::WriteFile(tempPath, historyStr);

  static const std::string autoComposeCommand = UiConfig::GetStr("auto_compose_command");
  std::string cmd = autoComposeCommand;
  if (cmd.empty())
  {
    // use bundled compose script, extracted on each use as the temp dir is transient
    const std::string scriptPath = FileUtil::GetTempDir() + "/compose";
    FileUtil::WriteFile(scriptPath, std::string((const char*)ComposeScript, sizeof(ComposeScript)));
    cmd = "python3 '" + scriptPath + "' -c '%1'";
  }

  std::string str;
  StrUtil::ReplaceString(cmd, "%1", tempPath);
  const bool rv = RunCommand(cmd, &str);
  if (rv)
  {
    int& entryPos = m_EntryPos[profileId][chatId];
    std::wstring& entryStr = m_EntryStr[profileId][chatId];

    if (!m_View->GetEmojiEnabled())
    {
      str = StrUtil::Textize(str);
    }

    if (m_VimMode) BeginVimEdit();
    entryStr = StrUtil::ToWString(str);
    entryPos = (int)entryStr.size();
    if (m_VimMode && !m_VimInsertMode) CommitVimEdit();
  }

  FileUtil::RmFile(tempPath);
  UpdateEntry();
  return rv;
}

bool UiModel::Impl::DescribeImage()
{
  AnyUserKeyInput();

  if (!GetSelectMessageActive()) return false;

  const std::string& profileId = m_CurrentChat.first;
  const std::string& chatId = m_CurrentChat.second;
  const std::vector<std::string>& messageVec = m_MessageVec[profileId][chatId];
  const int messageSelectionOffset = m_MessageSelectionOffset[profileId][chatId];
  if ((messageSelectionOffset < 0) || (messageSelectionOffset >= (int)messageVec.size())) return false;
  auto msgIt = std::next(messageVec.begin(), messageSelectionOffset);

  const std::string imageMsgId = *msgIt;
  auto& messages = m_Messages[profileId][chatId];
  auto srcIt = messages.find(imageMsgId);
  if (srcIt == messages.end()) return false;
  const int64_t imageTimeSent = srcIt->second.timeSent;

  std::string filePath;
  if (!GetMessageAttachmentPath(filePath, DownloadFileActionNone))
  {
    LOG_WARNING("no downloaded image attachment on current message");
    return false;
  }

  static const std::string describeImageCommand = UiConfig::GetStr("describe_image_command");
  std::string cmd = describeImageCommand;
  std::string scriptPath;
  if (cmd.empty())
  {
    scriptPath = FileUtil::GetTempDir() + "/describe";
    FileUtil::WriteFile(scriptPath, std::string((const char*)DescribeScript, sizeof(DescribeScript)));
    cmd = "python3 '" + scriptPath + "' -i '%1'";
  }

  std::string str;
  StrUtil::ReplaceString(cmd, "%1", StrUtil::EscapeSingleQuote(filePath));
  const bool rv = RunCommand(cmd, &str);
  if (!scriptPath.empty()) FileUtil::RmFile(scriptPath);
  if (rv)
  {
    if (!str.empty() && str.back() == '\n') str.pop_back();

    const std::string localId = "local-desc:" + imageMsgId;
    ChatMessage localMsg;
    localMsg.id = localId;
    localMsg.senderId = "AI";
    localMsg.text = "[AI] " + str;
    localMsg.timeSent = imageTimeSent + 1;
    localMsg.isOutgoing = false;
    localMsg.isRead = true;

    std::vector<std::string>& msgVec = m_MessageVec[profileId][chatId];
    const int viewportOffset = m_MessageOffset[profileId][chatId];
    const std::string viewportMessageId = ((viewportOffset >= 0) && (viewportOffset < (int)msgVec.size())) ?
      msgVec[viewportOffset] : "";
    auto existingIt = messages.find(localId);
    if (existingIt == messages.end())
    {
      msgVec.push_back(localId);
    }
    messages[localId] = localMsg;

    std::sort(msgVec.begin(), msgVec.end(),
              [&](const std::string& lhs, const std::string& rhs) -> bool
    {
      return messages.at(lhs).timeSent > messages.at(rhs).timeSent;
    });

    auto imageIt = std::find(msgVec.begin(), msgVec.end(), imageMsgId);
    if (imageIt != msgVec.end())
    {
      m_MessageSelectionOffset[profileId][chatId] = std::distance(msgVec.begin(), imageIt);
    }
    auto viewportIt = std::find(msgVec.begin(), msgVec.end(), viewportMessageId);
    if (viewportIt != msgVec.end())
    {
      m_MessageOffset[profileId][chatId] = std::distance(msgVec.begin(), viewportIt);
    }

    UpdateHistory();
  }

  return rv;
}

// ---------------------------------------------------------------------
// UiModel
// ---------------------------------------------------------------------

UiModel::UiModel()
  : m_Impl(this)
{
}

UiModel::~UiModel()
{
}

void UiModel::Init()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().Init();
}

void UiModel::Cleanup()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().Cleanup();
}

void UiModel::ReinitView()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().ReinitView();
}

void UiModel::AddProtocol(std::shared_ptr<Protocol> p_Protocol)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().AddProtocol(p_Protocol);
}

std::unordered_map<std::string, std::shared_ptr<Protocol>> UiModel::GetProtocols()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetProtocols();
}

bool UiModel::IsMultipleProfiles()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().IsMultipleProfiles();
}

void UiModel::Draw()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().Draw();
}

void UiModel::KeyHandler(wint_t p_Key)
{
  if (UiKeyInput::IsPasteKey(p_Key))
  {
    OnTerminalPaste();
    return;
  }

  static wint_t keyPrevPage = UiKeyConfig::GetKey("prev_page");
  static wint_t keyNextPage = UiKeyConfig::GetKey("next_page");
  static wint_t keyEnd = UiKeyConfig::GetKey("end");
  static wint_t keyHome = UiKeyConfig::GetKey("home");

  static wint_t keySendMsg = UiKeyConfig::GetKey("send_msg");
  static wint_t keyNextChat = UiKeyConfig::GetKey("next_chat");
  static wint_t keyPrevChat = UiKeyConfig::GetKey("prev_chat");
  static wint_t keyUnreadChat = UiKeyConfig::GetKey("unread_chat");

  static wint_t keyQuit = UiKeyConfig::GetKey("quit");
  static wint_t keySelectEmoji = UiKeyConfig::GetKey("select_emoji");
  static wint_t keySelectSkinTone = UiKeyConfig::GetKey("select_skin_tone");
  static wint_t keySelectContact = UiKeyConfig::GetKey("select_contact");
  static wint_t keyTransfer = UiKeyConfig::GetKey("transfer");
  static wint_t keyDeleteMsg = UiKeyConfig::GetKey("delete_msg");
  static wint_t keyDeleteChat = UiKeyConfig::GetKey("delete_chat");
  static wint_t keyArchiveChat = UiKeyConfig::GetKey("archive_chat");
  static wint_t keyPin = UiKeyConfig::GetKey("pin");
  static wint_t keyEditMsg = UiKeyConfig::GetKey("edit_msg");
  static wint_t keyCancel = UiKeyConfig::GetKey("cancel");

  static wint_t keyOpen = UiKeyConfig::GetKey("open");
  static wint_t keyOpenLink = UiKeyConfig::GetKey("open_link");
  static wint_t keyOpenMsg = UiKeyConfig::GetKey("open_msg");
  static wint_t keySave = UiKeyConfig::GetKey("save");

  static wint_t keyCut = UiKeyConfig::GetKey("cut");
  static wint_t keyCopy = UiKeyConfig::GetKey("copy");
  static wint_t keyPaste = UiKeyConfig::GetKey("paste");

  static wint_t keyReact = UiKeyConfig::GetKey("react");
  static wint_t keySpell = UiKeyConfig::GetKey("spell");

  static wint_t keyJumpQuoted = UiKeyConfig::GetKey("jump_quoted");
  static wint_t keyJumpPinned = UiKeyConfig::GetKey("jump_pinned");
  static wint_t keyFind = UiKeyConfig::GetKey("find");
  static wint_t keyFindNext = UiKeyConfig::GetKey("find_next");

  static wint_t keyForwardMsg = UiKeyConfig::GetKey("forward_msg");
  static wint_t keyGotoChat = UiKeyConfig::GetKey("goto_chat");

  static wint_t keyToggleList = UiKeyConfig::GetKey("toggle_list");
  static wint_t keyToggleTop = UiKeyConfig::GetKey("toggle_top");
  static wint_t keyToggleHelp = UiKeyConfig::GetKey("toggle_help");
  static wint_t keyToggleEmoji = UiKeyConfig::GetKey("toggle_emoji");

  static wint_t keyDecreaseListWidth = UiKeyConfig::GetKey("decrease_list_width");
  static wint_t keyIncreaseListWidth = UiKeyConfig::GetKey("increase_list_width");

  static wint_t keyExtEdit = UiKeyConfig::GetKey("ext_edit");
  static wint_t keyExtCall = UiKeyConfig::GetKey("ext_call");

  static wint_t keyOtherCommandsHelp = UiKeyConfig::GetKey("other_commands_help");
  static wint_t keyTerminalFocusIn = UiKeyConfig::GetKey("terminal_focus_in");
  static wint_t keyTerminalFocusOut = UiKeyConfig::GetKey("terminal_focus_out");
  static wint_t keyTerminalResize = UiKeyConfig::GetKey("terminal_resize");

  static wint_t keyAutoCompose = UiKeyConfig::GetKey("auto_compose");
  static wint_t keyDescribeImage = UiKeyConfig::GetKey("describe_image");
  static wint_t keySelectMention = UiKeyConfig::GetKey("select_mention");

  bool isGotoChat = (p_Key == keyGotoChat);
  bool chatNavigationFocused = false;
  if (isGotoChat && iswprint(keyGotoChat))
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    isGotoChat = !GetImpl().GetVimMode() || GetImpl().CanFocusChatNavigation();
    chatNavigationFocused = GetImpl().GetChatNavigationFocused();
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    chatNavigationFocused = GetImpl().GetChatNavigationFocused();
  }

  if (p_Key == keyTerminalResize)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().TerminalResize();
  }
  else if (p_Key == keyTerminalFocusIn)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().SetTerminalActive(true);
  }
  else if (p_Key == keyTerminalFocusOut)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().SetTerminalActive(false);
  }
  else if (p_Key == keyToggleHelp)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyToggleHelp();
  }
  else if (p_Key == keyToggleList)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyToggleList();
  }
  else if (p_Key == keyToggleTop)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyToggleTop();
  }
  else if (p_Key == keyToggleEmoji)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyToggleEmoji();
  }
  else if (p_Key == keyQuit)
  {
    OnKeyQuit();
  }
  else if (p_Key == keyOtherCommandsHelp)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyOtherCommandsHelp();
  }
  else if (p_Key == keyDecreaseListWidth)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyDecreaseListWidth();
  }
  else if (p_Key == keyIncreaseListWidth)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyIncreaseListWidth();
  }
  else if (chatNavigationFocused)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ChatNavigationKeyHandler(p_Key);
  }
  else if (p_Key == keyNextChat)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyNextChat();
  }
  else if (p_Key == keyPrevChat)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyPrevChat();
  }
  else if (p_Key == keyUnreadChat)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyUnreadChat();
  }
  else if (p_Key == keyPrevPage)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyPrevPage();
  }
  else if (p_Key == keyNextPage)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyNextPage();
  }
  else if (p_Key == keyHome)
  {
    bool performedFetchAllCache = false;
    {
      std::unique_lock<owned_mutex> lock(m_ModelMutex);
      performedFetchAllCache = GetImpl().OnKeyHomeFetchCache();
    }

    if (performedFetchAllCache)
    {
      TimeUtil::Sleep(0.2); // @todo: wait for request completion, with timeout
    }

    {
      std::unique_lock<owned_mutex> lock(m_ModelMutex);
      GetImpl().OnKeyHomeFetchNext();
    }
  }
  else if (p_Key == keyEnd)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyEnd();
  }
  else if (p_Key == keySendMsg)
  {
    OnKeySendMsg();
  }
  else if (p_Key == keyExtEdit)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyExtEdit();
  }
  else if (p_Key == keyDeleteMsg)
  {
    OnKeyDeleteMsg();
  }
  else if (p_Key == keyDeleteChat)
  {
    OnKeyDeleteChat();
  }
  else if (p_Key == keyArchiveChat)
  {
    OnKeyArchiveChat();
  }
  else if (p_Key == keyPin)
  {
    OnKeyPin();
  }
  else if (p_Key == keyOpen)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyOpenAttachment();
  }
  else if (p_Key == keyOpenLink)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyOpenLink();
  }
  else if (p_Key == keySave)
  {
    OnKeySaveAttachment();
  }
  else if (p_Key == keyTransfer)
  {
    OnKeyTransfer();
  }
  else if (p_Key == keySelectEmoji)
  {
    OnKeySelectEmoji();
  }
  else if (p_Key == keySelectSkinTone)
  {
    OnKeySelectSkinTone();
  }
  else if (p_Key == keySelectContact)
  {
    OnKeySelectContact();
  }
  else if (p_Key == keyCut)
  {
    OnKeyCut();
  }
  else if (p_Key == keyCopy)
  {
    OnKeyCopy();
  }
  else if (p_Key == keyPaste)
  {
    OnKeyPaste();
  }
  else if (p_Key == keyReact)
  {
    OnKeyReact();
  }
  else if (p_Key == keySpell)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeySpell();
  }
  else if (p_Key == keyEditMsg)
  {
    OnKeyEditMsg();
  }
  else if (p_Key == keyCancel)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyCancel();
  }
  else if (p_Key == keyOpenMsg)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyOpenMsg();
  }
  else if (p_Key == keyExtCall)
  {
    OnKeyExtCall();
  }
  else if (p_Key == keyJumpQuoted)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyJumpQuoted();
  }
  else if (p_Key == keyJumpPinned)
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyJumpPinned();
  }
  else if (p_Key == keyFind)
  {
    OnKeyFind();
  }
  else if (p_Key == keyFindNext)
  {
    OnKeyFindNext();
  }
  else if (p_Key == keyForwardMsg)
  {
    OnKeyForwardMsg();
  }
  else if (isGotoChat)
  {
    OnKeyGotoChat();
  }
  else if (p_Key == keySelectMention)
  {
    OnKeySelectMention();
  }
  else if (p_Key == keyAutoCompose)
  {
    OnKeyAutoCompose();
  }
  else if (p_Key == keyDescribeImage)
  {
    OnKeyDescribeImage();
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().VimKeyHandler(p_Key);
  }
}

void UiModel::MessageHandler(std::shared_ptr<ServiceMessage> p_ServiceMessage)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().MessageHandler(p_ServiceMessage);
}

bool UiModel::Process()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  if (GetImpl().IsProtocolUiControlActive())
  {
    GetImpl().HandleProtocolUiControlStart();

    while (GetImpl().IsProtocolUiControlActive())
    {
      lock.unlock();
      TimeUtil::Sleep(0.050); // match GetKey timeout
      lock.lock();
    }

    GetImpl().HandleProtocolUiControlEnd();
  }

  const bool rv = GetImpl().Process();
  const std::string sendFailedText = GetImpl().TakeSendFailedText();
  lock.unlock();

  // Open modal dialog without model mutex held
  if (!sendFailedText.empty())
  {
    MessageDialog("Warning", sendFailedText, 0.7, 6);
  }

  return rv;
}

void UiModel::RequestContacts()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().RequestContacts();
}

int UiModel::GetScreenWidth()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetScreenWidth();
}

int UiModel::GetScreenHeight()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetScreenHeight();
}

void UiModel::GetAvailableEmojis(std::set<std::string>& p_AvailableEmojis, bool& p_Pending)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().GetAvailableEmojis(p_AvailableEmojis, p_Pending);
}

std::vector<std::pair<std::string, std::string>> UiModel::GetChatVec()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetChatVec();
}

std::string UiModel::GetContactListName(const std::string& p_ProfileId, const std::string& p_ChatId, bool p_AllowId,
                                        bool p_AllowAlias)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetContactListName(p_ProfileId, p_ChatId, p_AllowId, p_AllowAlias);
}

bool UiModel::IsContactSelf(const std::string& p_ProfileId, const std::string& p_ContactId)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().IsContactSelf(p_ProfileId, p_ContactId);
}

std::unordered_map<std::string, std::unordered_map<std::string, ContactInfo>> UiModel::GetContactInfos()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetContactInfos();
}

std::string UiModel::GetProfileDisplayName(const std::string& p_ProfileId)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetProfileDisplayName(p_ProfileId);
}

std::string UiModel::GetProfileSuffix(const std::string& p_ProfileId)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetProfileSuffix(p_ProfileId);
}

int64_t UiModel::GetContactInfosUpdateTime()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetContactInfosUpdateTime();
}

int64_t UiModel::GetGroupMembersUpdateTime()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetGroupMembersUpdateTime();
}

void UiModel::RequestGroupMembers(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().RequestGroupMembers(p_ProfileId, p_ChatId);
}

std::vector<std::string> UiModel::GetGroupMembers(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetGroupMembers(p_ProfileId, p_ChatId);
}

bool UiModel::GetEmojiEnabled()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetEmojiEnabled();
}

int UiModel::GetHelpOffset()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  return GetImpl().GetHelpOffset();
}

void UiModel::SetHelpOffset(int p_HelpOffset)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().SetHelpOffset(p_HelpOffset);
}

void UiModel::SetMessageDialogActive(bool p_MessageDialogActive)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().SetMessageDialogActive(p_MessageDialogActive);
}

void UiModel::SetListDialogActive(bool p_ListDialogActive)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().SetListDialogActive(p_ListDialogActive);
}

void UiModel::SetFileListDialogActive(bool p_FileListDialogActive)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().SetFileListDialogActive(p_FileListDialogActive);
}

void UiModel::SetStatusOnline(const std::string& p_ProfileId, bool p_IsOnline)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().SetStatusOnline(p_ProfileId, p_IsOnline);
}

void UiModel::SetTerminalActive(bool p_TerminalActive)
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().SetTerminalActive(p_TerminalActive);
}

bool UiModel::GetChatIsUnreadLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatIsUnread(p_ProfileId, p_ChatId);
}

bool UiModel::GetChatIsPinnedLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatIsPinned(p_ProfileId, p_ChatId);
}

std::string UiModel::GetChatStatusLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatStatus(p_ProfileId, p_ChatId);
}

std::vector<std::pair<std::string, std::string>>& UiModel::GetChatVecLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatVec();
}

std::string UiModel::GetContactListNameLocked(const std::string& p_ProfileId, const std::string& p_ChatId,
                                              bool p_AllowId, bool p_AllowAlias)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetContactListName(p_ProfileId, p_ChatId, p_AllowId, p_AllowAlias);
}

std::string UiModel::GetContactNameLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetContactName(p_ProfileId, p_ChatId);
}

std::string UiModel::GetContactPhoneLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetContactPhone(p_ProfileId, p_ChatId);
}

int UiModel::GetCurrentChatIndexLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetCurrentChatIndex();
}

std::pair<std::string, std::string>& UiModel::GetCurrentChatLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetCurrentChat();
}

bool UiModel::GetEditMessageActiveLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetEditMessageActive();
}

bool UiModel::GetEmojiEnabledLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetEmojiEnabled();
}

int UiModel::GetEntryPosLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetEntryPos();
}

std::wstring UiModel::GetEntryStrLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetEntryStr();
}

bool UiModel::GetVimInsertModeLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetVimInsertMode();
}

bool UiModel::GetVimModeLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetVimMode();
}

bool UiModel::GetVimVisualLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetVimVisual();
}

int UiModel::GetVimVisualAnchorLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetVimVisualAnchor();
}

bool UiModel::GetChatNavigationFocusedLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatNavigationFocused();
}

bool UiModel::GetChatNavigationFilteringLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatNavigationFiltering();
}

std::wstring UiModel::GetChatNavigationQueryLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatNavigationQuery();
}

std::vector<UiChatListItem> UiModel::GetChatNavigationVisibleItemsLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatNavigationVisibleItems();
}

UiChatListItem UiModel::GetChatNavigationCandidateLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetChatNavigationCandidate();
}

int UiModel::GetHelpOffsetLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetHelpOffset();
}

int64_t UiModel::GetLastMessageTimeLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetLastMessageTime(p_ProfileId, p_ChatId);
}

bool UiModel::GetListDialogActiveLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetListDialogActive();
}

bool UiModel::GetFileListDialogActiveLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetFileListDialogActive();
}

bool UiModel::GetMessageDialogActiveLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetMessageDialogActive();
}

int UiModel::GetMessageOffsetLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetMessageOffset(p_ProfileId, p_ChatId);
}

int UiModel::GetMessageSelectionOffsetLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetMessageSelectionOffset(p_ProfileId, p_ChatId);
}

std::unordered_map<std::string, ChatMessage>& UiModel::GetMessagesLocked(const std::string& p_ProfileId,
                                                                         const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetMessages(p_ProfileId, p_ChatId);
}

std::vector<std::string>& UiModel::GetMessageVecLocked(const std::string& p_ProfileId, const std::string& p_ChatId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetMessageVec(p_ProfileId, p_ChatId);
}

std::string UiModel::GetProfileDisplayNameLocked(const std::string& p_ProfileId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetProfileDisplayName(p_ProfileId);
}

std::string UiModel::GetProfileSuffixLocked(const std::string& p_ProfileId)
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetProfileSuffix(p_ProfileId);
}

bool UiModel::GetSelectMessageActiveLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().GetSelectMessageActive();
}

void UiModel::DownloadAttachmentLocked(const std::string& p_ProfileId, const std::string& p_ChatId,
                                       const std::string& p_MsgId,
                                       const std::string& p_FileId, DownloadFileAction p_DownloadFileAction)
{
  nc_assert(m_ModelMutex.owns_lock());
  GetImpl().DownloadAttachment(p_ProfileId, p_ChatId, p_MsgId, p_FileId, p_DownloadFileAction);
}

void UiModel::FetchCachedMessageLocked(const std::string& p_ProfileId, const std::string& p_ChatId,
                                       const std::string& p_MsgId)
{
  nc_assert(m_ModelMutex.owns_lock());
  GetImpl().FetchCachedMessage(p_ProfileId, p_ChatId, p_MsgId);
}

bool UiModel::IsMultipleProfilesLocked()
{
  nc_assert(m_ModelMutex.owns_lock());
  return GetImpl().IsMultipleProfiles();
}

void UiModel::MarkReadLocked(const std::string& p_ProfileId, const std::string& p_ChatId, const std::string& p_MsgId,
                             bool p_WasUnread)
{
  nc_assert(m_ModelMutex.owns_lock());
  GetImpl().MarkRead(p_ProfileId, p_ChatId, p_MsgId, p_WasUnread);
}

void UiModel::OnStatusUpdateLocked(uint32_t p_Status)
{
  nc_assert(m_ModelMutex.owns_lock());
  GetImpl().OnStatusUpdate(p_Status);
}

void UiModel::OnKeyGotoChat()
{
  // Pre-req
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetEditMessageActive()) return;
    if (GetImpl().GetVimMode())
    {
      if (!GetImpl().CanFocusChatNavigation()) return;
      GetImpl().FocusChatNavigation();
      return;
    }
  }

  // Open modal dialog without model mutex held
  UiDialogParams params(this, "Go to Chat", 0.75, 0.65);
  UiChatListDialog dialog(params);
  if (dialog.Run())
  {
    UiChatListItem selectedChatListItem = dialog.GetSelectedChatItem();
    std::pair<std::string, std::string> newCurrentChat =
      std::make_pair(selectedChatListItem.profileId, selectedChatListItem.chatId);

    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().GotoChat(newCurrentChat);
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ReinitView();
  }
}

std::vector<std::string> UiModel::SelectFile()
{
  std::vector<std::string> filePaths;
  static const std::string filePickerCommand = UiConfig::GetStr("file_picker_command");
  if (!filePickerCommand.empty())
  {
    {
      std::unique_lock<owned_mutex> lock(m_ModelMutex);
      GetImpl().TerminalControlPause();
    }
    std::string outPath = FileUtil::GetTempDir() + "/filepicker.txt";
    std::string cmd = "2>&1 " + filePickerCommand;
    StrUtil::ReplaceString(cmd, "%1", outPath);

    // run command
    LOG_TRACE("cmd \"%s\" start", cmd.c_str());
    int rv = SysUtil::System(cmd);
    if (rv == 0)
    {
      std::string filesStr = FileUtil::ReadFile(outPath);
      if (!filesStr.empty())
      {
        filePaths = StrUtil::Split(filesStr, '\n');
        std::set<std::string> filePathsSet = ToSet(filePaths); // hack to handle nnn's duplicate results
        filePathsSet.erase(""); // remove empty element
        filePaths = ToVector(filePathsSet);
      }
    }
    else
    {
      LOG_WARNING("cmd \"%s\" failed (%d)", cmd.c_str(), rv);
    }

    FileUtil::RmFile(outPath);

    {
      std::unique_lock<owned_mutex> lock(m_ModelMutex);
      GetImpl().TerminalControlResume();
    }
  }
  else
  {
    static std::string currentDir;
    static const bool filePickerPersistDir = UiConfig::GetBool("file_picker_persist_dir");
    if (!filePickerPersistDir || currentDir.empty())
    {
      currentDir = FileUtil::GetCurrentWorkingDir();
    }

    UiDialogParams params(this, "Send File", 0.75, 0.65);
    UiFileListDialog dialog(params, currentDir);
    if (dialog.Run())
    {
      std::string filePath = dialog.GetSelectedPath();
      filePaths = std::vector<std::string>({ filePath });
      currentDir = dialog.GetCurrentDir();
    }
  }

  return filePaths;
}

void UiModel::OnKeyTransfer()
{
  // Pre-req
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetEditMessageActive()) return;
  }

  // Open modal dialog without model mutex held
  std::vector<std::string> filePaths = SelectFile();

  // Perform transfer
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().TransferFile(filePaths);
}

void UiModel::OnKeySelectEmoji()
{
  // Open modal dialog without model mutex held
  UiDialogParams params(this, "Insert Emoji", 0.75, 0.65);
  UiEmojiListDialog dialog(params);
  if (dialog.Run())
  {
    const std::wstring emoji = dialog.GetSelectedEmoji(GetEmojiEnabled());
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().InsertEmoji(emoji);
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ReinitView();
  }
}

void UiModel::OnKeySelectSkinTone()
{
  const int configuredTone = UiConfig::GetNum("emoji_skin_tone");
  const EmojiSkinTone currentTone = ((configuredTone >= EmojiSkinToneNeutral) &&
                                     (configuredTone <= EmojiSkinToneDark)) ?
                                    static_cast<EmojiSkinTone>(configuredTone) : EmojiSkinToneNeutral;
  UiDialogParams params(this, "Select Skin Tone", 0.5, 8);
  UiSkinToneListDialog dialog(params, currentTone);
  if (dialog.Run())
  {
    UiConfig::SetNum("emoji_skin_tone", static_cast<int>(dialog.GetSelectedTone()));
    UiConfig::Save();
  }

  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().ReinitView();
}

void UiModel::OnKeySelectContact()
{
  // Pre-req
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetEditMessageActive()) return;
  }

  // Open modal dialog without model mutex held
  UiDialogParams params(this, "Open Chat", 0.75, 0.65);
  UiContactListDialog dialog(params);
  if (dialog.Run())
  {
    UiContactListItem selectedContact = dialog.GetSelectedContactItem();
    std::string profileId = selectedContact.profileId;
    std::string userId = selectedContact.contactId;
    std::pair<std::string, std::string> newChat = std::make_pair(profileId, userId);
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OpenCreateChat(newChat);
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ReinitView();
  }
}

void UiModel::OnKeySelectMention()
{
  std::string profileId;
  std::string chatId;
  bool isGroup = false;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetEditMessageActive()) return;

    profileId = GetImpl().GetCurrentChat().first;
    chatId = GetImpl().GetCurrentChat().second;
    isGroup = GetImpl().GetChatInfoIsGroup(profileId, chatId);
  }

  if (!isGroup)
  {
    MessageDialog("Warning", "Mentions only supported in group chats.", 0.7, 5);
    return;
  }

  // Open modal dialog without model mutex held
  UiDialogParams params(this, "Mention", 0.75, 0.65);
  UiGroupMemberListDialog dialog(params, profileId, chatId);
  if (dialog.Run())
  {
    UiGroupMemberListItem item = dialog.GetSelectedItem();
    std::string contactName;
    {
      std::unique_lock<owned_mutex> lock(m_ModelMutex);
      contactName = GetImpl().GetContactListName(profileId, item.memberId, false /*p_AllowId*/,
                                                 false /*p_AllowAlias*/);
    }

    if (contactName.empty())
    {
      contactName = item.name;
    }

    bool hasSpace = (contactName.find(' ') != std::string::npos);
    static const bool mentionsQuoted = AppConfig::GetBool("mentions_quoted");
    std::string mentionText;
    if (mentionsQuoted && hasSpace)
    {
      mentionText = "@[" + contactName + "]";
    }
    else
    {
      mentionText = "@" + contactName;
    }

    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().InsertText(StrUtil::ToWString(mentionText));
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ReinitView();
  }
}

void UiModel::OnKeyReact()
{
  // Pre-req
  std::string profileId;
  std::string chatId;
  std::string senderId;
  std::string msgId;
  std::string selfEmoji;
  bool hasLimitedReactions = false;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (!GetImpl().GetSelectMessageActive() || GetImpl().GetEditMessageActive()) return;

    bool messageExists = GetImpl().PreReact(profileId, chatId, senderId, msgId, selfEmoji, hasLimitedReactions);
    if (!messageExists) return;
  }

  // Open modal dialog without model mutex held
  UiDialogParams params(this, "Set Reaction", 0.75, 0.65);
  UiEmojiListDialog dialog(params, selfEmoji, true /*p_HasNone*/, hasLimitedReactions);
  if (dialog.Run())
  {
    std::string emoji = StrUtil::ToString(dialog.GetSelectedEmoji(true /*p_EmojiEnabled*/));
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().SetReact(profileId, chatId, senderId, msgId, selfEmoji, emoji);
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ReinitView();
  }
}

void UiModel::OnKeyFind()
{
  // Pre-req
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetEditMessageActive()) return;

    GetImpl().SetFindMessageActive(true);
  }

  // Open modal dialog without model mutex held
  UiDialogParams params(this, "Find", 0.5, 5);
  UiTextInputDialog textInputDialog(params, "Text: ", m_FindText);
  if (textInputDialog.Run())
  {
    m_FindText = textInputDialog.GetInput();
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().Find(m_FindText);
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ReinitView();
  }
}

void UiModel::OnKeyFindNext()
{
  if (m_FindText.empty())
  {
    OnKeyFind();
    return;
  }

  // Pre-req
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetEditMessageActive() || GetImpl().GetFindMessageActive()) return;

    GetImpl().SetFindMessageActive(true);
  }

  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().Find(m_FindText);
  }
}

void UiModel::OnKeyForwardMsg()
{
  // Pre-req
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (!GetImpl().GetSelectMessageActive() || GetImpl().GetEditMessageActive()) return;
  }

  // Open modal dialog without model mutex held
  UiDialogParams params(this, "Forward to Chat", 0.75, 0.65);
  UiChatListDialog dialog(params);

  if (dialog.Run())
  {
    UiChatListItem selectedChatListItem = dialog.GetSelectedChatItem();
    std::pair<std::string, std::string> selectedChat =
      std::make_pair(selectedChatListItem.profileId, selectedChatListItem.chatId);

    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ForwardMessage(selectedChat);
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().ReinitView();
  }
}

bool UiModel::MessageDialog(const std::string& p_Title, const std::string& p_Text, float p_WReq, float p_HReq)
{
  UiDialogParams params(this, p_Title, p_WReq, p_HReq);
  UiMessageDialog messageDialog(params, p_Text);
  bool rv = messageDialog.Run();
  ReinitView();
  return rv;
}

void UiModel::OnKeySendMsg()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  const std::string sendBlockedReason = GetImpl().GetSendBlockedReason();
  if (sendBlockedReason.empty())
  {
    GetImpl().OnKeySendMsg();
    return;
  }

  lock.unlock();
  MessageDialog("Warning", sendBlockedReason, 0.7, 5);
}

void UiModel::OnKeyDeleteMsg()
{
  // Pre-req
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (!GetImpl().GetSelectMessageActive() || GetImpl().GetEditMessageActive()) return;
  }

  // Open modal dialog without model mutex held
  static const bool confirmDeletion = UiConfig::GetBool("confirm_deletion");
  if (confirmDeletion)
  {
    if (!MessageDialog("Confirmation", "Confirm message deletion?", 0.5, 5))
    {
      return;
    }
  }

  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().OnKeyDeleteMsg();
}

void UiModel::OnKeyDeleteChat()
{
  // Pre-req
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetSelectMessageActive() || GetImpl().GetEditMessageActive()) return;
  }

  // Open modal dialog without model mutex held
  static const bool confirmDeletion = UiConfig::GetBool("confirm_deletion");
  if (confirmDeletion)
  {
    if (!MessageDialog("Confirmation", "Confirm chat deletion?", 0.5, 5))
    {
      return;
    }
  }

  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().OnKeyDeleteChat();
}

void UiModel::OnKeyArchiveChat()
{
  bool hasFeature = false;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetSelectMessageActive() || GetImpl().GetEditMessageActive()) return;

    const std::string& profileId = GetImpl().GetCurrentChat().first;
    hasFeature = GetImpl().HasProtocolFeature(profileId, FeatureArchiveChat);
  }

  if (!hasFeature)
  {
    MessageDialog("Warning", "Protocol does not support archiving.", 0.7, 5);
    return;
  }

  // Open modal dialog without model mutex held
  static const bool confirmArchiving = UiConfig::GetBool("confirm_archiving");
  if (confirmArchiving)
  {
    if (!MessageDialog("Confirmation", "Confirm chat archiving?", 0.5, 5))
    {
      return;
    }
  }

  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().OnKeyArchiveChat();
}

void UiModel::OnKeyPin()
{
  bool pinMessage = false;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (GetImpl().GetEditMessageActive()) return;

    pinMessage = GetImpl().GetSelectMessageActive();
  }

  if (pinMessage)
  {
    bool hasFeature = false;
    {
      std::unique_lock<owned_mutex> lock(m_ModelMutex);
      const std::string& profileId = GetImpl().GetCurrentChat().first;
      hasFeature = GetImpl().HasProtocolFeature(profileId, FeaturePinMessage);
    }

    if (!hasFeature)
    {
      MessageDialog("Warning", "Protocol does not support message pinning.", 0.7, 5);
      return;
    }

    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyPinMsg();
  }
  else
  {
    bool hasFeature = false;
    {
      std::unique_lock<owned_mutex> lock(m_ModelMutex);
      const std::string& profileId = GetImpl().GetCurrentChat().first;
      hasFeature = GetImpl().HasProtocolFeature(profileId, FeaturePinChat);
    }

    if (!hasFeature)
    {
      MessageDialog("Warning", "Protocol does not support chat pinning.", 0.7, 5);
      return;
    }

    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().OnKeyPinChat();
  }
}

void UiModel::OnKeySaveAttachment()
{
  std::string dstFilePath;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    dstFilePath = GetImpl().OnKeySaveAttachment();
  }

  // Open modal dialog without model mutex held
  if (!dstFilePath.empty())
  {
    MessageDialog("Notification", "File saved in\n" + dstFilePath, 0.8, 6);
  }
}

void UiModel::OnKeyEditMsg()
{
  // Pre-req
  bool isAllowed = false;
  std::string profileId;
  std::string chatId;
  std::string msgId;
  std::string msgDialogText;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (!GetImpl().GetSelectMessageActive() || GetImpl().GetEditMessageActive()) return;

    isAllowed = GetImpl().PreEditMsg(profileId, chatId, msgId, msgDialogText);
  }

  // Open modal dialog without model mutex held
  if (!isAllowed)
  {
    if (!msgDialogText.empty())
    {
      float wReq = (msgDialogText.size() < 40) ? 0.7 : 0.8;
      MessageDialog("Warning", msgDialogText, wReq, 5);
    }
    return;
  }

  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().StartEditMsg(profileId, chatId, msgId);
}

void UiModel::OnKeyQuit()
{
  if (Status::Get(Status::FlagSyncing) & Status::FlagSyncing)
  {
    if (!MessageDialog("Confirmation", "Syncing in progress, confirm exit?", 0.75, 5))
    {
      return;
    }
  }

  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().OnKeyQuit();
}

void UiModel::OnKeyExtCall()
{
  std::string phone;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    phone = GetImpl().PreExtCall();
  }

  if (phone.empty())
  {
    MessageDialog("Warning", "Contact phone number unknown.", 0.7, 5);
    return;
  }

  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().StartExtCall(phone);
}

void UiModel::OnKeyAutoCompose()
{
  static const bool autoComposeEnabled = [&]()
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    return UiConfig::GetBool("auto_compose_enabled");
  }();

  if (!autoComposeEnabled)
  {
    MessageDialog("Warning", "Auto-compose not enabled.", 0.7, 5);
    return;
  }

  bool rv = false;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    rv = GetImpl().AutoCompose();
  }

  if (!rv)
  {
    MessageDialog("Warning", "Auto-compose failed.", 0.7, 5);
  }
}

void UiModel::OnKeyDescribeImage()
{
  bool rv = false;
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    rv = GetImpl().DescribeImage();
  }

  if (!rv)
  {
    MessageDialog("Warning", "Describe image failed. Ensure the message has a downloaded image attachment.", 0.7, 5);
  }
}

void UiModel::OnKeyCut()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().Cut();
}

void UiModel::OnKeyCopy()
{
  std::unique_lock<owned_mutex> lock(m_ModelMutex);
  GetImpl().Copy();
}

void UiModel::OnKeyPaste()
{
  if (Clipboard::HasImage())
  {
    // Open modal dialog without model mutex held
    static const bool confirmSendPastedImage = UiConfig::GetBool("confirm_send_pasted_image");
    if (confirmSendPastedImage)
    {
      if (!MessageDialog("Confirmation", "Send pasted image?", 0.5, 5))
      {
        return;
      }
    }

    const std::string tempPath = PastedImagePath(".png");
    if (!Clipboard::GetImage(tempPath))
    {
      MessageDialog("Warning", "Failed getting clipboard image.", 0.7, 5);
      return;
    }

    SendPastedImage(tempPath);
  }
  else
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    GetImpl().Paste();
  }
}

void UiModel::OnTerminalPaste()
{
  const UiTerminalPaste::Paste paste = UiKeyInput::TakePaste();
  if (!paste.error.empty())
  {
    MessageDialog("Warning", paste.error, 0.7, 5);
    return;
  }

  const std::string extension = UiTerminalPaste::ImageExtension(paste.mime);
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (paste.context != UiKeyInput::GetPasteContext()) return;
    if (GetImpl().GetChatNavigationFocused())
    {
      if (extension.empty()) GetImpl().PasteText(paste.data);
      return;
    }
    const auto& chat = GetImpl().GetCurrentChat();
    if (chat.first.empty() || chat.second.empty()) return;
    if (extension.empty())
    {
      GetImpl().PasteText(paste.data);
      return;
    }
    if (GetImpl().GetEditMessageActive() || paste.data.empty()) return;
  }

  const std::string path = PastedImagePath(extension);
  std::ofstream image(path, std::ios::binary);
  image.write(paste.data.data(), paste.data.size());
  image.close();
  if (!image)
  {
    FileUtil::RmFile(path);
    MessageDialog("Warning", "Failed saving pasted image.", 0.7, 5);
    return;
  }

  SendPastedImage(path, paste.context);
}

std::string UiModel::PastedImagePath(const std::string& p_Extension)
{
  static unsigned index = 0;
  return FileUtil::GetTempDir() + "/clipboard-" + std::to_string(++index) + p_Extension;
}

void UiModel::SendPastedImage(const std::string& p_Path, uint64_t p_PasteContext)
{
  {
    std::unique_lock<owned_mutex> lock(m_ModelMutex);
    if (p_PasteContext && (p_PasteContext != UiKeyInput::GetPasteContext())) return;
    GetImpl().TransferFile({ p_Path });
  }

  // Allow the asynchronous protocol adapter time to read the file.
  FileUtil::RmFilesByAge(FileUtil::GetTempDir(), "clipboard-*", 60);
}

bool UiModel::IsAttachmentDownloaded(const FileInfo& p_FileInfo)
{
  return UiModel::Impl::IsAttachmentDownloaded(p_FileInfo);
}

bool UiModel::IsAttachmentDownloadable(const FileInfo& p_FileInfo, bool p_AllowRetryFailed)
{
  return UiModel::Impl::IsAttachmentDownloadable(p_FileInfo, p_AllowRetryFailed);
}

// uichatmutedialog.cpp
//
// nchat is distributed under the MIT license, see LICENSE for details.

#include "uichatmutedialog.h"

#include <algorithm>

#include "apputil.h"
#include "strutil.h"
#include "uicolorconfig.h"
#include "uicontroller.h"
#include "uidrawutil.h"
#include "uikeyconfig.h"
#include "uikeyinput.h"
#include "uimodel.h"

UiChatMuteDialog::UiChatMuteDialog(UiModel &p_Model,
                                   const UiChatListItem &p_Target, bool p_Muted)
    : m_Model(p_Model), m_Target(p_Target),
      m_Choices(p_Muted
                    ? decltype(m_Choices){{L"Unmute",
                                           SetChatMuteRequest::Choice::Unmute}}
                    : decltype(m_Choices){
                          {L"8 hours", SetChatMuteRequest::Choice::EightHours},
                          {L"1 week", SetChatMuteRequest::Choice::OneWeek},
                          {L"Always", SetChatMuteRequest::Choice::Always}}) {}

UiChatMuteDialog::~UiChatMuteDialog() { UiKeyInput::CancelPastes(); }

bool UiChatMuteDialog::Run(SetChatMuteRequest::Choice &p_Choice) {
  const wint_t keyReturn = UiKeyConfig::GetKeyCode("KEY_RETURN");
  const wint_t keyEnter = UiKeyConfig::GetKeyCode("KEY_ENTER");
  const wint_t keyUp = UiKeyConfig::GetKeyCode("KEY_UP");
  const wint_t keyDown = UiKeyConfig::GetKeyCode("KEY_DOWN");
  const wint_t keyFocusIn = UiKeyConfig::GetKey("terminal_focus_in");
  const wint_t keyFocusOut = UiKeyConfig::GetKey("terminal_focus_out");
  const wint_t keyResize = UiKeyConfig::GetKey("terminal_resize");
  const wint_t keyQuit = UiKeyConfig::GetKey("quit");
  UiKeyInput::CancelPastes();
  curs_set(0);
  bool resized = false;
  while (!AppUtil::IsTerminateRequested() && Draw(resized)) {
    const wint_t key = UiController::GetKey(50);
    resized = (key == keyResize);
    if ((key == 27) || (key == keyQuit)) {
      return false;
    } else if ((key == keyReturn) || (key == keyEnter) || (key == L'\r')) {
      p_Choice = m_Choices.at(m_Index).second;
      return true;
    } else if (UiKeyInput::IsPasteKey(key)) {
      UiKeyInput::TakePaste();
    } else if ((key == keyUp) || (key == L'k')) {
      m_Index = std::max(m_Index - 1, 0);
    } else if ((key == keyDown) || (key == L'j')) {
      m_Index = std::min(m_Index + 1, (int)m_Choices.size() - 1);
    } else if ((key == keyFocusIn) || (key == keyFocusOut)) {
      m_Model.SetTerminalActive(key == keyFocusIn);
    }
  }
  return false;
}

bool UiChatMuteDialog::Draw(bool p_Resize) {
  if (p_Resize)
    m_Win.reset();

  const int row =
      m_Model.DrawChatMuteBackground(m_Target, m_AnchorRow, p_Resize);
  if (row < 0)
    return false;

  int labelWidth = 0;
  for (const auto &choice : m_Choices)
    labelWidth = std::max(labelWidth, StrUtil::WStringWidth(choice.first));
  const int width = std::min(labelWidth + 4, COLS);
  const int height = (int)m_Choices.size() + 2;
  const int below = row + 1;
  const int y = (below + height <= LINES) ? below : row - height;
  if ((y < 0) || (width < labelWidth + 2))
    return false;

  if (!m_Win || (row != m_AnchorRow))
    m_Win.reset(newwin(height, width, y, 0));
  if (!m_Win)
    return false;
  m_AnchorRow = row;

  WINDOW *win = m_Win.get();
  const int colorPair = UiColorConfig::GetOpaqueDialogColorPair();
  static const int borderAttribute = UiColorConfig::GetAttribute("dialog_attr");
  wbkgdset(win, colorPair | ' ');
  werase(win);
  wattron(win, borderAttribute);
  box(win, 0, 0);
  wattroff(win, borderAttribute);
  const int labelX = (width - labelWidth) / 2;
  for (int i = 0; i < (int)m_Choices.size(); ++i) {
    if (i == m_Index)
      wattron(win, A_REVERSE);
    const std::wstring label =
        StrUtil::TrimPadWString(m_Choices.at(i).first, labelWidth);
    UiDrawUtil::AddWStr(win, i + 1, labelX, label, labelWidth);
    if (i == m_Index)
      wattroff(win, A_REVERSE);
  }
  wnoutrefresh(win);
  doupdate();
  return true;
}
